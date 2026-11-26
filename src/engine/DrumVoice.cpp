// Port of DrumVoice.c (plus the Drum 1-3 cases of midiParser_ccHandler) from the LXR-02 firmware
// (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
#include "engine/DrumVoice.h"
#include <cassert>

namespace elixir
{
    using namespace fw;

    namespace
    {
        constexpr float kFilterShaper = -0.9f;   // FILTER_SHAPER in globals.h

        /** valueShaperF2F() from valueShaper.h: the knob curve. */
        float valueShaper (float val, float shape) noexcept
        {
            const float k = 2 * shape / (1.0001f - shape);
            return ((1 + k) * val / (1 + k * std::fabs (val)));
        }

        /** One-pole coefficient 0.01 at 44,140 Hz, adjusted so the smoothing time is the same. */
        float smootherCoef (float rateRatio) noexcept
        {
            return rateRatio == 1.f ? 0.01f : (float) (1.0 - std::pow (0.99, (double) rateRatio));
        }
    }

    DrumVoice::DrumVoice()
    {
        // initDrumVoice()
        modOsc.freq = 440;
        modOsc.waveform = Tri;
        osc.waveform = Tri;
        distortion.setShape (0.f);
    }

    void DrumVoice::prepare (double newRate) noexcept
    {
        sampleRate = (float) newRate;
        rateRatio = kFirmwareRate / sampleRate;
        if (std::fabs (rateRatio - 1.f) < 1.0e-6f)
            rateRatio = 1.f;

        filter.setRateRatio (rateRatio);

        const float r = smootherCoef (rateRatio);
        faderFilter.r = mixerVolFilter.r = distortion.smoother.r = r;
    }

    void DrumVoice::setParam (DrumParam p, int value) noexcept
    {
        const auto itg = (uint8_t) std::clamp (value, 0, 127);
        const float flt = itg / 127.f;

        switch (p)
        {
            case DrumParam::OscWave:       osc.waveform = itg; break;
            case DrumParam::Coarse:        osc.setCoarse (itg); break;
            case DrumParam::Fine:          osc.setFine (itg); break;
            case DrumParam::Pwm:           pwm = flt; break;

            case DrumParam::Attack:        ampEg.setAttack (itg); break;
            case DrumParam::Decay:         ampEg.setDecay (itg); break;
            case DrumParam::AmpSlope:      ampEg.setSlope (itg); break;

            case DrumParam::PitchDecay:    pitchEg.setDecay (itg); break;
            case DrumParam::PitchSlope:    pitchEg.setSlope (itg); break;
            case DrumParam::PitchAmount:   egPitchModAmount = flt * flt * 32; break;   // calcPitchModAmount
            case DrumParam::VeloToVolume:  volumeMod = itg != 0; break;

            case DrumParam::FmAmount:      fmModAmount = flt; break;
            case DrumParam::FmFreq:        modOsc.setCoarse (itg); break;
            case DrumParam::ModWave:       modOsc.waveform = itg; break;
            case DrumParam::MixMode:       mixOscs = itg != 0; break;

            case DrumParam::ClickWave:     transient.setWaveform (itg); break;
            case DrumParam::ClickVolume:   transient.volume = flt; break;
            case DrumParam::ClickFreq:     transient.pitch = 1.f + ((itg / 33.9f) - 0.75f); break;

            case DrumParam::FilterCutoff:  filter.setCutoff (valueShaper (flt, kFilterShaper)); break;
            case DrumParam::FilterReso:    filter.setReso (flt); break;
            case DrumParam::FilterType:    filterType = (uint8_t) (itg + 1); break;
            case DrumParam::FilterDrive:   filter.setDrive (flt); break;

            case DrumParam::Volume:        vol = flt; break;
            case DrumParam::Pan:           pan = itg; break;
            case DrumParam::SampleRate:    decimationRate = valueShaper (flt, -0.7f); break;
            case DrumParam::Drive:         distortion.setShape (flt); break;

            case DrumParam::NumParams:     break;
        }
    }

