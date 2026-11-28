// Port of mixer.c, modulationNode.c and midiParser_ccHandler() from the LXR-02 firmware
// (GPL-3.0-only), Copyright (C) 2012-2026 Erica Synths.
#include "engine/SoundEngine.h"

namespace elixir
{
    using namespace fw;
    using namespace fwp;

    namespace
    {
        constexpr float kFilterShaper = -0.9f;   // FILTER_SHAPER in globals.h

        uint16_t targetParam (uint8_t index) noexcept
        {
            return index < kNumModTargets ? kModTargets[index].param : (uint16_t) PAR_NONE;
        }

        /** A voice's velocity target: the firmware's menu only offers that voice's own parameters, so a
            target on another voice (old projects, automation) counts as "Off". */
        uint16_t veloTarget (uint8_t index, int voice) noexcept
        {
            return index < kNumModTargets && kModTargets[index].voice == voice ? kModTargets[index].param
                                                                                : (uint16_t) PAR_NONE;
        }

        /** float -> uint8_t on the ARM chip: convert to uint32 (saturating), keep the low byte. */
        uint8_t toU8 (float x) noexcept { return (uint8_t) toU32 (x); }

        /** Index 0-5 of a parameter that has one entry per voice in a row (PAR_x1 ... PAR_x6). */
        int idx (uint16_t par, uint16_t first) noexcept { return par - first; }
    }

    SoundEngine::SoundEngine()
    {
        for (auto& track : lockDest)
            track.fill (PAR_NONE);
        decimationRate.fill (1.f);
        loadKit (kInitKit);
    }

    void SoundEngine::prepare (double sampleRate) noexcept
    {
        rate.sampleRate = (float) sampleRate;
        rate.ratio = (float) (kFirmwareRate / sampleRate);
        samplesPerTick = fw::kBlockSize * sampleRate / kFirmwareRate;
        if (std::fabs (rate.ratio - 1.f) < 1.0e-6f)
        {
            rate.ratio = 1.f;
            samplesPerTick = fw::kBlockSize;
        }

        fx.prepare (rate.sampleRate);
        for (auto& d : drums) d.prepare (rate);
        snare.prepare (rate);
        cymbal.prepare (rate);
        hihat.prepare (rate);

        tickCarry = 0.0;
        tickLength = tickPos = 0;
    }

    void SoundEngine::setBpm (float newBpm) noexcept
    {
        if (newBpm == bpm)
            return;
        bpm = newBpm;
        for (auto& l : lfos)
            l.recalc (bpm);
    }

    void SoundEngine::setFader (int v, float x) noexcept
    {
        switch (v)
        {
            case 0: case 1: case 2: drums[v].faderVolume = x; break;
            case 3: snare.faderVolume = x; break;
            case 4: cymbal.faderVolume = x; break;
            case 5: hihat.faderVolume = x; break;
            default: break;
        }
    }

    void SoundEngine::setParam (uint16_t par, int value) noexcept
    {
        if (par == PAR_NONE || par >= kNumSoundParams)
            return;

        // modulation targets are indices into kModTargets (0-228); everything else is 0-127
        const bool isTarget = (par >= PAR_VEL_DEST_1 && par <= PAR_VEL_DEST_6)
                           || (par >= PAR_TARGET_LFO1 && par <= PAR_TARGET_LFO6);
        const auto v = (uint8_t) std::clamp (value, 0, isTarget ? kNumModTargets - 1 : 127);
        knobs[par] = v;
        applyParam (par, v, v / 127.f, false);
    }

    void SoundEngine::loadKit (const uint8_t* kit) noexcept
    {
        for (uint16_t par = 1; par < kNumSoundParams; ++par)
            setParam (par, kit[par]);
    }

    // ---------------------------------------------------------------------------------------------
    // midiParser_ccHandler(): turn a 0-127 value into DSP settings. For modulators, flt is the
    // modulated 0-1 value and itg = flt * 127.

