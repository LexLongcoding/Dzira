// Oscillator: port of Oscillator.c from the LXR-02 firmware (GPL-3.0-only),
// Copyright (C) 2012-2026 Erica Synths.
#pragma once

#include "engine/FirmwareCompat.h"

namespace elixir
{
    enum OscWave : uint8_t { Sine, Tri, Saw, Rec, Noise, Pwm, NumOscWaves };

    struct Oscillator
    {
        int16_t  output = 0;
        uint32_t phaseInc = 0;
        uint32_t phase = 0;          // 32-bit phase accumulator
        float    freq = 440.0f;      // Hz, before pitch modulation
        uint8_t  waveform = Sine;
        uint8_t  tableOffset = 0;    // which band-limited table (by octave)
        float    pitchMod = 1.0f;    // frequency multiplier (pitch envelope, snap)
        float    fmMod = 0.0f;       // FM depth
        float    modNodeValue = 1.0f;
        uint16_t midiFreq = (70 << 8) | 64;   // upper byte coarse note, lower byte fine tune
        uint8_t  baseNote = 0;       // firmware memory starts zeroed; set on every trigger

        /** Set the played note; the voice's own tuning is added to it. */
        void setBaseNote (uint8_t note) noexcept;
        /** Recalculate freq after coarse/fine changed. */
        void recalcFreq() noexcept;
        /** Update the phase increment from freq × pitchMod at the given sample rate. */
        void updatePhaseInc (float sampleRate) noexcept;

        /** calcNextOscSampleBlock(): plain oscillator. */
        void render (int16_t* buf, int n, float gain, float pwm, fw::Rng& rng) noexcept;
        /** calcNextOscSampleFmBlock(): phase modulated by modBuf. */
        void renderFm (const int16_t* modBuf, int16_t* buf, int n, float gain, float pwm, fw::Rng& rng) noexcept;

        /** calcNoiseBlock(): sample-and-hold noise at the oscillator's frequency. */
        void renderNoise (int16_t* buf, int n, float gain, fw::Rng& rng) noexcept;

        void setCoarse (uint8_t v) noexcept { midiFreq = (uint16_t) ((midiFreq & 0x00ff) | (v << 8)); recalcFreq(); }
        void setFine (uint8_t v) noexcept   { midiFreq = (uint16_t) ((midiFreq & 0xff00) | v); recalcFreq(); }
    };

    /** midiParser_calcDetune(): 0..127 -> ±half a semitone frequency factor. */
    float calcDetune (uint8_t value) noexcept;
}
