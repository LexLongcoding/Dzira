// PANEL view: the LXR-02's front panel and workflow.
//  - VOICE mode: the voice buttons pick a voice, the 8 SELECT buttons pick a page (press again for its
//    second 4 parameters), the 4 knobs edit what the display shows. The ENCODER moves the cursor through
//    the parameters; click it to edit the one under the cursor with the encoder. The 16 step buttons
//    show and toggle the voice's steps in the chosen BAR.
//  - Press VOICE again for STEP mode: step buttons pick a step, knobs edit its velocity / probability.
//  - PERF mode: tempo, sample rate and swing on the knobs; voice buttons mute and unmute.
//  - SHIFT (click to latch) + step 12 CONFIG, 14 LAST STEP, 16 PATTERN; SHIFT + voice = mute;
//    SHIFT + COPY = CLEAR. COPY then a source and a target. REC records played notes. PLAY runs
//    Elixir's own clock when the DAW is stopped.
#pragma once

#include "ui/PanelControls.h"
#include "engine/FirmwareParams.h"
#include "plugin/PluginProcessor.h"
#include <map>

struct MenuEntry
{
    int par;                    // firmware parameter number, -1 = empty slot
    const char* shortName;
    const char* category;
    const char* longName;
    int dtype;                  // firmware display type
};

class PanelView final : public juce::Component, private juce::Timer
{
public:
    enum Mode { Voice, Step, Perf, Load, Save, Pattern, LastStep, LastStepAll, Config, Clear, NotYet };

    explicit PanelView (ElixirProcessor&);
    ~PanelView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // ---- what a knob / cursor slot controls
    struct Target
    {
        enum Kind { None, Param, LfoVoice, LfoDest, TrackLength, TrackNote, Channel, NotAvailable,
                    StepVelocity, StepProbability, Tempo, Sync, Source, Swing, Info } kind = None;
        juce::RangedAudioParameter* param = nullptr;
        int voice = 0;          // engine voice 0-5 (LfoVoice / LfoDest)
        int track = 0;          // sequencer track 0-6
        juce::String label;     // short name on the display
        juce::String longName;  // shown in edit mode
        int dtype = 1;
    };

    void timerCallback() override;
    void refresh();
    void updateDisplay();
    void updateLights();

    std::array<Target, 8> currentTargets() const;
    Target targetFor (const MenuEntry&) const;
    int valueOf (const Target&) const;
    void rangeOf (const Target&, int& lo, int& hi) const;
    juce::String textOf (const Target&) const;
    void setValue (const Target&, int value);
    void nudge (const Target&, int delta);
    void beginGesture (const Target&);
    void endGesture (const Target&);

    bool pageHasSecondHalf (int page) const;
    void moveCursor (int inc);
    int activeSlot() const;      // pattern slot shown (held key, else selected)
    elixir::Sequencer& seq() const;
    elixir::Pattern& pattern() const;

    // button handlers
    void selectPressed (int page);
    void modePressed (int mode);
    void voicePressed (int voice, const juce::ModifierKeys&);
    void stepPressed (int index, const juce::ModifierKeys&);
    void stepReleased (int index);
    void barPressed (int bar);
    void shiftPressed();
    void copyPressed();
    void executeClear();
    void markChanged();
    void showNotYet (const juce::String& what);

    ElixirProcessor& processor;
    ElixirProcessor::PanelState& st;

    panel::Display display;
    std::array<panel::Knob, 4> knobs;
    panel::Encoder encoder;
    std::array<panel::RoundButton, 8> selects;
    std::array<panel::RoundButton, 4> modes;
    std::array<panel::RoundButton, 7> voices;
    std::array<juce::Slider, 7> faders;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 7> faderAttachments;
    panel::FaderLook faderLook;
    panel::RoundButton shift { "SHIFT" }, copy { "COPY" }, rec { "REC" }, play { "PLAY" };
    std::array<panel::RoundButton, 16> steps;
    std::array<panel::RoundButton, 4> bars;

    std::map<int, juce::RangedAudioParameter*> paramByPar;
    juce::RangedAudioParameter* tempoParam = nullptr;
    juce::RangedAudioParameter* syncParam = nullptr;
    juce::RangedAudioParameter* sourceParam = nullptr;
    juce::RangedAudioParameter* srrParam = nullptr;
    std::array<juce::RangedAudioParameter*, 7> muteParams {};

    std::array<float, 4> knobAccum {};
    bool shiftOn = false;
    int copyStage = 0;            // 0 off, 1 waiting for source, 2 waiting for target
    int copySource = -1;
    int clearTarget = 0;          // 0 track, 1 pattern
    juce::String notYetText;
    int messageTimer = 0;
    juce::String flash;           // short message on the display (e.g. "COPIED")
    bool blink = false;
    int blinkCounter = 0;
    int lastRecorded = 0;

    juce::Rectangle<int> selectCaption, modeCaption, volumeCaption, voiceCaption, seqCaption, barCaption,
                         fadersWell, bottomLine, encoderLabel, barStrip;
};
