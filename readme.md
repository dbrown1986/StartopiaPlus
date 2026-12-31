# Startopia+ (Startopia Plus) Modding Suite

<p align="center">
  <img width="416" height="624" alt="StartopiaPlusCover" src="https://github.com/user-attachments/assets/2acc1b49-8445-4be0-b274-d6fad5122632" />
</p>

<div align="center">
  <a href="https://discord.gg/rwFuJxyF4V">Join the Discord</a> | <a href="https://startopia.archeonindustries.com">Visit Website</a>
</div><br/>

A comprehensive native C/C++ modding suite, binary patcher, plugin ecosystem, and standalone asset toolkit for Mucky Foot's 2001 sci-fi space station simulation, **Startopia** (targeting `1.00`, `1.01`, `1.01.1-b3`, `1.01.1-b3_debug`, and `1.02`).

> **Note on Experimental Components:** Items marked with an asterisk (**`[*]`**) are **early work-in-progress** and may not be fully functional or complete.

---

## Download

* **[Download Latest Release (GitHub Releases)](../../releases/latest)** — Pre-built, self-contained 32-bit (`x86`) Windows binaries (no external VC++ Redistributable or MinGW DLLs required).

---

## Project Overview & Architecture

The **Startopia+** suite modernizes Startopia's 2001 engine without breaking stock save compatibility or vanilla mission scripting. It consists of three main layers:

