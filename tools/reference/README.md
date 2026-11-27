# Checking the port against the original firmware

There are no hardware recordings to compare by ear, so Elixir checks itself against the real
firmware code instead. The LXR-02 firmware's own C files are compiled for the PC with GCC, with
small stand-in headers (`shim/`) replacing the chip-specific parts. Both versions then render the
same test sounds, and the results are compared sample by sample.

| File | What it is |
|---|---|
| `cases.txt` | Test sounds: one per line, as changes from the init kit |
| `lxr_reference.c`, `shim/`, `build.sh` | Reference renderer built from the unmodified firmware sources |
| `../render/elixir_render.cpp` | The same cases rendered by Elixir's port (CMake target `elixir_render`) |
| `compare.py` | Compares the two at 44,140 Hz and writes `.wav` files to listen to |
| `check_rates.py` | Checks level and pitch at DAW sample rates against the 44,140 Hz result |

## Running it

From the project folder, in Git Bash (needs MSYS2 GCC on the PATH: `export PATH=/c/msys64/ucrt64/bin:$PATH`):

```sh
sh tools/reference/build.sh
mkdir -p build/compare
build/reference/lxr_reference.exe tools/reference/cases.txt build/compare
cmake --build build --config Release --target elixir_render
build/Release/elixir_render.exe tools/reference/cases.txt build/compare
python tools/reference/compare.py build/compare

# other sample rates
for r in 44100 48000 96000; do build/Release/elixir_render.exe tools/reference/cases.txt build/compare $r; done
python tools/reference/check_rates.py build/compare 44100 48000 96000
```

## Things to know

- `elixir_render` is built with `ELIXIR_EMULATE_X86_CASTS=1`: float-to-integer conversions then
  behave like the PC-compiled firmware. The plugin itself uses the ARM chip's rules
  (`src/engine/FirmwareCompat.h`), which differ only when a value is out of range. The main
  audible case: on the hardware, **negative FM modulator values are clamped to 0**, so FM only
  pushes the phase one way.
- GCC on the real chip may fuse some multiply-adds (FMA), which can change the last bit of some
  results. Bit-exactness with the hardware itself can't be guaranteed, only with its code.
- The reference now runs the whole firmware engine: all voices, `lfo.c`, `modulationNode.c`,
  `ParameterArray.c` and `midiParser_ccHandler()` (copied out of `MidiParser.c` at build time by
  `extract_cchandler.py`). Parameters are set through the firmware's own handler.
- Results on Nov 26 2026 (Milestone 4): 39 of 39 cases match (33 bit-identical, the rest within
  ±2 of 32,768). Through `RateAdapter` at 48/96 kHz the audible band (below 18 kHz) matches the
  44,140 Hz output within 0.2 dB; at native 44.1 kHz within 0.3 dB.
- A free-running LFO lands up to one 1.45 ms step differently relative to a hit when the
  timing grid shifts, so LFO-heavy cases (e.g. `lfo_wave`) differ between sample rates.
