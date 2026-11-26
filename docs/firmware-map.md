# LXR-02 firmware map

A guide to the parts of the LXR-02 firmware that Elixir ports. Written in Milestone 2 (Nov 26 2026)
against `third_party/lxr02-firmware` at commit `5de79e0` (github.com/erica-synths/lxr-desktop-app).

All paths below are relative to `third_party/lxr02-firmware/Core/`. `Src/` holds code, `Inc/` holds
the matching headers.

---

## 1. The short version

- **Sample rate:** a fixed **44,140 Hz** (`REAL_FS` in `Inc/Soundengine/config.h`). It's not quite
  44.1 kHz because the chip's clock divider can't hit 44,100 exactly.
- **Block size:** audio is made in blocks of **64 samples**. Envelopes, LFOs and pitch updates run
  **once per block**, about **690 times a second** (one step every 1.45 ms). Only the oscillators,
  filter, transient and distortion run per sample.
- **Maths:** **mixed.** Oscillators, transients and the mixing of signals use **16-bit integers**
  with saturating (clipping) adds. Filter, envelopes, LFOs, distortion and gains use **32-bit
  float** (amp envelope in double). There's no fixed-point maths beyond the 16-bit sample format.
- **Lookup tables:** a 4,096-point sine table, band-limited saw/triangle/square tables
  (11 octave bands × 1,024 points each), 12 short 8-bit "transient" samples, a note-to-frequency table.
- **Six sound engines, seven triggers:** Drum 1–3 share one engine type (`DrumVoice`), plus Snare,
  Cymbal and HiHat. Closed and open hihat both trigger the HiHat engine; open just uses a different
  decay time, so one cuts off the other naturally.
- **Every parameter is a 0–127 value**, addressed by a number (228 slots). Knobs, MIDI CCs,
  modulation, morph and presets all go through that one list.
- **Porting difficulty: moderate.** The algorithms are small and readable. The work is in matching
  the 16-bit clipping points, the once-per-block timing and the 44,140 Hz assumptions at any host
  sample rate (see section 9).

---

## 2. Where things are

### Sound engine (port these)

| File | What it does |
|---|---|
| `Src/Soundengine/DSPAudio/DrumVoice.c` | Drum 1–3 engine: main osc + mod osc (FM or mix), pitch EG, transient, filter, amp EG, distortion |
| `Src/Soundengine/DSPAudio/Snare.c` | Snare: tone osc + sample-and-hold noise, filter on the noise only, amp EG with repeat |
| `Src/Soundengine/DSPAudio/CymbalVoice.c` | Cymbal/clap: 3-oscillator FM (two modulators → one carrier), filter, amp EG with repeat |
| `Src/Soundengine/DSPAudio/HiHat.c` | Hihat: same 3-osc FM layout as cymbal, separate closed/open decay |
| `Src/Soundengine/DSPAudio/Oscillator.c` | All oscillators: sine, tri, saw, square, noise, PWM; FM versions; note → frequency |
| `Src/Soundengine/DSPAudio/wavetable.c` | Sine table and band-limited tri/saw/square tables (data only, 7,500 lines) |
| `Src/Soundengine/DSPAudio/ResonantFilter.c` | Zero-delay-feedback state-variable filter, 7 modes, soft-clip drive |
| `Src/Soundengine/DSPAudio/SlopeEg2.c` | Amp envelope: attack, decay, curve ("slope"), repeat |
| `Src/Soundengine/DSPAudio/Decay.c` | Pitch envelope: decay-only with curve |
| `Src/Soundengine/DSPAudio/snapEg.c` | "Snap" click: a very fast pitch spike (transient mode 0) |
| `Src/Soundengine/DSPAudio/transientGenerator.c` | Transient/click player: snap, phase offset, or one of 12 samples |
| `Src/Soundengine/DSPAudio/transientTables.c` | The 12 transient samples (8-bit, ~50 ms each) |
| `Src/Soundengine/DSPAudio/distortion.c` | Per-voice waveshaper |
| `Src/Soundengine/DSPAudio/lfo.c` | Per-voice LFO, 8 waveforms, free or tempo-synced |
| `Src/Soundengine/DSPAudio/modulationNode.c` | Routes LFO / velocity to any parameter |
| `Src/Soundengine/DSPAudio/mixer.c` | Runs each block: LFOs → envelopes → voices → sample-rate reducer → pan → outputs/FX |
| `Src/Soundengine/DSPAudio/BufferTools.h` | Saturating 16-bit add, gain ramps |
| `Src/Soundengine/DSPAudio/1PoleLp.c` | One-pole smoother (used for fader/volume/drive smoothing) |
| `Inc/Soundengine/MIDI/valueShaper.h` | The curve function used to map knob values (see section 6) |
| `Src/Soundengine/FxBus.c`, `DSPAudio/FX/*` | FX bus: distortion, ring mod, compressor, delay (reverb exists but is compiled out) |

