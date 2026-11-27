#include "plugin/PluginProcessor.h"
#include "ui/PanelView.h"

namespace
{

    const char* const kVoiceShort[] = { "D1", "D2", "D3", "SN", "CY", "CH", "OH" };
    const char* const kVoiceLong[] = { "DRUM 1", "DRUM 2", "DRUM 3", "SNARE", "CYM/CLAP", "HH CLOSED", "HH OPEN" };
    const char* const kPageNames[] = { "OSC", "AEG", "MOD", "FM", "CLICK", "FIL", "LFO", "MIX" };
    const char* const kModeNames[] = { "VOICE", "PERF", "LOAD", "SAVE" };
    const char* const kFaderLabels[] = { "DRUM 1", "DRUM 2", "DRUM 3", "SNARE", "CYM/CL", "HIHAT", "MAIN" };


}

PanelView::PanelView (ElixirProcessor& p) : processor (p), model (p.panelModel()), st (p.panelState)
{
    addAndMakeVisible (display);

    for (int i = 0; i < 4; ++i)
    {
        auto& k = knobs[(size_t) i];
        addAndMakeVisible (k);
        k.onDragStart = [this, i]
        {
            knobAccum[(size_t) i] = 0.0f;
            const auto t = currentTargets();
            beginGesture (t[(size_t) (st.half * 4 + i)]);
            st.cursor = st.half * 4 + i;    // touching a knob moves the cursor to it, like the hardware
        };
        k.onDragEnd = [this, i] { endGesture (currentTargets()[(size_t) (st.half * 4 + i)]); };
        k.onDrag = [this, i] (float px)
        {
            const auto t = currentTargets()[(size_t) (st.half * 4 + i)];
            int lo = 0, hi = 0;
            rangeOf (t, lo, hi);
            if (hi <= lo) return;
            const float perStep = juce::jlimit (1.5f, 18.0f, 220.0f / (float) (hi - lo));
            knobs[(size_t) i].stepPixels = perStep;
            auto& acc = knobAccum[(size_t) i];
            acc += px;
            int steps = 0;
            while (acc >= perStep) { acc -= perStep; ++steps; }
            while (acc <= -perStep) { acc += perStep; --steps; }
            if (steps != 0)
            {
                hintIfUnrouted (st.half * 4 + i);
                nudge (t, steps);
                refresh();
            }
        };
        k.onReset = [this, i]
        {
            const auto t = currentTargets()[(size_t) (st.half * 4 + i)];
            if (t.kind == Target::Param && t.param != nullptr)
            {
                t.param->beginChangeGesture();
                t.param->setValueNotifyingHost (t.param->getDefaultValue());
                t.param->endChangeGesture();
                refresh();
            }
        };
    }

    addAndMakeVisible (encoder);
    encoder.onTurn = [this] (int dir)
    {
        if (st.mode == LastStep || st.mode == LastStepAll)
        {
            const int len = juce::jlimit (1, elixir::kSeqSteps, (int) pattern().length[st.voice].load() + dir);
            for (int t = 0; t < 7; ++t)
                if (st.mode == LastStepAll || t == st.voice)
                    pattern().length[t] = (uint8_t) len;
            markChanged();
        }
        else if (st.mode == Clear)
            clearTarget = juce::jlimit (0, 1, clearTarget + dir);
        else if (st.mode == Pattern)
            seq().selectedSlot = juce::jlimit (0, elixir::kPatternSlots - 1, seq().selectedSlot.load() + dir);
        else if (st.edit)
        {
            const auto t = currentTargets()[(size_t) st.cursor];
            hintIfUnrouted (st.cursor);
            beginGesture (t);
            nudge (t, dir);
            endGesture (t);
        }
        else
            moveCursor (dir);
        refresh();
    };
    encoder.onClick = [this]
    {
        if (st.mode == Clear)
            executeClear();
        else if (st.mode == Voice || st.mode == Step || st.mode == Perf || st.mode == Config)
            st.edit = ! st.edit;
        refresh();
    };

    for (int i = 0; i < 8; ++i)
    {
        auto& b = selects[(size_t) i];
        b.label = kPageNames[i];
        b.onPress = [this, i] (const juce::ModifierKeys&) { selectPressed (i); };
        addAndMakeVisible (b);
    }
    for (int i = 0; i < 4; ++i)
    {
        auto& b = modes[(size_t) i];
        b.label = kModeNames[i];
        b.onPress = [this, i] (const juce::ModifierKeys&) { modePressed (i); };
        addAndMakeVisible (b);
    }
    for (int i = 0; i < 7; ++i)
    {
        auto& b = voices[(size_t) i];
        b.label = kVoiceShort[i];
        b.onPress = [this, i] (const juce::ModifierKeys& m) { voicePressed (i, m); };
        addAndMakeVisible (b);

        auto& f = faders[(size_t) i];
        f.setSliderStyle (juce::Slider::LinearVertical);
        f.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        f.setLookAndFeel (&faderLook);
        f.setDoubleClickReturnValue (true, 1.0);
        f.setTooltip (juce::String (kFaderLabels[i]) + " volume");
        addAndMakeVisible (f);
        faderAttachments[(size_t) i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            p.parameters, elixir::kFaderIds[i], f);
    }

    shift.offColour = theme::text.withAlpha (0.92f);
    shift.offRing = juce::Colour (0xff8a8399);
    shift.onPress = [this] (const juce::ModifierKeys&) { shiftPressed(); };
    copy.onPress = [this] (const juce::ModifierKeys&) { copyPressed(); };
    copy.altLabel = "CLEAR";
    rec.litColour = theme::rec;
    rec.litRing = juce::Colour (0xffffb3c4);
    rec.offColour = juce::Colour (0xff3a1d28);
    rec.offRing = juce::Colour (0xff8a3a52);
    rec.labelColour = juce::Colour (0xffff9db5);
    rec.onPress = [this] (const juce::ModifierKeys&)
    {
        processor.recEnabled = ! processor.recEnabled.load();
        refresh();
    };
    play.litColour = theme::play;
    play.litRing = theme::playRing;
    play.onPress = [this] (const juce::ModifierKeys&)
    {
        processor.playRequested = ! processor.playRequested.load();
        refresh();
    };
    for (auto* b : { &shift, &copy, &rec, &play })
        addAndMakeVisible (*b);

    const std::map<int, const char*> alt { { 8, "KIT" }, { 10, "SONG" }, { 12, "CONFIG" }, { 14, "LAST STEP" }, { 16, "PATTERN" } };
    for (int i = 0; i < 16; ++i)
    {
        auto& b = steps[(size_t) i];
        b.diameter = 46.0f;
        b.number = juce::String (i + 1);
        if (auto it = alt.find (i + 1); it != alt.end())
            b.altLabel = it->second;
        b.onPress = [this, i] (const juce::ModifierKeys& m) { stepPressed (i, m); };
        b.onRelease = [this, i] { stepReleased (i); };
        addAndMakeVisible (b);
    }
    for (int i = 0; i < 4; ++i)
    {
        auto& b = bars[(size_t) i];
        b.diameter = 34.0f;
        b.numberBeside = true;
        b.number = juce::String (i + 1);
        b.onPress = [this, i] (const juce::ModifierKeys&) { barPressed (i); };
        addAndMakeVisible (b);
    }

    // tooltips for things a mouse user might not guess
    encoder.setTooltip ("ENCODER: turn (drag or mouse wheel) to move the cursor; click to edit the value under it.");
    shift.setTooltip ("SHIFT: click to latch, then press a step (12 CONFIG, 14 LAST STEP, 16 PATTERN), a voice (mute) or COPY (clear).");
    copy.setTooltip ("COPY: then press the source and the target (voices, steps, or patterns in PATTERN mode). SHIFT + COPY = CLEAR.");
    rec.setTooltip ("REC: notes you play while the sequencer runs are written into the pattern.");
    play.setTooltip ("PLAY: run the pattern without starting the DAW. The DAW's play/stop takes over.");

    for (int i = 0; i < 4; ++i)
        knobs[(size_t) i].onRightClick = [this, i] { showKnobMenu (i); };
    for (int i = 0; i < 7; ++i)
        faders[(size_t) i].onRightClick = [this, i] { showFaderMenu (i); };
    addChildComponent (learnOverlay);

    lastRecorded = processor.recordedHits.load();
    refresh();
    startTimerHz (30);
}