    void SoundEngine::applyParam (uint16_t par, uint8_t itg, float flt, bool isMod) noexcept
    {
        const auto oscWave = [&] () -> uint8_t
        {
            if (! isMod) return itg;
            const uint8_t w = toU8 ((int) NumOscWaves * flt);
            return w >= NumOscWaves ? NumOscWaves - 1 : w;
        };

        // per-voice parts reachable by voice index 0-5
        ResonantFilter* filters[] = { &drums[0].filter, &drums[1].filter, &drums[2].filter, &snare.filter, &cymbal.filter, &hihat.filter };
        uint8_t* filterTypes[] = { &drums[0].filterType, &drums[1].filterType, &drums[2].filterType, &snare.filterType, &cymbal.filterType, &hihat.filterType };
        Transient* transients[] = { &drums[0].transient, &drums[1].transient, &drums[2].transient, &snare.transient, &cymbal.transient, &hihat.transient };
        SlopeEg* ampEgs[] = { &drums[0].ampEg, &drums[1].ampEg, &drums[2].ampEg, &snare.ampEg, &cymbal.ampEg, &hihat.ampEg };
        Distortion* dists[] = { &drums[0].distortion, &drums[1].distortion, &drums[2].distortion, &snare.distortion, &cymbal.distortion, &hihat.distortion };
        float* vols[] = { &drums[0].vol, &drums[1].vol, &drums[2].vol, &snare.vol, &cymbal.vol, &hihat.vol };
        uint8_t* pans[] = { &drums[0].pan, &drums[1].pan, &drums[2].pan, &snare.pan, &cymbal.pan, &hihat.pan };
        bool* volumeMods[] = { &drums[0].volumeMod, &drums[1].volumeMod, &drums[2].volumeMod, &snare.volumeMod, &cymbal.volumeMod, &hihat.volumeMod };
        float* pwms[] = { &drums[0].pwm, &drums[1].pwm, &drums[2].pwm, &snare.pwm, &cymbal.pwm, &hihat.pwm };
        DecayEg* pitchEgs[] = { &drums[0].pitchEg, &drums[1].pitchEg, &drums[2].pitchEg, &snare.pitchEg };
        float* pitchAmounts[] = { &drums[0].egPitchModAmount, &drums[1].egPitchModAmount, &drums[2].egPitchModAmount, &snare.egPitchModAmount };

        switch (par)
        {
            // --- oscillator waveforms
            case PAR_OSC_WAVE_DRUM1: case PAR_OSC_WAVE_DRUM2: case PAR_OSC_WAVE_DRUM3:
                drums[idx (par, PAR_OSC_WAVE_DRUM1)].osc.waveform = oscWave(); break;
            case PAR_OSC_WAVE_SNARE: snare.osc.waveform = oscWave(); break;
            case PAR_WAVE1_CYM:      cymbal.osc.waveform = oscWave(); break;
            case PAR_WAVE1_HH:       hihat.osc.waveform = oscWave(); break;
            case PAR_MOD_WAVE_DRUM1: case PAR_MOD_WAVE_DRUM2: case PAR_MOD_WAVE_DRUM3:
                drums[idx (par, PAR_MOD_WAVE_DRUM1)].modOsc.waveform = oscWave(); break;
            case PAR_WAVE2_CYM: cymbal.modOsc.waveform = oscWave(); break;
            case PAR_WAVE3_CYM: cymbal.modOsc2.waveform = oscWave(); break;
            case PAR_WAVE2_HH:  hihat.modOsc.waveform = oscWave(); break;
            case PAR_WAVE3_HH:  hihat.modOsc2.waveform = oscWave(); break;

            // --- tuning
            case PAR_COARSE1: drums[0].osc.setCoarse (itg); break;
            case PAR_FINE1:   drums[0].osc.setFine (itg); break;
            case PAR_COARSE2: drums[1].osc.setCoarse (itg); break;
            case PAR_FINE2:   drums[1].osc.setFine (itg); break;
            case PAR_COARSE3: drums[2].osc.setCoarse (itg); break;
            case PAR_FINE3:   drums[2].osc.setFine (itg); break;
            case PAR_COARSE4: snare.osc.setCoarse (itg); break;
            case PAR_FINE4:   snare.osc.setFine (itg); break;
            case PAR_COARSE5: cymbal.osc.setCoarse (itg); break;
            case PAR_FINE5:   cymbal.osc.setFine (itg); break;
            case PAR_COARSE6: hihat.osc.setCoarse (itg); break;
            case PAR_FINE6:   hihat.osc.setFine (itg); break;
            case PAR_PWM_1: case PAR_PWM_2: case PAR_PWM_3: case PAR_PWM_4: case PAR_PWM_5: case PAR_PWM_6:
                *pwms[idx (par, PAR_PWM_1)] = flt; break;

            // --- snare noise and mix
            case PAR_NOISE_FREQ1: snare.noiseOsc.freq = flt * 22000; break;
            case PAR_MIX1:        snare.mix = flt; break;

            // --- FM
            case PAR_FMAMNT1:  drums[0].fmModAmount = flt; break;
            case PAR_FMAMNT2:  drums[1].fmModAmount = flt; break;
            case PAR_FMAMNT3:  drums[2].fmModAmount = flt; break;
            case PAR_FM_FREQ1: drums[0].modOsc.setCoarse (itg); break;
            case PAR_FM_FREQ2: drums[1].modOsc.setCoarse (itg); break;
            case PAR_FM_FREQ3: drums[2].modOsc.setCoarse (itg); break;
            case PAR_MIX_MOD_1: case PAR_MIX_MOD_2: case PAR_MIX_MOD_3:
                drums[idx (par, PAR_MIX_MOD_1)].mixOscs = itg != 0; break;
            case PAR_MOD_OSC_F1_CYM:    cymbal.modOsc.setCoarse (itg); break;
            case PAR_MOD_OSC_F2_CYM:    cymbal.modOsc2.setCoarse (itg); break;
            case PAR_MOD_OSC_GAIN1_CYM: cymbal.fmModAmount1 = flt; break;
            case PAR_MOD_OSC_GAIN2_CYM: cymbal.fmModAmount2 = flt; break;
            case PAR_MOD_OSC_F1:        hihat.modOsc.setCoarse (itg); break;
            case PAR_MOD_OSC_F2:        hihat.modOsc2.setCoarse (itg); break;
            case PAR_MOD_OSC_GAIN1:     hihat.fmModAmount1 = flt; break;
            case PAR_MOD_OSC_GAIN2:     hihat.fmModAmount2 = flt; break;

            // --- filter
            case PAR_FILTER_FREQ_1: case PAR_FILTER_FREQ_2: case PAR_FILTER_FREQ_3:
            case PAR_FILTER_FREQ_4: case PAR_FILTER_FREQ_5: case PAR_FILTER_FREQ_6:
                filters[idx (par, PAR_FILTER_FREQ_1)]->setCutoff (valueShaper (flt, kFilterShaper)); break;
            case PAR_RESO_1: case PAR_RESO_2: case PAR_RESO_3: case PAR_RESO_4: case PAR_RESO_5: case PAR_RESO_6:
                filters[idx (par, PAR_RESO_1)]->setReso (flt); break;
            case PAR_FILTER_DRIVE_1: case PAR_FILTER_DRIVE_2: case PAR_FILTER_DRIVE_3:
            case PAR_FILTER_DRIVE_4: case PAR_FILTER_DRIVE_5: case PAR_FILTER_DRIVE_6:
                filters[idx (par, PAR_FILTER_DRIVE_1)]->setDrive (flt); break;
            case PAR_FILTER_TYPE_1: case PAR_FILTER_TYPE_2: case PAR_FILTER_TYPE_3:
            case PAR_FILTER_TYPE_4: case PAR_FILTER_TYPE_5: case PAR_FILTER_TYPE_6:
            {
                uint8_t type = (uint8_t) (itg + 1);   // +1: type 0 would mean off
                if (isMod)
                {
                    type = toU8 ((int) ResonantFilter::Naive2Pole * flt + 1);
                    if (type >= ResonantFilter::Off) type = ResonantFilter::Off - 1;
                }
                *filterTypes[idx (par, PAR_FILTER_TYPE_1)] = type;
                break;
            }

            // --- amp envelope
            case PAR_VELOA1: ampEgs[0]->setAttack (itg); break;
            case PAR_VELOA2: ampEgs[1]->setAttack (itg); break;
            case PAR_VELOA3: ampEgs[2]->setAttack (itg); break;
            case PAR_VELOA4: ampEgs[3]->setAttack (itg); break;
            case PAR_VELOA5: ampEgs[4]->setAttack (itg); break;
            case PAR_VELOA6: ampEgs[5]->setAttack (itg); break;
            case PAR_VELOD1: ampEgs[0]->setDecay (itg); break;
            case PAR_VELOD2: ampEgs[1]->setDecay (itg); break;
            case PAR_VELOD3: ampEgs[2]->setDecay (itg); break;
            case PAR_VELOD4: ampEgs[3]->setDecay (itg); break;
            case PAR_VELOD5: ampEgs[4]->setDecay (itg); break;
            case PAR_VELOD6_CLOSED: hihat.decayClosed = SlopeEg::decayFor (itg); break;
            case PAR_VELOD6_OPEN:   hihat.decayOpen = SlopeEg::decayFor (itg); break;
            case PAR_VOL_SLOPE1: case PAR_VOL_SLOPE2: case PAR_VOL_SLOPE3:
            case PAR_VOL_SLOPE4: case PAR_VOL_SLOPE5: case PAR_VOL_SLOPE6:
                ampEgs[idx (par, PAR_VOL_SLOPE1)]->setSlope (itg); break;
            case PAR_REPEAT4: snare.ampEg.repeat = itg; break;
            case PAR_REPEAT5: cymbal.ampEg.repeat = itg; break;

            // --- pitch envelope (Drum 1-3, Snare)
            case PAR_MOD_EG1: case PAR_MOD_EG2: case PAR_MOD_EG3: case PAR_MOD_EG4:
                pitchEgs[idx (par, PAR_MOD_EG1)]->setDecay (itg); break;
            case PAR_PITCH_SLOPE1: case PAR_PITCH_SLOPE2: case PAR_PITCH_SLOPE3: case PAR_PITCH_SLOPE4:
                pitchEgs[idx (par, PAR_PITCH_SLOPE1)]->setSlope (itg); break;
            case PAR_MODAMNT1: case PAR_MODAMNT2: case PAR_MODAMNT3: case PAR_MODAMNT4:
            {
                const float val = itg / 127.f;   // calcPitchModAmount()
                *pitchAmounts[idx (par, PAR_MODAMNT1)] = val * val * 32;
                break;
            }

            // --- click / transient
            case PAR_TRANS1_VOL: case PAR_TRANS2_VOL: case PAR_TRANS3_VOL:
            case PAR_TRANS4_VOL: case PAR_TRANS5_VOL: case PAR_TRANS6_VOL:
                transients[idx (par, PAR_TRANS1_VOL)]->volume = flt; break;
            case PAR_TRANS1_WAVE: case PAR_TRANS2_WAVE: case PAR_TRANS3_WAVE:
            case PAR_TRANS4_WAVE: case PAR_TRANS5_WAVE: case PAR_TRANS6_WAVE:
                transients[idx (par, PAR_TRANS1_WAVE)]->setWaveform (isMod ? toU8 (tables::kNumTransients * flt) : itg); break;
            case PAR_TRANS1_FREQ: case PAR_TRANS2_FREQ: case PAR_TRANS3_FREQ:
            case PAR_TRANS4_FREQ: case PAR_TRANS5_FREQ: case PAR_TRANS6_FREQ:
                transients[idx (par, PAR_TRANS1_FREQ)]->pitch = 1.f + ((itg / 33.9f) - 0.75f); break;

            // --- mix page
            case PAR_VOL1: case PAR_VOL2: case PAR_VOL3: case PAR_VOL4: case PAR_VOL5: case PAR_VOL6:
                *vols[idx (par, PAR_VOL1)] = flt; break;
            case PAR_PAN1: case PAR_PAN2: case PAR_PAN3: *pans[idx (par, PAR_PAN1)] = itg; break;
            case PAR_PAN4: case PAR_PAN5: case PAR_PAN6: *pans[3 + idx (par, PAR_PAN4)] = itg; break;
            case PAR_DRIVE1: case PAR_DRIVE2: case PAR_DRIVE3:
            case PAR_SNARE_DISTORTION: case PAR_CYMBAL_DISTORTION: case PAR_HAT_DISTORTION:
                dists[idx (par, PAR_DRIVE1)]->setShape (flt); break;
            case PAR_VOICE_DECIMATION1: case PAR_VOICE_DECIMATION2: case PAR_VOICE_DECIMATION3:
            case PAR_VOICE_DECIMATION4: case PAR_VOICE_DECIMATION5: case PAR_VOICE_DECIMATION6:
            case PAR_VOICE_DECIMATION_ALL:
                decimationRate[(size_t) idx (par, PAR_VOICE_DECIMATION1)] = valueShaper (flt, -0.7f); break;
            case PAR_AUDIO_OUT1: case PAR_AUDIO_OUT2: case PAR_AUDIO_OUT3:
            case PAR_AUDIO_OUT4: case PAR_AUDIO_OUT5: case PAR_AUDIO_OUT6:
                audioOut[(size_t) idx (par, PAR_AUDIO_OUT1)] = itg; break;

            // --- velocity
            case PAR_VOLUME_MOD_ON_OFF1: case PAR_VOLUME_MOD_ON_OFF2: case PAR_VOLUME_MOD_ON_OFF3:
            case PAR_VOLUME_MOD_ON_OFF4: case PAR_VOLUME_MOD_ON_OFF5: case PAR_VOLUME_MOD_ON_OFF6:
                *volumeMods[idx (par, PAR_VOLUME_MOD_ON_OFF1)] = itg != 0; break;
            case PAR_VELO_MOD_AMT_1: case PAR_VELO_MOD_AMT_2: case PAR_VELO_MOD_AMT_3:
            case PAR_VELO_MOD_AMT_4: case PAR_VELO_MOD_AMT_5: case PAR_VELO_MOD_AMT_6:
                veloAmount[(size_t) idx (par, PAR_VELO_MOD_AMT_1)] = flt; break;

            // --- LFO
            case PAR_FREQ_LFO1: case PAR_FREQ_LFO2: case PAR_FREQ_LFO3:
            case PAR_FREQ_LFO4: case PAR_FREQ_LFO5: case PAR_FREQ_LFO6:
                lfo (idx (par, PAR_FREQ_LFO1)).setFreq (flt, bpm); break;
            case PAR_AMOUNT_LFO1: case PAR_AMOUNT_LFO2: case PAR_AMOUNT_LFO3:
            case PAR_AMOUNT_LFO4: case PAR_AMOUNT_LFO5: case PAR_AMOUNT_LFO6:
                lfo (idx (par, PAR_AMOUNT_LFO1)).amount = flt; break;
            case PAR_WAVE_LFO1: case PAR_WAVE_LFO2: case PAR_WAVE_LFO3:
            case PAR_WAVE_LFO4: case PAR_WAVE_LFO5: case PAR_WAVE_LFO6:
                lfo (idx (par, PAR_WAVE_LFO1)).waveform = isMod ? toU8 ((int) Lfo::NumWaves * flt) : itg; break;
            case PAR_RETRIGGER_LFO1: case PAR_RETRIGGER_LFO2: case PAR_RETRIGGER_LFO3:
            case PAR_RETRIGGER_LFO4: case PAR_RETRIGGER_LFO5: case PAR_RETRIGGER_LFO6:
                lfo (idx (par, PAR_RETRIGGER_LFO1)).retrigger = isMod ? toU8 (7 * flt) : itg; break;
            case PAR_SYNC_LFO1: case PAR_SYNC_LFO2: case PAR_SYNC_LFO3:
            case PAR_SYNC_LFO4: case PAR_SYNC_LFO5: case PAR_SYNC_LFO6:
                lfo (idx (par, PAR_SYNC_LFO1)).setSync (itg, bpm); break;
            case PAR_OFFSET_LFO1: case PAR_OFFSET_LFO2: case PAR_OFFSET_LFO3:
            case PAR_OFFSET_LFO4: case PAR_OFFSET_LFO5: case PAR_OFFSET_LFO6:
                lfo (idx (par, PAR_OFFSET_LFO1)).phaseOffset = toU32 (flt * 0xffffffff); break;

            // --- FX bus (FxBus.c, via ccHandler CC2_FX_*)
            case PAR_FX_TYPE:       fx.setType (itg); break;
            case PAR_FX_ROUTING:    fx.setRouting (itg); break;
            case PAR_FX_DRY_WET:    fx.setDryWet (itg); break;
            case PAR_FX_DIST_TYPE:  fx.setDistortionType (itg); break;
            case PAR_FX_P1:         fx.setParameter (0, flt); break;
            case PAR_FX_P2:         fx.setParameter (1, flt); break;
            case PAR_FX_P3:         fx.setParameter (2, flt); break;
            case PAR_FX_P4:         fx.setParameter (3, flt); break;
            case PAR_FX_RATIO:      fx.setRatio (itg); break;
            case PAR_FX_WAVE:       fx.setRingWave (itg); break;
            case PAR_FX_DELAY_TYPE: fx.setDelayType (itg); break;

            // targets (PAR_VEL_DEST_x, PAR_TARGET_LFOx) are read from the knobs each tick
            default:
                break;
        }
    }

