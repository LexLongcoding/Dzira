#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class ElixirProcessor;

// Temporary window: logo strip plus JUCE's generic parameter list, so Drum 1 can be tweaked
// while porting. The PANEL and GRID views replace this in Milestone 6.
class ElixirEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ElixirEditor (ElixirProcessor&);
    ~ElixirEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    std::unique_ptr<juce::Drawable> icon;
    juce::GenericAudioProcessorEditor generic;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElixirEditor)
};