PanelView::~PanelView()
{
    for (auto& f : faders)
        f.setLookAndFeel (nullptr);
}

void PanelView::moveCursor (int inc)
{
    if (st.mode != Voice)
    {
        // single-page modes: move within the page's filled slots
        const auto t = currentTargets();
        int c = st.cursor;
        for (int n = 0; n < 8; ++n)
        {
            c = (c + inc + 8) % 8;
            if (t[(size_t) c].kind != Target::None) break;
        }
        st.cursor = c;
        st.half = c / 4;
        return;
    }

    // voice mode: like the firmware, the cursor runs through every parameter of the voice,
    // page by page (OSC 1-4, OSC 5-8, AEG ...), skipping empty slots
    std::vector<std::pair<int, int>> order;
    for (int p = 0; p < 8; ++p)
        for (int i = 0; i < 8; ++i)
            if (PanelModel::menuEntry (st.voice, p, i).par >= 0)
                order.push_back ({ p, i });
    if (order.empty()) return;
    int at = 0;
    for (size_t k = 0; k < order.size(); ++k)
        if (order[k].first == st.page && order[k].second == st.cursor)
            at = (int) k;
    at = juce::jlimit (0, (int) order.size() - 1, at + inc);
    st.page = order[(size_t) at].first;
    st.cursor = order[(size_t) at].second;
    st.half = st.cursor / 4;
}

// ---- buttons ------------------------------------------------------------------------------------

void PanelView::selectPressed (int page)
{
    if (st.mode != Voice)
    {
        st.mode = Voice;
        st.half = 0;
    }
    st.edit = false;
    if (page == st.page)
        st.half = (st.half == 0 && pageHasSecondHalf (page)) ? 1 : 0;   // same button again: other 4
    else
    {
        st.page = page;
        st.half = (st.half == 1 && pageHasSecondHalf (page)) ? 1 : 0;
    }
    st.cursor = st.half * 4;
    refresh();
}

void PanelView::modePressed (int mode)
{
    st.edit = false;
    copyStage = 0;
    switch (mode)
    {
        case 0:   // VOICE; pressed again: STEP mode
            st.mode = st.mode == Voice ? Step : Voice;
            st.half = 0;
            st.cursor = 0;
            break;
        case 1:
            st.mode = Perf;
            st.half = 0;
            st.cursor = 0;
            break;
        case 2:
            st.mode = Load;
            break;
        case 3:
            st.mode = Save;
            break;
        default: break;
    }
    refresh();
}

