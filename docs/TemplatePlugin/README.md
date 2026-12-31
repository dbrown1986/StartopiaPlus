# Startopia+ Plugin Templates

Starting files for a new Startopia mod. Copy the folder into the repository, rename the plugin, build a 32-bit DLL, and drop it into `<Startopia>\plugins\`.

## Files

| File | Purpose |
| --- | --- |
| `StartopiaTemplate.h` | Shared helpers: all five build address tables, version detection, logger API wrappers, path helpers, safe memory access, INI helpers, crash logger. |
| `TemplateDLLMain.cpp` | Standard `.dll` plugin. Starts from `DllMain` in a worker thread, also exports `InitializeASI`. |
| `TemplateASI.cpp` | `.asi` style plugin. `DllMain` stays almost empty; startup runs in the `InitializeASI` export. Build it as a 32-bit DLL and rename the file to `.asi`. |
| `StartopiaPluginAPI.h` | Copy of `Shared/StartopiaPluginAPI.h` (included here so the folder builds on its own). |

Both entry files include the same shared header, so the helper functions and address tables are identical. Pick the entry style you want.

## Quick start

1. Copy this folder to `StartopiaPluginsLoader/MyPlugin/` in the Startopia+ source tree.
2. Rename `TemplateDLLMain.cpp` or `TemplateASI.cpp` to `MyPluginDLLMain.cpp`.
3. In that file, change `TEMPLATE_PLUGIN_SOURCE` to `"MyPlugin"`. For the loader's `status` command, this name must match the output file name without `.dll` / `.asi` (case-insensitive).
4. Add your code in `PluginWorker`, after `ST::DetectBuild()` succeeds.
5. Add a target to the root `CMakeLists.txt` (see below).
6. Copy the built file into `<Startopia>\plugins\`. The loader scans `*.dll` and `*.asi` in alphabetical order.

## Build

The project is **32-bit x86 only**, C++17, static runtime. All three toolchains must build without new warnings: MSVC 2022 x86, MSYS2 MinGW32 GCC, and llvm-mingw Clang.

Root `CMakeLists.txt` target example:

```cmake
add_startopia_plugin(MyPlugin MYPLUGIN_EXPORTS
    StartopiaPluginsLoader/MyPlugin/MyPluginDLLMain.cpp
    StartopiaPluginsLoader/MyPlugin/StartopiaTemplate.h
)
target_include_directories(MyPlugin PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Shared"
    "${CMAKE_CURRENT_SOURCE_DIR}/StartopiaPluginsLoader/MyPlugin"
)
# Only needed when TEMPLATE_ENABLE_EXAMPLE_HOOK is 1, or when you use MinHook:
target_link_libraries(MyPlugin PRIVATE minhook)
```

`add_startopia_plugin` already applies `/W3 /sdl /permissive- /FI Shared/mingw_compat.h` on MSVC, `-Wall -include Shared/mingw_compat.h` on GCC/Clang, static runtime linking, plugin output folder, and no `lib` prefix on MinGW.

If you use the example MinHook hook, set `#define TEMPLATE_ENABLE_EXAMPLE_HOOK 1` in your entry file and keep `minhook` linked.

## Supported game builds

The header detects the running build in this order:

1. Match the PE `TimeDateStamp` and verify the `menuInit` code signature.
2. If a repack changed the timestamp, try the code signature alone.

`SizeOfImage` is reported for diagnostics only. Do not use it for detection: Startopia+ Patcher and other tools change the PE image size on patched exes.

| Build | TimeDateStamp | SizeOfImage (stock) | Typical exe |
| --- | --- | --- | --- |
| Retail 1.00 | `0x3B1043EA` | `0x008C3A34` | `startopia_1.00.exe` |
| 1.01 / 1.01b | `0x3B727110` | `0x008CD000` | `startopia_1.01.exe` |
| 1.01.1-b3 | `0x60985B0A` | `0x00857000` | `startopia_1.01.1-b3.exe` |
| 1.01.1-b3_debug | `0x625AC486` | `0x00866000` | `startopia_1.01.1-b3_debug.exe` |
| 1.02 Experimental | `0x4129209B` | `0x0098F000` | `startopia_1.02.exe` |

All addresses in `StartopiaTemplate.h` are **preferred virtual addresses** (`0x004xxxxx`, the numbers shown in Ghidra for the stock exe). Translate them at runtime with `ST::At<T>(va)` or `ST::ToRuntimeAddress(va)`. Never call the raw number directly.

## Addresses included in `kBuilds`

Every field has a value for all five builds.

### Frontend, boot and mission code

| Field | Type | Notes |
| --- | --- | --- |
| `menuInit` | `void __thiscall (void* fm)` | Opens the main menu screens. |
| `frontendUpdate` | `bool __thiscall (void* fm, char mode)` | Builds the frontend screens on state 1 (`mode 1` skips the menu). |
| `bootStep` | `void __fastcall (void* ctx)` | Boot step called just before the direct-start flag check. |
| `startSandbox` | `void __fastcall (uint8_t mode, uint8_t arg)` | Opens the sandbox setup screen. |
| `actionDispatch` | `__fastcall (int fm)` | Runs the action byte at `fm + 0x18`. |

