#include "plugin/Parameters.h"

namespace elixir
{
    namespace
    {
        constexpr const char* kWaves = "Sine|Triangle|Saw|Square|Noise|PWM";
        constexpr const char* kClicks = "Snap|Offset|Click 1|Click 2|Click 3|Click 4|Click 5|Click 6|"
                                        "Click 7|Click 8|Click 9|Click 10|Click 11|Click 12";
        constexpr const char* kFilters = "Low-pass|High-pass|Band-pass|Unity band-pass|Notch|Peak|2-pole low-pass";
    }

    const std::vector<ParamSpec>& drum1Params()
    {
        using P = DrumParam;
        using K = ParamSpec::Kind;

        static const std::vector<ParamSpec> specs {
            { P::OscWave,      "d1_osc_wave",      "D1 Osc Wave",        K::Choice, 0,   kWaves },
            { P::Coarse,       "d1_osc_coarse",    "D1 Osc Coarse",      K::Int,    31,  nullptr },
            { P::Fine,         "d1_osc_fine",      "D1 Osc Fine",        K::Int,    63,  nullptr },
            { P::Pwm,          "d1_osc_pwm",       "D1 Osc PWM",         K::Int,    0,   nullptr },

            { P::Attack,       "d1_aeg_attack",    "D1 Amp Attack",      K::Int,    0,   nullptr },
            { P::Decay,        "d1_aeg_decay",     "D1 Amp Decay",       K::Int,    21,  nullptr },
            { P::AmpSlope,     "d1_aeg_slope",     "D1 Amp Slope",       K::Int,    46,  nullptr },

            { P::PitchDecay,   "d1_mod_decay",     "D1 Pitch Decay",     K::Int,    26,  nullptr },
            { P::PitchSlope,   "d1_mod_slope",     "D1 Pitch Slope",     K::Int,    22,  nullptr },
            { P::PitchAmount,  "d1_mod_amount",    "D1 Pitch Amount",    K::Int,    44,  nullptr },
            // Init kit has this off; Elixir turns it on so DAW velocity and accents are heard.
            { P::VeloToVolume, "d1_mod_velo_vol",  "D1 Velocity > Vol",  K::Toggle, 1,   nullptr },

            { P::FmAmount,     "d1_fm_amount",     "D1 FM Amount",       K::Int,    0,   nullptr },
            { P::FmFreq,       "d1_fm_freq",       "D1 FM Freq",         K::Int,    0,   nullptr },
            { P::ModWave,      "d1_fm_wave",       "D1 FM Wave",         K::Choice, 0,   kWaves },
            { P::MixMode,      "d1_fm_mode",       "D1 FM Mode",         K::Choice, 0,   "FM|Mix" },

            { P::ClickWave,    "d1_click_wave",    "D1 Click Wave",      K::Choice, 0,   kClicks },
            { P::ClickVolume,  "d1_click_volume",  "D1 Click Volume",    K::Int,    0,   nullptr },
            { P::ClickFreq,    "d1_click_freq",    "D1 Click Freq",      K::Int,    0,   nullptr },

            { P::FilterCutoff, "d1_fil_cutoff",    "D1 Filter Cutoff",   K::Int,    127, nullptr },
            { P::FilterReso,   "d1_fil_reso",      "D1 Filter Reso",     K::Int,    0,   nullptr },
            { P::FilterType,   "d1_fil_type",      "D1 Filter Type",     K::Choice, 0,   kFilters },
            { P::FilterDrive,  "d1_fil_drive",     "D1 Filter Drive",    K::Int,    0,   nullptr },

            { P::Volume,       "d1_mix_volume",    "D1 Volume",          K::Int,    127, nullptr },
            { P::Pan,          "d1_mix_pan",       "D1 Pan",             K::Int,    63,  nullptr },
            { P::SampleRate,   "d1_mix_srr",       "D1 Sample Rate",     K::Int,    127, nullptr },
            { P::Drive,        "d1_mix_drive",     "D1 Drive",           K::Int,    63,  nullptr },
        };
        return specs;
    }

    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        int version = 1;

        for (const auto& s : drum1Params())
        {
            const juce::ParameterID pid { s.id, version };
            switch (s.kind)
            {
                case ParamSpec::Int:
                    layout.add (std::make_unique<juce::AudioParameterInt> (pid, s.name, 0, 127, s.defaultValue));
                    break;
                case ParamSpec::Choice:
                    layout.add (std::make_unique<juce::AudioParameterChoice> (
                        pid, s.name, juce::StringArray::fromTokens (s.choices, "|", ""), s.defaultValue));
                    break;
                case ParamSpec::Toggle:
                    layout.add (std::make_unique<juce::AudioParameterBool> (pid, s.name, s.defaultValue != 0));
                    break;
            }
        }
        return layout;
    }
}