void PanelView::voicePressed (int voice, const juce::ModifierKeys&)
{
    // COPY: voice -> voice copies that track of the pattern
    if (copyStage > 0 && st.mode != Pattern)
    {
        if (copyStage == 1)
        {
            copySource = voice;
            copyStage = 2;
        }
        else
        {
            auto& p = pattern();
            for (int s = 0; s < elixir::kSeqSteps; ++s)
            {
                p.velocity[voice][s] = p.velocity[copySource][s].load();
                p.probability[voice][s] = p.probability[copySource][s].load();
            }
            p.length[voice] = p.length[copySource].load();
            copyStage = 0;
            flash = juce::String ("COPIED ") + kVoiceShort[copySource] + " > " + kVoiceShort[voice];
            messageTimer = 45;
            markChanged();
        }
        refresh();
        return;
    }

    // PERF mode, or SHIFT in the other modes: mute / unmute
    if (st.mode == Perf || shiftOn)
    {
        if (auto* m = model.muteParams[(size_t) voice])
        {
            m->beginChangeGesture();
            m->setValueNotifyingHost (m->getValue() > 0.5f ? 0.0f : 1.0f);
            m->endChangeGesture();
        }
        shiftOn = false;
        refresh();
        return;
    }

    st.voice = voice;
    st.edit = false;
    if (st.mode != Voice && st.mode != Step)
        st.mode = Voice;
    // keep the cursor on the same page slot if it exists for this voice
    if (PanelModel::menuEntry (voice, st.page, st.cursor).par < 0)
    {
        st.cursor = 0;
        st.half = 0;
    }
    // like the hardware, show the bar this track is playing in
    const int playing = seq().uiStep[(size_t) voice].load();
    if (playing >= 0)
        st.bar = playing / 16;
    refresh();
}

void PanelView::stepPressed (int index, const juce::ModifierKeys& mods)
{
    const int step = st.bar * 16 + index;

    if (shiftOn)
    {
        shiftOn = false;
        switch (index + 1)
        {
            case 8:  showNotYet ("KIT: kits arrive with presets (Milestone 7)."); break;
            case 10: showNotYet ("SONG: pattern chains aren't in Elixir yet."); break;
            case 12: st.mode = Config; st.cursor = 0; st.half = 0; st.edit = false; break;
            case 14: st.mode = st.mode == LastStep ? LastStepAll : LastStep; break;
            case 16: st.mode = Pattern; break;
            default: break;
        }
        refresh();
        return;
    }

    switch (st.mode)
    {
        case Pattern:
        {
            if (copyStage == 1) { copySource = index; copyStage = 2; break; }
            if (copyStage == 2)
            {
                auto& from = seq().patterns[(size_t) copySource];
                auto& to = seq().patterns[(size_t) index];
                for (int t = 0; t < elixir::kSeqTracks; ++t)
                {
                    for (int s = 0; s < elixir::kSeqSteps; ++s)
                    {
                        to.velocity[t][s] = from.velocity[t][s].load();
                        to.probability[t][s] = from.probability[t][s].load();
                    }
                    to.length[t] = from.length[t].load();
                }
                to.shuffle = from.shuffle.load();
                copyStage = 0;
                flash = "COPIED PATTERN " + juce::String (copySource + 1) + " > " + juce::String (index + 1);
                messageTimer = 45;
                markChanged();
                break;
            }
            if (mods.isPopupMenu())
            {
                const int owner = ElixirProcessor::slotOwner (index);
                juce::PopupMenu m;
                m.addSectionHeader ("Pattern " + juce::String (index + 1) + " trigger key: "
                                    + juce::String (processor.getTrackNote (owner)));
                m.addItem (1, "Learn trigger key (play it next)");
                m.addItem (2, "Reset all trigger keys (60-75)");
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&steps[(size_t) index]),
                                 [this, owner] (int r)
                                 {
                                     if (r == 1) processor.startLearn (owner);
                                     if (r == 2) processor.resetSlotKeys();
                                     refresh();
                                 });
                break;
            }
            seq().selectedSlot = index;
            markChanged();
            break;
        }
        case LastStep:
        case LastStepAll:
            for (int t = 0; t < 7; ++t)
                if (st.mode == LastStepAll || t == st.voice)
                    pattern().length[t] = (uint8_t) (step + 1);
            markChanged();
            break;
        case Step:
            st.step = step;
            break;
        default:
        {
            if (copyStage == 1) { copySource = step; copyStage = 2; break; }
            if (copyStage == 2)
            {
                auto& p = pattern();
                p.velocity[st.voice][step] = p.velocity[st.voice][copySource].load();
                p.probability[st.voice][step] = p.probability[st.voice][copySource].load();
                copyStage = 0;
                flash = "COPIED STEP " + juce::String (copySource + 1) + " > " + juce::String (step + 1);
                messageTimer = 45;
                markChanged();
                break;
            }
            if (mods.isPopupMenu())
            {
                // right-click: edit this step (STEP mode), like pressing VOICE twice and picking it
                st.mode = Step;
                st.step = step;
                st.cursor = 0;
                st.half = 0;
                break;
            }
            auto& cell = pattern().velocity[st.voice][step];
            cell = cell.load() > 0 ? 0 : elixir::kVelocityOn;
            markChanged();
            break;
        }
    }
    refresh();
}