1. **Core Executable Patcher & Loader (`StartopiaPlusPatcher`, `StartopiaPluginsLoader`):** Extends `startopia.exe` to unlock custom campaigns and boots a deterministic 32-bit `.dll` / `.asi` plugin loader at startup.
2. **Modular Engine Plugins (`plugins\`):** Drop-in 32-bit plugins that hook specific engine subsystems (Cheeseburger Menu trainer, high-fidelity audio streaming, windowed/borderless display fixes, quick sandbox launching, and HUD/graphics enhancements).
3. **Standalone Modding Utilities (`tools\WAVtoTFA.exe`, `tools\DDSConv.exe`):** Offline Win32 GUI tooling. `WAVtoTFA` converts between standard `.WAV` audio and Startopia's proprietary `.TFA` format; unlike older TFA tools, it can convert both ways and produces smaller TFA files than the game's own /tfa argument. `DDSConv` converts TGA, PNG, JPG/JPEG and BMP images to Startopia `.ddt` textures and converts `.ddt` textures back to images.

---

## Progress

| Component | Status |
| --- | :---: |
| Core Patcher (`StartopiaPlusPatcher`) | ✅ |
| Plugins Loader (`StartopiaPluginsLoader`) | ✅ |
| Cheeseburger Debug Menu (`CheeseburgerMenu`) | ✅ |
| Startopia Music Plugin (`StartopiaMusic`) | ✅ |
| Startopia Display Plugin (`StartopiaDisplay`) | ✅ |
| Quick Sandbox Plugin (`QuickSandbox`) | ✅ |
| `WAVtoTFA` Converter | ✅ |
| `DDSConv` Texture Converter | ✅ |
| Startopia HUD Plugin (`StartopiaHUD`) | ✅ |
| Graphics Overhaul (`StartopiaGraphics`) | ✅ |
| Gameplay Tweaks (`GameplayTweaks`) | ✅ |

**Legend:**
* ✅ **Working State**
* ❌ **Early / WIP**
* ⚠️ **Broken / Bugged**

---

## Core Tools & Standalone Utilities

### 1. StartopiaPlusPatcher (`StartopiaPlusPatcher.exe`)
A standalone x86 binary patcher that modifies `startopia.exe` (creating a backup automatically) to lift legacy hardcoded limits and bootstrap the plugin architecture:
* **Campaign Expansion:** Removes the hardcoded 10-mission campaign ceiling, dynamically parsing `missions\levels.txt` and `Text\English\Lev##.txt` to load custom campaign missions (`13`–`29` and `35`–`89`) with custom menu titles and profile progression tracking.
* **Ignores Tutorials/Sandbox:** Patched content is designed to ignore parsing Tutorial and Sandbox mission data and the '00' globals. It will only parse data from levels.txt, and user contributions should only include missions that are 13-29 or 35-89.
* **Plugin Loader Bootstrap:** Injects a safe `.mod` section hook (`CreateWindowExA` IAT redirect) that loads `StartopiaPluginsLoader.dll` cleanly before the main menu, video playback, or audio subsystems initialize. This avoids the use of Xenos injector or other tools.
* **Version Branding:** Updates the main menu version string from `"1.0X"` to `"1.0X-StartopiaPlus"` to reflect that the executable has been succesfully patched (this does not currently show in 1.01.1-b3 builds, if unsure, use task manager to ensure StartopiaPluginsLoader.dll is side-loaded with Startopia.exe, or enable CheeseburgerMenu's console output).

### 2. StartopiaPluginsLoader (`StartopiaPluginsLoader.dll`)
A lightweight, deterministic 32-bit (`x86`) plugin loader triggered at boot by `StartopiaPlusPatcher`:
* **Zero System-Proxy Conflicts:** Avoids fragile `winmm.dll` or `binkw32.dll` export-forwarding bloat and Windows AppCompat shim redirection.
* **Automatic Plugin Discovery:** Scans `<Startopia>\plugins\` in alphabetical order for valid 32-bit `.dll` and `.asi` modules, invoking `DllMain` as well as optional `InitializeASI` / lifecycle exports.
* **Configuration & Diagnostics:** Supports INI-based diagnostics and startup logging via `StartopiaPlugins.ini` and `StartopiaPlugins.log`.
* **Optional CLI Console:** Set `Enabled=1` under `[Console]` in `StartopiaPlugins.ini` to open a native console at startup. All loader and plugin lines still go to `StartopiaPlugins.log` when the console is off. Commands: `help`, `plugins`, `status`, `watchdog`, `mirror`, and `log status|pause|resume|clear|filter <text>|filter clear`.
* **Plugin Log Routing:** Built-in plugins send log lines through the loader's shared `StartopiaPluginAPI.h` API. For third-party plugins, the loader can mirror new lines from `plugins\*.log` and capture debug output from `OutputDebugString` (`MirrorPluginLogs=1`, `CaptureDebugOutput=1`, `MirrorPollMs=500`). This mirror is best-effort and cannot see private plugin actions that never reach a log or debug output.

### 3. WAVtoTFA (`tools\WAVtoTFA.exe`)
A self-contained, single-executable Win32 GUI utility (statically linked for zero loose runtime dependencies) for bi-directional audio conversion (**WAV ↔ TFA**):
* **Proprietary Codec Support:** Implements Startopia's exact 22-byte header (`WAVEFORMATEX` + uncompressed PCM byte length) and Mucky Foot's variable-bit-width adaptive-scale 256-sample block delta codec (`0x000100FF` stream prefix and quantization tables).
* **Dual Encoding Modes:** Supports both **Music** (`22,050 Hz`, `16-bit`, `Stereo`) and **SFX / Dialogue** (`22,050 Hz`, `16-bit`, `Mono`).
* **Pre-Conversion Audio Scanner:** Validates channel count, sample rate (`22.05 kHz`), and bit depth (`16-bit PCM`) prior to encoding or decoding, aborting with clear property diagnostics if an input file does not match the selected target format.

### 4. DDSConv (`tools\DDSConv.exe`)
A self-contained Win32 GUI texture converter (statically linked, 32-bit x86) for Startopia's `.ddt` (DDS) textures:
* **Bi-Directional Conversion:** Converts TGA, PNG, JPG/JPEG and BMP images to Startopia DDT textures, and converts DDT textures back to TGA, PNG, BMP or JPEG. `Auto` mode sends images to DDT and DDT files to TGA.
* **DXT Output:** Writes DXT1 for opaque images and DXT5 when transparency is present, with a full mip chain and the same DDS header layout as the game's own DDT files. It reads DXT1, DXT3 and DXT5 DDS/DDT files, including files with a DX10 header or uncompressed pixels (8-bit palettized or luminance up to 32-bit RGB/RGBA).
* **Automatic Repair:** Instead of rejecting an image that breaks the DXT or Startopia rules, DDSConv resizes non-power-of-two images to the nearest power of two, reduces images above 4096 pixels to 4096, rounds images below 4x4 up to 4x4, converts 16-bit pixels to 8-bit, re-encodes non-DXT1/5 DDS pixels and rebuilds missing mip levels. If an editor exported an empty or solid alpha channel, or a solid color with the real texture in alpha, it drops the empty alpha and rebuilds the color from alpha so the image is not a solid color. Every change is listed in the conversion log and the completion summary.
* **Image Preview:** Click **Preview** to open a resizable preview window for the selected image or DDT texture. The preview decodes DDT/DDS pixels, fits the image to the window, shows transparency on a checkerboard, and uses the same alpha and solid-color repair as conversion.
* **Built-in AI Upscale (Upscayl):** Tick the built-in AI box to upscale images 4x on your own PC, with no internet and no API key. It uses the same engine and models as the Upscayl app (upscayl-bin.exe, ncnn + Vulkan). The engine, its DLL and the models are embedded in `DDSConv.exe`; the first use unpacks them to `%LOCALAPPDATA%\DDSConv\Upscayl`. A Vulkan graphics driver is required. Credits: Upscayl (AGPL-3.0) and Real-ESRGAN (BSD-3).
* **Gemini Upscale:** Tick the Gemini box to upscale images with the cloud API. It reads the prompt from `AGENTS.md` next to the exe and needs an API key.
* **Alpha Mask:** Tick the alpha mask box to let DDSConv decide when a mask is needed. Leave Mask File and Mask Folder empty to use an `AlphaMasks` folder next to the input or the exe.
* **Batch Mode:** Select multiple files or a folder, choose an output folder and format, and convert them in one pass. Files and folders can also be dropped onto the window.

---

## Modular Plugins (`plugins\`)

Place compiled 32-bit `.dll` or `.asi` plugins into `<Startopia>\plugins\` to load them automatically on startup.

### 5. GameplayTweaks (`GameplayTweaks.dll`)
An in-game gameplay options overlay powered by **Dear ImGui**, toggled via **F11**:
* **Menu:** A small window with checkboxes. Tick a tweak to turn it on; the setting is saved in `StartopiaGameplayTweaks.ini` next to the DLL.
* **Memau targetable:** Lets the cursor target Memau (peep type 20).
* **Vermin targetable:** Lets the cursor target Vermin (peep type 19).
* **Diagnostics:** Writes startup, version and hook results to `GameplayTweaks.log` next to the DLL.

### 6. CheeseburgerMenu (`CheeseburgerMenu.dll`)
*(Named in tribute to Gibbed's "Hamburger Menu" in Deus Ex: Human Revolution)*

An in-game cheat, sandbox manipulation, and live memory-editing overlay powered by **Dear ImGui** (DX11 external overlay) with a **Classic Win32** fallback UI, toggled via **F12** (configurable in `StartopiaCheeseburger.ini`):
* **Energy & Technology (`Energy/Tech`):** Add/subtract custom energy amounts, including +50,000, +500,000 and -50,000, or a custom amount.
* **Peep & Droid Spawner (`Peeps`):** Spawn any alien species, Maintenance Scutter (Mk I–III), or Security Scutter onto Deck 0 (Sub Deck), Deck 1 (Leisure), or Deck 2 (Bio) with custom Resident/Visitor status and Skill, Dedication, and Loyalty (`0–5`) stats. Define auto-maintain counts to respawn if residents/visitors quit or die.
* **Crate & Portable Spawner (`Crates`):** Spawn all 17 crate/portable categories with alphabetized sub-menus for all 95 Technology crates, 40 Hardplan room flat-packs, 43 Furniture plans, and 19 Droid crates, plus a one-click batch spawn for all 17 types. Define auto-maintain counts to respawn crates if you run out.
* **Live Station Census & Auto-Maintain:** Scans active entity linked lists every 15 seconds (plus manual refresh) to count hired Residents, Visitors, and station Crates, and automatically spawns paced replacements if counts drop below user-defined targets (`0–999`).
* **Live Engine Variables (`Build Changers`):** Indexes Startopia's live `BUILD SLONGS` and `BUILD FLOATS` memory lists for real-time filtering, editing, and resetting of game balance variables.
* **Misc:** Discover all technology at once, 0-cost segments, speed up plant growth, harvest all plants at once, disable crate rot.

### 7. StartopiaMusic (`StartopiaMusic.dll`)
A high-fidelity audio streaming replacement plugin that bypasses the engine's `22.05 kHz` `.TFA` bottleneck while keeping vanilla `.TFA` SFX, VAL dialogue, and `startopia.exe /tfa` packing intact:
* **Multi-Format Native Playback:** Decodes lossless `.flac` (`dr_flac`), `.mp3` (`dr_mp3`), and `.ogg` (`stb_vorbis`) tracks at their native sample rates (`44.1 kHz`, `48 kHz`, `96 kHz`, etc.) into dedicated DirectSound secondary ring buffers.
* **WAV is disabled:** Since WAV is used by the engine to convert to TFA, it is not included in the StartopiaMusic.dll in order to avoid conflicts (use flac instead).
* **On-the-Fly Silent `.TFA` Synchronization:** Generates duration-matched silent `.TFA` cache files (`plugins\silent_<track>.tfa`) so the engine's internal music scheduler stays in sync without manual audio conversion.
* **Persistent Deck Timelines & Focus Awareness:** Maintains independent playback clocks for Deck 0, Deck 1, and Deck 2, pauses on `Alt+Tab` or `ESC` pause menus, ducks music volume to `40%` during VAL announcements and trader voiceovers, and transitions during combat themes.
* **Playback Hotkeys:** Supports **Numpad 4** (rewind / previous track) and **Numpad 6** (next track).

### 8. StartopiaDisplay (`StartopiaDisplay.dll`)
A standalone display and window-management plugin extracted from the core menu mod to modernize Startopia's DirectDraw 7 presentation on modern Windows desktops:
* **Windowed & Borderless Mode Enforcement:** Intercepts `CreateWindowExA`, `SetWindowLongA`, and `DirectDrawCreateEx` to force clean windowed or borderless `WS_POPUP` execution without exclusive fullscreen mode-switching crashes.
* **Resolution Injection & Flip Emulation:** Injects custom `/r<W>x<H>x16` parameters, suppresses OS cursor conflicts, and emulates DirectDraw 7 `Flip` calls via windowed `Blt` operations (configured via `StartopiaDisplay.ini`).

### 9. `[*]` QuickSandbox (`QuickSandbox.dll`)
A fast-boot plugin designed to bypass frontend menus and drop directly into a Sandbox session:
* **Command-Line Trigger:** Checks for `/sandbox` or `/sandbox:<id>` (defaulting to map `98`, or custom sector counts `90`–`93`) at launch; remains completely dormant during normal launches.
* **Direct Launch:** The `startSandbox` hook does not run the native setup screen. It does the game's own Start action work right away: selects the mission, builds the frontend screens with the frontend build step only (it never calls `menuInit`, which would open the main menu and make Escape close the menu and crash), sets the current font to the default font (the loading screen text needs it when the menu is skipped), clears the sandbox screen mode bit, sets the frontend action byte `+0x18` = 1, and calls the frontend action dispatcher. This jumps straight into the station. It keeps the native direct-start flag set so the game's loading screen path runs; the game clears that flag itself when loading ends.
* **Adapts to Sandbox Settings:** The plugin reads the mission that the game itself selected (the setup screen selector, the loaded mission, or `/sandbox:<id>`) and keeps it. All other sandbox values (energy, economy, war, happiness) stay in the game's own globals loaded from the user profile and are never overwritten by the plugin.
* **Crash Logging:** A vectored exception handler writes the exception code, faulting address (`game+offset`), access type, CPU registers, an 8-deep EBP frame backtrace (`FRAME+0..7`) and a 48-word stack dump to `QuickSandbox.log`. The start path logs each step, the frontend manager fields, the mode flags and the mission before and after the change.
* **Current Status (`[*]`):** Works on 1.01 with `/sandbox` and `/sandbox:<id>`.

### 10. `[*]` StartopiaHUD (`StartopiaHUD.dll`)
An interface and telemetry plugin aimed at exposing additional station metrics and HUD enhancements:
* **Scope:** Designed to hook Startopia's 2D rendering and UI routines and scale them dynamically with the users specified resolution.
* **Current Status (`[*]`):** Working, let me know if you find a UI element that was missed.

### 11. `[*]` StartopiaGraphics (`StartopiaGraphics.dll`)
A loader designed to replace loading of `.SSM` and `.DDT` files from a separate assets folder:
* **Scope:** Designed to hook Startopia's asset loading routines to redirect `.SSM` and `.DDT` file requests to a separate assets folder, enabling easier modding and asset management. This should allow for increased mesh vertices and texture definition.
* **Current Status (`[*]`):** Working.

<p align="center">
  <img width="256" height="256" alt="gimp-3_9GsMGgnPPI" src="https://github.com/user-attachments/assets/39704bd4-632a-4efd-b72a-276fb786af87" />
  <img width="256" height="256" alt="repaint-this-video-game-texture-as" src="https://github.com/user-attachments/assets/bc41ccf2-3727-4986-81a5-16b36e662836" />
</p>
<p align="center">
  <img width="480" height="270" alt="startopia_7KP2GKG9SK" src="https://github.com/user-attachments/assets/c1eabedd-39b8-4e11-8749-beeb7b31d0c8" />
  <img width="480" height="270" alt="startopia_4jsiOLm9NU" src="https://github.com/user-attachments/assets/53fe0a91-37b6-400a-8a0b-9e554a03641c" />
</p>
<p align="center">
  <img width="642" height="639" alt="siren_startopia+" src="https://github.com/user-attachments/assets/08a6744f-d64d-4f51-b1b3-b132d79e425e" />
</p>

---

## Why Modular Plugins?
Alongside limiting bugs to certain plugins rather than having one large plugin that has a bug buried somewhere in its code, this also allows users to pick and choose what they want included in their game experience.

---

## Installation & Quick Start

1. **Backup Your Game Directory:** Make a copy of your clean `startopia.exe` (`1.01` recommended).
2. **Patch the Executable:** Place `StartopiaPlusPatcher.exe` and `StartopiaPluginsLoader.dll` in your root Startopia folder (next to `startopia.exe`) and run `StartopiaPlusPatcher.exe` once.
3. **Install Plugins:** Create a `plugins\` folder in your root Startopia directory (or run the game once to auto-generate it) and copy your desired 32-bit plugins into `plugins\`:
   * `CheeseburgerMenu.dll`
   * `StartopiaMusic.dll`
   * `StartopiaDisplay.dll`
   * `QuickSandbox.dll`
   * `StartopiaHUD.dll`
   * `StartopiaGraphics.dll`
   * `GameplayTweaks.dll`
4. **Configure Display Mode:** Ensure Startopia is configured to run in Windowed/Borderless mode (via `StartopiaDisplay.dll`), required if using the Dear ImGui overlay in `CheeseburgerMenu.dll`.
5. **Launch:** Run `startopia.exe` and check `StartopiaPlugins.log` to verify all plugins loaded cleanly. If using Cheeseburger Menu, you can press **F12** in-game to open it to test if plugins are loading.

---

## Building from Source

StartopiaPlus uses **CMake 3.20+** with `CMakePresets.json` and builds **strictly 32-bit (`x86`) Release** binaries across three supported Windows toolchains:

| Preset | Toolchain | Output Directory |
| :--- | :--- | :--- |
| `msvc-x86` | Visual Studio 2022 (`cl.exe`, Win32) | `build/msvc-x86/Release/` |
| `ninja-release` | MSYS2 MinGW32 (`i686-w64-mingw32-gcc`, Ninja) | `build/ninja-release/Release/` |
| `llvm-mingw-x86` | `llvm-mingw` (Clang 32-bit, Ninja) | `build/llvm-mingw-x86/Release/` |

### Quick Build (`build.bat`)
Run **`build.bat`** from the repository root to choose a toolchain interactively (`[1]` MSVC 2022, `[2]` Ninja + GCC, `[3]` Ninja + Clang). Output is streamed live to the console and saved to a matching `.log` file.

### Manual CMake CLI
```powershell
# MSVC 2022 (x86)
cmake --preset msvc-x86
cmake --build --preset msvc-x86-release

# MSYS2 MinGW32 (GCC + Ninja)
cmake --preset ninja-release
cmake --build --preset ninja-release

# llvm-mingw (Clang + Ninja)
cmake --preset llvm-mingw-x86
cmake --build --preset llvm-mingw-x86-release