### Frontend data

| Field | Type | Notes |
| --- | --- | --- |
| `frontendMgr` | pointer global | Frontend manager object. |
| `modeFlags` | `int` global | Bit value `0x2` = sandbox setup screen (QuickSandbox clears it with `& ~2u`). |
| `currentFont` | pointer global | Font the text renderer uses now. |
| `defaultFont` | pointer global | Default font set at startup. |

### Gameplay

| Field | Type | Notes |
| --- | --- | --- |
| `attackCheck` | `int __cdecl (void)` | Cursor "can attack this peep" check. Returns 1 allow, 2 deny, 0 other. |
| `cursorTargetId` | `ushort` global | Object id under the cursor. |
| `objectTable` | pointer table global | Entry for an object id is `table + id * 8`. |

The struct comments in `StartopiaTemplate.h` also list the preferred addresses per build.

### Adding your own address

1. Find the function or global in that build's Ghidra dump.
2. Add a field to `struct BuildInfo` with a short comment that says the type and calling convention.
3. Fill in the preferred address for all five builds, or `0` when the build does not have it.
4. Use `ST::At<FnType>(ST::g_build.yourField)`, and check that it is not 0 before calling.

Keep the field order in all five entries in the same order as the struct.

## Logger API

`StartopiaPluginsLoader.dll` exports the shared logging API. `StartopiaPluginAPI.h` wraps it:

| Function | What it does |
| --- | --- |
| `SP_LogWrite(source, level, message)` | Writes a line to `StartopiaPlugins.log` and the optional console. Returns 1 on success, 0 when the loader is absent. |
| `SP_LogSetStatus(source, status)` | Sets the status text shown by the loader's `status` command. `source` must match the plugin file name without extension. |
| `SP_IsConsoleEnabled()` | Returns 1 when the loader console is enabled. |

The template wraps these as `ST::LogInfo`, `ST::LogWarn`, `ST::LogError`, `ST::SetStatus`, and `ST::IsLoaderConsoleEnabled`.

When the loader is absent, `SP_LogWrite` returns 0 and the template appends the line to `<plugin folder>\<source>.log` with a timestamp. You keep getting logs even if someone loads the plugin another way.

The loader can also mirror `plugins\*.log` files and capture `OutputDebugString` when `StartopiaPlugins.ini` enables `[Console] MirrorPluginLogs=1` / `CaptureDebugOutput=1`.

## Other helper functions

| Helper | Use |
| --- | --- |
| `ST::InitPaths(hModule)` | Finds the plugin folder and sets the log and INI paths. Call before log/INI helpers. |
| `ST::GetPluginDirectory()`, `ST::GetGameDirectory(out, size)` | Folder paths. |
| `ST::DetectBuild()` | Identifies the game build and fills `ST::g_build`, `ST::g_gameBase`, timestamps. |
| `ST::ToRuntimeAddress(va)`, `ST::At<T>(va)` | Translate a preferred address to the running process. |
| `ST::IsMemoryReadable(ptr, len)` | Checks committed, readable memory. |
| `ST::ReadBytes`, `ReadU8`, `ReadU16`, `ReadU32`, `ReadFloat`, `ReadPointer` | Safe reads that do not crash on bad pointers. |
| `ST::WriteBytes`, `WriteU8`, `WriteU32`, `WriteFloat` | Safe writes with `VirtualProtect` and a cache flush. |
| `ST::IniReadInt`, `IniReadBool`, `IniReadString`, `IniWriteInt`, `IniWriteBool`, `IniWriteString` | Settings in `<source>.ini` beside the plugin. |
| `ST::InstallCrashLogger()` / `ST::RemoveCrashLogger(handle)` | Vectored exception handler that writes exception code, faulting address (`game+offset`), registers and 8 EBP frames to the plugin log. |

## Loader behaviour and conventions

- Put the file in `<Startopia>\plugins\`. The loader checks that it is a valid 32-bit DLL, calls `DllMain`, then calls `InitializeASI` if exported.
- Do not do heavy work in `DllMain`. Create a thread and wait about 1 second, as the template does. The game has not finished startup when plugins load.
- Check `ST::DetectBuild()` first. Stay idle and log a warning on an unknown build instead of calling unverified addresses.
- Log `game+offset` addresses in crash messages (`eip - g_gameBase`), or the Ghidra-style preferred address (`eip - g_gameBase + 0x00400000`). Both make reports easier to match to a dump.
- Avoid MSVC-only code unless it is guarded by `#ifdef _MSC_VER`. Use `Shared/mingw_compat.h` helpers for naked functions, code segments and SEH. The template avoids SEH altogether.
- Keep functions that run inside hooks small and safe. Never let an exception escape into game code.
- When you call a hooked function, always pass through to the original when the hook has no reason to block it.
- Test on all five builds when possible. At minimum, check one retail build and one b3 build.

## Example hook

Set `TEMPLATE_ENABLE_EXAMPLE_HOOK` to 1 to compile the MinHook example. It hooks `frontendUpdate`, logs the first call, and passes the call through unchanged:

```cpp
typedef bool(__thiscall* tFrontendUpdate)(void* frontendMgr, char mode);
```

Replace that typedef, the target address, and the detour body with your own hook.