void PanelView::stepReleased (int) {}

void PanelView::barPressed (int bar)
{
    st.bar = bar;
    refresh();
}

void PanelView::shiftPressed()
{
    shiftOn = ! shiftOn;
    refresh();
}

void PanelView::copyPressed()
{
    if (shiftOn)
    {
        shiftOn = false;
        st.mode = Clear;
        clearTarget = 0;
    }
    else if (st.mode == Clear)
        executeClear();
    else
    {
        copyStage = copyStage == 0 ? 1 : 0;
        copySource = -1;
    }
    refresh();
}

void PanelView::executeClear()
{
    auto& p = pattern();
    if (clearTarget == 0)
    {
        for (int s = 0; s < elixir::kSeqSteps; ++s)
        {
            p.velocity[st.voice][s] = 0;
            p.probability[st.voice][s] = 100;
        }
        flash = juce::String ("CLEARED TRACK ") + kVoiceShort[st.voice];
    }
    else
    {
        p.clear();
        flash = "CLEARED PATTERN " + juce::String (activeSlot() + 1);
    }
    messageTimer = 45;
    st.mode = Voice;
    markChanged();
}

bool PanelView::lfoUnrouted() const
{
    const int voice = st.voice >= 6 ? 5 : st.voice;   // CH and OH share the hihat's LFO
    const auto it = model.paramByPar.find (elixir::fwp::PAR_TARGET_LFO1 + voice);
    return it != model.paramByPar.end() && juce::roundToInt (it->second->convertFrom0to1 (it->second->getValue())) == 0;
}

bool PanelView::veloUnrouted() const
{
    const int voice = st.voice >= 6 ? 5 : st.voice;
    const auto it = model.paramByPar.find (elixir::fwp::PAR_VEL_DEST_1 + voice);
    return it != model.paramByPar.end() && juce::roundToInt (it->second->convertFrom0to1 (it->second->getValue())) == 0;
}

void PanelView::hintIfUnrouted (int slot)
{
    if (st.mode != Voice)
        return;
    const auto& e = PanelModel::menuEntry (st.voice, st.page, slot);
    using namespace elixir::fwp;
    const int voice = st.voice >= 6 ? 5 : st.voice;
    const bool lfoKnob = st.page == 6 && (e.par == PAR_FREQ_LFO1 + voice || e.par == PAR_AMOUNT_LFO1 + voice
                                          || e.par == PAR_WAVE_LFO1 + voice || e.par == PAR_SYNC_LFO1 + voice);
    const bool veloKnob = e.par == PAR_VELO_MOD_AMT_1 + voice;
    if (lfoKnob && lfoUnrouted())
        flash = "This LFO has no destination yet.\nPress LFO again (page 2/2), then set\nVOI (voice) and DST (parameter).";
    else if (veloKnob && veloUnrouted())
        flash = "Velocity has no destination yet:\nset DST (to the left) first.";
    else
        return;
    messageTimer = 120;   // 4 seconds
}

void PanelView::showNotYet (const juce::String& what)
{
    notYetText = what;
    st.mode = NotYet;
}

// ---- drawing ------------------------------------------------------------------------------------

void PanelView::timerCallback()
{
    if (++blinkCounter >= 8)
    {
        blinkCounter = 0;
        blink = ! blink;
    }
    if (messageTimer > 0 && --messageTimer == 0)
        flash.clear();
    {
        auto& learn = processor.midiLearn();
        const bool show = learn.isLearnMode() || learn.getArmed().isNotEmpty();
        if (learnOverlay.isVisible() != show)
            learnOverlay.setVisible (show);
        if (show || learn.getChangeCount() != lastLearnChanges)
        {
            lastLearnChanges = learn.getChangeCount();
            learnOverlay.repaint();
        }
    }
    if (const int n = processor.recordedHits.load(); n != lastRecorded)
    {
        lastRecorded = n;
        markChanged();
    }
    refresh();
}

void PanelView::refresh()
{
    updateDisplay();
    updateLights();
}

