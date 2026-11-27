// Port of FxBus.c and DSPAudio/FX/{Distortion,Ringmod,Compressor,Delay}.c from the LXR-02 firmware
// (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths. Kept close to the original so it can be
// compared sample by sample (tools/reference: fx cases).
#include "engine/FxBus.h"

#include <cstring>

namespace elixir
{
    using namespace fw;

    namespace
    {
        // ---- ARM helpers ---------------------------------------------------------------------------
        inline int32_t ssat16 (int32_t v) noexcept { return std::clamp (v, -32768, 32767); }

        /** __PKHBT (a, b, 16) then __QADD16 with an existing stereo frame: each lane saturates. */
        inline void addFrame (int16_t* frame, int32_t a, int32_t b) noexcept
        {
            frame[0] = qadd16 (frame[0], (int16_t) a);
            frame[1] = qadd16 (frame[1], (int16_t) b);
        }

        // ---- __fp16 (IEEE half, round to nearest even) -----------------------------------------------
        uint16_t floatToHalf (float f) noexcept
        {
            uint32_t x;
            std::memcpy (&x, &f, 4);
            const uint32_t sign = (x >> 16) & 0x8000u;
            int32_t exp = (int32_t) ((x >> 23) & 0xff) - 127 + 15;
            uint32_t mant = x & 0x7fffffu;
            if (((x >> 23) & 0xff) == 0xff)
                return (uint16_t) (sign | 0x7c00u | (mant ? 0x200u : 0u));
            if (exp >= 31)
                return (uint16_t) (sign | 0x7c00u);
            if (exp <= 0)
            {
                if (exp < -10)
                    return (uint16_t) sign;
                mant |= 0x800000u;
                const int shift = 14 - exp;
                uint32_t half = mant >> shift;
                const uint32_t rem = mant & ((1u << shift) - 1u);
                const uint32_t mid = 1u << (shift - 1);
                if (rem > mid || (rem == mid && (half & 1u)))
                    ++half;
                return (uint16_t) (sign | half);
            }
            uint32_t half = ((uint32_t) exp << 10) | (mant >> 13);
            const uint32_t rem = mant & 0x1fffu;
            if (rem > 0x1000u || (rem == 0x1000u && (half & 1u)))
                ++half;   // may carry into the exponent, which is correct
            return (uint16_t) (sign | half);
        }

        float halfToFloat (uint16_t h) noexcept
        {
            const uint32_t sign = (uint32_t) (h & 0x8000u) << 16;
            uint32_t exp = (h >> 10) & 0x1fu;
            uint32_t mant = h & 0x3ffu;
            uint32_t x;
            if (exp == 0)
            {
                if (mant == 0)
                    x = sign;
                else
                {
                    exp = 127 - 15 + 1;
                    while ((mant & 0x400u) == 0) { mant <<= 1; --exp; }
                    mant &= 0x3ffu;
                    x = sign | (exp << 23) | (mant << 13);
                }
            }
            else if (exp == 31)
                x = sign | 0x7f800000u | (mant << 13);
            else
                x = sign | ((exp - 15 + 127) << 23) | (mant << 13);
            float f;
            std::memcpy (&f, &x, 4);
            return f;
        }

