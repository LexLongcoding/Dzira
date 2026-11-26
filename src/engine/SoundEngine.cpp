#include "engine/SoundEngine.h"

namespace elixir
{
    using namespace fw;

    void SoundEngine::prepare (double sampleRate) noexcept
    {
        samplesPerTick = fw::kBlockSize * sampleRate / kFirmwareRate;
        rateRatio = (float) (kFirmwareRate / sampleRate);
        if (std::fabs (rateRatio - 1.f) < 1.0e-6f)
        {
            rateRatio = 1.f;
            samplesPerTick = fw::kBlockSize;
        }
        tickCarry = 0.0;
        tickLength = tickPos = 0;
        drum1.prepare (sampleRate);
    }

    void SoundEngine::startTick() noexcept
    {
        const double t = samplesPerTick + tickCarry;
        tickLength = std::clamp ((int) t, 1, kMaxTickLength);
        tickCarry = t - (int) t;
        tickPos = 0;
        drum1.beginTick (tickLength);
    }

    void SoundEngine::triggerDrum1 (uint8_t velocity) noexcept
    {
        // The firmware triggers between blocks. End the current tick here so the hit
        // isn't delayed by up to one tick (1.45 ms).
        if (tickPos > 0 && tickPos < tickLength)
            tickLength = tickPos;

        drum1.trigger (velocity);
    }

    void SoundEngine::decimate (int16_t* buf, int n) noexcept
    {
        // mixer_decimateBlock(): sample-and-hold at (rate × 44,140) Hz. At the full setting it's a
        // bypass, also when the host runs faster than 44,140 Hz.
        float phaseInc = drum1.decimationRate * globalDecimation;
        if (rateRatio != 1.f && phaseInc < 1.f)
            phaseInc = std::min (phaseInc * rateRatio, 1.f);

        for (int i = 0; i < n; ++i)
        {
            decimationCount += phaseInc;
            if (decimationCount >= 1.f)
            {
                decimationCount -= 1.f;
                heldSample = buf[i];
            }
            buf[i] = heldSample;
        }
    }

    void SoundEngine::render (float* left, float* right, int n) noexcept
    {
        int16_t buf[kMaxTickLength];
        int done = 0;

        while (done < n)
        {
            if (tickPos >= tickLength)
                startTick();

            const int m = std::min (n - done, tickLength - tickPos);
            drum1.renderPiece (buf, tickPos, m);
            decimate (buf, m);

            for (int i = 0; i < m; ++i)
            {
                // mixer_addDataToOutput(): pan, then saturating add into the 16-bit output
                const int16_t l = qadd16 (0, toI16 (buf[i] * drum1.panL));
                const int16_t r = qadd16 (0, toI16 (buf[i] * drum1.panR));
                left[done + i] = l / 32768.f;
                right[done + i] = r / 32768.f;
            }

            tickPos += m;
            done += m;
        }
    }

    void SoundEngine::renderRawDrum1 (int16_t* out, int n) noexcept
    {
        int done = 0;
        while (done < n)
        {
            if (tickPos >= tickLength)
                startTick();

            const int m = std::min (n - done, tickLength - tickPos);
            drum1.renderPiece (out + done, tickPos, m);
            tickPos += m;
            done += m;
        }
    }
}