void PanelView::updateDisplay()
{
    panel::DisplayContent c;
    const auto targets = currentTargets();

    const int slot = activeSlot();
    c.status[0] = processor.recEnabled.load() ? "REC" : "PAT " + juce::String (slot + 1).paddedLeft ('0', 2);
    c.recording = processor.recEnabled.load();
    c.status[1] = "BAR " + juce::String (st.bar + 1) + "/4";
    c.status[2] = juce::String (processor.uiTempo.load(), 1) + " BPM";
    const int src = model.sourceParam != nullptr ? juce::roundToInt (model.sourceParam->convertFrom0to1 (model.sourceParam->getValue())) : 2;
    c.status[3] = juce::StringArray { "INTERNAL", "DAW MIDI", "INT+MIDI" }[src];

    auto fillColumns = [&]
    {
        for (int i = 0; i < 4; ++i)
        {
            const auto& t = targets[(size_t) (st.half * 4 + i)];
            c.labels[(size_t) i] = t.label;
            c.values[(size_t) i] = textOf (t);
        }
        if (st.cursor / 4 == st.half)
            c.cursor = st.cursor % 4;
        c.edit = st.edit;
    };

    switch (st.mode)
    {
        case Voice:
        {
            c.titleLeft = kVoiceLong[st.voice];
            c.titleRight = juce::String (kPageNames[st.page]) + (pageHasSecondHalf (st.page) ? (st.half == 0 ? " 1/2" : " 2/2") : "");
            fillColumns();
            if (st.page == 6 && lfoUnrouted())
                c.titleRight = juce::String ("LFO ") + (st.half == 0 ? "1/2" : "2/2") + juce::String::fromUTF8 (" \xc2\xb7 NO DST");
            if (st.edit && targets[(size_t) st.cursor].kind != Target::None)
                c.titleRight = targets[(size_t) st.cursor].longName.toUpperCase();
            bool empty = true;
            for (auto& t : targets) if (t.kind != Target::None) empty = false;
            if (empty)
                c.message = juce::String (kVoiceLong[st.voice]) + " has no " + kPageNames[st.page] + " page.";
            break;
        }
        case Step:
            c.titleLeft = "STEP " + juce::String (st.step + 1).paddedLeft ('0', 2);
            c.titleRight = juce::String (kVoiceShort[st.voice]) + (st.half == 0 ? " 1/2" : " 2/2");
            fillColumns();
            break;
        case Perf:
            c.titleLeft = "PERFORMANCE";
            c.titleRight = st.half == 0 ? "1/2" : "2/2";
            fillColumns();
            break;
        case Config:
            c.titleLeft = "CONFIG";
            c.titleRight = "GLOBAL";
            fillColumns();
            break;
        case LastStep:
        case LastStepAll:
            c.titleLeft = "LAST STEP";
            c.titleRight = st.mode == LastStepAll ? "ALL TRACKS" : kVoiceShort[st.voice];
            c.message = "Length " + juce::String ((int) pattern().length[st.voice].load())
                        + "\nPress a step button or turn the encoder."
                        + (st.mode == LastStep ? "\nSHIFT+14 again: all tracks." : "");
            break;
        case Pattern:
        {
            const int sel = seq().selectedSlot.load();
            const int playing = seq().uiPlayingSlot.load();
            const int key = processor.getTrackNote (ElixirProcessor::slotOwner (sel));
            c.titleLeft = "PATTERN " + juce::String (sel + 1).paddedLeft ('0', 2);
            c.titleRight = playing >= 0 ? "PLAYING " + juce::String (playing + 1).paddedLeft ('0', 2) : "";
            c.message = "Trigger key " + juce::MidiMessage::getMidiNoteName (key, true, true, 3) + " (" + juce::String (key) + ")"
                        + "\nSteps pick a pattern. Right-click: learn key."
                        + (processor.getLearnTrack() == ElixirProcessor::slotOwner (sel) ? "\nPLAY THE KEY NOW" : "");
            break;
        }
        case Clear:
            c.titleLeft = "CLEAR";
            c.titleRight = clearTarget == 0 ? "TRACK" : "PATTERN";
            c.message = (clearTarget == 0 ? juce::String ("Track ") + kVoiceShort[st.voice] + " of pattern "
                                          : juce::String ("All of pattern ")) + juce::String (slot + 1)
                        + "\nTurn encoder to choose. Click encoder or\nCOPY/CLEAR to confirm, any mode button to cancel.";
            break;
        case Load:
        case Save:
            c.titleLeft = st.mode == Load ? "LOAD" : "SAVE";
            c.message = "Kits and pattern presets arrive in\nMilestone 7. Your work is saved with\nthe DAW project.";
            break;
        case NotYet:
            c.titleLeft = "SHIFT";
            c.message = notYetText;
            break;
        default: break;
    }

    auto& learn = processor.midiLearn();
    if (learn.getArmed().isNotEmpty())
        c.message = "MIDI LEARN: move a control on your\ncontroller for " + learn.describe (learn.getArmed())
                    + (learn.isLearnMode() ? "\n(click MIDI LEARN when done)" : "");
    else if (learn.isLearnMode())
        c.message = "MIDI LEARN: click a knob or fader,\nthen move a control on your controller.\nRight-click a control to clear its link.";

    if (copyStage == 1)
        c.message = "COPY: press the source\n(a voice, a step, or a pattern\nin PATTERN mode). COPY cancels.";
    else if (copyStage == 2)
        c.message = "COPY: now press the target.";
    if (flash.isNotEmpty())
        c.message = flash;

    const bool labelsChanged = c.labels != display.content.labels;
    display.content = c;
    display.repaint();
    if (labelsChanged)
        repaint (knobs[0].getX(), knobs[0].getBottom(), knobs[3].getRight() - knobs[0].getX(), 22);   // labels under the knobs

    // knobs follow the 4 shown slots
    for (int i = 0; i < 4; ++i)
    {
        const auto& t = targets[(size_t) (st.half * 4 + i)];
        int lo = 0, hi = 0;
        rangeOf (t, lo, hi);
        auto& k = knobs[(size_t) i];
        const bool usable = (hi > lo || t.kind == Target::Tempo) && t.kind != Target::NotAvailable && t.kind != Target::None
                            && (st.mode == Voice || st.mode == Step || st.mode == Perf || st.mode == Config);
        if (k.enabled != usable) { k.enabled = usable; k.repaint(); }
        if (usable)
        {
            if (t.kind == Target::Tempo)
                k.setPosition ((float) (processor.uiTempo.load() - 40.0) / 260.0f);
            else
                k.setPosition ((float) (valueOf (t) - lo) / (float) (hi - lo));
        }
        k.setTooltip (usable ? t.longName : juce::String());
    }
}