        // ---- Distortion.c tables ------------------------------------------------------------------
        const float table1n914[257] = {
            -0.647479f,
            -0.647111f, -0.646743f, -0.646375f, -0.646007f, -0.645639f, -0.645271f, -0.644903f, -0.644535f, -0.644167f, -0.643799f,
            -0.643431f, -0.642998f, -0.642508f, -0.642019f, -0.641529f, -0.641039f, -0.640550f, -0.640060f, -0.639571f, -0.639081f,
            -0.638591f, -0.638102f, -0.637604f, -0.636993f, -0.636382f, -0.635771f, -0.635160f, -0.634549f, -0.633937f, -0.633326f,
            -0.632715f, -0.632104f, -0.631493f, -0.630882f, -0.630198f, -0.629465f, -0.628733f, -0.628000f, -0.627267f, -0.626535f,
            -0.625802f, -0.625069f, -0.624337f, -0.623604f, -0.622871f, -0.622123f, -0.621268f, -0.620414f, -0.619560f, -0.618706f,
            -0.617852f, -0.616997f, -0.616143f, -0.615289f, -0.614435f, -0.613581f, -0.612727f, -0.611791f, -0.610816f, -0.609840f,
            -0.608864f, -0.607889f, -0.606913f, -0.605937f, -0.604961f, -0.603986f, -0.603010f, -0.602034f, -0.601035f, -0.599937f,
            -0.598840f, -0.597743f, -0.596646f, -0.595548f, -0.594451f, -0.593354f, -0.592256f, -0.591159f, -0.590062f, -0.588965f,
            -0.587735f, -0.586456f, -0.585177f, -0.583740f, -0.582106f, -0.580472f, -0.578782f, -0.576793f, -0.574804f, -0.572815f,
            -0.570515f, -0.568172f, -0.565828f, -0.563275f, -0.560576f, -0.557877f, -0.555070f, -0.552016f, -0.548962f, -0.545901f,
            -0.542492f, -0.539083f, -0.535674f, -0.531758f, -0.527172f, -0.521927f, -0.516021f, -0.509456f, -0.502230f, -0.494344f,
            -0.485269f, -0.474132f, -0.460956f, -0.445352f, -0.426263f, -0.403305f, -0.376436f, -0.346270f, -0.313817f, -0.280021f,
            -0.245520f, -0.210672f, -0.175659f, -0.140568f, -0.105442f, -0.070300f, -0.035152f, -0.000001f, 0.035152f, 0.070301f,
            0.105442f, 0.140567f, 0.175658f, 0.210671f, 0.245520f, 0.280021f, 0.313817f, 0.346270f, 0.376436f, 0.403304f,
            0.426263f, 0.445263f, 0.460964f, 0.474058f, 0.484899f, 0.494282f, 0.502657f, 0.510037f, 0.516238f, 0.521415f,
            0.526164f, 0.530741f, 0.535030f, 0.539196f, 0.543024f, 0.546779f, 0.550148f, 0.553492f, 0.556400f, 0.559308f,
            0.561781f, 0.564229f, 0.566291f, 0.568278f, 0.570024f, 0.571681f, 0.573337f, 0.574994f, 0.576651f, 0.578308f,
            0.579964f, 0.581585f, 0.583058f, 0.584532f, 0.586005f, 0.587478f, 0.588951f, 0.590424f, 0.591898f, 0.593250f,
            0.594539f, 0.595829f, 0.597119f, 0.598408f, 0.599698f, 0.600988f, 0.602254f, 0.603360f, 0.604467f, 0.605573f,
            0.606679f, 0.607785f, 0.608891f, 0.609997f, 0.610995f, 0.611918f, 0.612840f, 0.613763f, 0.614685f, 0.615608f,
            0.616530f, 0.617443f, 0.618182f, 0.618921f, 0.619660f, 0.620399f, 0.621138f, 0.621877f, 0.622616f, 0.623260f,
            0.623816f, 0.624371f, 0.624927f, 0.625482f, 0.626038f, 0.626593f, 0.627149f, 0.627683f, 0.628217f, 0.628752f,
            0.629286f, 0.629820f, 0.630354f, 0.630888f, 0.631422f, 0.631957f, 0.632491f, 0.633025f, 0.633559f, 0.634093f,
            0.634627f, 0.635161f, 0.635696f, 0.636230f, 0.636764f, 0.637298f, 0.637832f, 0.638366f, 0.638901f, 0.639435f,
            0.639969f, 0.640503f, 0.641037f, 0.641571f, 0.642106f, 0.642640f, 0.643174f, 0.643708f, 0.644242f, 0.644776f,
            0.645288f, 0.645727f, 0.646165f, 0.646604f, 0.647042f,
            0.647042f
        };

