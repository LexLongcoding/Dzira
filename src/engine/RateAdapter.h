// Runs the engine at the host's sample rate when that is 44.1 kHz (it then matches the hardware
// to within 0.3 dB), and otherwise at the hardware's own 44,140 Hz with a windowed-sinc resampler,
// because the LXR's digital character (aliasing in its FM and noise) depends on that rate.
#pragma once

#include "engine/SoundEngine.h"

#include <vector>

namespace elixir
{
    class RateAdapter
    {
    public:
        void prepare (double hostRate);

        /** Trigger a track at the current output position (sample-accurate in both modes). */
        void trigger (int track, uint8_t velocity) noexcept { trigger (track, velocity, nullptr, nullptr); }
        /** With a sequencer step's parameter locks (applied at the same moment as the hit). */
        void trigger (int track, uint8_t velocity, const uint8_t* lockTargets, const uint8_t* lockValues) noexcept;

        void render (float* left, float* right, int n) noexcept { render (left, right, nullptr, nullptr, n); }
        /** left2 / right2: the second stereo output, or null when the host hasn't enabled it. */
        void render (float* left, float* right, float* left2, float* right2, int n) noexcept
        {
            SoundEngine::OutputSet o;
            o.left[0] = left; o.right[0] = right; o.left[1] = left2; o.right[1] = right2;
            render (o, n);
        }
        /** All outputs (main, second, the voices' own; see SoundEngine::OutputSet). */
        void render (const SoundEngine::OutputSet& outputs, int n) noexcept;

        /** Latency added by the resampler, in host samples (0 when running natively). */
        int getLatencySamples() const noexcept { return latency; }
        bool isResampling() const noexcept { return resampling; }

        SoundEngine engine;

    private:
        static constexpr int kHalfTaps = 32;      // filter half-length, in engine samples
        static constexpr int kPhases = 512;
        static constexpr int kRing = 4096;        // engine-sample history (power of two)

        void generateUpTo (int64_t count) noexcept;   // make engine samples [0, count) available
        float tap (int phase, int k) const noexcept { return table[(size_t) (phase * 2 * kHalfTaps + k)]; }

        bool resampling = false;
        int latency = 0;
        double step = 1.0;              // engine samples per host sample
        int64_t outCount = 0;           // host samples produced
        int64_t inCount = 0;            // engine samples generated
        std::vector<float> table;       // (kPhases + 1) x (2 * kHalfTaps)
        std::vector<float> ringL[SoundEngine::kNumOutputs], ringR[SoundEngine::kNumOutputs];
        bool active[SoundEngine::kNumOutputs] {};   // outputs the engine is rendering into the rings
    };
}
