// Transient (click) generator: port of transientGenerator.c from the LXR-02 firmware
// (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
#pragma once

#include "engine/FirmwareCompat.h"
#include "engine/Tables.h"

namespace elixir
{
    struct Transient
    {
        enum : uint8_t { Snap = 0, Offset = 1, FirstSample = 2 };

        float    pitch = 1.f;
        uint32_t phase = 0;
        uint8_t  waveform = Snap;
        float    volume = 1.f;

        static constexpr uint32_t kEndPhase = 2311061504u;   // 2204 << 20

        void setWaveform (uint8_t w) noexcept
        {
            waveform = w < tables::kNumTransients + 2 ? w : 0;
        }

        void trigger() noexcept { phase = 0; }

        /** transient_calcBlock(). rateRatio = 44140 / host rate (1 at the firmware's own rate). */
        void render (int16_t* buf, int n, float rateRatio) noexcept
        {
            if (waveform <= Offset || phase >= kEndPhase)   // snap and offset make no sound here
            {
                std::fill (buf, buf + n, (int16_t) 0);
                return;
            }

            float inc = pitch * (1 << 20);
            if (rateRatio != 1.f)
                inc *= rateRatio;

            for (int i = 0; i < n; ++i)
            {
                if (phase < kEndPhase)
                {
                    const uint32_t p = phase >> 20;
                    const int s = tables::transientSample (waveform - FirstSample, (int) p) * 256;
                    buf[i] = toI16 (volume * s * (p < (uint32_t) tables::kTransientLength));
                    // the firmware adds a float to the uint32 phase, so the sum goes through float
                    phase = fw::toU32 ((float) phase + inc);
                }
                else
                {
                    buf[i] = 0;
                }
            }
        }

    private:
        static int16_t toI16 (double x) noexcept { return fw::toI16 (x); }
    };

    /** Per-voice waveshaper (distortion.c). */
    struct Distortion
    {
        float shape = 0.f;
        fw::OnePole smoother;   // DriveParamFilter (SMOOTH_MIXER_VOL_PAN_DRIVE)

        void setShape (float s) noexcept
        {
            s = (float) (s - 0.0078125);   // prevent division by 0
            shape = 2 * (s) / (1 - (s));
        }

        static int16_t apply (int16_t in, float s) noexcept
        {
            float x = in / 32767.f;
            x = (1 + s) * x / (1 + s * std::fabs (x));
            return fw::toI16 (x * 32767);
        }

        /** calcDistBlock() */
        void process (int16_t* buf, int n) const noexcept
        {
            for (int i = 0; i < n; ++i)
                buf[i] = apply (buf[i], shape);
        }

        /** calcDistBlockFiltered(): the shape is smoothed per sample. */
        void processSmoothed (int16_t* buf, int n) noexcept
        {
            for (int i = 0; i < n; ++i)
                buf[i] = apply (buf[i], smoother.process (shape));
        }
    };
}
