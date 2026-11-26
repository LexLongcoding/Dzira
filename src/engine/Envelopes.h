// Envelopes: ports of SlopeEg2.c (amp EG), Decay.c (pitch EG) and snapEg.c from the LXR-02
// firmware (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
// All of them advance one step per firmware block (64 samples at 44,140 Hz), not per sample.
#pragma once

#include <cmath>
#include <cstdint>

namespace elixir
{
    /** Amp envelope (SlopeEg2): linear attack/decay, bent by the slope curve, optional repeat. */
    struct SlopeEg
    {
        enum State : uint8_t { Stopped, Attack, Decay, Repeat };

        double  attack = 0.01;
        double  decay = 0.01;
        double  slope = 0.0;
        double  invSlope = 0.0;
        uint8_t repeat = 0;      // extra decay cycles during the attack time (clap effect)
        uint8_t repeatCnt = 0;
        double  value = 0.0;
        uint8_t state = Stopped;

        SlopeEg() { setSlope (0); }   // slopeEg2_init() passes 0.5f, which becomes 0 as uint8_t

        static double calcTime (uint8_t data2, double amount) noexcept
        {
            const double val = data2 / 127.0;
            // USE_BIG_SAMPLE_BUFFER: called half as often as originally designed -> * 2
            const float ret = (float) ((1.0 - ((1.0 + amount) * val / (1.0 + amount * std::fabs (val)))) * 2.f);
            return ret > 1.f ? 1.f : ret;
        }

        static constexpr double kTimeAttack = 2 * 0.99 / (1.0 - 0.99);
        static constexpr double kTimeDecay  = 2 * 0.999 / (1.0 - 0.999);

        void setAttack (uint8_t v) noexcept { attack = calcTime (v, kTimeAttack); }
        void setDecay (uint8_t v) noexcept  { decay = calcTime (v, kTimeDecay); }
        static double decayFor (uint8_t v) noexcept { return calcTime (v, kTimeDecay); }

        void setSlope (uint8_t v) noexcept
        {
            const double amount = ((v / 127.f) - 0.5f) * 1.999f;
            const double invAmount = -amount;
            slope = 2 * amount / (1 - amount);
            invSlope = 2 * invAmount / (1 - invAmount);
        }

        void trigger() noexcept
        {
            if (! repeat)
            {
                state = Attack;
            }
            else
            {
                state = Repeat;   // the attack time becomes the repeat decay time
                value = 1.0;
            }
            repeatCnt = repeat;
        }

        static double shape (double val, double s) noexcept
        {
            return (1.0 + s) * val / (1.0 + s * std::fabs (val));
        }

        double tick() noexcept
        {
            double val = value;
            switch (state)
            {
                case Stopped:
                    return 0.0;

                case Repeat:
                    if (val > 0)
                    {
                        val -= attack;
                    }
                    else
                    {
                        repeatCnt--;
                        if (repeatCnt > 0)
                        {
                            val = 1.0;
                        }
                        else
                        {
                            state = Decay;
                            val = 1.0;
                        }
                    }
                    value = val;
                    return shape (val, slope);

                case Attack:
                    val += attack;
                    if (val >= 1.0)
                    {
                        val = 1.0;
                        state = Decay;
                    }
                    value = val;
                    return shape (val, invSlope);

                case Decay:
                    if (val > 0)
                    {
                        val -= decay;
                        value = val;
                        return shape (val, slope);
                    }
                    value = 0;
                    return 0;
            }
            return 0;
        }
    };

    /** Pitch envelope (Decay.c): decay-only, float maths. */
    struct DecayEg
    {
        float decay = 0.01f;
        float value = 0.0f;
        float slope = 0.0f;

        static constexpr float kTimeK = (2 * 0.99f / (1.f - 0.99f));

        void setDecay (uint8_t data2) noexcept
        {
            const float val = data2 / 127.f;
            const float ret = (1.f - ((1.f + kTimeK) * val / (1.f + kTimeK * std::fabs (val)))) * 2.f;
            decay = ret > 1.f ? 1.f : ret;
        }

        void setSlope (uint8_t data2) noexcept
        {
            const float amount = ((data2 / 127.f) - 0.5f) * 2;
            slope = 2 * amount / (1 - amount);
        }

        void trigger() noexcept { value = 1.f; }

        float tick() noexcept
        {
            float val = value;
            if (val > 0)
                val -= decay;
            else
                val = 0;
            value = val;
            return (1 + slope) * val / (1 + slope * std::fabs (val));
        }
    };

    /** Snap EG: a short pitch spike used when the transient is set to "snap". */
    struct SnapEg
    {
        float value = 0.0f;

        void trigger() noexcept { value = 1; }

        float tick (float time) noexcept
        {
            float ret = 0;
            if (value > 0)
            {
                ret = value * value * 24.f;      // SNAP_MAX_VALUE
                value -= 0.2f * time;            // SNAP_REDUCTION
            }
            return ret;
        }
    };
}