    // ---------------------------------------------------------------------------------------------
    // modNode_updateValue(): bipolar modulation around the knob value.

    void SoundEngine::modulate (uint16_t dest, float amount, float value) noexcept
    {
        const float originalValue = knobs[dest] / 127.f;
        float newValue = originalValue + amount * (value * 2.f - 1.f);
        newValue = newValue < 0.f ? 0 : newValue > 1.f ? 1.f : newValue;
        applyParam (dest, toU8 (newValue * 127), newValue, true);
    }

    void SoundEngine::applyStepLocks (int track, const uint8_t* targets, const uint8_t* values) noexcept
    {
        if (track < 0 || track >= 7)
            return;
        for (int i = 0; i < 2; ++i)
        {
            auto& dest = lockDest[(size_t) track][(size_t) i];
            // autoNode_setDestination(): the old destination goes back to its knob value
            if (dest != PAR_NONE)
                applyParam (dest, knobs[dest], knobs[dest] / 127.f, false);
            dest = targets[i] < kNumModTargets ? kModTargets[targets[i]].param : (uint16_t) PAR_NONE;
            // autoNode_updateValue()
            if (dest != PAR_NONE)
            {
                const auto v = (uint8_t) std::min<int> (values[i], 127);
                applyParam (dest, v, v / 127.f, false);
            }
        }
    }

