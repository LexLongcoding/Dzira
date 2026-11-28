// The engine: all six LXR-02 voices, LFOs, velocity modulation and the mixer, following mixer.c and
// midiParser_ccHandler() from the LXR-02 firmware (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
//
// Parameters use the firmware's numbering (FirmwareParams.h) and 0-127 values, exactly like the
// hardware's knobs, kits and modulation targets.
#pragma once

#include "engine/FirmwareParams.h"
#include "engine/Lfo.h"
#include "engine/OtherVoices.h"
#include "engine/FxBus.h"

#include <array>

namespace elixir
{
    /** The 7 sequencer tracks / trigger sources. CH and OH both play the HiHat voice. */
    enum Track : int { TrackD1, TrackD2, TrackD3, TrackSN, TrackCY, TrackCH, TrackOH, NumTracks };

    class SoundEngine
    {
    public:
        static constexpr int kNumVoices = 6;

        /** Where render() writes: [0] main ("St1"), [1] second output ("St2"), [2 + voice] that voice's own
            output (Dzira's multi-out). A null pair = that output is off. A voice whose own output is on
            plays only there (panned, dry), whatever its OUT routing says. */
        static constexpr int kNumOutputs = 2 + kNumVoices;
        struct OutputSet
        {
            float* left[kNumOutputs] {};
            float* right[kNumOutputs] {};
            bool has (int o) const noexcept { return left[o] != nullptr && right[o] != nullptr; }
        };
        static constexpr int kMaxTickLength = 1024;

        SoundEngine();

        void prepare (double sampleRate) noexcept;

        /** Tempo for synced LFOs. */
        void setBpm (float bpm) noexcept;

        /** Set a sound parameter (firmware number, 0-127), like turning a knob on the hardware. */
        void setParam (uint16_t par, int value) noexcept;
        int getParam (uint16_t par) const noexcept { return knobs[par]; }

        /** Load every parameter from a kit (e.g. fwp::kInitKit). */
        void loadKit (const uint8_t* kit) noexcept;

        /** Trigger a track. Ends the current tick early so the hit lands on this exact sample. */
        void trigger (int track, uint8_t velocity) noexcept;

        /** A sequencer step's parameter locks (firmware seq_parseAutomationNodes, before the trigger):
            each of the track's two nodes first puts its previous parameter back to the knob value, then
            sets its new one. target = index into kModTargets (0 = none), value 0-127. */
        void applyStepLocks (int track, const uint8_t* targets, const uint8_t* values) noexcept;

        /** Puts every locked parameter back to its knob value (the sequencer stopped). */
        void releaseStepLocks() noexcept;

        /** Render n stereo samples as -1..1 floats: the main output ("St1"), and optionally the second
            stereo output ("St2"; null if the host hasn't enabled it, then St2 / L2 / R2 fall back to
            the main output like the hardware does when nothing is plugged into those jacks). */
        void render (float* left, float* right, int n) noexcept { render (left, right, nullptr, nullptr, n); }
        void render (float* left, float* right, float* left2, float* right2, int n) noexcept
        {
            OutputSet o;
            o.left[0] = left; o.right[0] = right; o.left[1] = left2; o.right[1] = right2;
            render (o, n);
        }
        void render (const OutputSet& outputs, int n) noexcept;

        /** Render the firmware's 16-bit outputs, interleaved stereo (dac2 may be null). voiceDacs: 6
            interleaved stereo buffers for the voices' own outputs (null array or entries = off). */
        void render16 (int16_t* dac1, int16_t* dac2, int n) noexcept { render16 (dac1, dac2, nullptr, n); }
        void render16 (int16_t* dac1, int16_t* dac2, int16_t* const* voiceDacs, int n) noexcept;

        /** Render the main output only, as two 16-bit channels (used by the comparison tool). */
        void render16 (int16_t* left, int16_t* right, int n, bool) noexcept;

        /** Per-voice VOLUME faders on the panel (0-1). */
        void setFader (int voice, float v) noexcept;

    private:
        void applyParam (uint16_t par, uint8_t itg, float flt, bool isModulator) noexcept;
        void startTick() noexcept;
        void modulate (uint16_t dest, float amount, float value) noexcept;
        void renderVoice (int v, int16_t* buf, int n) noexcept;
        void decimate (int v, int16_t* buf, int n) noexcept;
        Lfo& lfo (int v) noexcept { return lfos[(size_t) v]; }

        DrumVoice drums[3];
        SnareVoice snare;
        MetalVoice cymbal { false };
        MetalVoice hihat { true };

        std::array<Lfo, kNumVoices> lfos;
        std::array<float, kNumVoices> veloAmount {};     // velocityModulators[].amount
        std::array<float, kNumVoices> veloLastVal {};    // velocityModulators[].lastVal
        std::array<uint16_t, 2 * kNumVoices> lastDest {}; // targets modulated in the previous tick

        std::array<uint8_t, fwp::kNumSoundParams> knobs {};
        std::array<std::array<uint16_t, 2>, 7> lockDest {};    // per track: the parameter each node holds
        std::array<float, kNumVoices + 1> decimationRate {};   // [6] = all voices
        std::array<float, kNumVoices> decimationCount {};
        std::array<int16_t, kNumVoices> heldSample {};
        std::array<uint8_t, kNumVoices> audioOut {};           // PAR_AUDIO_OUTx: St1 St2 L1 R1 L2 R2 FX
        FxBus fx;
        bool auxAvailable = false;                              // second stereo output enabled
        uint8_t route (uint8_t dest) const noexcept;            // mixer_checkOutJackAvailable()

        fw::Rng rng;
        RateInfo rate;
        float bpm = 120.f;

        double samplesPerTick = fw::kBlockSize;
        double tickCarry = 0.0;
        int tickLength = 0;
        int tickPos = 0;
    };
}
