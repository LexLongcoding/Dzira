#include "plugin/Parameters.h"

namespace elixir
{
    using namespace fwp;

    const char* const kFaderIds[7] = { "fader_d1", "fader_d2", "fader_d3", "fader_sn", "fader_cy", "fader_hh", "fader_main" };

    namespace
    {
        const juce::StringArray kWaves { "Sine", "Triangle", "Saw", "Square", "Noise", "PWM" };
        const juce::StringArray kClicks { "Snap", "Offset", "Click 1", "Click 2", "Click 3", "Click 4", "Click 5",
                                          "Click 6", "Click 7", "Click 8", "Click 9", "Click 10", "Click 11", "Click 12" };
        const juce::StringArray kFilters { "Low-pass", "High-pass", "Band-pass", "Unity band-pass", "Notch", "Peak", "2-pole low-pass" };
        const juce::StringArray kLfoWaves { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Random", "Exp Up", "Exp Down" };
        const juce::StringArray kLfoSync { "Free", "4/1", "2/1", "1/1", "1/2", "1/3", "1/4", "1/6", "1/8", "1/12", "1/16", "1/32" };
        const juce::StringArray kRetrigger { "Off", "D1", "D2", "D3", "SN", "CY", "HH" };
        const juce::StringArray kFmMode { "FM", "Mix" };
        // audio routing (outputNames): St1 = main output, St2 = second output ("Out 2" in the DAW)
        const juce::StringArray kOutputs { "St1 (main)", "St2 (out 2)", "L1 (main L)", "R1 (main R)",
                                           "L2 (out 2 L)", "R2 (out 2 R)", "FX bus" };
        const juce::StringArray kFxOutputs { "St1 (main)", "St2 (out 2)", "L1 (main L)", "R1 (main R)",
                                             "L2 (out 2 L)", "R2 (out 2 R)" };
        const juce::StringArray kFxTypes { "Off", "Distortion", "Ring Mod", "Compressor", "Delay" };
        const juce::StringArray kDistTypes { "Tube", "Fold", "Clip" };
        const juce::StringArray kRatios { "1:1", "2:1", "3:1", "4:1", "6:1", "8:1" };
        const juce::StringArray kDelayTypes { "Delay", "Ping-pong" };

        /** Names of the LFO / velocity targets, made unique (the firmware reuses "Waveform"). */
        juce::StringArray targetNames()
        {
            juce::StringArray names;
            for (int i = 0; i < kNumModTargets; ++i)
            {
                juce::String n (kModTargets[i].label);
                if (names.contains (n))
                {
                    int k = 2;
                    while (names.contains (n + " " + juce::String (k))) ++k;
                    n << " " << k;
                }
                names.add (n);
            }
            return names;
        }

        struct Builder
        {
            std::vector<ParamSpec>& out;
            juce::String id, name;   // voice prefixes, e.g. "sn" / "SN"

            void add (uint16_t par, const char* suffix, const char* label, ParamSpec::Kind kind = ParamSpec::Int,
                      const juce::StringArray& choices = {}, int overrideDefault = -1, int maxValue = 127)
            {
                int def = overrideDefault >= 0 ? overrideDefault : kInitKit[par];
                if (kind == ParamSpec::Choice)
                    def = juce::jlimit (0, choices.size() - 1, def);
                else if (kind == ParamSpec::Toggle)
                    def = def != 0 ? 1 : 0;
                out.push_back ({ par, id + "_" + suffix, name + " " + label, kind,
                                 kind == ParamSpec::Int ? juce::jlimit (0, maxValue, def) : def, choices, maxValue });
            }

            void click (uint16_t wave, uint16_t vol, uint16_t freq)
            {
                add (wave, "click_wave", "Click Wave", ParamSpec::Choice, kClicks);
                add (vol, "click_volume", "Click Volume");
                add (freq, "click_freq", "Click Freq");
            }

            void filter (int v)
            {
                add ((uint16_t) (PAR_FILTER_FREQ_1 + v), "fil_cutoff", "Filter Cutoff");
                add ((uint16_t) (PAR_RESO_1 + v), "fil_reso", "Filter Reso");
                add ((uint16_t) (PAR_FILTER_TYPE_1 + v), "fil_type", "Filter Type", ParamSpec::Choice, kFilters);
                add ((uint16_t) (PAR_FILTER_DRIVE_1 + v), "fil_drive", "Filter Drive");
            }

            void velocity (int v, const juce::StringArray& targets)
            {
                // Elixir turns Velocity > Volume on (the init kit has it off) so DAW velocity is heard
                add ((uint16_t) (PAR_VOLUME_MOD_ON_OFF1 + v), "mod_velo_vol", "Velocity > Vol", ParamSpec::Toggle, {}, 1);
                add ((uint16_t) (PAR_VEL_DEST_1 + v), "mod_velo_dest", "Velocity Target", ParamSpec::Choice, targets);
                add ((uint16_t) (PAR_VELO_MOD_AMT_1 + v), "mod_velo_amount", "Velocity Amount");
            }

            void lfo (int v, const juce::StringArray& targets)
            {
                add ((uint16_t) (PAR_FREQ_LFO1 + v), "lfo_freq", "LFO Freq");
                add ((uint16_t) (PAR_SYNC_LFO1 + v), "lfo_sync", "LFO Sync", ParamSpec::Choice, kLfoSync);
                add ((uint16_t) (PAR_AMOUNT_LFO1 + v), "lfo_amount", "LFO Amount");
                add ((uint16_t) (PAR_WAVE_LFO1 + v), "lfo_wave", "LFO Wave", ParamSpec::Choice, kLfoWaves);
                add ((uint16_t) (PAR_RETRIGGER_LFO1 + v), "lfo_retrigger", "LFO Retrigger", ParamSpec::Choice, kRetrigger);
                add ((uint16_t) (PAR_OFFSET_LFO1 + v), "lfo_offset", "LFO Offset");
                add ((uint16_t) (PAR_TARGET_LFO1 + v), "lfo_target", "LFO Target", ParamSpec::Choice, targets);
            }

            void mix (int v, uint16_t pan, uint16_t drive)
            {
                add ((uint16_t) (PAR_VOL1 + v), "mix_volume", "Volume");
                add (pan, "mix_pan", "Pan");
                add ((uint16_t) (PAR_VOICE_DECIMATION1 + v), "mix_srr", "Sample Rate");
                add (drive, "mix_drive", "Drive");
                add ((uint16_t) (PAR_AUDIO_OUT1 + v), "mix_out", "Output", ParamSpec::Choice, kOutputs);
            }
        };

        std::vector<ParamSpec> buildSpecs()
        {
            std::vector<ParamSpec> s;
            const auto targets = targetNames();
            using K = ParamSpec::Kind;

            const uint16_t coarse[] = { PAR_COARSE1, PAR_COARSE2, PAR_COARSE3 };
            const uint16_t fine[] = { PAR_FINE1, PAR_FINE2, PAR_FINE3 };
            const uint16_t attack[] = { PAR_VELOA1, PAR_VELOA2, PAR_VELOA3 };
            const uint16_t decay[] = { PAR_VELOD1, PAR_VELOD2, PAR_VELOD3 };
            const uint16_t fmAmount[] = { PAR_FMAMNT1, PAR_FMAMNT2, PAR_FMAMNT3 };
            const uint16_t fmFreq[] = { PAR_FM_FREQ1, PAR_FM_FREQ2, PAR_FM_FREQ3 };
            const uint16_t pans[] = { PAR_PAN1, PAR_PAN2, PAR_PAN3 };

            // --- Drum 1-3
            for (int v = 0; v < 3; ++v)
            {
                Builder b { s, "d" + juce::String (v + 1), "D" + juce::String (v + 1) };
                b.add ((uint16_t) (PAR_OSC_WAVE_DRUM1 + v), "osc_wave", "Osc Wave", K::Choice, kWaves);
                b.add (coarse[v], "osc_coarse", "Osc Coarse");
                b.add (fine[v], "osc_fine", "Osc Fine");
                b.add ((uint16_t) (PAR_PWM_1 + v), "osc_pwm", "Osc PWM");
                b.add (attack[v], "aeg_attack", "Amp Attack");
                b.add (decay[v], "aeg_decay", "Amp Decay");
                b.add ((uint16_t) (PAR_VOL_SLOPE1 + v), "aeg_slope", "Amp Slope");
                b.add ((uint16_t) (PAR_MOD_EG1 + v), "mod_decay", "Pitch Decay");
                b.add ((uint16_t) (PAR_PITCH_SLOPE1 + v), "mod_slope", "Pitch Slope");
                b.add ((uint16_t) (PAR_MODAMNT1 + v), "mod_amount", "Pitch Amount");
                b.velocity (v, targets);
                b.add (fmAmount[v], "fm_amount", "FM Amount");
                b.add (fmFreq[v], "fm_freq", "FM Freq");
                b.add ((uint16_t) (PAR_MOD_WAVE_DRUM1 + v), "fm_wave", "FM Wave", K::Choice, kWaves);
                b.add ((uint16_t) (PAR_MIX_MOD_1 + v), "fm_mode", "FM Mode", K::Choice, kFmMode);
                b.click ((uint16_t) (PAR_TRANS1_WAVE + v), (uint16_t) (PAR_TRANS1_VOL + v), (uint16_t) (PAR_TRANS1_FREQ + v));
                b.filter (v);
                b.lfo (v, targets);
                b.mix (v, pans[v], (uint16_t) (PAR_DRIVE1 + v));
            }

            // --- Snare
            {
                Builder b { s, "sn", "SN" };
                b.add (PAR_OSC_WAVE_SNARE, "osc_wave", "Osc Wave", K::Choice, kWaves);
                b.add (PAR_COARSE4, "osc_coarse", "Osc Coarse");
                b.add (PAR_FINE4, "osc_fine", "Osc Fine");
                b.add (PAR_NOISE_FREQ1, "osc_noise", "Noise Freq");
                b.add (PAR_MIX1, "osc_mix", "Noise Mix");
                b.add (PAR_PWM_4, "osc_pwm", "Osc PWM");
                b.add (PAR_VELOA4, "aeg_attack", "Amp Attack");
                b.add (PAR_VELOD4, "aeg_decay", "Amp Decay");
                b.add (PAR_REPEAT4, "aeg_repeat", "Amp Repeat");
                b.add (PAR_VOL_SLOPE4, "aeg_slope", "Amp Slope");
                b.add (PAR_MOD_EG4, "mod_decay", "Pitch Decay");
                b.add (PAR_PITCH_SLOPE4, "mod_slope", "Pitch Slope");
                b.add (PAR_MODAMNT4, "mod_amount", "Pitch Amount");
                b.velocity (3, targets);
                b.click (PAR_TRANS4_WAVE, PAR_TRANS4_VOL, PAR_TRANS4_FREQ);
                b.filter (3);
                b.lfo (3, targets);
                b.mix (3, PAR_PAN4, PAR_SNARE_DISTORTION);
            }

            // --- Cymbal and HiHat
            for (int v = 4; v < 6; ++v)
            {
                const bool hat = v == 5;
                Builder b { s, hat ? "hh" : "cy", hat ? "HH" : "CY" };
                b.add (hat ? PAR_WAVE1_HH : PAR_WAVE1_CYM, "osc_wave", "Osc Wave", K::Choice, kWaves);
                b.add (hat ? PAR_COARSE6 : PAR_COARSE5, "osc_coarse", "Osc Coarse");
                b.add (hat ? PAR_FINE6 : PAR_FINE5, "osc_fine", "Osc Fine");
                b.add ((uint16_t) (PAR_PWM_1 + v), "osc_pwm", "Osc PWM");
                b.add (hat ? PAR_VELOA6 : PAR_VELOA5, "aeg_attack", "Amp Attack");
                if (hat)
                {
                    b.add (PAR_VELOD6_CLOSED, "aeg_decay", "Decay Closed");
                    b.add (PAR_VELOD6_OPEN, "aeg_decay_open", "Decay Open");
                }
                else
                {
                    b.add (PAR_VELOD5, "aeg_decay", "Amp Decay");
                    b.add (PAR_REPEAT5, "aeg_repeat", "Amp Repeat");
                }
                b.add ((uint16_t) (PAR_VOL_SLOPE1 + v), "aeg_slope", "Amp Slope");
                b.velocity (v, targets);
                b.add (hat ? PAR_MOD_OSC_F1 : PAR_MOD_OSC_F1_CYM, "fm_freq1", "FM Osc 1 Freq");
                b.add (hat ? PAR_MOD_OSC_F2 : PAR_MOD_OSC_F2_CYM, "fm_freq2", "FM Osc 2 Freq");
                b.add (hat ? PAR_MOD_OSC_GAIN1 : PAR_MOD_OSC_GAIN1_CYM, "fm_gain1", "FM Osc 1 Gain");
                b.add (hat ? PAR_MOD_OSC_GAIN2 : PAR_MOD_OSC_GAIN2_CYM, "fm_gain2", "FM Osc 2 Gain");
                b.add (hat ? PAR_WAVE2_HH : PAR_WAVE2_CYM, "fm_wave1", "FM Osc 1 Wave", K::Choice, kWaves);
                b.add (hat ? PAR_WAVE3_HH : PAR_WAVE3_CYM, "fm_wave2", "FM Osc 2 Wave", K::Choice, kWaves);
                b.click ((uint16_t) (PAR_TRANS1_WAVE + v), (uint16_t) (PAR_TRANS1_VOL + v), (uint16_t) (PAR_TRANS1_FREQ + v));
                b.filter (v);
                b.lfo (v, targets);
                b.mix (v, hat ? PAR_PAN6 : PAR_PAN5, hat ? PAR_HAT_DISTORTION : PAR_CYMBAL_DISTORTION);
            }

            // --- global
            Builder g { s, "glob", "All" };
            g.add (PAR_VOICE_DECIMATION_ALL, "srr", "Sample Rate");

            // --- FX bus (SHIFT + step 15 on the PANEL); P1-P4 mean different things per effect
            Builder f { s, "fx", "FX" };
            f.add (PAR_FX_TYPE, "type", "Type", K::Choice, kFxTypes);
            f.add (PAR_FX_ROUTING, "routing", "Output", K::Choice, kFxOutputs);
            f.add (PAR_FX_DRY_WET, "drywet", "Dry/Wet", K::Int, {}, -1, 100);
            f.add (PAR_FX_DIST_TYPE, "dist_type", "Distortion Type", K::Choice, kDistTypes);
            f.add (PAR_FX_P1, "p1", "P1");
            f.add (PAR_FX_P2, "p2", "P2");
            f.add (PAR_FX_P3, "p3", "P3");
            f.add (PAR_FX_P4, "p4", "P4");
            f.add (PAR_FX_RATIO, "ratio", "Comp Ratio", K::Choice, kRatios);
            f.add (PAR_FX_WAVE, "wave", "Ring Wave", K::Choice, kWaves);
            f.add (PAR_FX_DELAY_TYPE, "delay_type", "Delay Type", K::Choice, kDelayTypes);
            return s;
        }
    }