    void SoundEngine::releaseStepLocks() noexcept
    {
        for (auto& track : lockDest)
            for (auto& dest : track)
            {
                if (dest != PAR_NONE)
                    applyParam (dest, knobs[dest], knobs[dest] / 127.f, false);
                dest = PAR_NONE;
            }
    }

    void SoundEngine::trigger (int track, uint8_t velocity) noexcept
    {
        if (track < 0 || track >= NumTracks)
            return;

        // The firmware triggers between blocks: end the current tick here so the hit isn't late.
        if (tickPos > 0 && tickPos < tickLength)
            tickLength = tickPos;

        const int v = track < TrackCH ? track : 5;

        // lfo_retrigger()
        for (auto& l : lfos)
            if (l.retrigger == v + 1)
                l.phase = l.phaseOffset;

        // velocity modulation, applied straight away
        veloLastVal[(size_t) v] = velocity / 127.f;
        if (const auto dest = veloTarget (knobs[PAR_VEL_DEST_1 + v], v))
            modulate (dest, veloAmount[(size_t) v], veloLastVal[(size_t) v]);

        switch (track)
        {
            case TrackD1: case TrackD2: case TrackD3: drums[track].trigger (velocity); break;
            case TrackSN: snare.trigger (velocity); break;
            case TrackCY: cymbal.trigger (velocity, false); break;
            case TrackCH: hihat.trigger (velocity, false); break;
            case TrackOH: hihat.trigger (velocity, true); break;
            default: break;
        }
    }

