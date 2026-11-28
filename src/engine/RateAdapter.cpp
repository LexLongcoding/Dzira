#include "engine/RateAdapter.h"

#include <cmath>

namespace elixir
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;

        double besselI0 (double x)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 50; ++k)
            {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;
                if (term < 1.0e-12 * sum) break;
            }
            return sum;
        }
    }

    void RateAdapter::prepare (double hostRate)
    {
        // 44.1 kHz (or the firmware's own rate): run natively, no latency
        resampling = std::fabs (hostRate - 44100.0) > 1.0 && std::fabs (hostRate - fw::kFirmwareRate) > 1.0;
        outCount = inCount = 0;

        if (! resampling)
        {
            latency = 0;
            engine.prepare (hostRate);
            return;
        }

        engine.prepare (fw::kFirmwareRate);
        step = fw::kFirmwareRate / hostRate;
        latency = (int) std::lround (kHalfTaps / step);

        // Kaiser-windowed sinc. Cutoff 0.45 of the engine rate (about 19.9 kHz, much like the
        // hardware DAC's own filter), lower when the host rate is below 44,140 Hz.
        const double fc = 0.45 * std::min (1.0, 1.0 / step);
        const double beta = 9.0;
        const double i0Beta = besselI0 (beta);

        table.assign ((size_t) (kPhases + 1) * 2 * kHalfTaps, 0.f);
        for (int p = 0; p <= kPhases; ++p)
        {
            const double frac = (double) p / kPhases;
            double sum = 0.0;
            std::vector<double> h (2 * kHalfTaps);
            for (int k = 0; k < 2 * kHalfTaps; ++k)
            {
                const double t = (k - kHalfTaps + 1) - frac;          // distance in engine samples
                const double x = 2.0 * fc * t;
                const double sinc = std::fabs (x) < 1.0e-9 ? 1.0 : std::sin (kPi * x) / (kPi * x);
                const double w = t / kHalfTaps;
                const double win = std::fabs (w) >= 1.0 ? 0.0 : besselI0 (beta * std::sqrt (1.0 - w * w)) / i0Beta;
                h[(size_t) k] = sinc * win;
                sum += h[(size_t) k];
            }
            for (int k = 0; k < 2 * kHalfTaps; ++k)
                table[(size_t) (p * 2 * kHalfTaps + k)] = (float) (h[(size_t) k] / sum);   // unity gain
        }

        for (int o = 0; o < SoundEngine::kNumOutputs; ++o)
        {
            ringL[o].assign (kRing, 0.f);
            ringR[o].assign (kRing, 0.f);
        }
    }

    void RateAdapter::generateUpTo (int64_t count) noexcept
    {
        while (inCount < count)
        {
            const int pos = (int) (inCount & (kRing - 1));
            const int n = (int) std::min<int64_t> ({ count - inCount, kRing - pos, 512 });
            SoundEngine::OutputSet o;
            for (int k = 0; k < SoundEngine::kNumOutputs; ++k)
                if (k == 0 || active[k])
                {
                    o.left[k] = ringL[k].data() + pos;
                    o.right[k] = ringR[k].data() + pos;
                }
            engine.render (o, n);
            inCount += n;
        }
    }

    void RateAdapter::trigger (int track, uint8_t velocity, const uint8_t* lockTargets, const uint8_t* lockValues) noexcept
    {
        if (resampling)
        {
            // Output sample outCount corresponds to engine time outCount * step (the resampler's
            // delay is reported to the DAW). Render the engine up to that moment, then trigger.
            generateUpTo ((int64_t) std::ceil (outCount * step - 1.0e-9));
        }
        if (lockTargets != nullptr && lockValues != nullptr)
            engine.applyStepLocks (track, lockTargets, lockValues);
        engine.trigger (track, velocity);
    }

    void RateAdapter::render (const SoundEngine::OutputSet& outputs, int n) noexcept
    {
        for (int k = 1; k < SoundEngine::kNumOutputs; ++k)
            active[k] = outputs.has (k);
        if (! resampling)
        {
            engine.render (outputs, n);
            outCount += n;
            return;
        }

        // keep each pass well inside the history buffer
        constexpr int kChunk = 1024;
        if (n > kChunk)
        {
            auto part = outputs;
            while (n > kChunk)
            {
                render (part, kChunk);
                for (int k = 0; k < SoundEngine::kNumOutputs; ++k)
                    if (part.has (k)) { part.left[k] += kChunk; part.right[k] += kChunk; }
                n -= kChunk;
            }
            render (part, n);
            return;
        }

        int list[SoundEngine::kNumOutputs];
        int numActive = 0;
        for (int k = 0; k < SoundEngine::kNumOutputs; ++k)
            if (outputs.has (k)) list[numActive++] = k;

        // engine samples needed for the last output of this block
        generateUpTo ((int64_t) std::floor ((outCount + n - 1) * step) + 1);

        for (int j = 0; j < n; ++j)
        {
            const double x = (outCount + j) * step - kHalfTaps;    // delayed read position
            const double fl = std::floor (x);
            const auto i0 = (int64_t) fl;
            const double phasePos = (x - fl) * kPhases;
            const int p = (int) phasePos;
            const float mix = (float) (phasePos - p);

            float l[SoundEngine::kNumOutputs] {}, r[SoundEngine::kNumOutputs] {};
            for (int k = 0; k < 2 * kHalfTaps; ++k)
            {
                const int64_t idx = i0 + k - kHalfTaps + 1;
                if (idx < 0)
                    continue;
                const float c = tap (p, k) + mix * (tap (p + 1, k) - tap (p, k));
                const auto ri = (size_t) (idx & (kRing - 1));
                for (int a = 0; a < numActive; ++a)
                {
                    l[a] += c * ringL[list[a]][ri];
                    r[a] += c * ringR[list[a]][ri];
                }
            }
            for (int a = 0; a < numActive; ++a)
            {
                outputs.left[list[a]][j] = l[a];
                outputs.right[list[a]][j] = r[a];
            }
        }
        outCount += n;
    }
}
