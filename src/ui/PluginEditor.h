#pragma once

#include "ui/GridView.h"
#include "ui/PanelView.h"
#include <juce_audio_processors/juce_audio_processors.h>

class ElixirProcessor;

/** The plugin window: a 1280 x 840 layout (the design canvas) scaled to the window size.
    Top strip: logo, PANEL / GRID tabs, SOURCE switch, tempo readout. Below: PANEL or GRID view. */
class ElixirEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ElixirEditor (ElixirProcessor&);
    ~ElixirEditor() override = default;

    void paint (juce::Graphics&) override {}
    void resized() override;

private:
    static constexpr int kWidth = 1280, kHeight = 912;

    /** Pill-shaped segmented button (tabs, SOURCE). */
    struct Segment final : juce::Component, juce::SettableTooltipClient
    {
        juce::String text;
        bool selected = false;
        bool outlined = false;   // standalone button (MIDI LEARN) rather than part of a group
        std::function<void()> onClick, onRightClick;
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mouseWasClicked()) return;
            if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); }
            else if (onClick) onClick();
        }
    };

    /** Everything, at design size; scaled as one piece. */
    struct Root final : juce::Component
    {
        void paint (juce::Graphics&) override;
        std::unique_ptr<juce::Drawable> icon;
        juce::Rectangle<int> tabsBox, sourceBox, tempoBox;
        juce::String tempoText;
    };

    /** Invisible button over the logo: opens the About box. */
    struct LogoButton final : juce::Component, juce::SettableTooltipClient
    {
        std::function<void()> onClick;
        void mouseUp (const juce::MouseEvent& e) override { if (e.mouseWasClicked() && onClick) onClick(); }
    };

    void timerCallback() override;
    void showGrid (bool);
    void showAbout();

    ElixirProcessor& processor;
    Root root;
    PanelView panelView;
    GridView gridView;
    Segment tabPanel, tabGrid;
    std::array<Segment, 3> source;
    Segment midiLearn;
    LogoButton logo;
    juce::TooltipWindow tooltips { this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElixirEditor)
};
