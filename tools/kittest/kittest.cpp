// Kit / preset / morph checks: LXR .SND files round-trip byte for byte, loading a kit sets the sound
// parameters, pattern sets and setups save and load, and morph blends towards the morph kit.
// Build target: elixir_kittest.
#include "plugin/PluginProcessor.h"

#include <cstdio>
#include <vector>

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

    // 9: FX bus end to end: D1 routed to the FX bus with a delay leaves echoes after the kick
    {
        auto tailEnergy = [] (ElixirProcessor& q, int blocks, int fromBlock, juce::AudioBuffer<float>* aux = nullptr)
        {
            double e = 0.0, eAux = 0.0;
            for (int b = 0; b < blocks; ++b)
            {
                const int ch = q.getTotalNumOutputChannels();
                juce::AudioBuffer<float> buffer (ch, 512);
                buffer.clear();
                juce::MidiBuffer midi;
                if (b == 0) midi.addEvent (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 127), 0);
                q.processBlock (buffer, midi);
                if (b >= fromBlock)
                    for (int i = 0; i < 512; ++i)
                    {
                        e += buffer.getSample (0, i) * (double) buffer.getSample (0, i);
                        if (ch >= 4) eAux += buffer.getSample (2, i) * (double) buffer.getSample (2, i);
                    }
            }
            if (aux != nullptr) aux->setSample (0, 0, (float) eAux);
            return e;
        };

        auto dry = std::make_unique<ElixirProcessor>();
        dry->prepareToPlay (44100.0, 512);
        set (*dry, "d1_aeg_decay", 20.0f);
        const double dryTail = tailEnergy (*dry, 60, 20);

        auto wet = std::make_unique<ElixirProcessor>();
        wet->prepareToPlay (44100.0, 512);
        set (*wet, "d1_aeg_decay", 20.0f);
        set (*wet, "d1_mix_out", 6.0f);          // FX bus
        set (*wet, "fx_type", 4.0f);             // delay
        set (*wet, "fx_drywet", 60.0f);
        set (*wet, "fx_p1", 60.0f);              // time
        set (*wet, "fx_p2", 90.0f);              // range
        set (*wet, "fx_p3", 110.0f);             // tone
        set (*wet, "fx_p4", 80.0f);              // feedback
        const double wetTail = tailEnergy (*wet, 60, 20);
        std::printf ("  tail energy after the kick: dry %.4f, through the delay %.4f\n", dryTail, wetTail);
        check (wetTail > 20.0 * dryTail + 1.0e-6, "D1 through the FX bus delay leaves echoes");

        // 10: St2 with the second output off plays on the main output; switched on, it moves there
        auto st2 = std::make_unique<ElixirProcessor>();
        set (*st2, "d1_mix_out", 1.0f);          // St2
        st2->prepareToPlay (44100.0, 512);
        const double mainWhenOff = tailEnergy (*st2, 20, 0);

        auto st2b = std::make_unique<ElixirProcessor>();
        auto layout = st2b->getBusesLayout();
        layout.outputBuses.getReference (1) = juce::AudioChannelSet::stereo();
        const bool layoutOk = st2b->setBusesLayout (layout);
        set (*st2b, "d1_mix_out", 1.0f);
        st2b->prepareToPlay (44100.0, 512);
        juce::AudioBuffer<float> auxE (1, 1);
        const double mainWhenOn = tailEnergy (*st2b, 20, 0, &auxE);
        std::printf ("  St2 voice: main %.3f (out 2 off) | main %.3f, out 2 %.3f (out 2 on)\n", mainWhenOff, mainWhenOn, auxE.getSample (0, 0));
        check (layoutOk && mainWhenOff > 1.0 && mainWhenOn < 1.0e-6 && auxE.getSample (0, 0) > 1.0,
               "St2 falls back to the main output when Out 2 is off, and plays on Out 2 when it's on");
    }

    {
        // owner bug: coming from MIX 2/2 (knobs on slots 5-8), SAVE's knobs pointed at empty slots
        auto pk = std::make_unique<ElixirProcessor>();
        auto& m = pk->panelModel();
        bool onSecondHalf = true, knobsUsable = true;
        for (int mode : { 3, 2 })
        {
            m.modePressed (0);  // VOICE (leaves SAVE/LOAD, so the next press enters the mode)
            if (pk->panelState.mode != PanelModes::Voice) m.modePressed (0);
            m.selectPressed (7);
            if (pk->panelState.half == 0) m.selectPressed (7);    // MIX again: second half (OUT, LEN, ...)
            onSecondHalf = onSecondHalf && pk->panelState.half == 1;
            m.modePressed (mode);
            int lo = 0, hi = 0;
            m.rangeOf (m.knobTarget (0), lo, hi);
            knobsUsable = knobsUsable && hi > lo && m.knobTarget (0).kind == PanelModes::Target::FileKind;
            if (mode == 3)
                knobsUsable = knobsUsable && m.knobTarget (2).kind == PanelModes::Target::SaveChar;
        }
        check (onSecondHalf && knobsUsable, "LOAD/SAVE knobs work after coming from a page's second half");
    }

    {
        // owner bug: CY's MOD page DST could pick another voice's parameter ("D1 Coarse"), so cymbal
        // hits changed D1. Like the firmware's menu, DST only offers Off + the voice's own targets...
        auto pk = std::make_unique<ElixirProcessor>();
        auto& m = pk->panelModel();
        m.voicePressed (4);     // CY
        m.selectPressed (2);    // MOD
        PanelModes::Target dst;
        for (int slot = 0; slot < 8; ++slot)
            if (m.currentTargets()[(size_t) slot].kind == PanelModes::Target::VeloDest)
                dst = m.currentTargets()[(size_t) slot];
        bool ownOnly = dst.kind == PanelModes::Target::VeloDest;
        int lo = 0, hi = 0;
        m.rangeOf (dst, lo, hi);
        for (int v = 0; v <= hi && ownOnly; ++v)
        {
            m.setValue (dst, v);
            const int idx = value (*pk, "cy_mod_velo_dest");
            ownOnly = (v == 0 && idx == 0) || (v > 0 && elixir::fwp::kModTargets[idx].voice == 4);
        }
        check (ownOnly && hi > 10, "CY's velocity DST only offers Off and CY's own parameters");

        // ...and the engine ignores a cross-voice target (old projects, automation)
        auto render = [] (float cyDest)
        {
            auto q = std::make_unique<ElixirProcessor>();
            set (*q, "cy_mod_velo_dest", cyDest);
            set (*q, "cy_mod_velo_amount", 127.0f);
            set (*q, "cy_mix_out", 1.0f);       // CY on St2 (falls back to main): keep it, D1 is what we compare
            q->prepareToPlay (44100.0, 512);
            std::vector<float> out;
            for (int b = 0; b < 20; ++b)
            {
                juce::AudioBuffer<float> buffer (2, 512);
                buffer.clear();
                juce::MidiBuffer midi;
                if (b == 0)
                {
                    midi.addEvent (juce::MidiMessage::noteOn (10, 39, (juce::uint8) 127), 0);   // CY first
                    midi.addEvent (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 127), 0);   // then D1
                }
                q->processBlock (buffer, midi);
                out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 512);
            }
            return out;
        };
        check (render (0.0f) == render (2.0f), "a CY velocity target on D1 (\"D1 Coarse\") doesn't change D1");
    }

    {
        // roll + shift are saved with the project and copied with a pattern
        auto ra = std::make_unique<ElixirProcessor>();
        ra->sequencer.patterns[2].velocity[4][9] = 100;
        ra->sequencer.patterns[2].roll[4][9] = 4;      // x6
        ra->sequencer.patterns[2].shift[4][9] = -5;
        ra->sequencer.patterns[2].shift[0][63] = 7;
        ra->sequencer.patterns[2].swing[3] = false;
        juce::MemoryBlock mb;
        ra->getStateInformation (mb);
        auto rb = std::make_unique<ElixirProcessor>();
        rb->setStateInformation (mb.getData(), (int) mb.getSize());
        auto& q = rb->sequencer.patterns[2];
        rb->sequencer.patterns[5].copyFrom (q);
        check (q.roll[4][9].load() == 4 && q.shift[4][9].load() == -5 && q.shift[0][63].load() == 7
                   && q.roll[0][0].load() == 0 && rb->sequencer.patterns[5].roll[4][9].load() == 4
                   && ! q.swing[3].load() && q.swing[2].load() && ! rb->sequencer.patterns[5].swing[3].load()
                   && rb->sequencer.patterns[7].swing[3].load(),
               "step roll / shift and per-line swing are saved with the project and copied with the pattern");
    }

    {
        // the song and song mode are saved with the project
        auto sa = std::make_unique<ElixirProcessor>();
        sa->sequencer.song[0] = 3; sa->sequencer.song[1] = 3; sa->sequencer.song[2] = 7;
        sa->sequencer.song[3] = elixir::kSongLoop;
        sa->sequencer.songMode = true;
        juce::MemoryBlock mb;
        sa->getStateInformation (mb);
        auto sb = std::make_unique<ElixirProcessor>();
        sb->setStateInformation (mb.getData(), (int) mb.getSize());
        auto& sq = sb->sequencer;
        check (sq.songMode.load() && sq.song[0].load() == 3 && sq.song[2].load() == 7 && sq.song[3].load() == elixir::kSongLoop
                   && sq.song[4].load() == elixir::kSongEnd && sq.songEnd() == 3,
               "the song list and song mode are saved with the project");
    }

    {
        // parameter locks: D1 steps 1 and 5 on, step 1 locks Coarse to 127. Step 1 sounds different from
        // the same pattern without the lock; step 5 (no lock) sounds the same in both (the lock is undone)
        auto play = [] (bool lock, PanelModel** modelOut = nullptr)
        {
            auto q = std::make_unique<ElixirProcessor>();
            set (*q, "d1_aeg_decay", 20.0f);
            auto& pp = q->sequencer.patterns[0];
            pp.velocity[0][0] = 100;
            pp.velocity[0][4] = 100;
            if (lock) { pp.lockTarget[0][0][0] = 2; pp.lockValue[0][0][0] = 127; }   // kModTargets[2] = D1 Coarse
            q->prepareToPlay (44100.0, 441);
            q->playRequested = true;                     // Dzira's own clock, 120 BPM
            std::vector<float> out;
            for (int b = 0; b < 70; ++b)                 // ~0.7 s: steps 1-6
            {
                juce::AudioBuffer<float> buffer (2, 441);
                buffer.clear();
                juce::MidiBuffer midi;
                q->processBlock (buffer, midi);
                out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 441);
            }
            juce::ignoreUnused (modelOut);
            return out;
        };
        const auto plain = play (false), locked = play (true);
        const int stepLen = 5512;                         // a 16th at 120 BPM, 44.1 kHz
        double diffStep1 = 0.0, diffStep5 = 0.0;
        for (int i = 0; i < 2000; ++i)
        {
            diffStep1 += std::abs (plain[(size_t) i] - locked[(size_t) i]);
            diffStep5 += std::abs (plain[(size_t) (4 * stepLen + 50 + i)] - locked[(size_t) (4 * stepLen + 50 + i)]);
        }
        std::printf ("  lock test: difference on step 1 %.3f, on step 5 %.6f\n", diffStep1, diffStep5);
        check (diffStep1 > 1.0 && diffStep5 < 1.0e-3, "a parameter lock changes its step and is undone on the next step");

        // the PANEL's STEP page 2/2 writes locks; picking a parameter starts from its current value
        auto pk = std::make_unique<ElixirProcessor>();
        auto& m = pk->panelModel();
        set (*pk, "d1_osc_coarse", 40.0f);
        m.voicePressed (0);
        m.modePressed (0);          // VOICE again: STEP mode
        if (pk->panelState.mode != PanelModes::Step) m.modePressed (0);
        m.stepPressed (6, false);   // step 7
        m.stepPressed (6, false);   // again: 2/2 (locks)
        const auto t = m.currentTargets();
        const bool layout = pk->panelState.half == 1 && t[4].kind == PanelModes::Target::StepLockDest
                            && t[5].kind == PanelModes::Target::StepLockVal;
        m.setValue (t[4], 1);       // first D1 parameter (Coarse)
        const int startValue = pk->sequencer.patterns[0].lockValue[0][6][0].load();
        m.setValue (t[5], 100);
        juce::MemoryBlock mb;
        pk->getStateInformation (mb);
        auto pr = std::make_unique<ElixirProcessor>();
        pr->setStateInformation (mb.getData(), (int) mb.getSize());
        const auto& lp = pr->sequencer.patterns[0];
        check (layout && startValue == value (*pk, "d1_osc_coarse") && lp.lockTarget[0][6][0].load() == 2
                   && lp.lockValue[0][6][0].load() == 100 && lp.lockTarget[0][6][1].load() == 0,
               "STEP page 2/2 sets a lock (starting at the knob's value), saved with the project");
    }

    {
        // multi-out: with the "Snare" output on, the snare plays only there; the kick stays on the main
        // output. Checked at 44.1 kHz (engine runs natively) and 48 kHz (resampled).
        bool ok = true;
        for (double rate : { 44100.0, 48000.0 })
        {
            auto q = std::make_unique<ElixirProcessor>();
            auto layout = q->getBusesLayout();
            const bool hasBuses = layout.outputBuses.size() == 8;
            if (hasBuses)
                layout.outputBuses.getReference (5) = juce::AudioChannelSet::stereo();   // "Snare"
            const bool layoutOk = hasBuses && q->setBusesLayout (layout);
            q->prepareToPlay (rate, 512);
            const int ch = q->getTotalNumOutputChannels();
            const int snareCh = q->getChannelIndexInProcessBlockBuffer (false, 5, 0);
            double mainKick = 0, mainSnare = 0, ownSnare = 0, ownKick = 0;
            for (int part = 0; part < 2; ++part)        // part 0: kick only, part 1: snare only
                for (int blk = 0; blk < 30; ++blk)
                {
                    juce::AudioBuffer<float> buffer (ch, 512);
                    buffer.clear();
                    juce::MidiBuffer midi;
                    if (blk == 0) midi.addEvent (juce::MidiMessage::noteOn (10, part == 0 ? 36 : 38, (juce::uint8) 127), 0);
                    q->processBlock (buffer, midi);
                    for (int i = 0; i < 512; ++i)
                    {
                        const double m = buffer.getSample (0, i), own = snareCh < ch ? buffer.getSample (snareCh, i) : 0.0;
                        (part == 0 ? mainKick : mainSnare) += m * m;
                        (part == 0 ? ownKick : ownSnare) += own * own;
                    }
                }
            std::printf ("  multi-out at %.0f Hz: kick main %.2f own %.4f | snare main %.4f own %.2f\n", rate, mainKick, ownKick, mainSnare, ownSnare);
            ok = ok && layoutOk && mainKick > 1.0 && ownKick < 1.0e-6 && mainSnare < 1.0e-6 && ownSnare > 1.0;
        }
        check (ok, "multi-out: a voice with its own output switched on plays only there (44.1 and 48 kHz)");
    }

    {
        // RELOAD (SHIFT+13 twice) puts the sound back to the kit as the project was opened
        auto rk = std::make_unique<ElixirProcessor>();
        set (*rk, "d2_osc_coarse", 30.0f);
        juce::MemoryBlock mb;
        rk->getStateInformation (mb);
        rk->setStateInformation (mb.getData(), (int) mb.getSize());   // "open the project"
        set (*rk, "d2_osc_coarse", 90.0f);                             // an edit
        auto& m = rk->panelModel();
        m.shiftPressed(); m.stepPressed (12, false);                   // SHIFT+13: asks
        const int afterFirst = value (*rk, "d2_osc_coarse");
        m.shiftPressed(); m.stepPressed (12, false);                   // again: reloads
        check (afterFirst == 90 && value (*rk, "d2_osc_coarse") == 30, "RELOAD asks once, then undoes sound edits since the kit was opened");
    }

    {
        // owner bug: SAVE's TYP knob was stuck on "kit" (morph can't be saved and bounced back to kit)
        auto sv = std::make_unique<ElixirProcessor>();
        auto& m = sv->panelModel();
        m.modePressed (3);   // SAVE
        const auto typ = m.knobTarget (0);
        int seen[6];
        const int moves[6] = { 1, 1, 1, -1, -1, -1 };
        for (int i = 0; i < 6; ++i) { m.nudge (typ, moves[i]); seen[i] = m.fileKind; }
        check (seen[0] == 2 && seen[1] == 3 && seen[2] == 3 && seen[3] == 2 && seen[4] == 0 && seen[5] == 0
                   && m.saveName == sv->getKitName(),
               "SAVE's TYP knob turns kit > pat > setup and back, skipping morph");
    }

    {
        // starter content: 8 kits + 8 pattern sets are built in, copied once, and every one loads
        const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dzira-starter-test");
        base.deleteRecursively();
        ElixirProcessor::installFactoryContent (base);
        const auto kits = base.getChildFile ("Kits").findChildFiles (juce::File::findFiles, false, "*.SND");
        const auto pats = base.getChildFile ("Patterns").findChildFiles (juce::File::findFiles, false, "*.dzpat");
        bool loads = kits.size() == 8 && pats.size() == 8 && base.getChildFile (".starter-content-1").existsAsFile();
        for (const auto& f : kits)
        {
            auto q = std::make_unique<ElixirProcessor>();
            loads = loads && q->loadFile (ElixirProcessor::FileKind::Kit, f) && q->getKitName() == f.getFileNameWithoutExtension();
        }
        for (const auto& f : pats)
        {
            auto q = std::make_unique<ElixirProcessor>();
            loads = loads && q->loadFile (ElixirProcessor::FileKind::Patterns, f);
            int used = 0;
            for (const auto& pt : q->sequencer.patterns) used += pt.isEmpty() ? 0 : 1;
            loads = loads && used == 4 && q->sequencer.songEnd() == 8 && q->sequencer.song[8].load() == elixir::kSongLoop;
            if (! loads) std::printf ("  %s: %d patterns, song end %d\n", f.getFileName().toRawUTF8(), used, q->sequencer.songEnd());
        }
        std::printf ("  starter content: %d kits, %d pattern sets\n", kits.size(), pats.size());
        check (loads, "the starter kits and pattern sets install and all load (4 patterns + a looping song each)");
        base.deleteRecursively();
    }

    dir.deleteRecursively();
    std::printf ("\n%s (%d failed)\n", failures == 0 ? "ALL PASS" : "SOME FAILED", failures);
    return failures == 0 ? 0 : 1;
}