        const double ecc83Table[129] = {
            -0.993818651334, -0.993773150866, -0.993727650399, -0.993682149931, -0.993636649463, -0.993591148995, -0.993545648528, -0.99350014806,
            -0.993454647592, -0.993409147125, -0.993363646657, -0.993256563682, -0.99276458144, -0.991803719025, -0.990332655629, -0.988312889096,
            -0.98570873291, -0.982487310607, -0.978618547622, -0.974075160572, -0.968832643965, -0.962869254345, -0.956165991871, -0.948706579323,
            -0.940477438545, -0.931467664319, -0.921668995669, -0.911075784602, -0.899684962276, -0.887496002605, -0.874510883293, -0.860734044301,
            -0.84617234375, -0.830835011248, -0.814733598658, -0.797881928296, -0.780296038554, -0.76199412697, -0.742996490712, -0.723325464514,
            -0.703005356026, -0.682062378609, -0.660524581556, -0.63842177775, -0.615785468748, -0.592648767303, -0.569046317314, -0.545014211215,
            -0.520589904785, -0.495812129405, -0.470720801731, -0.445356930816, -0.419762522648, -0.393980482135, -0.368054512512, -0.342029012183,
            -0.315948969002, -0.289859851972, -0.263807500392, -0.237838010426, -0.211997619107, -0.186332585777, -0.160889070952, -0.135713012624,
            -0.11085, -0.0863451446598, -0.0622429491607, -0.0385871730651, -0.0154206964046, 0.00721461942549, 0.029278073338, 0.0507302687944,
            0.0715332606125, 0.091650704342, 0.111048008208, 0.12969248762, 0.147553522255, 0.164602715698, 0.180814057661, 0.196164088761,
            0.210632067871, 0.224200142038, 0.236853518967, 0.24858064207, 0.259373368093, 0.269227147298, 0.278141206221, 0.286118732995,
            0.293167065239, 0.299297880521, 0.304527389379, 0.30887653092, 0.312371170976, 0.315042302838, 0.316926250553, 0.318064874785,
            0.3188461248, 0.3196273748, 0.3204086248, 0.3211898748, 0.3219711248, 0.3227523748, 0.3235336248, 0.3243148748,
            0.3250961248, 0.3258773748, 0.3266586248, 0.3274398748, 0.3282211248, 0.3290023748, 0.3297836248, 0.3305648748,
            0.3313461248, 0.3321273748, 0.3329086248, 0.3336898748, 0.3344711248, 0.3352523748, 0.3360336248, 0.3368148748,
            0.3375961248, 0.3383773748, 0.3391586248, 0.3399398748, 0.3407211248, 0.3415023748, 0.3422836248, 0.3430648748,
            0.3438461248
        };

        float clampf (float d, float lo, float hi) { const float t = d < lo ? lo : d; return t > hi ? hi : t; }
        float fnms (float a, float b, float c) { return c - a * b; }
        float lerpf (float a, float b, float t) { return (float) std::fma ((double) t, (double) b, (double) fnms (t, a, a)); }

        float diode (float in)
        {
            in = clampf (in, -1.f, 1.f);
            const float index = (in + 1.f) * 128.f;
            const uint16_t itg = (uint16_t) (int16_t) index;
            const float frac = index - itg;
            return lerpf (table1n914[itg], table1n914[itg + 1], frac);
        }

        float foldback (float in, float threshold)
        {
            if (in > threshold || in < -threshold)
                in = (float) (std::fabs (std::fabs (std::fmod ((double) (in - threshold), (double) (threshold * 4))) - threshold * 2) - threshold);
            return in;
        }

        /** fx + SSAT((wet - fx) * dryWet): the dry/wet mix used by every effect. */
        inline int32_t mixDryWet (int16_t fx, int32_t wet, float dryWet) noexcept
        {
            return fx + ssat16 (toI32 ((float) (wet - fx) * dryWet));
        }
    }

    FxBus::FxBus()
    {
        buffer.assign (kBufferMask + 2, 0);

        // Ringmod_init()
        ring.osc.freq = 100.0f;
        ring.osc.modNodeValue = 1.0f;
        ring.osc.waveform = Rec;
        ring.osc.fmMod = 0.0f;
        ring.osc.midiFreq = (70 << 8) | 64;
        ring.osc.pitchMod = 1.0f;

        // Delay_init()
        delay.write = (kBufferMask) / 20 - 10;
        delay.feedback = 0.7f;
        prepare (fs);
    }

    void FxBus::prepare (float sampleRate)
    {
        fs = sampleRate;
        ring.osc.updatePhaseInc (fs);   // osc_setFreq()
    }

    void FxBus::setType (int t)
    {
        type = (uint8_t) t;
        updateParameters();
    }

    void FxBus::setParameter (int idx, float value)
    {
        parameter[idx & 3] = value;
        updateParameters();
    }

    void FxBus::setRatio (int r)
    {
        static const float ratios[] = { 1.0f, 0.5f, 1.f / 3.f, 0.25f, 1.f / 6.f, 0.125f };
        comp.ratio = (r >= 0 && r < 6) ? ratios[r] : 1.0f;
    }

