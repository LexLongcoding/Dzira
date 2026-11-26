#pragma once

#include "engine/DrumVoice.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace elixir
{
    struct ParamSpec
    {
        enum Kind { Int, Choice, Toggle };

        DrumParam param;
        const char* id;          // stable ID: never rename, DAW projects store it
        const char* name;
        Kind kind;
        int defaultValue;        // firmware 0-127 value, or choice index
        const char* choices;     // '|' separated, for Choice
    };

    /** Drum 1 parameters. Defaults come from the firmware's init kit (initKit.c). */
    const std::vector<ParamSpec>& drum1Params();

    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
}
