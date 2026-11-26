#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class ElixirProcessor;

// Placeholder window: logo and name only. The PANEL and GRID views come in Milestone 6.
class ElixirEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ElixirEditor (ElixirProcessor&);
    ~ElixirEditor() override = default;

    void paint (juce::Graphics&) override;

private:
    std::unique_ptr<juce::Drawable> icon;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElixirEditor)
};