    void FxBus::updateParameters()
    {
        // FxBus_updateParameter(): every parameter of the current effect is applied again
        switch (type)
        {
            case Distortion:
                dist.drive = parameter[0];
                dist.p1 = parameter[1];
                dist.p2 = parameter[2];
                dist.p3 = parameter[3];
                break;
            case Ring:
                ring.osc.freq = parameter[0] * 880.f;   // Ringmod_setFreq()
                ring.osc.updatePhaseInc (fs);
                break;
            case Compressor:
                comp.attack = 0.03f + parameter[0] * 100.f;
                comp.attack = (float) std::exp (-1000.0 / (comp.attack * fs));
                comp.release = 25 + parameter[1] * 175.f;
                comp.release = (float) std::exp (-1000.0 / (comp.release * fs));
                comp.thresh = -96 + parameter[2] * 96;
                comp.markupGain = 1.f + parameter[3] * 2;
                break;
            case Delay:
                delay.range = parameter[1];             // Delay_setRange() also sets the time again
                setDelayTime (delay.delayTime);
                setDelayTime (parameter[0]);
                delay.tone.r = parameter[2] * parameter[2];
                delay.tone2.r = parameter[2] * parameter[2];
                delay.feedback = parameter[3];
                break;
            default:
                break;
        }
    }

    // ---- FxBus_process ---------------------------------------------------------------------------

    void FxBus::process (const int16_t* fx, int16_t* dac1, int16_t* dac2, int n, uint8_t r, Rng& rng) noexcept
    {
        // dac1 = the firmware's outL2/outR2 ("St1"), dac2 = outL/outR ("St2")
        int16_t* out = dac1;
        switch (r)
        {
            default:
            case RouteSt1: out = dac1; break;
            case RouteSt2: out = dac2; break;
            case RouteL1:  out = dac1; break;
            case RouteR1:  out = dac1 + 1; break;
            case RouteL2:  out = dac2; break;
            case RouteR2:  out = dac2 + 1; break;
        }
        const int channels = r < RouteL1 ? 2 : 1;

        switch (type)
        {
            default:
            case Off:
                for (int i = 0; i < n; ++i)
                {
                    if (channels == 2)
                        addFrame (out + 2 * i, fx[2 * i], fx[2 * i + 1]);
                    else
                        out[2 * i] = qadd16 (out[2 * i], fx[2 * i]);   // mono: the left channel
                }
                break;
            case Distortion: processDistortion (fx, out, n, channels); break;
            case Ring:       processRing (fx, out, n, channels, rng); break;
            case Compressor: processCompressor (fx, out, n, channels); break;
            case Delay:
                if (delay.type == 0) processDelay (fx, out, n, channels);
                else                 processPingPong (fx, out, n, channels);
                break;
        }
    }

    // ---- Distortion.c -----------------------------------------------------------------------------