    const std::vector<ParamSpec>& soundParams()
    {
        static const std::vector<ParamSpec> specs = buildSpecs();
        return specs;
    }

    const char* const kSourceId = "seq_source";
    const char* const kMuteIds[7] = { "seq_mute_d1", "seq_mute_d2", "seq_mute_d3", "seq_mute_sn",
                                      "seq_mute_cy", "seq_mute_ch", "seq_mute_oh" };

    const char* const kSoloIds[7] = { "seq_solo_d1", "seq_solo_d2", "seq_solo_d3", "seq_solo_sn",
                                      "seq_solo_cy", "seq_solo_ch", "seq_solo_oh" };
    const char* const kTempoId = "seq_tempo";
    const char* const kSyncTempoId = "seq_sync_tempo";
    const char* const kMorphId = "morph";

    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        constexpr int version = 1;

        for (const auto& s : soundParams())
        {
            const juce::ParameterID pid { s.id, version };
            switch (s.kind)
            {
                case ParamSpec::Int:
                    layout.add (std::make_unique<juce::AudioParameterInt> (pid, s.name, 0, s.maxValue, s.defaultValue));
                    break;
                case ParamSpec::Choice:
                    layout.add (std::make_unique<juce::AudioParameterChoice> (pid, s.name, s.choices, s.defaultValue));
                    break;
                case ParamSpec::Toggle:
                    layout.add (std::make_unique<juce::AudioParameterBool> (pid, s.name, s.defaultValue != 0));
                    break;
            }
        }

