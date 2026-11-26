// Zero-delay-feedback state-variable filter: port of ResonantFilter.c from the LXR-02 firmware
// (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
#pragma once

#include "engine/FirmwareCompat.h"

namespace elixir
{
    struct ResonantFilter
    {
        enum Type : uint8_t { LP = 1, HP, BP, UnityBP, Notch, Peak, Naive2Pole, Off };

        float f = 0.20f;      // cutoff as a fraction of the FIRMWARE sample rate (max 0.45)
        float g = 0.f;        // integrator gain, warped for the host sample rate
        float q = 0.9f;
        float s1 = 0.f, s2 = 0.f;
        float a = 0.f, b = 0.f;
        float drive = 0.315f;

        ResonantFilter() { setCutoff (0.25f); }

        /** 44140 / host rate; 1 means run exactly as the firmware does. */
        void setRateRatio (float ratio) noexcept { rateRatio = ratio; recalc(); }

        /** SVF_directSetFilterValue(): val 0..1 after the knob curve. */
        void setCutoff (float val) noexcept { f = val * (0.5f * 0.90f); recalc(); }

        /** SVF_setReso() */
        void setReso (float feedback) noexcept
        {
            q = 1 - feedback;
            if (q < 0.1f) q = 0.02f;
        }

        /** SVF_setDrive() */
        void setDrive (float d) noexcept { drive = 0.4f + d * d * 6; }

        /** SVF_reset(), called on every trigger. */
        void reset() noexcept { s1 = s2 = 0; a = b = 0; }

        /** SVF_calcBlockZDF() */
        void process (uint8_t type, int16_t* buf, int n) noexcept;

    private:
        float rateRatio = 1.f;
        void recalc() noexcept;
    };
}
