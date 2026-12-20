# Startopia+ Patcher (refactor)

This folder is a new, self-contained copy of the patcher project. The uploaded
original files are not changed.

## Layout

| File | Purpose |
| --- | --- |
| `StartopiaPlusPatcher.cpp` | Entry point: backup, load, read the PE header, pick a build, report. |
| `PatcherTypes.h` | Shared types: `PatchConstants`, runtime state, section layout, `VersionPatch`. |
| `PatcherCore.cpp` | PE work shared by all builds: sections, IAT lookup, hook writing, payload copy. |
| `PayloadCommonImpl.h` | Source template of the injected payload. It is included once per build. |
| `Payload_1_00.cpp` .. `Payload_1_02.cpp` | One payload copy per build, with that build's `.mod`/`.moddat` addresses baked in (`.payload$100`..`$517`). |
| `versions/1.01.cpp` | Verified 1.01 mapping plus the 1.01 trampolines (`.payload$20C`..`$217`). |
| `versions/1.00.cpp` | 1.00 mapping and its own trampolines (`.payload$10C`..`$115`). |
| `versions/1.01.1-b3.cpp` | 1.01.1-b3 mapping and trampolines (`.payload$30C`..`$319`). |
| `versions/1.01.1-b3_debug.cpp` | 1.01.1-b3 debug build mapping and trampolines (`.payload$40C`..`$419`). |
| `versions/1.02.cpp` | 1.02 mapping and trampolines (`.payload$50C`..`.payload$519`). |
| `StartopiaPlusPatcher.vcxproj` | Project file for the new files (Win32, toolset v143, new project GUID). |
| `StartopiaPlusPatcher.sln` | Solution for Visual Studio 2022 with that one project (Debug and Release, Win32). |

Open `StartopiaPlusPatcher.sln` to build. To use the project inside the big
`StartopiaPlus.sln` instead, add it there and map only the x86 solution
platforms to it. It has no x64 configurations on purpose (see build notes).

The project file uses `..\StartopiaPlusPatcher.rc` and `..\startopia_plus.ico`,
so both must sit one folder up. The icon is optional: if it is missing, the
program still builds and just has no custom icon.

## How a build is selected

`patcher::FindVersion()` compares `TimeDateStamp` and `SizeOfImage` against the
registry in `PatcherCore.cpp`, in order:

1. `1.01` - exact match on `0x3B727110` / `0x008CD000`.
2. `1.00` - exact match on `0x3B1043EA` / `0x008C3A34`.
3. `1.01.1-b3` - exact match on `0x60985B0A` / `0x00857000`.
4. `1.01.1-b3_debug` - exact match on `0x625AC486` / `0x00866000`.
5. `1.02` - exact match on `0x4129209B` / `0x0098F000`.

## PE layout of the patched exe

Every build gets its own two appended sections placed directly after that
build's own image. No address is shared between builds:

| Build | Original image end | `.mod` (RX) | `.moddat` (RW) | New `SizeOfImage` |
| --- | --- | --- | --- | --- |
| 1.00 | `0x00CC3A34` -> `0x00CC4000` | `0x00CC4000` | `0x00CC6000` | `0x008C9000` |
| 1.01 | `0x00CCD000` | `0x00CCD000` | `0x00CCF000` | `0x008D2000` |
| 1.01.1-b3 | `0x00C57000` | `0x00C57000` | `0x00C59000` | `0x0085C000` |
| 1.01.1-b3_debug | `0x00C66000` | `0x00C66000` | `0x00C68000` | `0x0086B000` |
| 1.02 | `0x00D8F000` | `0x00D8F000` | `0x00D91000` | `0x00994000` |

Each build has its own payload copy (`Payload_1_*.cpp`) compiled with its own
addresses, and its own trampolines in `versions/`. The shared code template has
no addresses; only the per-build copy does. That removes the old failure where
one fixed `.mod` address (sized for 1.02) was used by every build.

Two more rules keep the result loadable:

- `SizeOfImage` is set to cover both new sections, rounded up to the section
  alignment. The old code added the two section sizes to the old value, which
  was correct only for 1.02; the other builds then had an image that did not
  cover the new sections and Windows showed "This app can't run on your PC".
- The new raw data goes after the last section when the file only carries
  alignment padding there (as the original 1.01 patcher did). When the file has
  real extra data past its last section (1.00 carries about 800 KB), the new
  raw data goes after the end of the file so that data stays.

The patcher stops before writing if the version table does not match the exe:
`.mod` must be at or after the aligned image end and `.moddat` must be directly
after `.mod` (`modSectionVA + 0x2000`).