### Parameters, MIDI, sequencer, presets

| File | What it does |
|---|---|
| `Inc/Parameters.h` | **The master parameter list** (`PAR_…` numbers). The list in `ParameterArray.h`'s `#else` branch is old and unused |
| `Src/Soundengine/MIDI/MidiParser.c` | `midiParser_ccHandler()`: **turns each 0–127 value into DSP values.** The key file for the port |
| `Src/Soundengine/MIDI/MidiVoiceControl.c` | Note-on → which voice to trigger |
| `Src/Soundengine/MIDI/ParameterArray.c` | Parameter number → pointer into the voice structs |
| `Inc/menu/menuPages.h` | Which parameters sit on each hardware page (OSC, AEG, MOD…). Section 5 is built from this |
| `Src/Soundengine/Sequencer/sequencer.c` | Step sequencer, swing, flam, probability, songs |
| `Src/Soundengine/Sequencer/EuklidGenerator.c` | Euclidean pattern generator |
| `Src/Preset/presetManager.c` | Kit/pattern saving, and **morph** (`preset_morph_tick`) |

### Not needed (hardware only)

Codec drivers (`cs4344_cs5343.c`), panel buttons/LEDs/LCD/encoder, SD card, USB, UART,
trigger outputs, bootloader, `Drivers/`, `Middlewares/`.

---

## 3. How audio is made, block by block

`mixer_calcNextSampleBlock()` in `mixer.c`, every 64 samples:

1. **Modulation:** reset modulated parameters to their knob values, then apply velocity
   modulation and each voice's LFO (one LFO value per block).
2. **Filter coefficients** recalculated for all six filters.
3. **"Async" step for each voice:** advance the amp, pitch and snap envelopes by one step, update
   oscillator frequencies.
4. **"Sync" step for each voice:** fill a 64-sample buffer (oscillators → transient → filter → amp →
   distortion → volume).
5. **Sample-rate reducer** (sample-and-hold) per voice.
6. **Pan and route** each voice to output 1, output 2 or the FX bus.
7. **FX bus** processed and added to its chosen output.

The amp envelope value is applied as a **ramp across the block** for Drum 1–3, but as a
**single value for the whole block** on Snare, Cymbal and HiHat.

---

## 4. The voices

### Drum 1–3 (`DrumVoice.c`): kick, tom, perc

```
 mod osc ──┬── (MIX mode) ── osc×(1−amt) + mod×amt ──┐
           └── (FM mode)  ── phase-modulates main osc ┤
                                                       + transient ─► filter ─► amp EG ─► velocity ─► distortion ─► volume
 pitch EG ─► main osc pitch (and FM amount)
 snap EG  ─► main osc pitch (if transient = snap)
```

- **Main osc:** sine/tri/saw/square/noise/PWM. Pitch = coarse note + fine (±50 cents).
- **Mod osc:** same waveforms, own coarse tune ("FM FREQ").
- **FM mode:** the mod osc's output shifts the main osc's phase. The FM depth is
  `FM amount × pitch-envelope value`, so **FM fades out as the pitch envelope decays.**
- **Pitch EG:** decay-only, multiplies frequency by `1 + EG × amount`. Max amount = ×33 (`amount² × 32`).
- **Transient** is added **before** the filter.
- On trigger the oscillator phase is reset (sine starts at the peak), and the filter state is cleared.

### Snare (`Snare.c`)

