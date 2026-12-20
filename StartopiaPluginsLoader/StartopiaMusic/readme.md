# StartopiaAudio

A native high-fidelity audio replacement plugin for **Startopia (1.00, 1.01, 1.01.1-b3, 1.01.1-b3_debug and 1.02)** that bypasses the engine's 22.05 kHz `.TFA` bottleneck to stream lossless `.flac`, `.mp3`, and `.ogg` tracks at their native sample rates (44.1 kHz, 48 kHz, 96 kHz, etc.) while preserving Startopia's original music state machine behavior.

## Features

* **High-Fidelity Audio Streaming:** Decodes `.flac` (`dr_flac`), `.mp3` (`dr_mp3`), and `.ogg` (`stb_vorbis`) into dedicated DirectSound secondary ring buffers at native sample rates without pitch/speed distortion or double-playback echo.
* **No Custom `.TFA` Encoding Required:** Automatically generates duration-matched silent `.TFA` cache files (`plugins\silent_<track>.tfa`) on the fly so the engine's internal scheduler stays synchronized without needing manual `.wav` to `.TFA` conversion.
* **Persistent Deck Timelines:** Tracks independent background playback clocks for **Deck 0 (Engineering)**, **Deck 1 (Pleasure)**, and **Deck 2 (Biodeck)** from `data\sfx\Music\music.txt`, resuming tracks at their live elapsed position when switching decks or exiting viewport windows.
* **Game-State & Focus Awareness:**
  * Pauses playback immediately when `startopia.exe` loses window focus (`Alt+Tab`).
  * Freezes active deck timelines during the in-game **ESC** pause menu while playing `menu` music, resuming the deck track at the exact paused timestamp upon unpausing.
  * Ducks music volume to **40%** during VAL notifications and trader voiceovers without cutting off the track.
  * Transitions into custom combat themes (`battleSound*.flac` / `.mp3` / `.ogg`) during skirmishes and resumes the active deck track afterward.
* **In-Game Playback Hotkeys:**
  * **Numpad 4:** Rewind current track to `0:00` (if `> 3s` elapsed) or skip to the previous track on the active deck.
  * **Numpad 6:** Skip to the next track on the active deck.

## Installation

1. Build `StartopiaAudio` in **Release | Win32 (`x86`)** with static runtime (`/MT`) to produce `StartopiaAudio.dll`.
2. Copy `StartopiaAudio.dll` into your `<Startopia>\plugins\` directory (loaded automatically via `StartopiaPluginsLoader.dll` or any standard ASI loader).
3. Place your `.flac`, `.mp3`, or `.ogg` audio files in `data\sfx\music\` (for menu, credits, and deck tracks) or `data\sfx\hi\SFX\system\` (for battle tracks) using matching filenames.
   * Keep the stock vanilla `.TFA` files (`menu.TFA`, `tune1.TFA`, etc.) in `data\sfx\music\` as fallback donors.
   * Diagnostic output is written to `plugins\StartopiaMusic.log`.

## Building from Source

* **Target Architecture:** 32-bit (`x86` / `Win32`)
* **Dependencies:**
  * [MinHook](https://github.com/TsudaKageyu/minhook) (`MinHook.h` / `libMinHook.x86.lib`)
  * `dr_mp3.h` & `dr_flac.h` (single-header decoders)
  * `stb_vorbis.c` (compiled as C in the project)
  * Windows SDK libraries: `winmm.lib`, `dsound.lib`

## Known Bugs

* **Combat Music Transitions:** Battle music (`battleSound*.flac` / `.mp3` / `.ogg`) detection and exit timing can occasionally behave inconsistently when skirmishes end—either cutting back to deck music early or continuing to loop until switching decks.