## The 1.00 build

1.00 is a different binary from 1.01: two extra SafeDisc sections, a smaller
`.text` (`0x0032F000`), other global addresses, and none of the 1.01 hook bytes.
It finds and patches its own sites (`tools/verify_100_hooks.py` re-checks them):

| Hook | Address | Bytes | Does |
| --- | --- | --- | --- |
| menu entry | `0x0058A155` | 7 | build the extra list at menu build time |
| append extras | `0x0058A330` | 5 | add one list node per extra mission |
| mission id table | `0x0057D166` | 6 | id lookup for the extra indexes |
| mission start | none | - | 1.00 starts missions differently, so no sync hook |
| title lookup | none | - | the 1.00 builder has no per-index title lookup |

The 1.00 menu builder (`FUN_0058A140`) creates two fixed lists that hold only
titles. The mission id is chosen when the player picks an item, in the menu
state machine (`FUN_0057D070`, case `0xB`). So the patch appends its own nodes
to the list and replaces the id table read. The append trampoline stores
`extraFirstIndex` in the runtime state and grows the list counters the same way
as the stock insert code. The id lookup trampoline calls `Payload_GetExtraId`
(`__stdcall`, it pops its own argument) and then loads the result into `cl`,
which is zero-extended into `ecx` before `0x0057D16C` stores it as the mission
id.

1.00 has no profile mission-count byte, so `profileCapacityAddr` is 0 and the
shared list builder leaves the profile alone.

1.00 has no mission-descriptor pair like 1.01/1.02: the menu choice stores the
mission id in `DAT_007FF4EC` (already fed by the `0x0057D166` hook) and the
start function `FUN_004B98C0` reads that scalar directly. There is no stale
0x10A-byte descriptor to resync, so `missionStartSite`, `initMissionFn`,
`missionStructA` and `missionStructB` stay 0 for 1.00 on purpose.

### Plugin load point (no command-line edits)

The Display plugin must not add game arguments such as `/rWxHxBPP`. Those stock
arguments change the game's own mode selection and cause a title bar, menus,
the debug window, wrong save paths and other side effects. StartopiaDisplay now
leaves the command line and the game's retail/windowed flags alone and only
manipulates DirectDraw (window style, sizes, fake primary/back buffer, Bink
scaling).

Plugins load on the first `CreateWindowExA` call of the exe. That happens
before DirectDraw is created on every build, so the Display hooks are in place
in time. The earlier CRT-startup `GetCommandLineA` trampoline was removed:
`cmdLineSite` is `0` for all five builds and the last trampoline slot is
unused. `tools/verify_cmdline_hooks.py` checks that all five tables keep this
setting.

Note: the 1.00 mapping was checked byte by byte against the exe, but it has not
been run in the game yet. The list node insert is copied from the stock code
(`0x0058A2C3`), and the id lookup replaces the stock table read exactly.

## Plugin support across all five builds

The patcher hooks the same three things on every build: the campaign menu
(custom missions from `missions\levels.txt`), the plugin loader
(`StartopiaPluginsLoader.dll` from the game folder, which loads every
`plugins\*.dll` and `plugins\*.asi`), and the startup version label
(`-StartopiaPlus`).

The shipped plugins detect the game build themselves by PE `TimeDateStamp`
(with a code-signature fallback for repacked exes) and keep per-build address
tables:

| Plugin | Builds |
| --- | --- |
| `CheeseburgerMenu` (plugin DLL and standalone `ddraw.dll`) | 1.00, 1.01, 1.01.1-b3, 1.01.1-b3_debug, 1.02 |
| `StartopiaDisplay` | all five (DirectDraw/Bink/IAT hooks are shared; no game flag or command-line edits) |
| `StartopiaMusic` (`StartopiaAudio` project) | all five |
| `QuickSandbox` | all five |
| `StartopiaHUD` | all five |
| `StartopiaPluginsLoader` | all five (version independent; logs the detected build) |

Unknown builds: the loader still loads the plugins and logs a warning; each
plugin logs that the build is unknown and stays inert.

Unknown builds are refused. The patcher prints the build fingerprint
(`TimeDateStamp`, `SizeOfImage`) so it is easy to add another entry.

## Adding a version

1. Copy `versions/1.01.cpp` to `versions/<version>.cpp`. Give the new file its
   own `.payload$NN` numbers so its functions do not merge with another build's.