    void FxBus::processDistortion (const int16_t* fx, int16_t* out, int n, int channels) noexcept
    {
        auto& d = dist;
        if (d.type == 0)   // tube
        {
            const double coff = 0.06537948995454451662 + d.p2 * 0.92410701734426630737;
            const float outputModifier = (float) ((1.0 + 0.55 * d.p1) + 0.55 * d.p1);

            for (int i = 0; i < n; ++i)
            {
                const int nch = channels == 2 ? 2 : 1;
                int32_t wetDry[2] {};
                for (int c = 0; c < nch; ++c)
                {
                    const int16_t in = fx[2 * i + c];
                    // stereo uses drive*4, mono plain drive (as in the firmware)
                    const int32_t input = toI32 ((float) in * (channels == 2 ? (1.f + d.drive * 4) : (1.f + d.drive)));
                    const uint8_t itg = (uint8_t) ((ssat16 (input) >> 9) + 64);
                    const float frac = (float) (input & 0x1ff) / 512.f;
                    double val = ecc83Table[itg] + (ecc83Table[itg + 1] - ecc83Table[itg]) * frac;
                    d.lp3[c] += coff * (val - d.lp3[c]);
                    val = d.lp3[c] * outputModifier * d.p3;
                    const int32_t wet = ssat16 (toI32 (val * 32768.0f));
                    wetDry[c] = mixDryWet (in, wet, dryWet);
                }
                if (channels == 2) addFrame (out + 2 * i, wetDry[0], wetDry[1]);
                else               out[2 * i] = qadd16 (out[2 * i], (int16_t) wetDry[0]);
            }
        }
        else if (d.type == 1)   // fold
        {
            const double coff = 0.06537948995454451662 + d.p2 * 0.92410701734426630737;
            for (int i = 0; i < n; ++i)
            {
                const int nch = channels == 2 ? 2 : 1;
                int32_t wetDry[2] {};
                for (int c = 0; c < nch; ++c)
                {
                    const int16_t in = fx[2 * i + c];
                    const float input = in / 32768.f;
                    float val = input * (1.f + d.drive * 4.f) + d.p1;
                    d.lp3[c] += coff * (val - d.lp3[c]);
                    val = foldback ((float) d.lp3[c], 1.f) * d.p3;
                    const int32_t wet = ssat16 (toI32 (val * 32768.0f));
                    wetDry[c] = mixDryWet (in, wet, dryWet);
                }
                if (channels == 2) addFrame (out + 2 * i, wetDry[0], wetDry[1]);
                else               out[2 * i] = qadd16 (out[2 * i], (int16_t) wetDry[0]);
            }
        }
        else   // RAT
        {
            const double coff = 0.06537948995454451662 + d.p2 * 0.92410701734426630737;
            const double gain = 1 + d.drive * 2304;
            for (int i = 0; i < n; ++i)
            {
                const int nch = channels == 2 ? 2 : 1;
                int32_t wetDry[2] {};
                for (int c = 0; c < nch; ++c)
                {
                    const int16_t in = fx[2 * i + c];
                    // stereo divides in double, mono in float (as in the firmware)
                    double s = channels == 2 ? in / 32768. : (double) (in / 32768.f);
                    s += d.lastOut[c] * d.p1 * 0.125;
                    d.hp1[c] += 0.64116641920131193922 * (s - d.hp1[c]);
                    s = s - d.hp1[c];
                    d.lp1[c] += (1. - 0.1025353241628911807) * (s - d.lp1[c]);
                    s = d.lp1[c];
                    d.hp3[c] += (1. - 0.99149556438154282898) * (s - d.hp3[c]);
                    s = s - d.hp3[c];
                    d.lp2[c] += (1. - 0.93130041642945205043) * (s - d.lp2[c]);
                    s = d.lp2[c];
                    s *= gain;
                    double diff = s - d.slew[c];
                    const double sign = diff > 0 ? 1. : -1.;
                    if (std::fabs (diff) > 6.79655641141821477118) diff = 6.79655641141821477118 * sign;
                    d.slew[c] += diff;
                    if (d.slew[c] > 4.2) d.slew[c] = 4.2;
                    else if (d.slew[c] < -4.2) d.slew[c] = -4.2;
                    s = diode ((float) d.slew[c]);
                    d.lp3[c] += coff * (s - d.lp3[c]);
                    d.lastOut[c] = d.lp3[c] * d.p3;
                    const int32_t wet = ssat16 (toI32 (d.lastOut[c] * 32768.0f));
                    wetDry[c] = mixDryWet (in, wet, dryWet);
                }
                if (channels == 2) addFrame (out + 2 * i, wetDry[0], wetDry[1]);
                else               out[2 * i] = qadd16 (out[2 * i], (int16_t) wetDry[0]);
            }
        }
    }

    // ---- Ringmod.c --------------------------------------------------------------------------------

    void FxBus::processRing (const int16_t* fx, int16_t* out, int n, int channels, Rng& rng) noexcept
    {
        int16_t buf[kBlockSize];
        for (int pos = 0; pos < n; pos += kBlockSize)
        {
            const int m = std::min (kBlockSize, n - pos);
            ring.osc.render (buf, m, 1.f, 0.3f, rng);
            for (int i = 0; i < m; ++i)
            {
                const int k = pos + i;
                const int16_t inL = fx[2 * k], inR = fx[2 * k + 1];
                if (channels == 2)
                {
                    const int32_t v1 = (int32_t) inL * buf[i], v2 = (int32_t) inR * buf[i];
                    const int16_t wet = (int16_t) (v1 >> 16), wet2 = (int16_t) (v2 >> 16);
                    addFrame (out + 2 * k, mixDryWet (inL, wet, dryWet), mixDryWet (inR, wet2, dryWet));
                }
                else
                {
                    const int32_t v1 = (int32_t) inL * buf[i];
                    const int16_t wet = qadd16 (out[2 * k], (int16_t) (v1 >> 16));
                    const int16_t dw = (int16_t) mixDryWet (inL, wet, dryWet);
                    out[2 * k] = qadd16 (out[2 * k], dw);
                }
            }
        }
    }

