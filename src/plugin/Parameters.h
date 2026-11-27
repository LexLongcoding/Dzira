#pragma once

#include "engine/FirmwareParams.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace elixir
{
    /** One DAW parameter that maps to one firmware sound parameter. */
    struct ParamSpec
    {
        enum Kind { Int, Choice, Toggle };

        uint16_t par;               // firmware parameter number (FirmwareParams.h)
        juce::String id;            // stable ID: never rename, DAW projects store it
        juce::String name;
        Kind kind;
        int defaultValue;           // firmware value (0-127, or choice index / target index)
        juce::StringArray choices;
        int maxValue = 127;         // Int parameters: highest value (FX dry/wet is 0-100)
    };

    /** Every sound parameter, voice by voice. Defaults come from the firmware's init kit. */
    const std::vector<ParamSpec>& soundParams();

    /** IDs of the panel's VOLUME faders: 6 voices, then MAIN. */
    extern const char* const kFaderIds[7];

    /** Sequencer: SOURCE switch (Internal / MIDI / Both) and one mute per track. */
    extern const char* const kSourceId;
    extern const char* const kMuteIds[7];
    extern const char* const kSoloIds[7];
    /** Tempo for the PLAY button's own clock, and whether it follows the DAW's tempo instead. */
    extern const char* const kTempoId;
    extern const char* const kSyncTempoId;
    /** Morph (the LXR's X-fade): 0 = this kit, 255 = the morph kit. */
    extern const char* const kMorphId;

    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
}
