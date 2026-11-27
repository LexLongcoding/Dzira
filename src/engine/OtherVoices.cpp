// Ports of Snare.c, CymbalVoice.c and HiHat.c from the LXR-02 firmware (GPL-3.0-only),
// Copyright (C) 2012-2026 Erica Synths.
#include "engine/OtherVoices.h"
#include <cassert>

namespace elixir
{
    using namespace fw;

    namespace
    {
        /** Oscillator start phase on trigger, shared by Snare/Cymbal/HiHat (no +1024 here,
            unlike the Drum voice). */
        void resetCarrierPhase (Oscillator& osc, const Transient& transient) noexcept
        {
            float offset = 1;
            if (transient.waveform == Transient::Offset)
                offset -= transient.volume;

            if (osc.waveform == Sine)
                osc.phase = toU32 ((0x3ff << 20) * offset);
            else if (osc.waveform > Sine && osc.waveform <= Rec)
                osc.phase = toU32 ((0xff << 22) * offset);
            else
                osc.phase = 0;
        }
    }

    // ---------------------------------------------------------------- Snare

    SnareVoice::SnareVoice()
    {
        // Snare_init()
        faderFilter.r = 0.1f;
        noiseOsc.freq = 440;
        noiseOsc.waveform = Tri;   // only selects the phase-increment formula; output is noise
        osc.freq = 440;
        osc.waveform = Tri;
        distortion.setShape (0.f);
    }

    void SnareVoice::prepare (const RateInfo& r) noexcept
    {
        rate = r;
        filter.setRateRatio (r.ratio);
        faderFilter.r = smootherCoef (0.1f, r);
    }

    void SnareVoice::trigger (uint8_t velocity, uint8_t note) noexcept
    {
        resetCarrierPhase (osc, transient);

        pitchEg.trigger();
        ampEg.trigger();
        velo = velocity / 127.f;
        osc.setBaseNote (note);
        transient.trigger();
        snapEg.trigger();

        panL = std::sqrt ((127 - pan) / 127.f);
        panR = std::sqrt (pan / 127.f);
    }

    void SnareVoice::beginTick() noexcept
    {
        const float egPitchVal = pitchEg.tick();
        const float pitchEgValue = egPitchVal * egPitchModAmount;
        osc.pitchMod = 1 + pitchEgValue;

        egValueOscVol = (float) ampEg.tick();

        if (transient.waveform == Transient::Snap)
        {
            const float snapVal = snapEg.tick (transient.pitch);
            osc.pitchMod += snapVal * transient.volume;
        }

        osc.updatePhaseInc (rate.sampleRate);
        noiseOsc.updatePhaseInc (rate.sampleRate);
    }

    void SnareVoice::renderPiece (int16_t* buf, int n, Rng& rng) noexcept
    {
        int16_t transBuf[1024], oscBuf[1024];
        assert (n <= 1024);

        noiseOsc.renderNoise (buf, n, 0.9f, rng);
        filter.process (filterType, buf, n);           // only the noise is filtered

        osc.render (oscBuf, n, (1.f - mix), pwm, rng);
        transient.render (transBuf, n, rate.ratio);

        const float combinedVolume = volumeMod ? vol * velo * egValueOscVol : vol * egValueOscVol;

        for (int j = 0; j < n; ++j)
        {
            float tmp = std::fma ((float) buf[j], mix, (float) oscBuf[j]);
            tmp += transBuf[j];
            buf[j] = toI16 (combinedVolume * tmp * faderFilter.process (faderVolume));
        }

        distortion.process (buf, n);
    }

    // ---------------------------------------------------------------- Cymbal / HiHat

    MetalVoice::MetalVoice (bool hat) : isHiHat (hat)
    {
        // Cymbal_init() / HiHat_init()
        faderFilter.r = 0.1f;
        distortion.setShape (0.f);
        modOsc.freq = 440;
        modOsc.waveform = Sine;
        modOsc2.freq = 440;
        modOsc2.waveform = Noise;
        osc.freq = 440;
        osc.waveform = Tri;
        osc.fmMod = 1;
    }

    void MetalVoice::prepare (const RateInfo& r) noexcept
    {
        rate = r;
        filter.setRateRatio (r.ratio);
        faderFilter.r = smootherCoef (0.1f, r);
    }

    void MetalVoice::trigger (uint8_t velocity, bool open, uint8_t note) noexcept
    {
        resetCarrierPhase (osc, transient);
        modOsc.phase = 0;
        modOsc2.phase = 0;

        osc.setBaseNote (note);
        modOsc.setBaseNote (note);
        modOsc2.setBaseNote (note);

        if (isHiHat)
        {
            isOpen = open;
            ampEg.decay = open ? decayOpen : decayClosed;
        }

        ampEg.trigger();
        velo = velocity / 127.f;
        transient.trigger();
        snapEg.trigger();

        panL = std::sqrt ((127 - pan) / 127.f);
        panR = std::sqrt (pan / 127.f);
    }

    void MetalVoice::beginTick() noexcept
    {
        egValueOscVol = (float) ampEg.tick();

        if (transient.waveform == Transient::Snap)
        {
            const float snapVal = snapEg.tick (transient.pitch);
            osc.pitchMod = 1 + snapVal * transient.volume;
        }

        osc.updatePhaseInc (rate.sampleRate);
        modOsc.updatePhaseInc (rate.sampleRate);
        modOsc2.updatePhaseInc (rate.sampleRate);
    }

    void MetalVoice::renderPiece (int16_t* buf, int n, Rng& rng) noexcept
    {
        int16_t mod1[1024], mod2[1024];
        assert (n <= 1024);

        modOsc.render (mod1, n, fmModAmount1, pwm, rng);
        modOsc2.render (mod2, n, fmModAmount2, pwm, rng);
        for (int i = 0; i < n; ++i)
            mod1[i] = qadd16 (mod1[i], mod2[i]);

        osc.renderFm (mod1, buf, n, isHiHat ? 0.5f : 1.f, pwm, rng);
        filter.process (filterType, buf, n);

        transient.render (mod1, n, rate.ratio);         // added after the filter

        const float combinedVolume = volumeMod ? vol * velo * egValueOscVol : vol * egValueOscVol;

        for (int i = 0; i < n; ++i)
            buf[i] = qadd16 (buf[i], mod1[i]);

        for (int j = 0; j < n; ++j)
            buf[j] = toI16 (buf[j] * (combinedVolume * faderFilter.process (faderVolume)));

        distortion.process (buf, n);
    }
}
