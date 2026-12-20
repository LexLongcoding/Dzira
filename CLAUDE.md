# Dzira (formerly "Elixir") — project brief

Dzira is a VST3 drum synthesizer plugin (Windows first). Renamed from Elixir on Nov 27 2026 (owner: avoids
confusion with the M-VAVE port). Visible name, wordmark, folders (Documents/Dzira, %APPDATA%/Dzira, old
Elixir folders copied once), file types (.dzpat / .dzira; .elxpat / .elixir still load), zip
(Desktop\Dzira-VST3.zip), installer ("Install Dzira.cmd" also removes Elixir.vst3) are Dzira. Kept on
purpose so saved projects load: plugin codes Elxr / Exr1, state type "ElixirState". Code names
(ElixirProcessor, namespace elixir, CMake target Elixir, repo folder) stay "Elixir". It ports the sound engine of the
open-source Erica Synths / Sonic Potions **LXR-02** firmware into a plugin. The interface
follows the hardware's layout, with Elixir's own name, colours and potion-bottle icon.

The owner is a musician, not a C++ developer. Explain build steps plainly. Ask before
large structural changes, and keep the plugin building after every step.

## Goals

1. **Sound:** port the LXR-02's six voices faithfully: Drum 1–3 (kick/tom/perc), Snare,
   Cymbal/Clap, Hihat (closed + open share one voice). Each voice has an oscillator,
   transient/click generator, filter, amp envelope, FM/mod, LFO, distortion and
   sample-rate reducer. Add morph (blending between two kits) once the basics work.
