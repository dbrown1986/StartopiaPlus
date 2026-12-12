# Startopia+ (Startopia Plus) Modding Suite

<img width="1664" height="2496" alt="StartopiaPlusCover" src="https://github.com/user-attachments/assets/2acc1b49-8445-4be0-b274-d6fad5122632" />

A comprehensive native C++ modding suite, binary patcher, plugin ecosystem, and standalone asset toolkit for Mucky Foot's 2001 sci-fi space station simulation, **Startopia** (targeting Steam `1.01.1-b3` and compatible retail/GOG builds).

> **Note on Experimental Components:** Items marked with an asterisk (**`[*]`**) are **very early work** and may not be fully functional or complete.

---

## Project Overview & Architecture

The **Startopia+** suite modernizes Startopia's 2001 engine without breaking stock save compatibility or vanilla mission scripting. It consists of three main layers:

1. **Core Executable Patcher & Loader (`StartopiaPlusPatcher`, `StartopiaPluginsLoader`):** Extends `startopia.exe` to unlock custom campaigns and boots a deterministic 32-bit `.dll` / `.asi` plugin loader at startup.
2. **Modular Engine Plugins (`plugins\`):** Drop-in 32-bit plugins that hook specific engine subsystems (Cheeseburger Menu trainer, high-fidelity audio streaming, windowed/borderless display fixes, quick sandbox launching, and HUD enhancements).
3. **Standalone Modding Utilities (`WAVtoTFA`):** Offline Win32 GUI tooling to convert between standard `.WAV` audio and Startopia's proprietary `.TFA` format.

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
<details>
  <summary>Click to expand</summary>

An in-game cheat, sandbox manipulation, and live memory-editing overlay powered by **Dear ImGui** (DX11 external overlay) with a **Classic Win32** fallback UI, toggled via **F12**

  The Cheeseburger Menu works with Startopia 1.01 and 1.01b.
  Press F12 to show or hide the menu.

General
- Show or hide the menu with a hotkey. You can change the hotkey in the plugin INI file.
- Keep the menu "always on top" of the game window.
- Pick the ImGui menu (new look) or the classic Windows menu in the INI file.
- See the game build at the top of the menu.

Energy tab
- Add 50,000 or 500,000 energy. Take away 50,000 energy.
- Type any amount of energy, positive or negative, and apply it.
- Freeze the current energy. Income and expenses then leave the number alone.

Peeps tab
- Spawn any of 19 species. This includes residents, visitors, droids, and creatures.
- Pick the deck, the tile, and the number of Peeps (up to 50 at a time).
- Set each new Peep's skill, dedication, and loyalty (0 to 5).
- Choose "Resident" to make the game hire the Peep as staff.
- See a live census: residents and visitors for the chosen species, and the whole station. It refreshes every 15 seconds, or you can refresh it at once.
- Set an auto-maintain target for each species (up to 999). The mod hires or spawns new Peeps to keep the number at the target.
- Clear all Peep rules, or save them to the INI file so they load at the next game start.

Crates tab
- Spawn any of 17 crate types: food, ore, medical, hardware, luxury, junk, litter, bombs, and more.
- For sub-type crates, pick the exact item:
	Technology crates: any theory or blueprint.
	Hardplan crates: any room plan.
	Furniture crates: any furniture plan.
	Droid crates: any droid type.
- Pick the deck, tile, and number of crates. There is also a "Spawn All 17 Types" button.
- See live crate counts on the station, plus counts for the chosen hardplan or tech sub-type.
- Set an auto-maintain target for standard crates (up to 999). New crates go to the Cargo Bay if you have one.
- Clear all crate rules, or save them to the INI file.

Build Changers tab
- See and change the game's own build changer values (the hidden settings the developers used to tune the game).
- Filter by 8 groups: Segments & Station, Factory & Cargo, Rooms & Furniture, Droids & Peeps, Combat & AI, Economy & Costs, Environment & Misc.
- Search by name. Change a value with a slider or a typed number. Reset one value, or reset every visible value, to its default.
- The list reads the live game values, so changes apply at once.

Moods tab
- Set the 9 Peep moods: mind, body, soul, love, nourishment, sleep, fun, toilet, and drunkness. 0 is empty, 10000 is full.
- Buttons: "All full (happy)", "All empty", and "Sober".
- Apply the moods to all residents, all visitors, or one Peep that you pick from a list.
- Read the current moods from a Peep into the sliders.
- "Keep these moods applied" holds the values, because the game changes moods by itself. Pick the rate: 1 second, 3 seconds (safe default), or slower. 3 seconds is safe. 1 second is faster but can slow a large station.

Misc tab
- Unlock all tech (all theories and blueprints). The menu warns about the Turakken research mission.
- Zero-cost new segments: new and repaired segments cost no energy. The mod keeps the price at zero if the game resets it. Clear the box to put the old price back.
- Faster plant growth for biodeck trees: a hook makes each growth step faster. Speed from 1x (normal) to 10x (fastest).
- Harvest all trees on the biodeck. The game turns the plants into resource crates, one plant at a time. This stops the game from flooding with crates.
- Disable crate rot: holds the game's cargo rot rate at 0, so crates never rot. Clear the box to put the original rate back.
Help/About tab

Shows the mod version, build date, game build, the hotkey, and where the INI file is.

Things to know
- Some actions are paced with timers, so the game does not stutter: spawns, harvests, and the mood keep rate.
- The mod warns that Peep counting, auto-maintain, and build changer edits are still in development and can give odd results.
- The peep/crate maintain rules and the general settings live in plugins\StartopiaCheeseburger.ini.

*(Named in tribute to Gibbed's "Hamburger Menu" in Deus Ex: Human Revolution)*
</details>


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

## Credits & Special Thanks

* **Mucky Foot Productions** — Creators of *Startopia* and authors of the official *Startopia Mod Scripting Guide*.
* **Omar Cornut** — [Dear ImGui](https://github.com/ocornut/imgui).
* **Tsuda Kageyu** — [MinHook](https://github.com/TsudaKageyu/minhook).
* **David Reid (`mackron`) & Sean Barrett (`nothings`)** — `dr_libs` (`dr_mp3`, `dr_flac`) and `stb_vorbis`.
* **Gibbed (Rick)** — Inspiration for the *Cheeseburger Menu* name via *Deus Ex: Human Revolution*.
