// Snare, Cymbal and HiHat voices: ports of Snare.c, CymbalVoice.c and HiHat.c from the LXR-02
// firmware (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
#pragma once

#include "engine/DrumVoice.h"

namespace elixir
{
    /** Snare: tone osc + sample-and-hold noise (filtered), amp EG with repeat (claps). */
    struct SnareVoice
    {
        SnareVoice();

        void prepare (const RateInfo& r) noexcept;
        void trigger (uint8_t velocity, uint8_t note = fw::kDefaultNote) noexcept;
        void beginTick() noexcept;
        void renderPiece (int16_t* buf, int n, fw::Rng& rng) noexcept;

        Oscillator osc, noiseOsc;
        uint8_t filterType = 0;          // zeroed memory at power-up: unfiltered until set
        float vol = 0.8f;
        uint8_t pan = 0;
        float panL = 0.f, panR = 0.f;
        float mix = 0.f;                 // 0 = all tone, 1 = all noise
        float velo = 0.f;

        ResonantFilter filter;
        DecayEg pitchEg;
        float egPitchModAmount = 0.5f;
        Transient transient;
        SlopeEg ampEg;
        float egValueOscVol = 0.f;
        Distortion distortion;
        SnapEg snapEg;
        bool volumeMod = true;
        float pwm = 0.f;
        float faderVolume = 1.f;

    private:
        fw::OnePole faderFilter;
        RateInfo rate;
    };

    /** Cymbal and HiHat: two modulator oscillators FM a carrier. The hihat has separate
        closed/open decays; the cymbal has repeat. */
    struct MetalVoice
    {
        explicit MetalVoice (bool isHiHat);

        void prepare (const RateInfo& r) noexcept;
        void trigger (uint8_t velocity, bool open, uint8_t note = fw::kDefaultNote) noexcept;
        void beginTick() noexcept;
        void renderPiece (int16_t* buf, int n, fw::Rng& rng) noexcept;

        const bool isHiHat;
        Oscillator osc, modOsc, modOsc2;
        float fmModAmount1 = 0.5f, fmModAmount2 = 0.5f;
        float vol = 0.8f;
        uint8_t pan = 0;
        float panL = 0.f, panR = 0.f;
        float velo = 0.f;

        ResonantFilter filter;
        uint8_t filterType = 0;
        Transient transient;
        double decayClosed = 0.0, decayOpen = 0.0;   // hihat only
        Distortion distortion;
        SlopeEg ampEg;
        float egValueOscVol = 0.f;
        SnapEg snapEg;
        bool volumeMod = true;
        bool isOpen = false;
        float pwm = 0.f;
        float faderVolume = 1.f;

    private:
        fw::OnePole faderFilter;
        RateInfo rate;
    };
}