2. **Two ways to trigger it:**
   - **Internal sequencer:** 7 tracks × 16 steps × up to 4 bars, with per-step accent and
     probability, per-track length (polymeter), and swing. It locks to the DAW's tempo,
     transport and song position.
   - **DAW MIDI:** notes from the DAW's piano roll or drum editor trigger the voices.
     Default map is General MIDI: D1 kick 36, D2 tom 50, D3 perc 54, Snare 38, Clap 39,
     Closed hat 42, Open hat 46. The map is user-editable, and velocity drives accent.
   - A SOURCE switch picks Internal / MIDI / Both.
   - **Pattern play by trigger keys** (like the owner's Bassline YF-21,
     github.com/LexLongcoding/BasslineYF21, see its release notes v0.1.1–v0.1.4): each pattern
     slot has its own trigger key (unique: taking another slot's key swaps them; LEARN by playing
     the key; right-click Learn / Reset all; saved with the project). Holding a key plays that slot
     in sync with the host; stopping the DAW ends it; the GRID follows the playing slot. Other keys
     play voices through the drum map. Carry over YF-21's fixes: a step that began up to one block
     earlier still plays when the key arrives late at a loop restart; wrap exactly at the host's
     loop end; every note-off undoes exactly what its note-on did. Default slot keys must not
     overlap the drum-map notes (YF-21's C0–D#1 would clash with GM 36/38/39).
     One 128-entry note table maps each MIDI note to: voice trigger, pattern slot, or nothing.
3. **Interface:** two views, matching the design canvas:
   - **PANEL:** follows the hardware's control names. All buttons are round with lit
     states, and labels are printed below them, like the hardware.
     - Top left: display with 4 knobs under it, ENCODER to the right, then
       4 MODE buttons (VOICE, PERF, LOAD, SAVE) and 8 SELECT buttons
       (OSC, AEG, MOD, FM, CLICK, FIL, LFO, MIX).
     - Top right: VOLUME faders (DRUM 1–3, SNARE, CYM/CL, HIHAT, MAIN) with the
       7 VOICE buttons (D1 D2 D3 SN CY CH OH) beneath.
     - Bottom row: SHIFT, COPY/CLEAR, REC, PLAY; then the 16 SEQUENCER buttons with
       white SHIFT labels (8 KIT, 10 SONG, 12 CONFIG, 14 LAST STEP, 16 PATTERN);
       then the 4 BAR buttons.
     - A plugin-only strip at the top holds the logo, the PANEL/GRID tabs, the SOURCE
       switch, MIDI LEARN and the host-sync readout.
   - **MIDI Learn (required):** the MIDI LEARN button highlights every learnable control.
     Click a control, then move a knob on a hardware controller to link it (CC, plus
     NRPN if possible). Right-click any control for Learn / Clear. A linked control
     shows its CC tag while learn mode is on. Mappings are saved with the DAW project
     and can also be saved as a global default. Every knob, fader, button and step can
     be learned.
   - **GRID:** a 909-style grid with one row per instrument (with mute/solo and track
     length) and one column per step. Clicking a cell cycles off → on → accent.
   - Design reference: https://claude.ai/artifact/PhTJnUQ6ieCibxsUxwPcXL
   - Icon: `assets/elixir-icon.svg`. Colours: panel #1d1a25, surface #26222f,
     accent #a066ff, display text #c79bff on #0d0716, text #e9e6f0, muted #a39db3.
     Fonts: Space Grotesk (wordmark), Inter (UI), JetBrains Mono (display).
4. **Plugin basics:** every sound parameter exposed for DAW automation; state and
   patterns saved with the DAW project; presets; optional multi-out (one stereo
   pair per voice) later.

## Branding and license rules

- Never use the Erica Synths or Sonic Potions names, logos or graphics in the plugin UI.
  Credit them in the About box and README as the source of the sound engine.
- **Check the LICENSE file in the LXR-02 firmware repo first.** If it is GPL, Elixir must
  be GPL too: use JUCE under its GPL option and publish the source.

## Tech stack

- C++17/20, **JUCE** (pulled in through CMake FetchContent), **CMake**,
  Visual Studio 2022 (Desktop development with C++ workload) on Windows.
- Output: VST3 (Standalone target too, for quick testing without a DAW).

## Suggested layout

```
Elixir/
  CMakeLists.txt
  assets/elixir-icon.svg
  third_party/lxr02-firmware/   (git submodule, unmodified reference)
  src/
    engine/      ported voice DSP: one file per voice, plus shared osc/filter/env/lfo
    sequencer/   pattern data, step clock synced to the host
    midi/        note map, MIDI-in handling
    plugin/      PluginProcessor, parameters, state save/load
    ui/          PanelView, GridView, custom knob/fader/step components, LookAndFeel
```

## Milestones (one session each, roughly)

1. **Setup:** check the toolchain, create the JUCE CMake project, build an empty VST3,
   and load it in the DAW.
2. **Read the firmware:** clone it, check the license, and find the voice DSP files.
   Write `docs/firmware-map.md` (which firmware file does what, sample rate, fixed-point
   vs float, and which parameters there are).
3. **First voice:** port Drum 1 (kick), trigger it from MIDI note 36, and compare it by ear
   with recordings of the hardware.
4. **All voices:** port the rest, plus the full parameter list and automation.
5. **Sequencer:** internal pattern engine synced to the host, plus the SOURCE switch.
6. **UI:** PANEL view, then GRID view, using the custom LookAndFeel; then MIDI Learn.
7. **Polish:** presets, state save/load, morph, FX, multi-out, installer.

## Porting notes

- The firmware runs on an embedded chip at a fixed sample rate, probably with
  fixed-point maths and lookup tables. Port the algorithms to float, but keep them
  faithful. Handle any host sample rate, either by resampling or by rescaling the
  coefficients.
- Keep the audio thread free of allocations and locks.

## Status

- [x] UI concept and icon (design canvas, Nov 26 2026)
- [x] Milestone 1: Setup (Nov 26 2026). Empty VST3 + Standalone build cleanly with JUCE
  8.0.17-security, VS 2022 Build Tools (MSVC 14.44), CMake 4.4. Loads in the owner's DAW.
  - The DAW runs on a **different computer** (64-bit Windows). Hand over builds as a zip of the
    `Elixir.vst3` folder; the owner copies it into `C:\Program Files\Common Files\VST3` there.
    The MSVC runtime is linked statically so no redistributable is needed on that PC.
  - Configure: `cmake -B build -G "Visual Studio 17 2022" -A x64`
  - Build: `cmake --build build --config Release`
  - Output: `build/Elixir_artefacts/Release/VST3/Elixir.vst3` (installing to
    `C:\Program Files\Common Files\VST3` needs an admin prompt)
- [x] Milestone 2: Read the firmware (Nov 26 2026). See `docs/firmware-map.md`: 44,140 Hz fixed rate,
  64-sample blocks (envelopes/LFOs tick once per block), 16-bit integer oscillators + float
  filter/envelopes, all parameters 0–127 via `Inc/Parameters.h` + `MidiParser.c` ccHandler.
- [x] Milestone 3: First voice (Nov 26 2026). Drum 1 ported (`src/engine/`), plays from MIDI note 36,
  26 automatable parameters (IDs `d1_*`, never rename). Verified against the original firmware code
  compiled with GCC (`tools/reference/`): 22/22 test sounds match, 21 bit-identical. Not yet ported:
  LFO and velocity-modulation targets (Milestone 4). No hardware recordings exist to compare with.
  - Engine design: voices run in "ticks" = one firmware block (64 samples at 44,140 Hz, so
    `64 × hostRate / 44140` samples at other rates); envelopes step once per tick; oscillator,
    filter, click and noise rates are rescaled to the host rate. A note-on ends the current tick
    early so hits are sample-accurate. 16-bit int buffers and ARM float→int rules
    (`FirmwareCompat.h`) are kept on purpose.
  - Elixir default differs from init kit: Velocity > Volume is ON.
- [x] Milestone 4: All voices (Nov 26 2026). Drum 1-3, Snare, Cymbal, HiHat (CH/OH choke), per-voice
  LFO, velocity modulation, sample-rate reducer, pan; ~200 automatable params (IDs `<d1|d2|d3|sn|cy|hh>_*`,
  `glob_srr`, `fader_*`) + 7 VOLUME faders; GM note map saved in state (`NoteMap` child, no UI yet).
  Engine uses firmware parameter numbers (`FirmwareParams.h`, generated) and a port of
  `midiParser_ccHandler` (`SoundEngine::applyParam`). Reference harness now runs the firmware's own
  ccHandler, modulation and LFO code: 39/39 cases match (33 bit-identical).
  - Sample rates (owner's choice): native at 44.1 kHz; at any other rate the engine runs at 44,140 Hz
    and `RateAdapter` resamples (Kaiser sinc, 64 taps, ~0.7 ms latency reported to the host),
    because the LXR's aliasing character depends on 44,140 Hz.
  - Not yet: FX bus, multi-out routing (`PAR_AUDIO_OUT*` stored only).
- NOTE MAP strip (Nov 26 2026, owner request): per-track note box + LEARN (next note-on is assigned,
  any channel), notes unique (assigning a used note swaps the two tracks), RESET GM. Temporary
  place above the generic editor (`ui/NoteMapPanel`); moves into the PANEL view in Milestone 6.
  Pattern-slot trigger keys (Milestone 5) must join the same uniqueness rule.
- [x] Milestone 5: Sequencer (Nov 26 2026). `src/sequencer/Sequencer.h` (no JUCE): 16 slots x 7 tracks x
  64 steps (velocity 0=off/100 on/127 accent, probability 0-100), per-track length, per-pattern swing.
  Firmware timing: swing delays odd 16ths by shuffle/127 x 16/24 step; probability = roll 1-100 <= prob.
  Steps are placed by absolute 16th since song start (track step = n mod length), so loops/jumps/slot
  switches need no counters; wraps inside the block at the host loop end; host position jitter handled.
  - Note table: `keyNotes[23]` = 7 tracks + 16 slot keys (defaults 60-75), all unique (swap on assign).
    Trigger keys: hold to play that slot in every SOURCE mode; newest held key wins; note-off undoes
    exactly its note-on (`noteHolds`); DAW stop releases all; a key up to max(1 block, 20 ms) late still
    plays the step it missed if nothing else played it. Learned slot keys don't start playing.
  - SOURCE (`seq_source`, default Both): Internal = selected slot plays with the transport, drum notes
    ignored; MIDI = drum notes + keys only; Both = both. Mutes `seq_mute_*` (sequencer only).
  - State: `Sequencer` child (selected slot, non-empty patterns as hex), NoteMap gained `s1..s16`.
  - Temporary UI `ui/SequencerPanel` (slot buttons with key + right-click Learn/Set/Reset/Copy, swing,
    CLEAR x2, BAR 1-4, grid with right-click probability). `elixir_seqtest` = 13 timing tests, all pass.
  - Not ported from firmware: flam, micro-shift, parameter locks, Euclid, songs.
  - Own clock (owner request, works like YF-21): with the DAW stopped, the PLAY button runs the selected
    slot (any SOURCE), and holding a trigger key plays that slot; starts at step 1, DAW tempo (120 if
    none). DAW start/stop turns PLAY off; DAW stop still releases keys. Also works in the Standalone.
  - TEMPO (`seq_tempo`, 40-300, default 120) + SYNC (`seq_sync_tempo`, default on): with the DAW
    stopped, PLAY uses the DAW's tempo if SYNC is on and the host reports one, else TEMPO. While the DAW
    plays, its tempo is always used. The chosen tempo also feeds the engine (LFO sync).
- [ ] Milestone 6: UI. Step 1 PANEL view done (Nov 26 2026); MIDI Learn for knobs + faders done (owner
  request, Nov 26 2026); GRID restyle done (Nov 26 2026); next: MIDI Learn for buttons/steps (+NRPN?).
  - `ui/GridView` (one painted component, region hit-testing) replaces NoteMapPanel + SequencerPanel:
    pattern slots above the columns (key under each; right-click learn/set key, copy, clear), BAR 1-4,
    SWING (shown as %, 50-83, drag/wheel), PLAY, CLEAR x2; rows: name (click = show voice on PANEL),
    note (click = learn / pick / reset GM), M / S, 16 cells (cycle, drag-paint, right-click probability),
    length (drag/wheel/menu). Solo added: `seq_solo_*` params (sequencer only; any solo mutes the rest).
  - LFO checked end to end (owner thought it did nothing): `elixir_lfotest` sets D1's LFO via PanelModel
    and measures pitch movement - works. Cause: init kit has LFO DST = Off and FRQ = 0 (hardware default).
    PANEL now shows "LFO x/2 · NO DST" and a 4 s hint when FRQ/SNC/MOD/WAV (or velocity AMT with DST Off)
    is turned.
  - Button MIDI Learn (Nov 26 2026; owner has no buttons to test, relies on `elixir_learntest`, 13 checks):
    "button:select0-7|mode0-3|voice0-6|step0-15|bar0-3|shift|copy|rec|play|encoderclick" (press = CC
    rising past 64) and "encoder" (endless +n/-n or absolute delta). Button/encoder logic moved from
    PanelView into PanelModel so MIDI works with the window closed. Learn mode outlines every control.
- [x] Milestone 6 done (Nov 26 2026).
  - MIDI Learn (`plugin/MidiLearn`): targets "knob1-4" (follow the display, RELATIVE like the LXR's pots
    via `PanelModel::knobTarget`; CC 0/127 = end stops) and "param:<id>" (absolute; faders, or a knob
    locked to one parameter via right-click). One CC per control (re-learn moves it). CCs: audio thread
    -> AbstractFifo -> 100 Hz message-thread timer (host records automation; works with editor closed).
    Saved in state child `MidiLearn`; right-click MIDI LEARN: save/load default
    (%APPDATA%/Elixir/midi-learn-default.xml, loaded by new instances), clear all.
    `elixir_learntest` = 7 checks, all pass. Panel logic moved to `plugin/PanelModel` (owned by the processor).
  - Owner: "look like the design canvas and follow the LXR workflow as close as we can".
  - Window = 1280x840 design layout scaled as one piece (fixed aspect, resizable). Top strip: logo,
    PANEL/GRID tabs, SOURCE, tempo readout. GRID tab = old NoteMap + SequencerPanel until step 2.
  - `ui/PanelView`: menu pages come from the firmware (`tools/extract_menu.py` -> `ui/MenuPages.inc`:
    per voice page x SELECT page, 8 params with firmware short/long names and display types).
    Workflow per firmware buttonHandler/menu.c: SELECT again = params 5-8; knobs edit the 4 shown;
    encoder moves cursor through all of the voice's params, click = edit mode; VOICE again = STEP
    mode (step buttons pick a step: VEL/PRB); PERF: BPM/SRT/SHF on knobs, voice buttons mute;
    SHIFT (latched by click) + step 12 CONFIG / 14 LAST STEP (again = all tracks) / 16 PATTERN;
    SHIFT+voice = mute; COPY then source + target (voice, step, pattern); SHIFT+COPY = CLEAR
    (encoder picks track/pattern); REC writes played drum notes to the nearest step (skips it once);
    PLAY = own clock. MIX page: LEN = sequencer track length, NTE = note map, CH shows "all".
    Not available (shown "---"): NTE/FLM/SHF per step, roll, morph, audio-out routing, KIT/SONG, LOAD/SAVE.
  - Fonts bundled from upstream (SIL OFL, licences in assets/fonts): Space Grotesk Bold, Inter
    3.19 Regular/SemiBold/Bold, JetBrains Mono Regular/SemiBold (static files, not variable).
- [x] Milestone 7: Polish (started Nov 26 2026, owner asleep; working through the list).
  - Kits/presets: kits ARE LXR .SND files (8-byte name + 247 bytes = kit[par], from presetManager.c),
    so hardware SD-card kits load and Elixir kits load on the hardware. Pattern sets `.elxpat` (XML),
    setups `.elixir` (full state XML). Folders: Documents/Elixir/Kits|Patterns|Setups.
    PANEL LOAD/SAVE: knob TYP (kit / morph / pat / setup), NUM or POS+CHR (8-char name, LXR charset);
    encoder turns, click or the mode button again = do it; SAVE asks again before overwriting;
    right-click display = load/save via file chooser, type name, open folder. SHIFT+8 KIT = kit list.
    Unused kit bytes kept in `kitExtras`; LFO voice byte written as target voice+1 like the LXR.
  - Morph (LXR X-fade): param `morph` 0-255 (PERF XFD), morph kit loaded via LOAD > morph (or "THIS KIT");
    firmware interpolate() per parameter in applyParameters, except mod targets and audio outs.
    State child `Kit` (name, extras, morph kit). `elixir_kittest` = 9 checks, all pass.
  - FX bus ported (`engine/FxBus`, from FxBus.c + FX/*.c): distortion (tube/fold/clip "RAT"), ring mod,
    compressor, delay (normal/ping-pong); the firmware has USE_REVERB 0, so no reverb. Delay line in
    __fp16 bit patterns (exact half conversion, checked vs GCC _Float16 on 20M values). FX params are
    kit params (234-245): `fx_type, fx_routing, fx_drywet (0-100), fx_dist_type, fx_p1-4, fx_ratio,
    fx_wave, fx_delay_type`. PANEL: SHIFT+15 FX (pages from the firmware's FX_MODE_PAGE via extract_menu).
    Firmware reference: `tools/reference/build_fx.sh` + `fx_reference.c` vs `elixir_fxrender`,
    `compare_fx.py`: 20/20 match, 15 bit-identical, delays within +/-6 of 32768 (-112..-130 dB; cause not
    found, not fma: `fw::fmaExact` added anyway, voices still 39/39).
  - Routing: per-voice `<v>_mix_out` (St1 St2 L1 R1 L2 R2 FX) like the LXR. Plugin has a second stereo
    bus "Out 2" (= St2, off by default). With it off, St2/L2/R2 fall back to St1/L1/R1 like an unplugged
    jack (FX routing too, a small deviation: the firmware drops it). MAIN fader scales both outputs.
  - SHIFT map now as the firmware's SeqButtonFunctions: 8 KIT, 9 MORPH, 10 SONG (not yet), 11 PROJECT
    (setups list), 12 CONFIG, 13 RELOAD (not mapped), 14 LAST STEP, 15 FX, 16 PATTERN.
  - Release: `tools/make_release.ps1` builds and writes Desktop\Elixir-VST3.zip = Elixir.vst3 +
    `installer/Install Elixir.cmd` (self-elevating copy to Common Files\VST3, removes the old one;
    tested against a temp folder) + README.txt. About box: click the logo (credits, GPL, not affiliated).
    `README.md` added (features, build, licences incl. fonts and the transient-sample caveat).
  - One-click SHIFT functions (owner request, Nov 27 2026): plugin-only row of 8 wide buttons under the
    bottom row (KIT MORPH SONG PROJECT CONFIG LAST STEP FX PATTERN) = `PanelModel::shiftFunction(step)`,
    lit via `shiftFunctionActive`; MIDI-learnable as "button:fn8..fn16". Window is now 1280x912.
    Fixed: LOAD/SAVE (and SHIFT 8/9/11) reset the knobs to the page's first half.
  - Velocity DST per voice (owner bug, Nov 27 2026): CY's MOD > DST could pick "D1 ..." targets, so cymbal
    hits changed D1. Now like the firmware's menu (modTargetVoiceOffsets): `Target::VeloDest` offers Off +
    the voice's own targets only, and `SoundEngine::veloTarget` treats a cross-voice target as Off.
  - Owner confirmed in Cubase (Nov 27 2026): build with the function row, SAVE-knob fix and velocity DST fix.
  - Step roll + shift (owner asked for roll in the GRID, Nov 27 2026): the firmware's StepTiming = flam
    (0 off, x2 x3 x4 x6 x8 hits in the step, same velocity; flamIdxToPattern on 24 pulses/step) and shift
    (-7..+7, x3 pulses). `Pattern::roll/shift`; the sequencer schedules hits per track (pending list, fired
    in time order across tracks), looks one step ahead for early shifts, same pulse = later step wins,
    host loop end cuts what runs past it. GRID: right-click step > Roll / Shift; cell shows "x3" + one
    bar per hit, shift = arrow + amount. PANEL STEP mode: FLM / SHF knobs. State: `<track>_timing` hex.
    `elixir_seqtest` 19 tests. `elixir_uishot <dir>` renders PANEL + GRID PNGs off-screen.
  - Song mode (Nov 27 2026), as the firmware's seq_activeSong: 64 entries (slot 0-15, LOOP, END; default
    "1, END"); an entry lasts its pattern's longest track. Position = absolute step since the song start
    (`Sequencer::songEntryAt`), so DAW position/loops pick the song position; a held key still wins.
    END on Elixir's own clock turns PLAY off. `seq.songMode` (saved, also in .elxpat; state "song" hex,
    fe = LOOP, ff = END). PANEL: SHIFT+10 / SONG button = SONG page (POS / PAT / SNG knobs, encoder scrolls,
    step buttons write the entry and advance, SHIFT+COPY deletes the row), SHIFT+PLAY = play the song
    (PLAY alone no longer turns song mode off: deviation, so the GRID toggle stays put). GRID: song strip
    (2 x 32 boxes, click past the end adds the pattern shown, click an entry for a menu, SONG MODE toggle).
    GRID / PANEL follow the playing entry's pattern.
  - GRID copy / paste + velocity (owner request, Nov 27 2026, like iZotope Break Tweaker): right-click a slot
    = copy / paste pattern / paste line into a track; right-click a name = copy / paste / clear line.
    Clipboard is static (shared by all instances). Velocity = bar height (min 14 px = 1, full = 127):
    drag up/down from a cell (decided after 4 px: vertical = velocity, sideways = paint), keep dragging
    sideways to draw velocities over the row's on-cells; click still cycles on > accent > off.
  - Per-line swing (owner request, Nov 27 2026): `Pattern::swing[track]` (default on = global swing as before),
    GRID "SW" button after M / S (kMuteW 144), saved per pattern as "swingTracks" bitmask (only when not all
    on), copied with lines/patterns. Sequencer: steps tick on the straight 16th, each track's hits get its
    own swing offset via the pending list.
  - Parameter locks (Nov 27 2026), as the firmware's Step param1/param2 + automationNode.c: two per step,
    `Pattern::lockTarget` (kModTargets index, 0 = none; UI offers the track's own voice) + `lockValue` 0-127.
    Hits carry them (`Sequencer::firedLocks()`), `RateAdapter::trigger(.., locks)` ->
    `SoundEngine::applyStepLocks` right before the trigger: each of the track's two nodes restores its old
    parameter to the knob value, then sets the new one (so a lock lasts until the track's next step).
    `releaseStepLocks()` on DAW start/stop and when the own clock stops (Dzira addition). PANEL STEP page is
    now VEL PRB FLM SHF | DS1 VA1 DS2 VA2 (NTE dropped: not available anyway); the selected step again flips
    1/2 <-> 2/2; picking a parameter starts at its current value. GRID: "P" badge, right-click > Parameter
    locks (shows them, Edit on the PANEL = jumps to STEP 2/2, Clear). State "<track>_locks" hex.
  - Multi-out (Nov 27 2026): 6 more stereo buses after Out 2 ("Drum 1".."HiHat", off by default). A voice
    whose bus is on plays only there (panned, dry; overrides its OUT routing, like a plugged-in jack).
    `SoundEngine::OutputSet` (8 outputs) through `render16(dac1, dac2, voiceDacs, n)`; RateAdapter keeps a
    ring per output and resamples only the active ones. MAIN fader scales every output. kittest checks it
    at 44.1 and 48 kHz. (check_rates' LFO / velo_filter differences between rates are pre-existing.)
  - Live roll (PERF, Nov 27 2026), firmware seq_setRoll: PERF page, hold step buttons 1-7 = roll that track
    (lit while held; mouse release or a learned button's CC falling below 64 lets go; changing mode lets go).
    RLL knob = `Sequencer::rollRate`: one, 1/1, 1/2, 1/4, 1/8, 1/16 (default), 1/32, 1/64 = the firmware
    menu's intent (its modulo maths is off by one, e.g. "1/4" = every 3 steps). Velocity 100, on the grid,
    plays even when muted; nothing playing = one hit (`rollShots`). Saved as "rollRate".
  - RELOAD (SHIFT+13, firmware SEQ_RELOAD reloads the kit): asks once, then `reloadKit()` = back to the kit as
    last loaded / saved / opened with the project (`reloadPoint`). Pattern reload not done (no saved copy).
  - Owner confirmed in Cubase (Nov 27 2026): everything up to multi-out, live roll, RELOAD, SAVE TYP fix, tube art.
  - Windows installer (Nov 27 2026): Inno Setup 6.7 installed per-user with winget
    (%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe). `installer/Dzira.iss`: Dzira.vst3 -> Common Files\VST3,
    optional standalone app + shortcuts, removes Elixir.vst3, uninstaller, GPL licence page. `/DTestDir=<dir>`
    builds a no-admin variant installing into <dir> (tested: install, Elixir.vst3 removed, uninstall clean).
    make_release.ps1 also writes Desktop\Dzira-Setup.exe (version from CMakeLists).
    Owner confirmed on Windows (Nov 27 2026): installer with the standalone option, and uninstall, both work.
    Linux build can't be tried by the owner (no Linux machine); Cubase is on the other Windows PC.
- [x] Milestone 7 done (Nov 27 2026).
- Starter content (Nov 28 2026, owner request): 8 kits (DEEPHOUS TECHNO BREAKS BOOMBAP ELECTRO MINIMAL INDUSTRL
  TRAP) and 8 pattern sets (HOUSE TECHNO BREAKS HIPHOP ELECTRO MINIMAL TRAP DNB; each 4 patterns = intro / main /
  variation / fill + an 8-entry looping song). Source: `assets/factory/kits.txt` + `patterns.txt` (text specs,
  documented at the top) -> `elixir_factory build assets/factory/kits.txt assets/factory/patterns.txt
  assets/factory` writes Kits/*.SND + Patterns/*.dzpat (+ Renders/*.wav, git-ignored, with per-voice peak /
  length / brightness / pitch). `elixir_factory demo KIT SET BPM out.wav` plays a set's song with a kit.
  The files are BinaryData (CMake glob, re-run cmake after adding files); `installFactoryContent()` copies
  them into Documents/Dzira on the first folderFor() per session, never over existing files, once per content
  version (marker `.starter-content-1`; bump the number to add new content later).
  Sounds were designed by measurement, not by ear: voice balance relative to the kick (snare -1, toms -3, perc
  -4, clap -3, hats -6 dB) and each kit's demo mix peaks at -1.1..-1.8 dB. Snare / clap drive acts like a
  limiter after the volume (sn drive 127 = about -3 dB whatever the volume), so they're capped (63 / 72).
  Clap = cy noise band-pass, attack 10, repeat 3-4, decay ~104 (3 bursts ~15 ms apart, then the tail).
- Linux (Nov 27 2026): builds in WSL Ubuntu-22.04 (GCC 11, CMake 3.22; owner installed the apt packages).
  `tools/make_linux.sh [outdir]` (JUCE_SRC=... skips the download) -> build-linux/, runs the 4 test programs,
  writes Dzira-Linux.tar.gz (Dzira.vst3, standalone, INSTALL.txt). Working copy for WSL: ~/dzira (git clone
  of this repo, `git pull` to update), JUCE copy ~/juce-src. All tests pass on Linux; firmware comparison
  39/39 (33 bit-identical) as on Windows; standalone opens under WSLg. Not tried in a Linux DAW.
  Only fix needed: fx_render.cpp lacked <memory>.
- Release 1.0.0 (Nov 28 2026): version in CMakeLists (installer + About follow it). User manual source
  `docs/manual/manual.html` (+ img/ from `elixir_uishot <dir> KIT.SND SET.dzpat`, which renders 9 manual pages),
  PDF via `tools/make_manual.ps1` (headless Chrome/Edge) -> docs/manual/Dzira-Manual.pdf (committed; also in the
  installer with a Start-menu shortcut, the zip, the Linux tarball and on the Desktop). Release notes:
  docs/release-notes-1.0.0.md. GitHub: github.com/LexLongcoding/Dzira (public; main pushed, release v1.0.0
  published Nov 28 2026 with Setup / zip / Linux tarball / manual; repo description + topics set); gh CLI installed per-user via
  winget (%LOCALAPPDATA%\Microsoft\WinGet\Packages\GitHub.cli_*in\gh.exe). Owner kept the firmware click samples.
- 1.0.1 (owner bug, Dec 19 2026): a trigger key's pattern stops at its note-off. `Sequencer::keysTookOver` (set by keyDown,
  cleared by stop()) stops Internal / Both falling back to the selected slot; keyUp drops the released pattern's scheduled
  hits (swing / roll / shift); a key switches PLAY off. seqtest: hand-back test now expects the stop, + swung-hit test.
- GitHub Actions (Dec 19 2026, owner request): `.github/workflows/build.yml` builds on every push (Windows via
  make_release.ps1 + Inno Setup from choco; Linux via make_linux.sh, which runs the 4 tests). Release: Actions >
  Build Dzira > Run workflow with "v1.0.2" etc.; body = docs/release-notes-<version>.md. v1.0.1 published this way
  (Setup.exe, Windows VST3 zip, Linux tarball, manual).
- Firmware comparison has 39 cases (earlier "61 of 61" counted 22 stale Milestone 3 files in build/compare;
  removed Nov 27 2026).
- Firmware: `third_party/lxr02-firmware` = github.com/erica-synths/lxr-desktop-app (submodule).
  License **GPL-3.0-only** plus section 7 terms: no use of "Erica Synths"/"LXR"/"LXR-02" names
  or logos implying affiliation (truthful compatibility statements OK); modified versions must be
  marked as different. NOTICE.md says the hardware's front panel and appearance are NOT GPL-licensed.
  So Elixir is GPL-3.0; JUCE 8 is used under AGPLv3, which GPLv3 section 13 allows combining with.
