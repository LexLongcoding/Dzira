#pragma once

#include "sequencer/Sequencer.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <functional>

class ElixirProcessor;

/** Temporary sequencer view (Milestone 5): SOURCE, pattern slots with trigger keys, swing, bars and
    a 909-style step grid. The styled PANEL / GRID views replace it in Milestone 6. */
class SequencerPanel final : public juce::Component, private juce::Timer
{
public:
    explicit SequencerPanel (ElixirProcessor&);
    ~SequencerPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    /** Slot button: left click selects, right click opens Learn / Reset. */
    struct SlotButton final : juce::TextButton
    {
        std::function<void (bool popup)> onPress;
        void clicked (const juce::ModifierKeys& mods) override { if (onPress) onPress (mods.isPopupMenu()); }
    };

    /** The step cells for the bar being shown. */
    struct StepGrid final : juce::Component
    {
        explicit StepGrid (SequencerPanel& o) : owner (o) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;

        bool cellAt (juce::Point<int> p, int& track, int& column) const;
        juce::Rectangle<float> cellBounds (int track, int column) const;

        SequencerPanel& owner;
        int dragTrack = -1;
        uint8_t dragVelocity = 0;
    };

    void timerCallback() override;
    void refresh();
    int viewedSlot() const;
    elixir::Pattern& viewedPattern() const;
    void setStep (int track, int step, uint8_t velocity);
    void showSlotMenu (int slot);
    void showStepMenu (int track, int step);

    ElixirProcessor& processor;
    elixir::Sequencer& seq;

    juce::ComboBox source;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> sourceAttachment;
    juce::Slider swing;
    juce::TextButton clear { "CLEAR" };
    juce::TextButton play { "PLAY" };
    juce::Slider tempo;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> tempoAttachment;
    juce::Label dawTempo;
    juce::ToggleButton sync { "SYNC" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAttachment;
    std::array<juce::TextButton, 4> bars;
    std::array<SlotButton, elixir::kPatternSlots> slots;
    std::array<juce::Label, elixir::kSeqTracks> names;
    std::array<juce::TextButton, elixir::kSeqTracks> mutes;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, elixir::kSeqTracks> muteAttachments;
    std::array<juce::ComboBox, elixir::kSeqTracks> lengths;
    StepGrid grid { *this };

    juce::Rectangle<int> keyRow, numberRow;
    int bar = 0;
    int lastViewed = -1;
    bool blink = false;
    int blinkCounter = 0;
    int clearArmed = 0;
    std::array<int, elixir::kPatternSlots> lastKeys {};
};