2. Fill `VersionTargets`: function and data addresses, the startup version
   format string, the scan windows, and the hook sites with their patch
   lengths. Leave a hook site at 0 if the build does not need it; the core
   then skips it and its trampoline slot may stay `{ nullptr, nullptr }`.
   `profileCapacityAddr` is a flag: when it is not 0, the payload dereferences
   `profilePtrAddr` and raises the mission count byte at offset
   `profileCapacityAddr - profilePtrAddr` (profile+9 on 1.01, profile+8 on the
   b3 builds) to `9 + extraCount`. Set it to 0 for builds that have no such
   counter (1.00 and 1.02 use their own menu hooks).
3. Copy the trampolines and change the absolute addresses in the `__asm`
   blocks (resume addresses, `DAT_` lookups, stock title call). Every version
   needs exactly `kTrampolineSlotCount` entries; use `{ nullptr, nullptr }` for
   a slot the build does not need.
4. Set `name`, `timestamp`, `sizeOfImage`, `note`, and
   `VersionStatus::Supported` in the `VersionPatch`.
5. Add the file to the project and to the registry in `PatcherCore.cpp`.

## The 1.02 build

1.02 is a later, larger build (4.7 MB of code, `TimeDateStamp 0x4129209B`), but
its campaign menu code has the same shape as 1.01. The sites were read from the
supplied 1.02 exe and dump (`tools/verify_102_hooks.py` re-checks every one):

| Hook | Address | Bytes | Does |
| --- | --- | --- | --- |
| menu entry | `0x005C42DF` | 5 | build the extra list at menu build time |
| title lookup | `0x005C4547` | 5 | stock title for 0..9, payload title for 10.. |
| mission id table | `0x005C45D7` | 7 | stock id table for 0..9, payload id for 10.. |
| profile guard | `0x005C44F8` | 9 | raise the per-item limit to total count - 1 |
| loop bound | `0x005C44EE` | 10 | loop up to the total count |
| mission start | `0x005B7245` | 5 | sync the mission descriptor on start |

Unlike 1.01, the 1.02 builder keeps the list index and the mission count in
stack slots (`[ebp-0x10]`, `[ebp-0x289]`), so the trampolines read and write
those slots. 1.02 also has a per-item guard against `profile[8]`; the guard hook
sets that limit to `total count - 1` (the stock compare is inclusive, `index <= limit`),
which is what lets the extra entries into the list. For that reason
`profileCapacityAddr` stays 0.

Other 1.02 addresses: mission descriptor A `0x00A48328`, descriptor B
`0x00A48218`, init function `0x004D9700`, and the label format `"v%d.%02d"` at
`0x008B5408`.

Note: the 1.02 mapping was checked byte by byte against the exe and the dump,
but it has not been run in the game yet.

## The 1.01.1-b3 builds

Both b3 builds are different binaries from 1.00/1.01, so they have their own
addresses and hook sites. The hook sites were read from the exe files
(`tools/verify_b3_hooks.py` re-checks every site and the byte length that gets
replaced).

| Hook | 1.01.1-b3 | 1.01.1-b3 debug | Bytes |
| --- | --- | --- | --- |
| menu entry (build list) | `0x005EBE8D` | `0x005F06ED` | 6 |
| menu guard (profile +8) | `0x005EBF80` | `0x005F07E0` | 9 |
| title lookup | `0x005EBFB0` | `0x005F0810` | 5 |
| mission id table | `0x005EC00F` | `0x005F086F` | 7 |
| loop bound (10) | `0x005EC05C` | `0x005F08BC` | 9 |
| mission start | `0x00671D1A` | `0x0067653A` | 5 |

The menu builder grows the second loop (the profile entries), not the ten stock
missions, so these builds also need a guard hook: the loop compares its index
against `profile[8]` on every pass. The trampoline keeps that stock limit for
indexes 0..9 and lets index 10..`10 + extraCount - 1` through.

Their startup label uses `"v%d.%02d"`, so `versionFmt` is set to
`"v%d.%02d-StartopiaPlus"` to keep the leading `v`.

## Build notes

Visual Studio 2022 with the C++ desktop workload is enough; the project uses
toolset `v143`. Build the `Release|Win32` configuration.

Only `Win32` configurations are useful: the injected code uses 32-bit MSVC
inline assembly and the target exe is 32-bit.

The payload files (`Payload_1_*.cpp` and `versions\*.cpp`) are always built
with `/O2`, in Debug and in Release alike. The project sets this per file. A
payload built without optimization (`/Od`) is about 19 KB and does not fit in
the 8 KB `.mod` section, so the patcher stops with
`[ERROR] Payload does not fit in the .mod section.` The patcher program itself
can still be debugged normally.

Buffer security checks stay off for the payload because the payload relies on
function order inside the `.payload$NN` sections.
