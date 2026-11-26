// Drum voice (Drum 1-3: kick, tom, perc): port of DrumVoice.c from the LXR-02 firmware
// (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
#pragma once

#include "engine/Envelopes.h"
#include "engine/Oscillator.h"
#include "engine/ResonantFilter.h"
#include "engine/Transient.h"

namespace elixir
{
    /** Drum voice parameters. Each takes the firmware's 0-127 value (choices: 0-based index). */
    enum class DrumParam
    {
        OscWave, Coarse, Fine, Pwm,                               // OSC page
        Attack, Decay, AmpSlope,                                  // AEG page
        PitchDecay, PitchSlope, PitchAmount, VeloToVolume,        // MOD page
        FmAmount, FmFreq, ModWave, MixMode,                       // FM page
        ClickWave, ClickVolume, ClickFreq,                        // CLICK page
        FilterCutoff, FilterReso, FilterType, FilterDrive,        // FIL page
        Volume, Pan, SampleRate, Drive,                           // MIX page
        NumParams
    };

    class DrumVoice
    {
    public:
        DrumVoice();

        /** Call before playback. 44,140 Hz reproduces the firmware exactly. */
        void prepare (double sampleRate) noexcept;

        void setParam (DrumParam p, int value) noexcept;

        /** Drum_trigger(). note 60 plays the voice at its tuned pitch. */
        void trigger (uint8_t velocity, uint8_t note = fw::kDefaultNote) noexcept;

        /** calcDrumVoiceAsync(): advance envelopes one step. Starts a firmware block ("tick")
            that will be tickLength samples long (64 at 44,140 Hz). */
        void beginTick (int tickLength) noexcept;

        /** calcDrumVoiceSyncBlock() for samples [start, start + n) of the current tick. */
        void renderPiece (int16_t* buf, int start, int n) noexcept;

        // Read by the mixer
        float panL = 0.f, panR = 0.f;     // captured at trigger time (USE_TRIGGERED_PAN)
        float decimationRate = 1.f;       // sample-rate reducer, 1 = full rate

        /** Stand-in for the hardware VOLUME fader (adc_getFaderVolume). */
        float faderVolume = 1.f;

    private:
        Oscillator osc, modOsc;
        float fmModAmount = 0.5f;
        float vol = 0.8f;
        float velo = 0.f;
        uint8_t pan = 0;

        DecayEg pitchEg;
        float egPitchModAmount = 0.5f;
        Transient transient;
        SnapEg snapEg;
        SlopeEg ampEg;
        Distortion distortion;
        ResonantFilter filter;
        uint8_t filterType = ResonantFilter::LP;

        double ampFilterInput = 0.0;    // amp EG value at the end of this tick
        double lastGain = 0.0;          // ...and at the end of the previous one
        int tickLength = fw::kBlockSize;

        bool mixOscs = true;            // MIX mode instead of FM
        bool volumeMod = true;          // velocity scales the volume
        float pwm = 0.f;

        fw::OnePole faderFilter, mixerVolFilter;
        fw::Rng rng;

        float sampleRate = fw::kFirmwareRate;
        float rateRatio = 1.f;          // 44140 / sampleRate
    };
}
