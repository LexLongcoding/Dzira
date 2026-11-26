// Port of ResonantFilter.c from the LXR-02 firmware (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
#include "engine/ResonantFilter.h"

namespace elixir
{
    using namespace fw;

    namespace
    {
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float kFilterGain = 0x7fff;

        float fastTanh (float v) noexcept
        {
            if (v < -1.95f) return -1.0f;
            if (v > 1.95f) return 1.0f;
            return 4.15f * v / (4.29f + v * v);
        }

        /** The firmware's approximation of tan(), kept so the cutoff curve matches. */
        float fastTan (float x) noexcept
        {
            const float x2 = x * x;
            const float A = -15 * x + x * x2;
            const float B = 3 * (-5 + 2 * x2);
            return A / B;
        }

        float tanhXdX (float x) noexcept
        {
            const float a = x * x;
            return ((a + 105) * a + 945) / ((15 * a + 420) * a + 945);
        }

        float softClipTwo (float in) noexcept
        {
            return in * tanhXdX ((float) (0.5 * in));
        }

        float removeNaN (float in) noexcept { return in != in ? 0.f : in; }

        int16_t out16 (float v) noexcept { return sat16 (toI32 (v)); }
    }

    void ResonantFilter::recalc() noexcept
    {
        const float gFirmware = fastTan (kPi * f);

        if (rateRatio == 1.f)
        {
            g = gFirmware;
            return;
        }

        // Keep the same analogue cutoff at another sample rate: undo the firmware's warp,
        // rescale, and re-warp for the host rate (kept below Nyquist).
        const double w = std::atan ((double) gFirmware) * rateRatio;
        g = (float) std::tan (std::min (w, 1.5));
    }

    void ResonantFilter::process (uint8_t type, int16_t* buf, int n) noexcept
    {
        const float fg = g;
        const float R = f >= 0.4499f ? 1 : q;   // fix unstable filter for high f and r settings
        const float ff = fg * fg;

        if (type == Off)
            return;

        if (type == Naive2Pole)
        {
            const float fLp2 = f * 2.21f * rateRatio;
            for (int i = 0; i < n; ++i)
            {
                const float x = softClipTwo ((buf[i] / ((float) 0x7fff)) * drive);
                const float qq = (float) ((1 - q) * 1.4 + (1 - q) / (1.0 - fLp2));

                a += fLp2 * ((x - a) + qq * (a - b));
                a = std::clamp (a, -1.f, 1.f);
                b += fLp2 * (a - b);
                b = std::clamp (b, -1.f, 1.f);

                buf[i] = out16 (b * kFilterGain);
            }
            return;
        }

        s1 = removeNaN (s1);
        s2 = removeNaN (s2);

        for (int i = 0; i < n; ++i)
        {
            const float x = softClipTwo ((buf[i] / ((float) 0x7fff)) * drive);

            // non-linear integrators are disabled in the firmware (t0 = t1 = 1)
            const float g0 = 1.f / (1.f + fg * 2 * R);
            const float ss1 = s1;
            const float ss2 = s2;

            const float f1 = ff * g0;
            const float y1 = (f1 * x + ss2 + fg * g0 * ss1) / (f1 + 1);

            const float xx = (x - y1);
            const float y0 = (softClipTwo (ss1) + fg * xx) * g0;

            s1 = softClipTwo (s1) + 2 * fg * (xx - 2 * R * y0);
            s2 = (s2) + 2 * fg * y0;

            switch (type)
            {
                case LP:
                    buf[i] = out16 (fastTanh (y1) * 0x7fff);
                    break;

                case HP:
                {
                    const float ugb = 2 * R * y0;
                    const float h = x - ugb - y1;
                    buf[i] = out16 (h * kFilterGain);
                    break;
                }

                case BP:
                    buf[i] = out16 (y0 * kFilterGain);
                    break;

                case UnityBP:
                    buf[i] = out16 (2 * R * y0 * kFilterGain);
                    break;

                case Notch:
                {
                    const float ugb = 2 * R * y0;
                    buf[i] = out16 ((x - ugb) * kFilterGain);
                    break;
                }

                case Peak:
                {
                    const float ugb = 2 * R * y0;
                    const float h = x - ugb - y1;
                    buf[i] = out16 ((y1 - h) * kFilterGain);
                    break;
                }

                default:
                    return;   // unknown type: firmware returns and leaves the rest untouched
            }
        }
    }
}