```
 noise (sample & hold) ─► filter ─┐
 tone osc ─────────────────────────┼─► mix ─► + transient ─► × (amp EG × velocity × volume) ─► distortion
```

- **The filter only affects the noise.** The tone osc and transient bypass it.
- **Noise:** a new random value is taken at a rate set by NOISE (0–22 kHz), giving a
  pitched or gritty noise.
- **Mix:** 0 = all tone, 1 = all noise.
- Has a pitch EG (like the drums) but no mod osc or FM.
- Amp EG **repeat** retriggers the decay several times, which is how claps are made.

### Cymbal (`CymbalVoice.c`): the CYM/CL voice

```
 mod osc 1 × gain1 ┐
 mod osc 2 × gain2 ┴─► sum ─► FM carrier osc ─► filter ─► + transient ─► × (amp EG × vel × vol) ─► distortion
```

- Three oscillators, each with its own waveform. The two modulators are tuned by coarse note.
- **Transient added after the filter.**
- No pitch EG. Amp EG has **repeat** (for claps).
- There's **no separate clap engine.** "Clap" means using the Cymbal (or Snare) voice with repeat.

### HiHat (`HiHat.c`): closed and open

- Same 3-oscillator FM layout as the Cymbal (carrier output level 0.5 instead of 1.0).
- Two decay settings: **closed** and **open**. Each trigger picks one. Because it's one voice, an
  open hat is cut off by the next closed hat, as on a real hihat.
- No pitch EG, no repeat.

---

## 5. Parameters by hardware page

From `Inc/menu/menuPages.h`. Each of the 7 voice buttons (D1 D2 D3 SN CY CH OH) shows these 8
SELECT pages. CH and OH show the same HiHat parameters; only the MIDI channel/note differ.

| Page | Drum 1–3 | Snare | Cymbal | HiHat |
|---|---|---|---|---|
| **OSC** | Coarse, Fine, Wave, PWM | Coarse, Fine, Noise freq, Mix, Wave, PWM | Coarse, Fine, Wave, PWM | Coarse, Fine, Wave, PWM |
| **AEG** | Attack, Decay, Slope | Attack, Decay, Repeat, Slope | Attack, Decay, Repeat, Slope | Attack, Decay closed, Decay open, Slope |
| **MOD** | Pitch decay, Pitch slope, Pitch amount · Velo dest, Velo amount, Velo→vol on/off | same as Drum | Velo dest, Velo amount, Velo→vol | same as Cymbal |
| **FM** | FM amount, FM freq, Mod wave, Mix/FM mode | (empty) | Mod1 freq, Mod2 freq, Mod1 gain, Mod2 gain, Mod1 wave, Mod2 wave | same as Cymbal |
| **CLICK** | Transient wave, Volume, Freq | same | same | same |
| **FIL** | Cutoff, Resonance, Type, Drive | same | same | same |
| **LFO** | Freq, Sync, Amount, Wave, Retrigger, Offset, Target voice, Target param | same | same | same |
| **MIX** | Volume, Pan, Sample rate, Drive (distortion), Audio out · Track length, MIDI channel, MIDI note | same | same | same |

**Global (not per voice):** sample rate for all voices (`PAR_VOICE_DECIMATION_ALL`), FX type /
routing / dry-wet / P1–P4 / dist type / ring wave / comp ratio / delay type, morph amount, morph
target kit, BPM, shuffle.

---

## 6. How knob values become sound

Every parameter arrives as 0–127. `midiParser_ccHandler()` converts it. Many use the curve
function from `valueShaper.h`:

```
shape(v, s) = (1 + k)·v / (1 + k·|v|),  where k = 2s / (1 − s),  v = value/127
```

Negative `s` bends the curve so most of the knob travel is spent on low values (good for
frequencies); positive `s` does the opposite.

