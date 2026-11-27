// MIDI Learn: link a controller's CC to a PANEL knob or fader.
//  - "knob1".."knob4": the CC works like the LXR's own pots. It controls whatever the display shows
//    and moves it relatively (by how far you turn), so nothing jumps when you change page.
//  - "param:<id>": the CC sets one parameter directly (faders, or a knob locked to one parameter).
//  - "button:<id>": a press (CC going up past 64) presses that PANEL button: select0-7, mode0-3,
//    voice0-6, step0-15, bar0-3, shift, copy, rec, play, encoderclick.
//  - "encoder": turns the ENCODER (endless encoders sending +n / -n, or an ordinary knob).
// CCs arrive on the audio thread and go through a lock-free queue; they are applied on the message
// thread, so the host records them as automation and they work with the plugin window closed.
// Links are saved with the project and can be saved as the default for new instances.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <vector>

class ElixirProcessor;

class MidiLearn final : private juce::Timer
{
public:
    struct Link
    {
        int channel = 1;        // 1-16
        int cc = 0;
        juce::String target;    // "knob1".."knob4" or "param:<parameter id>"
    };

    explicit MidiLearn (ElixirProcessor&);
    ~MidiLearn() override;

    /** Audio thread: queue a controller message. */
    void pushFromAudio (const juce::MidiMessage&) noexcept;

    // message thread
    void setLearnMode (bool on);
    bool isLearnMode() const { return learnMode; }
    void arm (const juce::String& target) { armed = target; }
    juce::String getArmed() const { return armed; }
    void clear (const juce::String& target);
    void clearAll();
    juce::String tagFor (const juce::String& target) const;   // "CC74", "CC74/2" (channel 2), or empty
    juce::String describe (const juce::String& target) const;
    int getChangeCount() const { return changes; }

    juce::ValueTree toState() const;
    void fromState (const juce::ValueTree&);
    bool saveAsDefault() const;
    bool loadDefault();

    /** Apply queued CCs now (the timer does this 100 times a second; tests call it directly). */
    void processPending() { timerCallback(); }
    static juce::File defaultFile();

private:
    void timerCallback() override;
    void handle (int channel, int cc, int value);
    void pressButton (const juce::String& id);
    void changed();

    ElixirProcessor& processor;
    juce::AbstractFifo fifo { 1024 };
    std::array<uint32_t, 1024> queue {};

    mutable juce::CriticalSection lock;   // links (state save can come from another thread)
    std::vector<Link> links;
    bool learnMode = false;
    juce::String armed;
    std::map<int, int> lastValue;         // channel * 128 + cc -> last value
    std::map<juce::String, float> knobRemainder;
    int changes = 0;
};
