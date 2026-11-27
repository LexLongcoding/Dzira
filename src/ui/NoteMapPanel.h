#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

class ElixirProcessor;

/** NOTE MAP: which MIDI note (or controller pad) plays each track, with LEARN per track.
    Temporary placement; it moves into the PANEL view in Milestone 6. */
class NoteMapPanel final : public juce::Component, private juce::Timer
{
public:
    explicit NoteMapPanel (ElixirProcessor&);
    ~NoteMapPanel() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refresh();

    static constexpr int kTracks = 7;
    ElixirProcessor& processor;
    std::array<juce::Label, kTracks> names;
    std::array<juce::ComboBox, kTracks> notes;
    std::array<juce::TextButton, kTracks> learn;
    juce::TextButton reset { "RESET GM" };
    std::array<int, kTracks> lastNotes { -1, -1, -1, -1, -1, -1, -1 };
    bool blink = false;
    int blinkCounter = 0;
};
