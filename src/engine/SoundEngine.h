// The engine: schedules firmware "ticks" (64 samples at 44,140 Hz) at any host sample rate and
// mixes the voices, following mixer.c from the LXR-02 firmware (GPL-3.0-only),
// Copyright (C) 2012-2026 Erica Synths.
#pragma once

#include "engine/DrumVoice.h"

namespace elixir
{
    class SoundEngine
    {
    public:
        static constexpr int kMaxTickLength = 1024;

        void prepare (double sampleRate) noexcept;

        /** Trigger Drum 1. Ends the current tick early so the hit starts exactly here. */
        void triggerDrum1 (uint8_t velocity) noexcept;

        /** Render n stereo samples, -1..1. */
        void render (float* left, float* right, int n) noexcept;

        /** Render the voice's raw 16-bit mono output, before the sample-rate reducer and pan
            (used by the reference comparison tool). */
        void renderRawDrum1 (int16_t* out, int n) noexcept;

        DrumVoice drum1;

        /** PAR_VOICE_DECIMATION_ALL: global sample-rate reducer, 1 = full rate. */
        float globalDecimation = 1.f;

    private:
        void startTick() noexcept;
        void decimate (int16_t* buf, int n) noexcept;

        double samplesPerTick = fw::kBlockSize;
        double tickCarry = 0.0;
        int tickLength = 0;
        int tickPos = 0;
        float rateRatio = 1.f;

        float decimationCount = 0.f;
        int16_t heldSample = 0;
    };
}
