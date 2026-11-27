// Kit / preset / morph checks: LXR .SND files round-trip byte for byte, loading a kit sets the sound
// parameters, pattern sets and setups save and load, and morph blends towards the morph kit.
// Build target: elixir_kittest.
#include "plugin/PluginProcessor.h"

#include <cstdio>

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok) ++failures;
}

static int value (ElixirProcessor& p, const char* id)
{
    auto* prm = p.parameters.getParameter (id);
    return juce::roundToInt (prm->convertFrom0to1 (prm->getValue()));
}

static void set (ElixirProcessor& p, const char* id, float v)
{
    auto* prm = p.parameters.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

static double renderEnergy (ElixirProcessor& p)
{
    double e = 0.0;
    for (int b = 0; b < 40; ++b)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        buffer.clear();
        juce::MidiBuffer midi;
        if (b == 0)
            midi.addEvent (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 127), 0);
        p.processBlock (buffer, midi);
        for (int i = 0; i < 512; ++i)
            e += buffer.getSample (0, i) * (double) buffer.getSample (0, i);
    }
    return e;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("elixir_kittest");
    dir.deleteRecursively();
    dir.createDirectory();

    auto p = std::make_unique<ElixirProcessor>();
    p->prepareToPlay (44100.0, 512);

    // 1: save a kit as .SND, change things, load it back
    set (*p, "d1_osc_coarse", 99.0f);
    set (*p, "sn_fil_type", 3.0f);
    set (*p, "d2_lfo_target", 20.0f);
    const auto snd = dir.getChildFile ("TESTKIT.SND");
    check (p->saveFile (ElixirProcessor::FileKind::Kit, snd, "TESTKIT") && snd.getSize() == 8 + 247,
           "kit saves as an LXR .SND file (8-byte name + 247 parameters)");
    set (*p, "d1_osc_coarse", 10.0f);
    set (*p, "sn_fil_type", 0.0f);
    set (*p, "d2_lfo_target", 0.0f);
    check (p->loadFile (ElixirProcessor::FileKind::Kit, snd) && value (*p, "d1_osc_coarse") == 99
               && value (*p, "sn_fil_type") == 3 && value (*p, "d2_lfo_target") == 20 && p->getKitName() == "TESTKIT",
           "loading the kit brings back its sound parameters and name");

    // 2: byte-exact round trip
    ElixirProcessor::Kit a, b;
    ElixirProcessor::readSnd (snd, a);
    const auto snd2 = dir.getChildFile ("COPY.SND");
    ElixirProcessor::writeSnd (snd2, a);
    ElixirProcessor::readSnd (snd2, b);
    check (a.values == b.values && snd.loadFileAsString() == snd2.loadFileAsString(), ".SND read/write round trip is byte for byte");

    // 3: the LFO voice byte the LXR expects (1-6) is written from the target
    check (a.values[elixir::fwp::PAR_VOICE_LFO2] == 1 + elixir::fwp::kModTargets[20].voice,
           "LFO target voice byte is written the way the LXR stores it");

    // 4: a short (older) file loads, missing parameters become 0 like the firmware
    juce::MemoryBlock shortFile ("OLDKIT  ", 8);
    for (int i = 0; i < 100; ++i) { const uint8_t v = 64; shortFile.append (&v, 1); }
    const auto old = dir.getChildFile ("OLD.SND");
    old.replaceWithData (shortFile.getData(), shortFile.getSize());
    ElixirProcessor::Kit o;
    check (ElixirProcessor::readSnd (old, o) && o.name == "OLDKIT" && o.values[50] == 64 && o.values[200] == 0,
           "short kit files load (missing parameters = 0, like the firmware)");

    // 5: pattern sets
    p->sequencer.patterns[3].velocity[2][5] = 111;
    p->sequencer.patterns[3].length[2] = 12;
    const auto pat = dir.getChildFile ("SET.elxpat");
    p->saveFile (ElixirProcessor::FileKind::Patterns, pat, "SET");
    p->sequencer.patterns[3].clear();
    check (p->loadFile (ElixirProcessor::FileKind::Patterns, pat) && p->sequencer.patterns[3].velocity[2][5].load() == 111
               && p->sequencer.patterns[3].length[2].load() == 12,
           "pattern set saves and loads");

    // 6: whole setup
    p->assignNote (0, 40);
    const auto setup = dir.getChildFile ("ALL.elixir");
    p->saveFile (ElixirProcessor::FileKind::Setup, setup, "ALL");
    p->assignNote (0, 36);
    set (*p, "d1_osc_coarse", 1.0f);
    check (p->loadFile (ElixirProcessor::FileKind::Setup, setup) && p->getTrackNote (0) == 40 && value (*p, "d1_osc_coarse") == 99,
           "setup (kit + patterns + note map) saves and loads");

    // 7: morph: a morph kit with a very different kick; XFD 0 = no change, 255 = sounds like the morph kit
    {
        auto q = std::make_unique<ElixirProcessor>();
        q->prepareToPlay (44100.0, 512);
        auto kitB = q->currentKit();
        kitB.values[elixir::fwp::PAR_VELOD1] = 2;      // very short kick
        kitB.values[elixir::fwp::PAR_VELOA1] = 0;
        q->setMorphKit (kitB);
        set (*q, elixir::kMorphId, 0.0f);
        const double e0 = renderEnergy (*q);

        auto r = std::make_unique<ElixirProcessor>();
        r->prepareToPlay (44100.0, 512);
        set (*r, "d1_aeg_decay", 2.0f);
        const double eB = renderEnergy (*r);

        auto q2 = std::make_unique<ElixirProcessor>();
        q2->prepareToPlay (44100.0, 512);
        q2->setMorphKit (kitB);
        set (*q2, elixir::kMorphId, 255.0f);
        const double e255 = renderEnergy (*q2);
        std::printf ("  kick energy: XFD 0 %.2f, XFD 255 %.2f, morph kit itself %.2f\n", e0, e255, eB);
        check (std::abs (e255 - eB) < 0.05 * eB && e0 > 2.0 * eB, "morph at 255 sounds like the morph kit, at 0 like the kit");

        // 8: the morph kit is saved with the project
        juce::MemoryBlock state;
        q2->getStateInformation (state);
        auto q3 = std::make_unique<ElixirProcessor>();
        q3->setStateInformation (state.getData(), (int) state.getSize());
        check (q3->hasMorph(), "morph kit is saved with the project");
    }

    dir.deleteRecursively();
    std::printf ("\n%s (%d failed)\n", failures == 0 ? "ALL PASS" : "SOME FAILED", failures);
    return failures == 0 ? 0 : 1;
}