    // ---------------------------------------------------------------------------------------------
    // mixer_calcNextSampleBlock(), split into ticks and pieces

    void SoundEngine::startTick() noexcept
    {
        const double t = samplesPerTick + tickCarry;
        tickLength = std::clamp ((int) t, 1, kMaxTickLength);
        tickCarry = t - (int) t;
        tickPos = 0;

        // modulation targets: [0-5] velocity, [6-11] LFOs
        std::array<uint16_t, 2 * kNumVoices> dest {};
        for (int v = 0; v < kNumVoices; ++v)
        {
            dest[(size_t) v] = veloTarget (knobs[PAR_VEL_DEST_1 + v], v);
            dest[(size_t) (kNumVoices + v)] = targetParam (knobs[PAR_TARGET_LFO1 + v]);
        }

        // modNode_resetTargets(): a parameter no longer modulated goes back to its knob value
        for (const auto old : lastDest)
            if (old != PAR_NONE && std::find (dest.begin(), dest.end(), old) == dest.end())
                applyParam (old, knobs[old], knobs[old] / 127.f, false);
        lastDest = dest;

        // modNode_reassignVeloMod(), then the LFOs (later ones win on the same target)
        for (int v = 0; v < kNumVoices; ++v)
            if (dest[(size_t) v] != PAR_NONE)
                modulate (dest[(size_t) v], veloAmount[(size_t) v], veloLastVal[(size_t) v]);

        for (int v = 0; v < kNumVoices; ++v)
        {
            const float value = lfos[(size_t) v].tick (rng);
            if (const auto d = dest[(size_t) (kNumVoices + v)])
                modulate (d, lfos[(size_t) v].amount, value);
        }

        for (auto& d : drums) d.beginTick (tickLength);
        snare.beginTick();
        cymbal.beginTick();
        hihat.beginTick();
    }

