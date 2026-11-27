// Drum voice (Drum 1-3: kick, tom, perc): port of DrumVoice.c from the LXR-02 firmware
// (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
#pragma once

#include "engine/Envelopes.h"
#include "engine/Oscillator.h"
#include "engine/ResonantFilter.h"
#include "engine/Transient.h"

namespace elixir
{
    /** Settings shared by every voice: host sample rate and its ratio to the firmware's. */
    struct RateInfo
    {
        float sampleRate = fw::kFirmwareRate;
        float ratio = 1.f;            // 44140 / sampleRate
    };

    struct DrumVoice
    {
        DrumVoice();

        void prepare (const RateInfo& r) noexcept;
        void trigger (uint8_t velocity, uint8_t note = fw::kDefaultNote) noexcept;   // Drum_trigger()
        void beginTick (int tickLength) noexcept;                                     // calcDrumVoiceAsync()
        void renderPiece (int16_t* buf, int start, int n, fw::Rng& rng) noexcept;     // calcDrumVoiceSyncBlock()

        Oscillator osc, modOsc;
        float fmModAmount = 0.5f;
        float vol = 0.8f;
        float velo = 0.f;
        uint8_t pan = 0;
        float panL = 0.f, panR = 0.f;   // captured at trigger time

        DecayEg pitchEg;
        float egPitchModAmount = 0.5f;
        Transient transient;
        SnapEg snapEg;
        SlopeEg ampEg;
        Distortion distortion;
        ResonantFilter filter;
        uint8_t filterType = ResonantFilter::LP;

        bool mixOscs = true;            // MIX mode instead of FM
        bool volumeMod = true;          // velocity scales the volume
        float pwm = 0.f;
        float faderVolume = 1.f;        // the panel's VOLUME fader (adc_getFaderVolume)

    private:
        double ampFilterInput = 0.0;
        double lastGain = 0.0;
        int tickLength = fw::kBlockSize;
        fw::OnePole faderFilter, mixerVolFilter;
        RateInfo rate;
    };

    /** valueShaperF2F() from valueShaper.h: the curve used by many knobs. */
    inline float valueShaper (float val, float shape) noexcept
    {
        const float k = 2 * shape / (1.0001f - shape);
        return ((1 + k) * val / (1 + k * std::fabs (val)));
    }

    /** A one-pole coefficient set at 44,140 Hz, adjusted so its time constant is the same at r.sampleRate. */
    inline float smootherCoef (float coefAtFirmwareRate, const RateInfo& r) noexcept
    {
        if (r.ratio == 1.f)
            return coefAtFirmwareRate;
        return (float) (1.0 - std::pow (1.0 - (double) coefAtFirmwareRate, (double) r.ratio));
    }
}