    // ---- Compressor.c -----------------------------------------------------------------------------

    void FxBus::processCompressor (const int16_t* fx, int16_t* out, int n, int channels) noexcept
    {
        auto& c = comp;
        const double dcOffset = 1.0E-25;
        auto lin2dB = [] (double lin) { return (double) std::log ((float) lin) * 8.6858896380650365530225783783321; };
        auto dB2lin = [] (double dB) { return (double) std::exp ((float) (dB * 0.11512925464970228420089957273422)); };

        for (int i = 0; i < n; ++i)
        {
            const int16_t inL = fx[2 * i], inR = fx[2 * i + 1];
            const float in = channels == 2 ? (float) (0.5 * (inL / 32768.f) + 0.5 * (inR / 32768.f)) : inL / 32768.f;
            double peak = std::fabs ((double) in);
            peak += dcOffset;
            const double peakdB = lin2dB (peak);
            double overdB = peakdB - c.thresh;
            if (overdB < 0.0)
                overdB = 0.0;
            const double coeff = overdB > c.env ? c.attack : c.release;
            c.env = overdB + coeff * (c.env - overdB);
            double gr = c.env * (c.ratio - 1.0);
            gr = dB2lin (gr);

            if (channels == 2)
            {
                const int16_t left = (int16_t) ssat16 (toI32 (inL * gr * c.markupGain));
                const int16_t right = (int16_t) ssat16 (toI32 (inR * gr * c.markupGain));
                addFrame (out + 2 * i, mixDryWet (inL, left, dryWet), mixDryWet (inR, right, dryWet));
            }
            else
            {
                const int16_t left = toI16 (inL * gr * c.markupGain);
                const int16_t dw = (int16_t) mixDryWet (inL, left, dryWet);
                out[2 * i] = qadd16 (out[2 * i], dw);
            }
        }
    }

    // ---- Delay.c ----------------------------------------------------------------------------------

    void FxBus::delayCalcBuffer (int idx) noexcept
    {
        auto& d = delay;
        auto interp = [] (float a, float b, float x) { return a * (1 - x) + b * x; };
        uint32_t& read = idx == 0 ? d.oldRead : d.newRead;
        const float frac = idx == 0 ? d.fracReadOld : d.fracReadNew;
        const uint32_t pos2 = (read + 1) & kBufferMask;
        d.tmp[idx] = toI16 (interp (halfToFloat (buffer[read]), halfToFloat (buffer[pos2]), frac) * 32767.f);
        read = (read + 1) & kBufferMask;
    }

    void FxBus::delayCalcBufferPingPong (int idx) noexcept
    {
        auto& d = delay;
        auto interp = [] (float a, float b, float x) { return a * (1 - x) + b * x; };
        const uint32_t halfsize = kBufferMask >> 1;
        uint32_t& read = idx == 0 ? d.oldRead : d.newRead;
        const float frac = idx == 0 ? d.fracReadOld : d.fracReadNew;
        const uint32_t pos2 = (read + 1) & halfsize;
        d.tmp[idx] = toI16 (interp (halfToFloat (buffer[read]), halfToFloat (buffer[pos2]), frac) * 32767.f);
        d.tmp2[idx] = toI16 (interp (halfToFloat (buffer[halfsize + read]), halfToFloat (buffer[halfsize + pos2]), frac) * 32767.f);
        read = (read + 1) & halfsize;
    }

    float FxBus::calcDelayTime (float timeCv) const noexcept
    {
        auto interp = [] (float a, float b, float x) { return a * (1 - x) + b * x; };
        // SECONDS_TO_SAMPLES(s) = s * REAL_FS with s a double constant
        const float lowMin = (float) (0.0006 * fs), lowMax = (float) (0.02 * fs), hiMin = (float) (0.02 * fs), hiMax = (float) kBufferMask;
        const float mn = interp (lowMin, hiMin, delay.range);
        const float mx = delay.type == 0 ? interp (lowMax, hiMax, delay.range) : interp (lowMax, hiMax * 0.48f, delay.range);
        return interp (mn, mx, timeCv);
    }