    void SoundEngine::renderVoice (int v, int16_t* buf, int n) noexcept
    {
        switch (v)
        {
            case 0: case 1: case 2: drums[v].renderPiece (buf, tickPos, n, rng); break;
            case 3: snare.renderPiece (buf, n, rng); break;
            case 4: cymbal.renderPiece (buf, n, rng); break;
            default: hihat.renderPiece (buf, n, rng); break;
        }
    }

    void SoundEngine::decimate (int v, int16_t* buf, int n) noexcept
    {
        // mixer_decimateBlock(): sample-and-hold at (rate × 44,140) Hz; a bypass at the full
        // setting, also when the host runs faster than 44,140 Hz.
        float phaseInc = decimationRate[(size_t) v] * decimationRate[kNumVoices];
        if (rate.ratio != 1.f && phaseInc < 1.f)
            phaseInc = std::min (phaseInc * rate.ratio, 1.f);

        float& count = decimationCount[(size_t) v];
        int16_t& held = heldSample[(size_t) v];
        for (int i = 0; i < n; ++i)
        {
            count += phaseInc;
            if (count >= 1.f)
            {
                count -= 1.f;
                held = buf[i];
            }
            buf[i] = held;
        }
    }

    uint8_t SoundEngine::route (uint8_t dest) const noexcept
    {
        // mixer_checkOutJackAvailable(): St1 / L1 / R1 always exist (the main output); St2, L2 and R2
        // only when the second output is enabled, otherwise they fall back like an unplugged jack
        if (auxAvailable)
            return dest;
        switch (dest)
        {
            case RouteSt2: return RouteSt1;
            case RouteL2:  return RouteL1;
            case RouteR2:  return RouteR1;
            default:       return dest;
        }
    }

