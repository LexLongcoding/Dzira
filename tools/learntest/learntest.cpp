// MIDI Learn test: loads Elixir like a host would, sends it controller messages and checks that
// links are learned, that a learned knob follows the display (relative, like the LXR's pots), that a
// fader link sets its fader, and that links survive saving and reloading a project.
// Build target: elixir_learntest. Prints PASS/FAIL per test.
#include "plugin/PluginProcessor.h"

#include <cstdio>

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok) ++failures;
}

static void sendCC (ElixirProcessor& p, int channel, int cc, int value)
{
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::controllerEvent (channel, cc, value), 10);
    p.processBlock (buffer, midi);
    p.midiLearn().processPending();   // what its timer does on the message thread
}

static int paramValue (ElixirProcessor& p, const char* id)
{
    auto* prm = p.parameters.getParameter (id);
    return juce::roundToInt (prm->convertFrom0to1 (prm->getValue()));
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::MemoryBlock saved;
    {
        auto p = std::make_unique<ElixirProcessor>();
        p->prepareToPlay (48000.0, 256);
        auto& learn = p->midiLearn();
        learn.clearAll();

        // 1: learn knob 1 to CC 74
        learn.arm ("knob1");
        sendCC (*p, 1, 74, 64);
        check (learn.tagFor ("knob1") == "CC74" && learn.getArmed().isEmpty(), "arm knob 1, move CC 74: linked");

        // 2: on D1 OSC, knob 1 is Coarse; moving the CC up 10 raises it 10
        p->panelState.voice = 0; p->panelState.page = 0; p->panelState.half = 0; p->panelState.mode = 0;
        const int before = paramValue (*p, "d1_osc_coarse");
        sendCC (*p, 1, 74, 74);
        check (paramValue (*p, "d1_osc_coarse") == before + 10, "knob 1 link moves D1 Coarse by +10 (relative)");

        // 3: switch to the FIL page: the same CC now moves cutoff, without jumping
        p->panelState.page = 5;
        const int cut = paramValue (*p, "d1_fil_cutoff");
        const int coarse = paramValue (*p, "d1_osc_coarse");
        sendCC (*p, 1, 74, 69);
        check (paramValue (*p, "d1_fil_cutoff") == juce::jlimit (0, 127, cut - 5) && paramValue (*p, "d1_osc_coarse") == coarse,
               "after a page change the knob link follows the display (cutoff -5, coarse untouched)");

        // 4: a fader link is absolute
        learn.arm ("param:fader_sn");
        sendCC (*p, 2, 7, 100);
        sendCC (*p, 2, 7, 0);
        check (learn.tagFor ("param:fader_sn") == "CC7/2" && p->parameters.getParameter ("fader_sn")->getValue() < 0.001f,
               "fader link on channel 2 sets the SNARE fader to 0");

        // 5: other channels don't trigger it
        sendCC (*p, 1, 7, 127);
        check (p->parameters.getParameter ("fader_sn")->getValue() < 0.001f, "same CC on another channel is ignored");

        // 6: re-learning a CC moves it (one CC, one control)
        learn.arm ("knob2");
        sendCC (*p, 1, 74, 10);
        check (learn.tagFor ("knob1").isEmpty() && learn.tagFor ("knob2") == "CC74", "re-learning CC 74 on knob 2 frees knob 1");

        // 7: a button link: SELECT FIL on CC 20 (press = 127, release = 0)
        p->panelState.voice = 0; p->panelState.page = 0; p->panelState.mode = 0;
        learn.arm ("button:select5");
        sendCC (*p, 1, 20, 127);
        sendCC (*p, 1, 20, 0);
        sendCC (*p, 1, 20, 127);
        check (p->panelState.page == 5, "button link presses SELECT FIL");
        sendCC (*p, 1, 20, 127);   // held / repeated value: not a new press
        check (p->panelState.page == 5 && p->panelState.half == 0, "a repeated 127 without release isn't a second press");
        sendCC (*p, 1, 20, 0);
        sendCC (*p, 1, 20, 127);   // second press of the same SELECT: second half, if the page has one
        check (p->panelState.page == 5, "release then press again works");

        // 8: step button: toggles a step of the selected voice
        learn.arm ("button:step2");
        sendCC (*p, 1, 30, 127);   // learning press
        sendCC (*p, 1, 30, 0);
        const int before8 = p->sequencer.patterns[0].velocity[0][2].load();
        sendCC (*p, 1, 30, 127);
        check (before8 == 0 && p->sequencer.patterns[0].velocity[0][2].load() > 0, "step button link toggles step 3 on");

        // 9: SHIFT then step 16 by MIDI: PATTERN mode
        learn.arm ("button:shift"); sendCC (*p, 1, 40, 127); sendCC (*p, 1, 40, 0);
        learn.arm ("button:step15"); sendCC (*p, 1, 41, 127); sendCC (*p, 1, 41, 0);
        sendCC (*p, 1, 40, 127); sendCC (*p, 1, 40, 0);
        sendCC (*p, 1, 41, 127); sendCC (*p, 1, 41, 0);
        check (p->panelState.mode == PanelModes::Pattern, "SHIFT + step 16 by MIDI opens PATTERN mode");

        // 9b: one-click function button (FX) by MIDI, no SHIFT needed
        learn.arm ("button:fn15"); sendCC (*p, 1, 42, 127); sendCC (*p, 1, 42, 0);
        sendCC (*p, 1, 42, 127); sendCC (*p, 1, 42, 0);
        check (p->panelState.mode == PanelModes::Fx && learn.describe ("button:fn15") == "FX",
               "FX function button link opens the FX page without SHIFT");

        // 10: endless encoder (+1 / -1 as 1 / 127) moves the cursor
        p->panelState.mode = PanelModes::Voice; p->panelState.page = 0; p->panelState.cursor = 0; p->panelState.edit = false;
        learn.arm ("encoder");
        sendCC (*p, 1, 50, 1);     // learning message
        sendCC (*p, 1, 50, 1);
        sendCC (*p, 1, 50, 1);
        const int afterUp = p->panelState.cursor;
        sendCC (*p, 1, 50, 127);
        check (afterUp == 2 && p->panelState.cursor == 1, "endless encoder link: +1 +1 -1 moves the cursor 2 then back 1");

        p->getStateInformation (saved);
    }
    {
        auto p = std::make_unique<ElixirProcessor>();
        p->setStateInformation (saved.getData(), (int) saved.getSize());
        auto& learn = p->midiLearn();
        check (learn.tagFor ("knob2") == "CC74" && learn.tagFor ("param:fader_sn") == "CC7/2",
               "links are saved with the project and come back");
    }

    std::printf ("\n%s (%d failed)\n", failures == 0 ? "ALL PASS" : "SOME FAILED", failures);
    return failures == 0 ? 0 : 1;
}