    void DrumVoice::trigger (uint8_t velocity, uint8_t note) noexcept
    {
        // TODO (Milestone 4): LFO retrigger and velocity modulation target.

        float offset = 1;
        if (transient.waveform == Transient::Offset)
            offset -= transient.volume;

        if (osc.waveform == Sine)
            osc.phase = toU32 (1024 + ((0x3ff << 20) - 1024) * offset);
        else if (osc.waveform > Sine && osc.waveform <= Rec)
            osc.phase = toU32 ((0xff << 22) * offset);
        else
            osc.phase = 0;

        if (modOsc.waveform == Sine)
            modOsc.phase = 1024 + ((0x3ff << 20) - 1024);
        else if (modOsc.waveform > Sine && modOsc.waveform <= Rec)
            modOsc.phase = (0xff << 22);
        else
            modOsc.phase = 0;

        osc.setBaseNote (note);
        modOsc.setBaseNote (note);

        pitchEg.trigger();
        ampEg.trigger();
        velo = velocity / 127.f;

        transient.trigger();
        snapEg.trigger();
        filter.reset();

        // Drum_updatePan()
        panL = std::sqrt ((127 - pan) / 127.f);
        panR = std::sqrt (pan / 127.f);
    }

    void DrumVoice::beginTick (int length) noexcept
    {
        tickLength = length;

        const float egPitchVal = pitchEg.tick();
        const float pitchEgValue = egPitchVal * egPitchModAmount;
        osc.pitchMod = 1 + pitchEgValue;

        if (transient.waveform == Transient::Snap)
        {
            const float snapVal = snapEg.tick (transient.pitch);
            osc.pitchMod += snapVal * transient.volume;
        }

        osc.fmMod = fmModAmount * egPitchVal;   // FM depth follows the pitch envelope

        if (ampEg.attack == 1 && (ampEg.state == SlopeEg::Attack || ampEg.state == SlopeEg::Repeat))
        {
            // attack set to 0: no interpolation
            ampFilterInput = ampEg.tick();
            lastGain = ampFilterInput;
        }
        else
        {
            lastGain = ampFilterInput;
            ampFilterInput = ampEg.tick();
        }

        osc.updatePhaseInc (sampleRate);
        modOsc.updatePhaseInc (sampleRate);
    }

    void DrumVoice::renderPiece (int16_t* buf, int start, int n) noexcept
    {
        int16_t modBuf[1024];
        assert (n <= 1024);

        modOsc.render (modBuf, n, fmModAmount, pwm, rng);

        if (mixOscs)
        {
            osc.render (buf, n, (1.f - fmModAmount), pwm, rng);
            for (int i = 0; i < n; ++i)
                buf[i] = qadd16 (buf[i], modBuf[i]);
        }
        else
        {
            osc.renderFm (modBuf, buf, n, 1.0f, pwm, rng);
        }

        transient.render (modBuf, n, rateRatio);
        for (int i = 0; i < n; ++i)
            buf[i] = qadd16 (buf[i], modBuf[i]);

        filter.process (filterType, buf, n);

        // amp EG, ramped across the tick (bufferTool_addGainInterpolated)
        const float gain = (float) ampFilterInput;
        const float last = (float) lastGain;
        for (int i = 0; i < n; ++i)
        {
            const int pos = start + i;
            const double frac = tickLength > 1 ? (double) (pos / (tickLength - 1.f)) : 1.0;
            const double currentGain = last + frac * (gain - last);
            buf[i] = toI16 (buf[i] * currentGain);
        }

        if (volumeMod)
            for (int i = 0; i < n; ++i)
                buf[i] = toI16 (buf[i] * velo);

        distortion.processSmoothed (buf, n);

        for (int i = 0; i < n; ++i)
        {
            const float mixVol = mixerVolFilter.process (vol);
            const float combinedVolume = mixVol * faderFilter.process (faderVolume);
            buf[i] = toI16 (buf[i] * combinedVolume);
        }
    }
}
