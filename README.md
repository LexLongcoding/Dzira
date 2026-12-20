# Dzira

A drum synthesizer plugin (VST3 and standalone, Windows 64-bit and Linux). Six synthesized voices, a step
sequencer locked to your DAW, kits, morph and an FX bus, with a front panel modelled on the hardware it comes from.

![Dzira's PANEL view](docs/manual/img/manual-panel.png)

**[Download the latest release](https://github.com/LexLongcoding/Dzira/releases/latest)** &middot;
**[User manual (PDF)](docs/manual/Dzira-Manual.pdf)**

Dzira's sound engine is a port of the open-source **LXR-02** drum machine firmware by **Erica Synths** and
**Sonic Potions**. The port follows the firmware line by line and is checked sample by sample against the original
code (see `tools/reference/`). Dzira is a separate, modified program and is **not made, affiliated with or endorsed
by Erica Synths**. It reads and writes kit files (`.SND`) in the LXR-02's format. (Early test builds were called
"Elixir"; projects saved with them open with Dzira.)

![Dzira's GRID view](docs/manual/img/manual-grid.png)

## What's in it

- **Voices:** Drum 1-3, Snare, Cymbal/Clap, HiHat (closed and open), each with oscillator, click
  transient, filter, amp and pitch envelopes, FM, LFO, velocity modulation, drive and sample-rate
  reduction, at the firmware's own 44,140 Hz (resampled to your DAW's rate).
- **PANEL view:** display, 4 knobs, encoder, SELECT / MODE / VOICE buttons, VOLUME faders, 16 step
  buttons and bars, working like the LXR (pages and names come from the firmware's menu).
- **GRID view:** a 909-style grid with mute / solo, track lengths (polymeter), velocity (drag a step up /
  down), probability, roll, shift, copy / paste of patterns and lines, pattern slots, trigger keys and a
  song list.
- **Sequencer:** 16 pattern slots x 7 tracks x 64 steps, swing, follows the DAW's position and loop,
  or runs on its own clock (PLAY). Hold a slot's trigger key to play that pattern; it stops when the key's MIDI note ends (once a key is used,
  Internal / Both don't fall back to the selected slot until the DAW stops, and a key switches PLAY off). REC records
  played notes.
- **MIDI:** any note or pad can play any voice (NOTE MAP, LEARN); MIDI Learn for every knob, fader
  and button.
- **Kits and presets:** LOAD / SAVE kits (`.SND`), pattern sets and whole setups in
  `Documents\Dzira`; morph between two kits. Comes with 8 starter kits and 8 starter pattern sets (house,
  techno, breaks, hip-hop, electro, minimal, trap, drum and bass), copied there the first time.
- **FX bus:** distortion (tube, fold, clip), ring modulator, compressor, delay / ping-pong.
- **Outputs:** per-voice routing to the main output, a second stereo output ("Out 2"), single
  channels or the FX bus; plus multi-out: switch on a voice's own output in the DAW (Drum 1, Drum 2,
  Drum 3, Snare, Cym-Clap, HiHat) and that voice plays there on its own.

## Installing

Run **Dzira-Setup.exe** (Windows asks for permission). It installs `Dzira.vst3` into
`C:\Program Files\Common Files\VST3`, can also install the standalone app, removes an old `Elixir.vst3`
(the same plugin under its earlier name), and adds an uninstaller to Windows Settings > Apps. Rescan
plugins in your DAW.

Without the installer: unzip `Dzira-VST3.zip` and double-click **Install Dzira.cmd**, or copy the
`Dzira.vst3` folder into `C:\Program Files\Common Files\VST3` yourself.

## Building

Needs Visual Studio 2022 (Desktop development with C++), CMake 3.22+ and Git. JUCE is downloaded
automatically.

```
git clone --recursive <this repository>
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
powershell -ExecutionPolicy Bypass -File tools\make_release.ps1     # makes the zip + Dzira-Setup.exe (Inno Setup 6)
```

Linux (x86-64, VST3 + standalone): install the packages listed at the top of `tools/make_linux.sh`, then
`bash tools/make_linux.sh` builds, tests and writes `Dzira-Linux.tar.gz` (see INSTALL.txt inside).

Tests (all plain console programs in `build/Release`): `elixir_seqtest` (sequencer timing),
`elixir_learntest` (MIDI Learn), `elixir_lfotest` (LFO end to end), `elixir_kittest` (kits, presets,
morph, FX, outputs). Firmware comparisons: `tools/reference/README.md`.

## Licence

Dzira is free software: GNU General Public License v3 (`LICENSE`).

- The LXR-02 firmware (`third_party/lxr02-firmware`) is GPL-3.0-only with additional terms in its
  `NOTICE.md` (no use of the Erica Synths / LXR names or logos implying affiliation; modified
  versions must be marked as such). The hardware's front panel design is not covered by the GPL;
  Dzira uses its own look, name and icon.
- JUCE is used under its AGPLv3 option, which may be combined with GPLv3 (GPLv3 section 13).
- Fonts (`assets/fonts`): Space Grotesk, Inter and JetBrains Mono, SIL Open Font License 1.1.
- The firmware's transient (click) samples come from several sources noted in
  `transientTables.c`; see `docs/firmware-map.md` before any public release.