        const char* const faderNames[7] = { "Fader D1", "Fader D2", "Fader D3", "Fader SN", "Fader CY", "Fader HH", "Fader Main" };
        for (int i = 0; i < 7; ++i)
            layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { kFaderIds[i], version },
                                                                     faderNames[i], 0.0f, 1.0f, 1.0f));

        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { kSourceId, version }, "Source",
                                                                  juce::StringArray { "Internal", "MIDI", "Both" }, 2));
        const char* const muteNames[7] = { "Mute D1", "Mute D2", "Mute D3", "Mute SN", "Mute CY", "Mute CH", "Mute OH" };
        for (int i = 0; i < 7; ++i)
            layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { kMuteIds[i], version },
                                                                    muteNames[i], false));

        const char* const soloNames[7] = { "Solo D1", "Solo D2", "Solo D3", "Solo SN", "Solo CY", "Solo CH", "Solo OH" };
        for (int i = 0; i < 7; ++i)
            layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { kSoloIds[i], version },
                                                                    soloNames[i], false));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { kTempoId, version }, "Tempo", juce::NormalisableRange<float> (40.0f, 300.0f, 0.1f), 120.0f,
            juce::AudioParameterFloatAttributes().withLabel ("BPM")));
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { kSyncTempoId, version },
                                                                "Sync To DAW Tempo", true));
        layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { kMorphId, version }, "Morph", 0, 255, 0));
        return layout;
    }
}