void PanelView::updateLights()
{
    using L = panel::RoundButton::Light;
    const bool voiceLike = st.mode == Voice || st.mode == Step;

    for (int i = 0; i < 8; ++i)
    {
        selects[(size_t) i].setLight (st.mode == Voice && st.page == i ? L::On : L::Off);
        selects[(size_t) i].setBlinkPhase (blink);
    }

    modes[0].setLight (st.mode == Voice ? L::On : (st.mode == Step ? L::Blink : L::Off));
    modes[1].setLight (st.mode == Perf ? L::On : L::Off);
    modes[2].setLight (st.mode == Load ? L::On : L::Off);
    modes[3].setLight (st.mode == Save ? L::On : L::Off);
    for (auto& m : modes) m.setBlinkPhase (blink);

    for (int v = 0; v < 7; ++v)
    {
        auto& b = voices[(size_t) v];
        const bool muted = model.muteParams[(size_t) v] != nullptr && model.muteParams[(size_t) v]->getValue() > 0.5f;
        if (st.mode == Perf || shiftOn)
            b.setLight (muted ? L::Off : L::On);          // mute view: lit = playing
        else
            b.setLight (v == st.voice ? L::On : (muted ? L::Off : L::Off));
        b.litColour = (st.mode == Perf || shiftOn) ? theme::play : theme::accent;
        b.litRing = (st.mode == Perf || shiftOn) ? theme::playRing : theme::accentRing;
        b.setTooltip (muted ? "Muted (PERF mode or SHIFT + voice to unmute)" : juce::String());
    }

    shift.setLight (shiftOn ? L::On : L::Off);
    shift.litColour = theme::accent;
    copy.setLight (copyStage > 0 || st.mode == Clear ? L::Blink : L::Off);
    copy.setBlinkPhase (blink);
    rec.setLight (processor.recEnabled.load() ? L::On : L::Off);
    const bool running = seq().uiPlayingSlot.load() >= 0 || processor.uiFreeRunning.load();
    play.setLight (running ? L::On : (processor.playRequested.load() ? L::Blink : L::Off));
    play.setBlinkPhase (blink);

    // step buttons
    auto& p = pattern();
    const int playing = seq().uiPlayingSlot.load();
    const int len = p.length[st.voice].load();
    const int playStep = playing == activeSlot() ? seq().uiStep[(size_t) st.voice].load() : -1;
    for (int i = 0; i < 16; ++i)
    {
        auto& b = steps[(size_t) i];
        const int step = st.bar * 16 + i;
        L light = L::Off;
        bool ring = false;
        b.litColour = theme::accent;
        b.litRing = theme::accentRing;

        if (shiftOn)
        {
            const bool fn = i == 7 || i == 9 || i == 11 || i == 13 || i == 15;
            light = fn ? L::Dim : L::Off;
        }
        else if (st.mode == Pattern)
        {
            const int sel = seq().selectedSlot.load();
            light = i == sel ? L::On : (seq().patterns[(size_t) i].isEmpty() ? L::Off : L::Dim);
            ring = i == playing;
            if (copyStage == 2 && i == copySource) light = L::Blink;
        }
        else if (st.mode == LastStep || st.mode == LastStepAll)
        {
            light = step < len ? (step == len - 1 ? L::Blink : L::Dim) : L::Off;
        }
        else
        {
            const int vel = p.velocity[st.voice][step].load();
            if (vel > 0)
            {
                light = step < len ? L::On : L::Dim;
                if (vel >= elixir::kVelocityAccent) { b.litColour = theme::accentRing; b.litRing = theme::text; }
            }
            ring = step == playStep || (st.mode == Step && step == st.step);
            if (st.mode == Step && step == st.step && vel == 0) light = L::Dim;
            if (copyStage == 2 && step == copySource) light = L::Blink;
        }
        b.whiteRing = ring;
        b.setLight (light);
        b.setBlinkPhase (blink);
        b.repaint();
    }

    const int playBar = playStep >= 0 ? playStep / 16 : -1;
    for (int i = 0; i < 4; ++i)
    {
        auto& b = bars[(size_t) i];
        const bool inUse = i * 16 < len;
        b.setLight (i == st.bar ? L::On : (inUse ? L::Dim : L::Off));
        b.whiteRing = i == playBar && playBar != st.bar;
        b.repaint();
    }
    (void) voiceLike;
}

// ---- MIDI Learn -------------------------------------------------------------------------------

juce::String PanelView::faderTarget (int fader) const
{
    return "param:" + juce::String (elixir::kFaderIds[fader]);
}

juce::String PanelView::learnTargetAt (juce::Point<int> p) const
{
    for (int i = 0; i < 4; ++i)
        if (knobs[(size_t) i].getBounds().contains (p))
            return knobTarget (i);
    for (int i = 0; i < 7; ++i)
        if (faders[(size_t) i].getBounds().expanded (6, 0).contains (p))
            return faderTarget (i);
    return {};
}

bool PanelView::LearnOverlay::hitTest (int x, int y)
{
    return owner.learnTargetAt ({ x, y }).isNotEmpty();
}

