#pragma once

#include "ui/NoteMapPanel.h"
#include "ui/SequencerPanel.h"
#include <juce_audio_processors/juce_audio_processors.h>

class ElixirProcessor;

// Temporary window: logo strip, NOTE MAP, SEQUENCER, and JUCE's generic parameter list.
// The PANEL and GRID views replace this in Milestone 6.
class ElixirEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ElixirEditor (ElixirProcessor&);
    ~ElixirEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    std::unique_ptr<juce::Drawable> icon;
    NoteMapPanel noteMap;
    SequencerPanel sequencer;
    juce::GenericAudioProcessorEditor generic;
    juce::TooltipWindow tooltips { this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElixirEditor)
};
