# Startopia+ Project Structure (Quick Reference)

This note is for every chat in this project. Read it before you change code.
It replaces the old Visual Studio `.vcxproj` layout.

GitHub repo: https://github.com/dbrown1986/StartopiaPlus. Pull files from the `testing` branch by default. Use another branch only when the user asks for it.

## Build System

- The project uses **CMake 3.20+** and builds **32-bit x86 Release** only.
- `CMakeLists.txt` is the only build file. Add new source files, headers, libraries, and targets there.
- Do not edit or add `.vcxproj` files.
- Do not break `CMakePresets.json` or `build.bat`.
- Presets:
  - `msvc-x86` (Visual Studio 2022, Win32): `build/msvc-x86/Release/`
  - `ninja-release` (MSYS2 MinGW32 GCC + Ninja): `build/ninja-release/Release/`
  - `llvm-mingw-x86` (llvm-mingw Clang 32-bit + Ninja): `build/llvm-mingw-x86/Release/`
- Run `build.bat` to build with any of these three toolchains.
- Plugins output to `<build>/<Config>/plugins/`. Tools output to `<build>/<Config>/tools/`.

## Source Layout

```
CMakeLists.txt
CMakePresets.json
build.bat
readme.md
StartopiaPlusPatcher.cpp / .rc / .ico
Shared/                         shared code and the MinHook sources
  mingw_compat.h                force-included on every target
  PatcherCore.cpp, PatcherTypes.h
  MinHook.h, buffer.c, hde32.c, hook.c, trampoline.c
  payloads/Payload_*.cpp
  versions/*.cpp
  imgui*.cpp, stb_vorbis.c, etc.
StartopiaPluginsLoader/
  StartopiaPluginsLoaderDLLMain.cpp
  CheeseburgerMenu/
  QuickSandbox/QuickSandboxDLLMain.cpp
  StartopiaDisplay/
  StartopiaGraphics/
  StartopiaHUD/
  StartopiaMusic/
WAVtoTFA/
DDSConv/                         standalone TGA/PNG/JPG/JPEG/BMP <-> DDT GUI tool
  DDSConvCore.cpp/.h             converter core (no Windows dependencies)
  DDSConvGui.cpp                 Win32 GUI, batch conversion, preview, full-size view, alpha mask, Gemini and built-in AI upscale
  GeminiUpscale.cpp/.h           Gemini API upscale client (WinHTTP, API key from gemini_key.txt)
  UpscaylUpscale.cpp/.h          built-in AI upscale: unpacks the embedded Upscayl engine on first use, then starts it as a child process
  UpscaylResources.h             resource IDs for the embedded Upscayl engine, DLL and models (shared with DDSConv.rc)
  DDSConv.rc                     app icon plus the Upscayl RCDATA resources that are baked into DDSConv.exe
  AGENTS.md                      default Gemini upscale instructions
  Upscayl/                       Upscayl engine (upscayl-bin.exe, vcomp140.dll) and models/ (ncnn models) embedded into DDSConv.exe at build; licence files
  stb_image.h, stb_image_write.h, stb_dxt.h
```

## Language and Compiler Rules

- Code is C++17 for `.cpp` files and C11 for `.c` files. Target is strictly 32-bit x86.
- `Shared/mingw_compat.h` is force-included on all targets. Use its helpers for
  naked functions, code segments, payload markers, and SEH instead of
  compiler-specific syntax.
- Avoid MSVC-only extensions unless they are guarded by `#ifdef _MSC_VER`.
- Keep `Shared/payloads/Payload_*.cpp` and `Shared/versions/*.cpp` compatible with
  `-O2 -fno-stack-protector -ffunction-sections` (GCC/Clang) and `/O2 /GS- /Gy`
  (MSVC) so they fit in the 8 KB `.mod` section.
- Code must build cleanly with `/W3` (MSVC) and `-Wall` (GCC/Clang), with no new warnings.
- Keep static runtime linking working: `/MT` on MSVC, and `-static` /
  `-static-libgcc -static-libstdc++` on MinGW/Clang.
- After a change that touches platform- or compiler-sensitive code, verify with
  `build.bat` on all three toolchains: MSVC, Ninja-GCC, and Ninja-Clang.

## QuickSandbox

- Source: `StartopiaPluginsLoader/QuickSandbox/QuickSandboxDLLMain.cpp`
- CMake target: `QuickSandbox`, linked with `minhook`.
- The plugin is active only when the game starts with `/sandbox` or `/sandbox:<id>`
  (also `-sandbox`, `/sandbox=<id>`). Without that argument it does nothing.
- The source in the GitHub repo already contains the sandbox-settings adaptation
  fix (`hkStartSandbox` keeps the mission and settings selected by the game).
- This fix has not yet been compiled or tested on Windows.
