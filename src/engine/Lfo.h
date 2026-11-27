// LFO: port of lfo.c from the LXR-02 firmware (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
// Runs once per firmware block (689.7 times a second), whatever the host sample rate.
#pragma once

#include "engine/FirmwareCompat.h"
#include "engine/Tables.h"

namespace elixir
{
    struct Lfo
    {
        enum Wave : uint8_t { Sine, Tri, SawUp, SawDown, Rec, Noise, ExpUp, ExpDown, NumWaves };

        static constexpr float kMaxFreq = 200.f;                                  // LFO_MAX_F
        static constexpr float kRate = fw::kFirmwareRate / (float) fw::kBlockSize; // LFO_SR

        uint32_t phase = 0;
        uint32_t phaseInc = 1;
        uint8_t  waveform = Sine;
        uint8_t  retrigger = 0;       // voice number + 1 that restarts this LFO (0 = off)
        uint32_t phaseOffset = 0;
        float    rnd = 0.f;
        uint8_t  sync = 0;            // 0 free, 1-11 = 4/1 ... 1/32
        float    freq = 1.f;
        float    amount = 0.f;        // modulation depth

        /** lfo_setFreq(): f is the 0-1 knob value. */
        void setFreq (float f, float bpm) noexcept
        {
            f = 0.0078125f + f * (1.f - 0.0078125f);
            f = f * f * f;
            freq = f * kMaxFreq;
            phaseInc = calcPhaseInc (freq, sync, bpm);
        }

        void setSync (uint8_t s, float bpm) noexcept
        {
            sync = s;
            phaseInc = calcPhaseInc (freq, sync, bpm);
        }

        void recalc (float bpm) noexcept { phaseInc = calcPhaseInc (freq, sync, bpm); }

        static uint32_t calcPhaseInc (float f, uint8_t syncMode, float bpm) noexcept
        {
            static constexpr float kScalers[12] = { 0, 0.25f, 0.5f, 1, 2, 3, 4, 6, 8, 12, 16, 32 };

            if (syncMode == 0 || syncMode > 11)
                return fw::toU32 (f / (kRate) * 0xffffffff);

            const float tempoAsFrequency = bpm > 0.0 ? bpm / 60.f / 4 : 0.0f;   // bar frequency
            const float lfoSyncFreq = tempoAsFrequency * kScalers[syncMode];
            return fw::toU32 ((lfoSyncFreq / (kRate)) * 0xffffffff);
        }

        /** lfo_calc(): advance one block and return 0..1. */
        float tick (fw::Rng& rng) noexcept
        {
            const uint32_t oldPhase = phase;
            const float inc = phaseInc * 1.0f;    // * modNodeValue, always 1
            phase += fw::toU32 (inc);
            const bool overflow = oldPhase > phase;
            constexpr float kMax = (float) 0xffffffff;

            switch (waveform)
            {
                case Sine:    return ((tables::sine[(phase >> 20)] / 32767.f) + 1) / 2.f;
                case Tri:     return (1.f - std::fabs ((phase / kMax) * 2 - 1));
                case SawUp:   return phase / kMax;
                case Rec:     return phase > 0x7fffffff ? 1.f : 0.f;
                case Noise:
                    if (overflow)
                    {
                        rnd = (float) rng.next();
                        rnd = rnd / kMax;
                    }
                    return rnd;
                case SawDown: return (0xffffffff - (phase)) / kMax;
                case ExpUp:   { const float x = phase / kMax; return x * x * x; }
                case ExpDown: { const float x = (0xffffffff - (phase)) / kMax; return x * x * x; }
                default:      return 0;
            }
        }
    };
}
