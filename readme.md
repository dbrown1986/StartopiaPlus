# Startopia+ (Startopia Plus) Modding Suite

<p align="center">
  <img width="416" height="624" alt="StartopiaPlusCover" src="https://github.com/user-attachments/assets/2acc1b49-8445-4be0-b274-d6fad5122632" />
</p>

A comprehensive native C++ modding suite, binary patcher, plugin ecosystem, and standalone asset toolkit for Mucky Foot's 2001 sci-fi space station simulation, **Startopia** (targeting 1.00, 1.01, 1.01.1-b3, 1.01.1-b3_debug and 1.02).

> **Note on Experimental Components:** Items marked with an asterisk (**`[*]`**) are **very early work** and may not be fully functional or complete.

---

## Project Overview & Architecture

The **Startopia+** suite modernizes Startopia's 2001 engine without breaking stock save compatibility or vanilla mission scripting. It consists of three main layers:

1. **Core Executable Patcher & Loader (`StartopiaPlusPatcher`, `StartopiaPluginsLoader`):** Extends `startopia.exe` to unlock custom campaigns and boots a deterministic 32-bit `.dll` / `.asi` plugin loader at startup.
2. **Modular Engine Plugins (`plugins\`):** Drop-in 32-bit plugins that hook specific engine subsystems (Cheeseburger Menu trainer, high-fidelity audio streaming, windowed/borderless display fixes, quick sandbox launching, and HUD enhancements).
3. **Standalone Modding Utilities (`WAVtoTFA`):** Offline Win32 GUI tooling to convert between standard `.WAV` audio and Startopia's proprietary `.TFA` format.

---

## Progress

| Component | Status |
| --- | :---: |
| Core Patcher | ✅ |
| Plugins Loader | ✅ |
| Cheeseburger Debug Menu | ✅ |
| Startopia Music Plugin | ✅ |
| Startopia Display Plugin | ✅ |
| Quick Sandbox Plugin | ✅ |
| Wav2TFA | ✅ |
| Startopia HUD Plugin | ❌ (WIP) |
| Graphics Overhaul | ❌ (WIP) |

---

## Core Tools & Standalone Utilities

### 1. StartopiaPlusPatcher (`StartopiaPlusPatcher.exe`)
A standalone x86 binary patcher that modifies `startopia.exe` (creating a backup automatically) to lift legacy hardcoded limits and bootstrap the plugin architecture:
* **Campaign Expansion:** Removes the hardcoded 10/12-mission campaign ceiling, dynamically parsing `missions\levels.txt` and `Text\English\Lev##.txt` to load custom campaign missions (`13`–`97`) with custom menu titles and profile progression tracking.
* **Plugin Loader Bootstrap:** Injects a safe `.mod` section hook (`CreateWindowExA` IAT redirect) that loads `StartopiaPluginsLoader.dll` cleanly before the main menu, video playback, or audio subsystems initialize.
* **Version Branding:** Updates the main menu version string from `"1.01"` to `"1.01-StartopiaPlus"`.

### 2. StartopiaPluginsLoader (`StartopiaPluginsLoader.dll`)
A lightweight, deterministic 32-bit (x86) plugin loader triggered at boot by `StartopiaPlusPatcher`:
* **Zero System-Proxy Conflicts:** Avoids fragile `winmm.dll` or `binkw32.dll` export-forwarding bloat and Windows AppCompat shim redirection.
* **Automatic Plugin Discovery:** Scans `<Startopia>\plugins\` in alphabetical order for valid 32-bit `.dll` and `.asi` modules, invoking `DllMain` as well as optional `InitializeASI` / lifecycle exports.
* **Configuration & Diagnostics:** Supports INI-based load ordering, ignore lists, and startup logging via `StartopiaPlugins.ini` and `StartopiaPlugins.log`.

### 3. WAVtoTFA (`WAVtoTFA.exe`)
A self-contained, single-executable Win32 GUI utility (statically linked with `/MT` for zero loose runtime dependencies) for bi-directional audio conversion (**WAV $\leftrightarrow$ TFA**):
* **Proprietary Codec Support:** Implements Startopia's exact 22-byte header (`WAVEFORMATEX` + uncompressed PCM byte length) and Mucky Foot's variable-bit-width adaptive-scale 256-sample block delta codec (`0x000100FF` stream prefix and quantization tables).
* **Dual Encoding Modes:** Supports both **Music** (`22,050 Hz`, `16-bit`, `Stereo`) and **SFX / Dialogue** (`22,050 Hz`, `16-bit`, `Mono`).
* **Pre-Conversion Audio Scanner:** Validates channel count, sample rate (`22.05 kHz`), and bit depth (`16-bit PCM`) prior to encoding or decoding, aborting with clear property diagnostics if an input file does not match the selected target format.

---

## Modular Plugins (`plugins\`)

Place compiled 32-bit `.dll` or `.asi` plugins into `<Startopia>\plugins\` to load them automatically on startup.

### 4. CheeseburgerMenu (`CheeseburgerMenu.dll`)
*(Named in tribute to Gibbed's "Hamburger Menu" in Deus Ex: Human Revolution)*

An in-game cheat, sandbox manipulation, and live memory-editing overlay powered by **Dear ImGui** (DX11 external overlay) with a **Classic Win32** fallback UI, toggled via **F12** (configurable in `StartopiaCheeseburger.ini`):
* **Energy & Technology (`Energy/Tech`):** Add/subtract custom energy amounts, enable instant `10,000e` refunds when unlocking new station segments, or execute `@alltech` (`0xFFFFFFFF`) to unlock all research theories and blueprints.
* **Peep & Droid Spawner (`Peeps`):** Spawn any alien species, Maintenance Scutter (Mk I–III), or Security Scutter onto Deck 0 (Sub Deck), Deck 1 (Leisure), or Deck 2 (Bio) with custom Resident/Visitor status and Skill, Dedication, and Loyalty (`0–5`) stats.
* **Crate & Portable Spawner (`Crates`):** Spawn all 17 crate/portable categories with alphabetized sub-menus for all 95 Technology crates, 40 Hardplan room flat-packs, 43 Furniture plans, and 19 Droid crates, plus a one-click batch spawn for all 17 types.
* **Live Station Census & Auto-Maintain:** Scans active entity linked lists every 15 seconds (plus manual refresh) to count hired Residents, Visitors, and station Crates, and automatically spawns paced replacements if counts drop below user-defined targets (`0–999`).
* **Live Engine Variables (`Build Changers`):** Indexes Startopia's live `BUILD SLONGS` and `BUILD FLOATS` memory lists for real-time filtering, editing, and resetting of game balance variables.

### 5. StartopiaAudio (`StartopiaAudio.dll`)
A high-fidelity audio streaming replacement plugin that bypasses the engine's `22.05 kHz` `.TFA` bottleneck while keeping vanilla `.TFA` SFX, VAL dialogue, and `startopia.exe /tfa` packing intact:
* **Multi-Format Native Playback:** Decodes lossless `.flac` (`dr_flac`), `.mp3` (`dr_mp3`), and `.ogg` (`stb_vorbis`) tracks at their native sample rates (`44.1 kHz`, `48 kHz`, `96 kHz`, etc.) into dedicated DirectSound secondary ring buffers.
* **On-the-Fly Silent `.TFA` Synchronization:** Generates duration-matched silent `.TFA` cache files (`plugins\silent_<track>.tfa`) so the engine's internal music scheduler stays in sync without manual audio conversion.
* **Persistent Deck Timelines & Focus Awareness:** Maintains independent playback clocks for Deck 0, Deck 1, and Deck 2, pauses on `Alt+Tab` or `ESC` pause menus, ducks music volume to `40%` during VAL announcements and trader voiceovers, and transitions during combat themes.
* **Playback Hotkeys:** Supports **Numpad 4** (rewind / previous track) and **Numpad 6** (next track).

### 6. StartopiaDisplay (`StartopiaDisplay.dll`)
A standalone display and window-management plugin extracted from the core menu mod to modernize Startopia's DirectDraw 7 presentation on modern Windows desktops:
* **Windowed & Borderless Mode Enforcement:** Intercepts `CreateWindowExA`, `SetWindowLongA`, and `DirectDrawCreateEx` to force clean windowed or borderless `WS_POPUP` execution without exclusive fullscreen mode-switching crashes.
* **Resolution Injection & Flip Emulation:** Injects custom `/r<W>x<H>x16` parameters, suppresses OS cursor conflicts, and emulates DirectDraw 7 `Flip` calls via windowed `Blt` operations (configured via `StartopiaBorderless.ini` / `StartopiaDisplay.ini`).

### 7. `[*]` QuickSandbox (`QuickSandbox.dll`) — *Early Work*
An experimental fast-boot plugin designed to bypass frontend menus and drop directly into a Sandbox session:
* **Command-Line Trigger:** Checks for `/sandbox` or `/sandbox:<id>` (defaulting to map `98`, or custom sector counts `90`–`93`) at launch; remains completely dormant during normal launches.
* **Automated Profile & Menu Bypass:** Scans `Profiles\*` to bind the first available player profile (`DAT_009be2c0`) and hooks frontend initialization (`FUN_00585300`) right after `apology.tga` clears to transition straight into the station.
* **Current Status (`[*]`):** Early work-in-progress; startup state-machine timing and Steam stub argument forwarding are still under active refinement.

### 8. `[*]` StartopiaHUD (`StartopiaHUD.dll`) — *Early Work*
An experimental interface and telemetry plugin aimed at exposing additional station metrics and HUD enhancements:
* **Scope:** Designed to hook Startopia's 2D rendering and UI update routines to surface live station telemetry, entity counts, and quality-of-life HUD overlays directly on the main viewport.
* **Current Status (`[*]`):** Very early work-in-progress; calling-convention verification and overlay rendering hooks are still in active development and may not be fully functional.

### 9. `[*]` StartopiaGraphics (`StartopiaGraphics.dll`) — *Early Work*
An experimental loader that will replace loading of SSM and DDT from a separate assets folder.
* **Scope:** Designed to hook Startopia's asset loading routines to redirect SSM and DDT file requests to a separate assets folder, enabling easier modding and asset management. This should increase vertices and texture definition.
* **Current Status (`[*]`):** Very early work-in-progress; asset redirection hooks and loading logic are still under active development and may not be fully functional.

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
Alongside limiting bugs to certain plugins rather than having one large plugin that has a bug burried somewhere in its code, this also allows users to pick and choose what they want included in their game experience.

---

## Installation & Quick Start

1. **Backup Your Game Directory:** Make a copy of your clean `startopia.exe` (Steam `1.01.1-b3` recommended).
2. **Patch the Executable:** Place `StartopiaPlusPatcher.exe` and `StartopiaPluginsLoader.dll` in your root Startopia folder (next to `startopia.exe`) and run `StartopiaPlusPatcher.exe` once.
3. **Install Plugins:** Create a `plugins\` folder in your root Startopia directory (or run the game once to auto-generate it) and copy your desired 32-bit plugins into `plugins\`:
   * `CheeseburgerMenu.dll`
   * `StartopiaAudio.dll`
   * `StartopiaDisplay.dll`
   * `QuickSandbox.dll` *(experimental)*
   * `StartopiaHUD.dll` *(experimental)*
4. **Configure Display Mode:** Ensure Startopia is configured to run in Windowed/Borderless mode (via `StartopiaDisplay.dll`) if using the Dear ImGui overlay in `CheeseburgerMenu.dll`.
5. **Launch:** Run `startopia.exe` and check `StartopiaPlugins.log` to verify all plugins loaded cleanly. Press **F12** in-game to open the Cheeseburger Menu.

---

## Building from Source

* **Target Architecture:** 32-bit (`Win32` / `x86`) across all executables and plugins.
* **Runtime Linking:** Static runtime (`/MT`) recommended for standalone tools (`WAVtoTFA.exe`, `StartopiaPlusPatcher.exe`) and plugins to eliminate external VC++ redistributable dependencies.
* **Key Third-Party Libraries:**
  * [MinHook](https://github.com/TsudaKageyu/minhook) (`MinHook.h` / `libMinHook.x86.lib`) — Function & API hooking across plugins.
  * [Dear ImGui](https://github.com/ocornut/imgui) — DirectX 11 overlay UI for `CheeseburgerMenu`.
  * `dr_mp3.h`, `dr_flac.h`, and `stb_vorbis.c` — Single-header audio decoders for `StartopiaAudio`.
  * Windows SDK (`dsound.lib`, `winmm.lib`, `d3d11.lib`, `dxgi.lib`).

---

## Known Issues & Caveats

* **Early-Stage Modules (`[*]`):** `QuickSandbox` and `StartopiaHUD` are early development builds and may experience crashes, incomplete UI elements, or inconsistent behavior across different game builds.
* **Occasional Black Screen on Map Load:** When starting a mission or sandbox session with plugins active, the screen may occasionally remain black; restarting the game and reloading resolves this.
* **Combat Music Transitions (`StartopiaAudio`):** Battle music (`battleSound*`) detection and exit timing can occasionally cut back to deck music early or continue looping until switching decks.

---

## ⚠️ AI-Generated Project Notice

This repository was primarily built using generative AI tools. 

* **Experimental Nature:** While the core features have been tested, edge cases, performance bottlenecks, or security vulnerabilities may exist. 
* **No Guarantees:** Do not use this project in critical or production systems without conducting your own thorough code audit.
* **Contributions:** Human pull requests, bug reports, and security audits are heavily encouraged!

---

## Credits & Special Thanks

* **Mucky Foot Productions** — Creators of *Startopia* and authors of the official *Startopia Mod Scripting Guide*.
* **Omar Cornut** — [Dear ImGui](https://github.com/ocornut/imgui).
* **Tsuda Kageyu** — [MinHook](https://github.com/TsudaKageyu/minhook).
* **David Reid (`mackron`) & Sean Barrett (`nothings`)** — `dr_libs` (`dr_mp3`, `dr_flac`) and `stb_vorbis`.
* **Gibbed (Rick)** — Inspiration for the *Cheeseburger Menu* name via *Deus Ex: Human Revolution*.