void PanelView::LearnOverlay::mouseDown (const juce::MouseEvent& e)
{
    const auto target = owner.learnTargetAt (e.getPosition());
    if (target.isEmpty())
        return;
    if (e.mods.isPopupMenu())
    {
        for (int i = 0; i < 4; ++i)
            if (target == knobTarget (i)) owner.showKnobMenu (i);
        for (int i = 0; i < 7; ++i)
            if (target == owner.faderTarget (i)) owner.showFaderMenu (i);
        return;
    }
    auto& learn = owner.processor.midiLearn();
    learn.arm (learn.getArmed() == target ? juce::String() : target);   // click again to cancel
    owner.refresh();
    repaint();
}

void PanelView::LearnOverlay::paint (juce::Graphics& g)
{
    auto& learn = owner.processor.midiLearn();
    const auto armed = learn.getArmed();
    const bool mode = learn.isLearnMode();

    auto tag = [&g] (juce::Rectangle<float> near, const juce::String& text, juce::Colour colour)
    {
        g.setFont (theme::ui (11.0f, true));
        const float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 12.0f;
        auto r = juce::Rectangle<float> (near.getRight() - w + 10.0f, near.getY() - 8.0f, w, 18.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colour (0xff120a1f));
        g.drawText (text, r, juce::Justification::centred);
    };

    auto outline = [&] (juce::Rectangle<float> r, bool round, const juce::String& target)
    {
        const bool isArmed = target == armed;
        if (isArmed)
        {
            g.setColour (theme::accent.withAlpha (owner.blink ? 0.35f : 0.15f));
            if (round) g.fillEllipse (r); else g.fillRoundedRectangle (r, 8.0f);
        }
        if (mode || isArmed)
        {
            juce::Path p;
            if (round) p.addEllipse (r); else p.addRoundedRectangle (r, 8.0f);
            juce::Path dashed;
            const float dashes[] = { 5.0f, 4.0f };
            juce::PathStrokeType (2.0f).createDashedStroke (dashed, p, dashes, 2);
            g.setColour (isArmed ? theme::glow : theme::accent);
            g.fillPath (dashed);
        }
    };

    for (int i = 0; i < 4; ++i)
    {
        const auto r = owner.knobs[(size_t) i].getBounds().toFloat().expanded (4.0f);
        outline (r, true, knobTarget (i));
        if (! mode) continue;
        const auto t = learn.tagFor (knobTarget (i));
        if (t.isNotEmpty())
            tag (r, t, theme::accent);
        else
        {
            // a CC locked to the parameter this knob shows right now
            const auto target = owner.model.knobTarget (i);
            if (target.kind == Target::Param && target.param != nullptr)
            {
                const auto pt = learn.tagFor ("param:" + target.param->getParameterID());
                if (pt.isNotEmpty())
                    tag (r, pt, theme::glow);
            }
        }
    }
    for (int i = 0; i < 7; ++i)
    {
        const auto r = owner.faders[(size_t) i].getBounds().toFloat().expanded (4.0f, 2.0f);
        outline (r, false, owner.faderTarget (i));
        if (! mode) continue;
        const auto t = learn.tagFor (owner.faderTarget (i));
        if (t.isNotEmpty())
            tag (r, t, theme::accent);
    }
}

void PanelView::showKnobMenu (int knob)
{
    auto& learn = processor.midiLearn();
    const auto target = model.knobTarget (knob);
    const auto knobTag = learn.tagFor (knobTarget (knob));
    juce::String paramId, paramTag, paramName;
    if (target.kind == Target::Param && target.param != nullptr)
    {
        paramId = "param:" + target.param->getParameterID();
        paramTag = learn.tagFor (paramId);
        paramName = target.param->getName (40);
    }

    juce::PopupMenu m;
    m.addSectionHeader ("Knob " + juce::String (knob + 1));
    m.addItem (1, "MIDI Learn: knob " + juce::String (knob + 1) + " (follows the display, like the hardware)");
    if (paramId.isNotEmpty())
        m.addItem (2, "MIDI Learn: " + paramName + " only");
    if (knobTag.isNotEmpty() || paramTag.isNotEmpty())
        m.addSeparator();
    if (knobTag.isNotEmpty())
        m.addItem (3, "Clear knob " + juce::String (knob + 1) + " link (" + knobTag + ")");
    if (paramTag.isNotEmpty())
        m.addItem (4, "Clear " + paramName + " link (" + paramTag + ")");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&knobs[(size_t) knob]),
                     [this, knob, paramId] (int r)
                     {
                         auto& l = processor.midiLearn();
                         if (r == 1) l.arm (knobTarget (knob));
                         if (r == 2) l.arm (paramId);
                         if (r == 3) l.clear (knobTarget (knob));
                         if (r == 4) l.clear (paramId);
                         refresh();
                     });
}

void PanelView::showFaderMenu (int fader)
{
    auto& learn = processor.midiLearn();
    const auto target = faderTarget (fader);
    const auto t = learn.tagFor (target);
    juce::PopupMenu m;
    m.addSectionHeader (juce::String (kFaderLabels[fader]) + " fader");
    m.addItem (1, "MIDI Learn");
    if (t.isNotEmpty())
        m.addItem (2, "Clear link (" + t + ")");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&faders[(size_t) fader]),
                     [this, target] (int r)
                     {
                         auto& l = processor.midiLearn();
                         if (r == 1) l.arm (target);
                         if (r == 2) l.clear (target);
                         refresh();
                     });
}