    void FxBus::setDelayTime (float t) noexcept
    {
        auto& d = delay;
        if (d.interpValue <= 0)
        {
            d.delayTime = t;
            const float offset = calcDelayTime (d.delayTime * d.range);
            const uint32_t offItg = (uint32_t) offset;
            d.fracReadNew = offset - offItg;
            d.newRead = d.write - 1 - offItg;
            d.newRead &= d.type == 0 ? kBufferMask : (kBufferMask >> 1);
            d.interpValue = 1.f;
            const float fadeInSamps = fs * 0.01f;
            d.interpStep = 1.0f / fadeInSamps;
        }
        else
        {
            d.pendingDelayTime = t;
            d.timePending = 1;
        }
    }

    void FxBus::processDelay (const int16_t* fx, int16_t* out, int n, int channels) noexcept
    {
        auto& d = delay;
        for (int i = 0; i < n; ++i)
        {
            const int16_t inL = fx[2 * i], inR = fx[2 * i + 1];
            int16_t o;
            if (d.interpValue <= 0.f)
            {
                delayCalcBuffer (0);
                o = d.tmp[0];
                if (d.timePending)
                {
                    d.timePending = 0;
                    setDelayTime (d.pendingDelayTime);
                }
            }
            else
            {
                delayCalcBuffer (0);
                delayCalcBuffer (1);
                o = toI16 ((double) (d.tmp[0] * d.interpValue) + d.tmp[1] * (1.0 - d.interpValue));
                d.interpValue -= d.interpStep;
                if (d.interpValue <= 0.0)
                {
                    d.oldRead = d.newRead;
                    d.fracReadOld = d.fracReadNew;
                }
            }

            o = toI16 (d.tone.process (o));

            // both channels summed: a mono delay
            const int16_t itg = qadd16 (qadd16 (inL, inR), toI16 (o * d.feedback));
            float val = itg / 32767.f;
            if (val > 1.f) val = 1.f;
            else if (val < -1.f) val = -1.f;
            buffer[d.write++] = floatToHalf (val);
            d.write &= kBufferMask;

            const int32_t a = ssat16 (mixDryWet (inL, o, dryWet));
            const int32_t b = ssat16 (mixDryWet (inR, o, dryWet));
            if (channels == 2) addFrame (out + 2 * i, a, b);
            else               out[2 * i] = qadd16 (out[2 * i], (int16_t) a);
        }
    }

    void FxBus::processPingPong (const int16_t* fx, int16_t* out, int n, int channels) noexcept
    {
        auto& d = delay;
        const uint32_t halfsize = kBufferMask >> 1;
        for (int i = 0; i < n; ++i)
        {
            const int16_t inL = fx[2 * i], inR = fx[2 * i + 1];
            int16_t oL, oR;
            if (d.interpValue <= 0.f)
            {
                delayCalcBufferPingPong (0);
                oL = d.tmp[0];
                oR = d.tmp2[0];
                if (d.timePending)
                {
                    d.timePending = 0;
                    setDelayTime (d.pendingDelayTime);
                }
            }
            else
            {
                delayCalcBufferPingPong (0);
                delayCalcBufferPingPong (1);
                oL = toI16 ((double) (d.tmp[0] * d.interpValue) + d.tmp[1] * (1.0 - d.interpValue));
                oR = toI16 ((double) (d.tmp2[0] * d.interpValue) + d.tmp2[1] * (1.0 - d.interpValue));
                d.interpValue -= d.interpStep;
                if (d.interpValue <= 0.0)
                {
                    d.oldRead = d.newRead;
                    d.fracReadOld = d.fracReadNew;
                }
            }

            oL = toI16 (d.tone.process (oL));
            oR = toI16 (d.tone2.process (oR));

            // left input feeds the right half of the buffer and the other way round: ping-pong
            int16_t itg = qadd16 (inL, toI16 (oL * d.feedback));
            float val = itg / 32767.f;
            if (val > 1.f) val = 1.f; else if (val < -1.f) val = -1.f;
            buffer[halfsize + d.write] = floatToHalf (val);

            itg = qadd16 (inR, toI16 (oR * d.feedback));
            val = itg / 32767.f;
            if (val > 1.f) val = 1.f; else if (val < -1.f) val = -1.f;
            buffer[d.write++] = floatToHalf (val);
            d.write &= halfsize;

            const int32_t a = ssat16 (mixDryWet (inL, oL, dryWet));
            const int32_t b = ssat16 (mixDryWet (inR, oR, dryWet));
            if (channels == 2) addFrame (out + 2 * i, a, b);
            else               out[2 * i] = qadd16 (out[2 * i], (int16_t) a);
        }
    }
}