    void SoundEngine::render16 (int16_t* dac1, int16_t* dac2, int16_t* const* voiceDacs, int n) noexcept
    {
        int16_t buf[kMaxTickLength];
        int16_t aux[2 * kMaxTickLength];
        int16_t fxBuf[2 * kMaxTickLength];
        int done = 0;

        while (done < n)
        {
            if (tickPos >= tickLength)
                startTick();

            const int m = std::min (n - done, tickLength - tickPos);
            int16_t* o1 = dac1 + 2 * done;
            int16_t* o2 = dac2 != nullptr ? dac2 + 2 * done : aux;
            std::fill (o1, o1 + 2 * m, (int16_t) 0);
            std::fill (o2, o2 + 2 * m, (int16_t) 0);
            std::fill (fxBuf, fxBuf + 2 * m, (int16_t) 0);
            int16_t* own[kNumVoices] {};
            if (voiceDacs != nullptr)
                for (int v = 0; v < kNumVoices; ++v)
                    if (voiceDacs[v] != nullptr)
                    {
                        own[v] = voiceDacs[v] + 2 * done;
                        std::fill (own[v], own[v] + 2 * m, (int16_t) 0);
                    }

            for (int v = 0; v < kNumVoices; ++v)
            {
                renderVoice (v, buf, m);
                decimate (v, buf, m);

                const float pl = v < 3 ? drums[v].panL : v == 3 ? snare.panL : v == 4 ? cymbal.panL : hihat.panL;
                const float pr = v < 3 ? drums[v].panR : v == 3 ? snare.panR : v == 4 ? cymbal.panR : hihat.panR;

                // mixer_addDataToOutput(): panned to a stereo output or the FX bus, unpanned to a mono jack
                int16_t* stereo = nullptr;
                int16_t* mono = nullptr;
                switch (route (audioOut[(size_t) v]))
                {
                    case RouteSt1: stereo = o1; break;
                    case RouteSt2: stereo = o2; break;
                    case RouteFx:  stereo = fxBuf; break;
                    case RouteL1:  mono = o1; break;
                    case RouteR1:  mono = o1 + 1; break;
                    case RouteL2:  mono = o2; break;
                    case RouteR2:  mono = o2 + 1; break;
                    default: break;   // out of range: not routed anywhere (as in the firmware)
                }
                if (own[v] != nullptr)
                {
                    stereo = own[v];   // multi-out: the voice's own output takes it (like a plugged-in jack)
                    mono = nullptr;
                }
                if (stereo != nullptr)
                    for (int i = 0; i < m; ++i)
                    {
                        stereo[2 * i] = qadd16 (stereo[2 * i], toI16 (buf[i] * pl));
                        stereo[2 * i + 1] = qadd16 (stereo[2 * i + 1], toI16 (buf[i] * pr));
                    }
                else if (mono != nullptr)
                    for (int i = 0; i < m; ++i)
                        mono[2 * i] = qadd16 (mono[2 * i], buf[i]);
            }

            fx.process (fxBuf, o1, o2, m, route (fx.getRouting()), rng);

            tickPos += m;
            done += m;
        }
    }

