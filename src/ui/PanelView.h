// PANEL view: the LXR-02's front panel and workflow.
//  - VOICE mode: the voice buttons pick a voice, the 8 SELECT buttons pick a page (press again for its
//    second 4 parameters), the 4 knobs edit what the display shows. The ENCODER moves the cursor through
//    the parameters; click it to edit the one under the cursor with the encoder. The 16 step buttons
//    show and toggle the voice's steps in the chosen BAR.
//  - Press VOICE again for STEP mode: step buttons pick a step, knobs edit its velocity / probability.
//  - PERF mode: tempo, sample rate and swing on the knobs; voice buttons mute and unmute.
//  - SHIFT (click to latch) + step 8 KIT, 9 MORPH, 11 PROJECT, 12 CONFIG, 14 LAST STEP, 15 FX,
//    16 PATTERN; SHIFT + voice = mute;
//    SHIFT + COPY = CLEAR. COPY then a source and a target. REC records played notes. PLAY runs
//    Elixir's own clock when the DAW is stopped.
#pragma once

#include "ui/PanelControls.h"
#include "engine/FirmwareParams.h"
#include "plugin/PluginProcessor.h"
#include "plugin/PanelModel.h"
#include <map>

class PanelView final : public juce::Component, public PanelModes, private juce::Timer
{
public:

    explicit PanelView (ElixirProcessor&);
    ~PanelView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refresh();
    void updateDisplay();
    void updateLights();

    // the panel's logic lives in the processor's PanelModel
    std::array<Target, 8> currentTargets() const { return model.currentTargets(); }
    int valueOf (const Target& t) const { return model.valueOf (t); }
    void rangeOf (const Target& t, int& lo, int& hi) const { model.rangeOf (t, lo, hi); }
    juce::String textOf (const Target& t) const { return model.textOf (t); }
    void setValue (const Target& t, int v) { model.setValue (t, v); }
    void nudge (const Target& t, int d) { model.nudge (t, d); }
    void beginGesture (const Target& t) { model.beginGesture (t); }
    void endGesture (const Target& t) { model.endGesture (t); }
    bool pageHasSecondHalf (int page) const { return model.pageHasSecondHalf (page); }
    int activeSlot() const { return model.activeSlot(); }
    elixir::Sequencer& seq() const { return model.seq(); }
    elixir::Pattern& pattern() const { return model.pattern(); }
    void markChanged() { model.markChanged(); }


    void stepPressed (int index, const juce::ModifierKeys&);

    // MIDI Learn
    /** On top of the panel while MIDI LEARN is on: catches clicks on knobs and faders (to pick what to
        link) and draws the dashed outlines and CC tags. Clicks elsewhere go through to the panel. */
    struct LearnOverlay final : juce::Component
    {
        explicit LearnOverlay (PanelView& o) : owner (o) { setInterceptsMouseClicks (true, false); }
        bool hitTest (int x, int y) override;
        void mouseDown (const juce::MouseEvent&) override;
        void paint (juce::Graphics&) override;
        PanelView& owner;
    };
    struct Learnable { juce::Rectangle<float> area; bool round; juce::String target; };
    std::vector<Learnable> learnables() const;
    void showLearnMenu (const juce::String& target);
    void showDisplayMenu();
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String learnTargetAt (juce::Point<int>) const;
    static juce::String knobTarget (int knob) { return "knob" + juce::String (knob + 1); }
    juce::String faderTarget (int fader) const;
    void showKnobMenu (int knob);
    void showFaderMenu (int fader);
    LearnOverlay learnOverlay { *this };
    int lastLearnChanges = -1;

    ElixirProcessor& processor;
    PanelModel& model;
    PanelState& st;

    panel::Display display;
    std::array<panel::Knob, 4> knobs;
    panel::Encoder encoder;
    std::array<panel::RoundButton, 8> selects;
    std::array<panel::RoundButton, 4> modes;
    std::array<panel::RoundButton, 7> voices;
    std::array<panel::Fader, 7> faders;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 7> faderAttachments;
    panel::FaderLook faderLook;
    panel::RoundButton shift { "SHIFT" }, copy { "COPY" }, rec { "REC" }, play { "PLAY" };
    std::array<panel::RoundButton, 16> steps;
    std::array<panel::RoundButton, 4> bars;
    std::array<panel::FnButton, 8> fns;     // KIT, MORPH, SONG, PROJECT, CONFIG, LAST STEP, FX, PATTERN
    static constexpr int kFnSteps[8] = { 8, 9, 10, 11, 12, 14, 15, 16 };

    std::array<float, 4> knobAccum {};
    bool blink = false;
    int blinkCounter = 0;
    int lastRecorded = 0;

    juce::Rectangle<int> selectCaption, modeCaption, volumeCaption, voiceCaption, seqCaption, barCaption,
                         fadersWell, bottomLine, encoderLabel, barStrip, fnCaption;
};