| Parameter | Mapping | Real-world result |
|---|---|---|
| Coarse (osc, mod osc, FM freq) | value = MIDI note number; `note + (playedNote − 60)`, clamped 0–127 | 8 Hz … 12.5 kHz in semitones |
| Fine | ±0.5 semitone, linear | ±50 cents |
| Wave (osc) | 0 sine, 1 tri, 2 saw, 3 square, 4 noise, 5 PWM | |
| PWM | 0–1 pulse width | |
| Snare noise freq | `v × 22,000` Hz sample-and-hold rate | |
| Mix (snare), FM amount, mod gains | `v`, linear 0–1 | |
| Pitch amount | `v² × 32` | pitch × 1 … × 33 at the start of the hit |
| Filter cutoff | `shape(v, −0.9) × 0.45 × fs` | 0 / 346 / 1,009 / 2,786 / 19,863 Hz at 0 / 32 / 64 / 96 / 127 |
| Resonance | `q = 1 − v`, min 0.02 | |
| Filter type | knob 0 LP, 1 HP, 2 BP, 3 unity BP, 4 notch, 5 peak, 6 "naive" 2-pole LP (stored +1 internally) | |
| Filter drive | `0.4 + 6·v²` input gain into a soft clipper | |
| Distortion (MIX page "Drive") | waveshaper `shape(x, v − 1/128)` applied to the audio | |
| Amp attack | linear rise, step = `(1 − shape(v, 0.99)) × 2` per block | 1.4 ms / 49 ms / 147 ms / 448 ms / 18 s at 0 / 32 / 64 / 96 / 126 |
| Amp decay | linear fall, step = `(1 − shape(v, 0.999)) × 2` per block | 1.4 ms / 0.49 s / 1.5 s / 4.5 s / 25 s / 183 s at 0 / 32 / 64 / 96 / 120 / 126. **127 = never ends** |
| Pitch decay | same as amp attack | |
| Slope (amp & pitch curve) | `shape(EG value, (v/127 − 0.5)·2)`; attack uses the inverted curve | 64 = straight line; higher = more exponential |
| Repeat | number of extra decay cycles during the attack time | clap effect |
| Transient wave | 0 snap (pitch spike), 1 phase offset, 2–13 samples | |
| Transient volume | 0–1 | in offset mode: how far into the waveform the osc starts |
| Transient freq | playback speed `1 + v/33.9 − 0.75` | ×0.25 … ×4 |
| LFO freq | `(0.0078 + v·0.992)³ × 200` Hz | ~0.0001 Hz … 200 Hz |
| LFO sync | 0 free; 1–11 = 4/1, 2/1, 1/1, 1/2, 1/3, 1/4, 1/6, 1/8, 1/12, 1/16, 1/32 | |
| LFO wave | sine, tri, saw up, saw down, square, random, exp up, exp down | output 0–1 |
| LFO / velocity amount | 0–1; modulation is **bipolar around the knob value**: `knob + amount × (mod × 2 − 1)` | |
| Sample rate (decimation) | `shape(v, −0.7)`; per-voice × global | 127 = full rate, 64 ≈ 15%, 0 = frozen |
| Volume | `v`, linear | |
| Pan | 0–127, square-root (equal-power) law | |

---

## 7. Modulation

- **Each voice has one LFO** and **one velocity modulator**. Each can target **any sound
  parameter** of any voice (target voice + target parameter, chosen from a list of allowed targets).
- Modulation works by **re-sending the parameter's value** through the same 0–127 → DSP conversion
  as a knob. So an LFO on "Filter cutoff" behaves exactly like turning that knob.
- LFOs update **once per block** (~690 Hz). An LFO can be **retriggered** by a chosen voice
  and given a start **offset** (phase).
- **Velocity always scales the volume** (if "Velo→vol" is on), plus its optional modulation target.

For Elixir, velocity from the sequencer's accent or from DAW notes should feed both of these.

---

## 8. Mixer, outputs and FX

- **Sample-rate reducer:** sample-and-hold per voice (`mixer_decimateBlock`), rate = voice
  setting × global setting.
- **Outputs:** each voice is routed to output pair 1, output pair 2 or the FX bus
  (`PAR_AUDIO_OUT1–6`). This maps naturally to Elixir's planned multi-out.
- **FX bus:** voices routed to it go through one effect, with dry/wet and its own output
  routing. Effects: distortion (several types), ring modulator, compressor, delay.
  The reverb code exists but is switched off (`USE_REVERB 0` in `FxBus.h`). FX are Milestone 7.