    void SoundEngine::render16 (int16_t* left, int16_t* right, int n, bool) noexcept
    {
        int16_t inter[2 * 512];
        const bool aux = auxAvailable;
        auxAvailable = false;
        for (int pos = 0; pos < n; pos += 512)
        {
            const int m = std::min (512, n - pos);
            render16 (inter, nullptr, m);
            for (int i = 0; i < m; ++i)
            {
                left[pos + i] = inter[2 * i];
                right[pos + i] = inter[2 * i + 1];
            }
        }
        auxAvailable = aux;
    }

    void SoundEngine::render (const OutputSet& out, int n) noexcept
    {
        int16_t d[kNumOutputs][2 * 512];
        auxAvailable = out.has (1);
        int16_t* voiceDacs[kNumVoices] {};
        bool anyVoice = false;
        for (int v = 0; v < kNumVoices; ++v)
            if (out.has (2 + v)) { voiceDacs[v] = d[2 + v]; anyVoice = true; }

        for (int pos = 0; pos < n; pos += 512)
        {
            const int m = std::min (512, n - pos);
            render16 (d[0], auxAvailable ? d[1] : nullptr, anyVoice ? voiceDacs : nullptr, m);
            for (int o = 0; o < kNumOutputs; ++o)
            {
                if (! out.has (o))
                    continue;
                for (int i = 0; i < m; ++i)
                {
                    out.left[o][pos + i] = d[o][2 * i] / 32768.f;
                    out.right[o][pos + i] = d[o][2 * i + 1] / 32768.f;
                }
            }
        }
    }
}