void PanelView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (theme::panel);
    g.fillRoundedRectangle (r, 16.0f);
    g.setColour (theme::panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 16.0f, 1.0f);

    g.setColour (theme::well);
    g.fillRoundedRectangle (fadersWell.toFloat(), 12.0f);
    g.setColour (theme::wellEdge);
    g.drawRoundedRectangle (fadersWell.toFloat(), 12.0f, 1.0f);

    g.setColour (theme::wellEdge);
    g.fillRect (bottomLine);

    g.setColour (theme::section);
    g.setFont (theme::ui (11.0f));
    auto caption = [&g] (juce::Rectangle<int> area, const char* text, juce::Justification j)
    {
        g.drawText (text, area, j);
    };
    caption (selectCaption, "S E L E C T", juce::Justification::centredLeft);
    caption (modeCaption, "M O D E", juce::Justification::centred);
    caption (volumeCaption, "V O L U M E", juce::Justification::centredLeft);
    caption (voiceCaption, "V O I C E", juce::Justification::centred);
    caption (barCaption, "B A R", juce::Justification::centred);

    g.setColour (theme::muted);
    g.setFont (theme::ui (12.0f, true));
    g.drawText ("E N C O D E R", encoderLabel, juce::Justification::centred);

    // fader labels
    g.setFont (theme::ui (11.0f, true));
    for (int i = 0; i < 7; ++i)
    {
        const auto fb = faders[(size_t) i].getBounds();
        g.drawText (kFaderLabels[i], fb.getX() - 10, fb.getBottom() + 6, fb.getWidth() + 20, 14, juce::Justification::centred);
    }

    // knob numbers under the knobs: the parameter each one is on
    g.setFont (theme::mono (12.0f));
    for (int i = 0; i < 4; ++i)
    {
        const auto kb = knobs[(size_t) i].getBounds();
        g.setColour (knobs[(size_t) i].enabled ? theme::glowDim : theme::section.withAlpha (0.5f));
        g.drawText (display.content.labels[(size_t) i], kb.getX(), kb.getBottom() + 4, kb.getWidth(), 14, juce::Justification::centred);
    }

    // four bar segments under the step row
    const float segW = barStrip.getWidth() / 4.0f;
    for (int i = 0; i < 4; ++i)
    {
        g.setColour (i == st.bar ? theme::accent : (i % 2 == 0 ? juce::Colour (0xff4a3570) : juce::Colour (0xff6b4fa0)).withAlpha (0.6f));
        g.fillRoundedRectangle ((float) barStrip.getX() + i * segW + 3.0f, (float) barStrip.getY(), segW - 6.0f, 3.0f, 1.5f);
    }
}

void PanelView::resized()
{
    // 1248 x 746, laid out like the design canvas
    const int x0 = 22, y0 = 22;

    display.setBounds (x0, y0, 520, 200);
    for (int i = 0; i < 4; ++i)
        knobs[(size_t) i].setBounds (x0 + i * 132 + 17, 266, 92, 92);

    selectCaption = { x0, 520, 200, 14 };
    for (int i = 0; i < 8; ++i)
        selects[(size_t) i].setBounds (x0 + i * 65, 540, 62, 76);

    const int ex = x0 + 520 + 22;   // encoder / mode column, 150 wide
    encoder.setBounds (ex, y0, 150, 150);
    encoderLabel = { ex, y0 + 156, 150, 16 };
    modeCaption = { ex, 432, 150, 14 };
    for (int i = 0; i < 4; ++i)
        modes[(size_t) i].setBounds (ex + 10 + (i % 2) * 70, 452 + (i / 2) * 88, 62, 76);

    const int rx = ex + 150 + 24;   // volume faders
    const int rw = getWidth() - 22 - rx;
    volumeCaption = { rx, y0, 200, 14 };
    fadersWell = { rx, y0 + 20, rw, 560 };
    const float colW = (rw - 28) / 7.0f;
    for (int i = 0; i < 7; ++i)
    {
        const int cx = rx + 14 + juce::roundToInt (colW * i + colW * 0.5f);
        faders[(size_t) i].setBounds (cx - 25, y0 + 38, 50, 360);
        voices[(size_t) i].setBounds (cx - 31, y0 + 450, 62, 76);
    }
    voiceCaption = { rx, fadersWell.getBottom() + 8, rw, 14 };

    bottomLine = { x0, 640, getWidth() - 2 * x0, 1 };
    const int by = 654;
    shift.setBounds (x0, by, 60, 88);
    copy.setBounds (x0 + 64, by, 60, 88);
    rec.setBounds (x0 + 128, by, 60, 88);
    play.setBounds (x0 + 192, by, 60, 88);

    const int sx = x0 + 270, sw = 1090 - sx;
    const float stepW = sw / 16.0f;
    for (int i = 0; i < 16; ++i)
        steps[(size_t) i].setBounds (sx + juce::roundToInt (i * stepW), by - 4, juce::roundToInt (stepW), 84);
    barStrip = { sx, by + 82, sw, 3 };

    const int bx = 1110;
    for (int i = 0; i < 4; ++i)
        bars[(size_t) i].setBounds (bx + (i % 2) * 58, by - 6 + (i / 2) * 40, 58, 36);
    barCaption = { bx - 6, by + 70, 112, 12 };
    learnOverlay.setBounds (getLocalBounds());
}
