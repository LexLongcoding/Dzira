// Port of Oscillator.c from the LXR-02 firmware (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
// Integer phase maths and table interpolation are kept exactly as on the hardware.
#include "engine/Oscillator.h"
#include "engine/Tables.h"

namespace elixir
{
    using namespace fw;
    using Table = const int16_t (*)[tables::kWaveSize];

    namespace
    {
        constexpr float kSemitoneUp = 1.0594630943592952645618252949463f;

        /** Read table[off][idx] where idx may be 1024: the firmware then reads the first
            value of the next band, because the 2D table is laid out contiguously. */
        inline int16_t tableAt (Table t, int off, uint32_t idx) noexcept
        {
            if (idx < (uint32_t) tables::kWaveSize)
                return t[off][idx];
            return off < tables::kWaveBands - 1 ? t[off + 1][0] : t[off][0];
        }

        /** Interpolated read of a 1024-point table with a 22-bit fraction. */
        inline int16_t readTable (Table t, int off, uint32_t index) noexcept
        {
            const uint32_t itg = index >> 22;
            const int16_t a = tableAt (t, off, itg);
            const int16_t b = tableAt (t, off, itg + 1);
            const uint32_t frac = index & 0x3FFFFF;
            return (int16_t) (a + (int16_t) (((int64_t) (b - a) * frac) >> 22));
        }

        /** Interpolated read of the 4096-point sine with a 20-bit fraction. */
        inline int16_t readSine (uint32_t index) noexcept
        {
            const uint32_t itg = index >> 20;
            const int16_t a = tables::sine[itg];
            const int16_t b = tables::sine[itg + 1];
            const uint32_t frac = index & 0xFFFFF;
            return (int16_t) (a + (int16_t) (((int64_t) (b - a) * frac) >> 20));
        }

        Table tableFor (uint8_t waveform) noexcept
        {
            switch (waveform)
            {
                case Tri: return tables::tri;
                case Rec: return tables::rec;
                default:  return tables::saw;
            }
        }
    }

    float calcDetune (uint8_t value) noexcept
    {
        const float frac = (value / 127.f - 0.5f);
        float cent = 1;
        cent += frac * (kSemitoneUp - 1);
        return cent;
    }

    void Oscillator::setBaseNote (uint8_t note) noexcept
    {
        baseNote = note;
        recalcFreq();
    }

    void Oscillator::recalcFreq() noexcept
    {
        const float cent = calcDetune ((uint8_t) (midiFreq & 0xff));
        int note = (midiFreq >> 8) + (baseNote - kDefaultNote);
        note = std::clamp (note, 0, 127);
        freq = tables::midiNoteFrequencies[note] * cent;
    }

    void Oscillator::updatePhaseInc (float fs) noexcept
    {
        const float f = freq * pitchMod * modNodeValue;

        if (waveform == Sine || waveform == Noise)
        {
            phaseInc = toU32 ((((4096 * f) / fs)) * 1048576);   // freq2PhaseIncr
            return;
        }

        phaseInc = toU32 ((((1024 * f) / fs)) * 4194304);       // freq2PhaseIncr1024

        // freqToTableIndex(), including its uint8 wrap-around for f < 440 Hz (CLZ(0) == 32)
        const auto log2 = (uint8_t) (31 - clz32 (toU32 (f / 440.f)));
        const int note = 12 * log2 + 70;
        const auto index = (uint8_t) (note / 12);
        tableOffset = index > 10 ? 10 : index;
    }

    void Oscillator::renderNoise (int16_t* buf, int n, float gain, Rng& rng) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const uint32_t lastPhase = phase;
            phase += phaseInc;
            if (lastPhase > phase)                    // wrapped: take a new random value
                output = (int16_t) rng.next();
            buf[i] = toI16 (output * gain);
        }
    }

    void Oscillator::render (int16_t* buf, int n, float gain, float pwm, Rng& rng) noexcept
    {
        switch (waveform)
        {
            case Sine:
                for (int i = 0; i < n; ++i)
                {
                    const int16_t out = readSine (phase);
                    phase += phaseInc;
                    buf[i] = toI16 (out * gain);
                }
                break;

            case Tri:
            case Saw:
            case Rec:
            {
                const Table t = tableFor (waveform);
                for (int i = 0; i < n; ++i)
                {
                    const int16_t out = readTable (t, tableOffset, phase);
                    phase += phaseInc;
                    buf[i] = toI16 (out * gain);
                }
                break;
            }

            case Noise:
                renderNoise (buf, n, gain, rng);
                break;

            case Pwm:
                for (int i = 0; i < n; ++i)
                {
                    // the second saw's phase is computed in float and converted back, as on the chip
                    const uint32_t phase2 = toU32 ((float) phase + pwm * (float) (UINT32_MAX / 2));
                    const int16_t a = readTable (tables::saw, tableOffset, phase);
                    const int16_t b = readTable (tables::saw, tableOffset, phase2);
                    const int16_t out = qsub16 (a, b);
                    phase += phaseInc;
                    output = out;
                    buf[i] = toI16 (out * gain);
                }
                break;

            default:   // sample playback slots: not used by the firmware's sound engine
                std::fill (buf, buf + n, (int16_t) 0);
                break;
        }
    }

    void Oscillator::renderFm (const int16_t* modBuf, int16_t* buf, int n, float gain, float pwm, Rng& rng) noexcept
    {
        switch (waveform)
        {
            case Sine:
                for (int i = 0; i < n; ++i)
                {
                    // toU32: negative modulator values become 0 on the ARM chip
                    const uint32_t index = phase + (toU32 (modBuf[i] * fmMod) << 17);
                    const int16_t out = readSine (index);
                    phase += phaseInc;
                    buf[i] = toI16 (out * gain);
                }
                break;

            case Tri:
            case Saw:
            case Rec:
            {
                const Table t = tableFor (waveform);
                for (int i = 0; i < n; ++i)
                {
                    const uint32_t index = phase + (toU32 (modBuf[i] * fmMod) << 19);
                    const int16_t out = readTable (t, tableOffset, index);
                    phase += phaseInc;
                    output = out;
                    buf[i] = toI16 (out * gain);
                }
                break;
            }

            case Noise:
                renderNoise (buf, n, gain, rng);   // the firmware doesn't FM the noise
                break;

            case Pwm:
                for (int i = 0; i < n; ++i)
                {
                    const uint32_t index = phase + (toU32 (modBuf[i] * fmMod) << 19);
                    const uint32_t index2 = toU32 ((float) index + pwm * (float) (UINT32_MAX / 2));
                    const int16_t a = readTable (tables::saw, tableOffset, index);
                    const int16_t b = readTable (tables::saw, tableOffset, index2);
                    const int16_t out = qsub16 (a, b);
                    phase += phaseInc;
                    output = out;
                    buf[i] = toI16 (out * gain);
                }
                break;

            default:
                std::fill (buf, buf + n, (int16_t) 0);
                break;
        }
    }
}
