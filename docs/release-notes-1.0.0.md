## Dzira 1.0.0

The first public release of Dzira, a drum synthesizer plugin (VST3 and standalone) for Windows and Linux. Its sound
engine and sequencer are a port of the open-source LXR-02 drum machine firmware by Erica Synths and Sonic Potions,
checked sample by sample against the original code.

### Downloads

| File | For |
|---|---|
| **Dzira-Setup.exe** | Windows 64-bit installer: VST3 plugin, optional standalone app, uninstaller |
| **Dzira-VST3.zip** | Windows without the installer: `Dzira.vst3` + "Install Dzira.cmd" |
| **Dzira-Linux.tar.gz** | Linux x86-64: VST3 + standalone (see INSTALL.txt inside) |
| **Dzira-Manual.pdf** | The user manual |

### What's in it

- Six synthesized voices: Drum 1-3, Snare, Cymbal/Clap, HiHat (closed and open), each with oscillator, FM, click
  transient, filter, envelopes, LFO, velocity modulation, drive and sample-rate reduction.
- PANEL view modelled on the hardware workflow, and a GRID view for mouse programming.
- Sequencer: 16 patterns x 7 tracks x 64 steps, velocity, probability, roll, micro-shift, two parameter locks per
  step, polymeter track lengths, swing per line, song mode, live roll. Follows the DAW's tempo and position or runs
  on its own clock; pattern trigger keys.
- Kits in the LXR-02 `.SND` format (they load on the hardware and back), morph between two kits, pattern sets and
  setups, copy / paste of patterns and lines.
- FX bus (distortion, ring mod, compressor, delay), a second stereo output and one output per voice.
- MIDI Learn for every knob, fader and button.
- 8 starter kits and 8 starter pattern sets.

### Notes

- Tested in Cubase on Windows. The Linux build passes all automated tests and runs standalone but hasn't been tried
  in a Linux DAW yet: reports welcome.
- The Windows installer isn't code-signed, so Windows SmartScreen may warn: choose *More info > Run anyway*.
- Early test builds were called "Elixir". The installer removes an old `Elixir.vst3`, and projects saved with it
  open with Dzira.

Dzira is free software under the GNU GPL v3. It is not made by, affiliated with or endorsed by Erica Synths.