- The output is 16-bit, so very loud sums clip hard.

---

## 9. Porting notes for Milestone 3

1. **Sample rate.** Recalculate everything that uses `REAL_FS` (44,140) from the host rate:
   oscillator phase steps, filter cutoff (`f × fs` → keep cutoff in Hz), noise rate, LFO rate.
   The transient samples were made for 44.1 kHz; play them back with a speed correction of
   `44,140 / hostRate`.
2. **Envelope timing.** Envelopes step once per 64 samples at 44,140 Hz. To sound the same at
   any host rate, either keep a 64-sample-equivalent "control tick" (tick every
   `hostRate / 689.7` samples) or convert each step size to per-sample. Keep the tick approach
   at first: it's closest to the hardware, including the slight zipper on Snare/Cymbal/HiHat.
3. **16-bit saturation.** The firmware clips at ±32,767 at specific points (osc + mod osc sum,
   + transient, filter output). Between other stages, float values are converted straight to 16-bit
   without clamping; on the chip an over-range value likely **wraps around** rather than clips
   (harsh crackle). Mostly the levels stay in range, but compare extreme settings by ear. That clipping is part of the sound when parameters are
   pushed. Work in float scaled to ±32,767 and clamp at the same points.
4. **Band-limited tables.** Saw/tri/square pick one of 11 tables by octave. Copy the tables as-is.
5. **Noise.** The hardware uses its random-number chip. Any decent random generator will do,
   but it should be per-voice and real-time safe (no `rand()`).
6. **Note handling.** On the hardware, the note number *changes the pitch* (relative to note 60),
   and each voice listens on its own MIDI channel. Elixir's plan maps notes to voices instead
   (GM map), so triggered voices should get note 60 (their tuned pitch). A "pitched" mode could be
   added later.
7. **Hardware faders.** Each voice's volume is multiplied by its panel fader
   (`adc_getFaderVolume`), smoothed. In Elixir, the VOLUME faders replace these.
8. **Parameter list.** Keep the firmware's parameter numbers internally. Presets, morph and
   modulation targets can then follow the firmware's logic, and later importing hardware kits
   becomes possible.
9. **Don't port** the "isFloatModulator" dance as-is. In a plugin, modulation can be applied
   to a copy of the values each block. Just reproduce the result (bipolar, clamped 0–1).

---

## 10. Sequencer (for Milestone 5)

From `Inc/Soundengine/Sequencer/sequencer.h` and `Inc/Preset/SeqStep.h`:

- **7 tracks** (D1, D2, D3, SN, CY, CH, OH), **64 steps** per pattern (4 bars × 16), **64 patterns**.
- **Per step:** on/off, velocity 0–127, probability 0–100, note, 2 parameter locks (any parameter +
  value), flam (off, ×2, ×3, ×4, ×6, ×8), micro-shift −7…+7.
- **Per track:** length (polymeter), rotation, Euclidean generator (length, steps, rotation), mute.
- **Per pattern:** shuffle (swing), linked kit number.
- **Songs:** chains of up to 64 patterns.

The firmware has no separate "accent". Velocity per step does that job. Elixir's GRID
"accent" can simply be a preset high velocity.

## 11. Morph (for Milestone 7)

`preset_morph_tick()` in `presetManager.c`: **linear blend of every 0–127 sound parameter** between
the current kit and a second "morph" kit, `value = lerp(kitA, kitB, morph/127)`. Audio routing and
modulation targets are not blended. The hardware updates one parameter per main-loop pass; Elixir
can update them all each block.

---

## 12. Licensing notes on bundled data

- All code and data files carry the GPL-3.0 header, so they can be used in Elixir under GPL-3.0.
- The **transient samples** are labelled in `transientTables.c` as coming from various sources
  (freesound uploads, an 808 clap, a "Mattel kick", "md" samples). The unused crash sample in
  `Samples.c` is marked CC0. Before a public release, it's worth confirming the transient samples'
  origins with Erica Synths, or replacing any doubtful ones.
- Names: per NOTICE.md, don't use "Erica Synths", "LXR" or "LXR-02" in a way that suggests
  endorsement. Factual credit is fine.
