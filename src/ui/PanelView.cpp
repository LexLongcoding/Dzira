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
    display.onRightClick = [this] { showDisplayMenu(); };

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
                model.hintIfUnrouted (st.half * 4 + i);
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
    encoder.onTurn = [this] (int dir) { model.encoderTurn (dir); refresh(); };
    encoder.onClick = [this] { model.encoderClick(); refresh(); };

    for (int i = 0; i < 8; ++i)
    {
        auto& b = selects[(size_t) i];
        b.label = kPageNames[i];
        b.onPress = [this, i] (const juce::ModifierKeys&) { model.selectPressed (i); refresh(); };
        addAndMakeVisible (b);
    }
    for (int i = 0; i < 4; ++i)
    {
        auto& b = modes[(size_t) i];
        b.label = kModeNames[i];
        b.onPress = [this, i] (const juce::ModifierKeys&) { model.modePressed (i); refresh(); };
        addAndMakeVisible (b);
    }
    for (int i = 0; i < 7; ++i)
    {
        auto& b = voices[(size_t) i];
        b.label = kVoiceShort[i];
        b.onPress = [this, i] (const juce::ModifierKeys&) { model.voicePressed (i); refresh(); };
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
    shift.onPress = [this] (const juce::ModifierKeys&) { model.shiftPressed(); refresh(); };
    copy.onPress = [this] (const juce::ModifierKeys&) { model.copyPressed(); refresh(); };
    copy.altLabel = "CLEAR";
    rec.litColour = theme::rec;
    rec.litRing = juce::Colour (0xffffb3c4);
    rec.offColour = juce::Colour (0xff3a1d28);
    rec.offRing = juce::Colour (0xff8a3a52);
    rec.labelColour = juce::Colour (0xffff9db5);
    rec.onPress = [this] (const juce::ModifierKeys&) { model.recPressed(); refresh(); };
    play.litColour = theme::play;
    play.litRing = theme::playRing;
    play.onPress = [this] (const juce::ModifierKeys&) { model.playPressed(); refresh(); };
    for (auto* b : { &shift, &copy, &rec, &play })
        addAndMakeVisible (*b);

    const std::map<int, const char*> alt { { 8, "KIT" }, { 9, "MORPH" }, { 10, "SONG" }, { 11, "PROJECT" }, { 12, "CONFIG" },
                                           { 13, "RELOAD" }, { 14, "LAST STEP" }, { 15, "FX" }, { 16, "PATTERN" } };
    for (int i = 0; i < 16; ++i)
    {
        auto& b = steps[(size_t) i];
        b.diameter = 46.0f;
        b.number = juce::String (i + 1);
        if (auto it = alt.find (i + 1); it != alt.end())
            b.altLabel = it->second;
        b.onPress = [this, i] (const juce::ModifierKeys& m) { stepPressed (i, m); };
        b.onRelease = [this, i] { model.stepReleased (i); refresh(); };
                addAndMakeVisible (b);
    }
    for (int i = 0; i < 8; ++i)
    {
        auto& f = fns[(size_t) i];
        const int stepNumber = kFnSteps[i];
        f.label = alt.at (stepNumber);
        f.number = juce::String (stepNumber);
        f.setTooltip (f.label + " (same as SHIFT + step " + juce::String (stepNumber) + ")");
        f.onPress = [this, stepNumber] { model.shiftFunction (stepNumber); refresh(); };
        addAndMakeVisible (f);
    }
    for (int i = 0; i < 4; ++i)
    {
        auto& b = bars[(size_t) i];
        b.diameter = 34.0f;
        b.numberBeside = true;
        b.number = juce::String (i + 1);
        b.onPress = [this, i] (const juce::ModifierKeys&) { model.barPressed (i); refresh(); };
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

void PanelView::stepPressed (int index, const juce::ModifierKeys& mods)
{
    if (model.stepPressed (index, mods.isPopupMenu()))
    {
        // PATTERN mode right-click: the slot's trigger key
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
    }
    refresh();
}

// ---- drawing ------------------------------------------------------------------------------------

void PanelView::timerCallback()
{
    if (++blinkCounter >= 8)
    {
        blinkCounter = 0;
        blink = ! blink;
    }
    if (model.messageTimer > 0 && --model.messageTimer == 0)
        model.flash.clear();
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
            if (st.page == 6 && model.lfoUnrouted())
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
            c.titleRight = juce::String (kVoiceShort[st.voice]) + (st.half == 0 ? " 1/2" : " LOCKS 2/2");
            fillColumns();
            break;
        case Perf:
            c.titleLeft = "PERFORMANCE";
            c.titleRight = st.half == 0 ? (processor.hasMorph() ? "XFD > " + processor.getMorphKitName().toUpperCase()
                                                                : juce::String ("NO MORPH KIT"))
                                        : juce::String ("2/2");
            fillColumns();
            break;
        case Fx:
        {
            const char* names[] = { "FX OFF", "FX DISTORTION", "FX RING MOD", "FX COMPRESSOR", "FX DELAY" };
            c.titleLeft = names[juce::jlimit (0, 4, model.fxType())];
            c.titleRight = pageHasSecondHalf (0) ? (st.half == 0 ? "1/2" : "2/2") : "";
            fillColumns();
            if (st.edit && targets[(size_t) st.cursor].kind != Target::None)
                c.titleRight = targets[(size_t) st.cursor].longName.toUpperCase();
            break;
        }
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
            c.titleRight = model.clearTarget == 0 ? "TRACK" : "PATTERN";
            c.message = (model.clearTarget == 0 ? juce::String ("Track ") + kVoiceShort[st.voice] + " of pattern "
                                          : juce::String ("All of pattern ")) + juce::String (slot + 1)
                        + "\nTurn encoder to choose. Click encoder or\nCOPY/CLEAR to confirm, any mode button to cancel.";
            break;
        case Load:
        {
            const char* kinds[] = { "KIT", "MORPH KIT", "PATTERNS", "SETUP" };
            c.titleLeft = juce::String ("LOAD ") + kinds[model.fileKind];
            const int n = model.numEntries();
            c.titleRight = n > 0 ? juce::String (model.fileIndex + 1) + "/" + juce::String (n) : juce::String ("EMPTY");
            fillColumns();
            if (n == 0)
                c.message = "Nothing saved yet in\nDocuments\\Dzira. Right-click here\nto load a file from anywhere.";
            else
            {
                auto line = [&] (int i, bool sel)
                {
                    if (i < 0 || i >= n) return juce::String();
                    return (sel ? "> " : "  ") + juce::String (i + 1).paddedLeft ('0', 2) + " " + model.entryName (i).toUpperCase();
                };
                c.message = line (model.fileIndex - 1, false) + "\n" + line (model.fileIndex, true) + "\n" + line (model.fileIndex + 1, false);
            }
            break;
        }
        case Save:
        {
            const char* kinds[] = { "KIT", "KIT", "PATTERNS", "SETUP" };
            c.titleLeft = juce::String ("SAVE ") + kinds[model.fileKind];
            fillColumns();
            const auto name = model.saveName.paddedRight ('_', 8).substring (0, 8).replaceCharacter (' ', '_');
            juce::String marker = juce::String::repeatedString (" ", 6 + model.saveCursor) + "^";
            c.message = "NAME: " + name + "\n" + marker + "\n"
                        + (model.overwriteArmed ? juce::String ("EXISTS: press SAVE again to overwrite")
                                                : juce::String ("Encoder click or SAVE again saves"));
            break;
        }
        case Song:
        {
            const bool on = seq().songMode.load();
            const int playPos = on ? seq().uiSongPos.load() : -1;
            c.titleLeft = juce::String ("SONG ") + (on ? "ON" : "OFF");
            c.titleRight = playPos >= 0 ? "PLAYING " + juce::String (playPos + 1).paddedLeft ('0', 2) : juce::String ("SHIFT+PLAY");
            fillColumns();
            auto line = [&] (int i)
            {
                if (i < 0 || i >= elixir::kSongLength) return juce::String();
                const int e = seq().song[(size_t) i].load();
                const juce::String what = e >= 0 ? "PATTERN " + juce::String (e + 1).paddedLeft ('0', 2)
                                                 : (e == elixir::kSongLoop ? juce::String ("LOOP") : juce::String ("END"));
                return juce::String (i == model.songCursor ? "> " : "  ") + juce::String (i + 1).paddedLeft ('0', 2) + "  " + what
                       + (i == playPos ? "  <" : "");
            };
            c.message = line (model.songCursor - 1) + "\n" + line (model.songCursor) + "\n" + line (model.songCursor + 1);
            break;
        }
        case NotYet:
            c.titleLeft = "SHIFT";
            c.message = model.notYetText;
            break;
        default: break;
    }

    auto& learn = processor.midiLearn();
    if (learn.getArmed().isNotEmpty())
        c.message = "MIDI LEARN: move a control on your\ncontroller for " + learn.describe (learn.getArmed())
                    + (learn.isLearnMode() ? "\n(click MIDI LEARN when done)" : "");
    else if (learn.isLearnMode())
        c.message = "MIDI LEARN: click a knob, fader or button,\nthen move or press a control on your\ncontroller. Right-click to clear a link.";

    if (model.copyStage == 1)
        c.message = "COPY: press the source\n(a voice, a step, or a pattern\nin PATTERN mode). COPY cancels.";
    else if (model.copyStage == 2)
        c.message = "COPY: now press the target.";
    if (model.flash.isNotEmpty())
        c.message = model.flash;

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
                            && (st.mode == Voice || st.mode == Step || st.mode == Perf || st.mode == Config
                                || st.mode == Load || st.mode == Save || st.mode == Fx || st.mode == Song);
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
        if (st.mode == Perf || model.shiftOn)
            b.setLight (muted ? L::Off : L::On);          // mute view: lit = playing
        else
            b.setLight (v == st.voice ? L::On : (muted ? L::Off : L::Off));
        b.litColour = (st.mode == Perf || model.shiftOn) ? theme::play : theme::accent;
        b.litRing = (st.mode == Perf || model.shiftOn) ? theme::playRing : theme::accentRing;
        b.setTooltip (muted ? "Muted (PERF mode or SHIFT + voice to unmute)" : juce::String());
    }

    shift.setLight (model.shiftOn ? L::On : L::Off);
    shift.litColour = theme::accent;
    copy.setLight (model.copyStage > 0 || st.mode == Clear ? L::Blink : L::Off);
    copy.setBlinkPhase (blink);
    rec.setLight (processor.recEnabled.load() ? L::On : L::Off);
    const bool running = seq().uiPlayingSlot.load() >= 0 || processor.uiFreeRunning.load();
    play.setLight (running ? L::On : (processor.playRequested.load() ? L::Blink : L::Off));
    play.setBlinkPhase (blink);

    for (int i = 0; i < 8; ++i)
        fns[(size_t) i].setLit (model.shiftFunctionActive (kFnSteps[i]));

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

        if (model.shiftOn)
        {
            const bool fn = i >= 7;   // 8 KIT ... 16 PATTERN (13 = RELOAD)
            light = fn ? L::Dim : L::Off;
        }
        else if (st.mode == Pattern)
        {
            const int sel = seq().selectedSlot.load();
            light = i == sel ? L::On : (seq().patterns[(size_t) i].isEmpty() ? L::Off : L::Dim);
            ring = i == playing;
            if (model.copyStage == 2 && i == model.copySource) light = L::Blink;
        }
        else if (st.mode == Perf)
        {
            // step buttons 1-7: live roll per track (lit while held)
            light = i < elixir::kSeqTracks ? (((seq().rollHeld.load() >> i) & 1u) ? L::On : L::Dim) : L::Off;
        }
        else if (st.mode == Song)
        {
            const int e = seq().song[(size_t) model.songCursor].load();
            light = i == e ? L::On : (seq().patterns[(size_t) i].isEmpty() ? L::Off : L::Dim);
            ring = i == playing;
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
            if (model.copyStage == 2 && step == model.copySource) light = L::Blink;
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

std::vector<PanelView::Learnable> PanelView::learnables() const
{
    std::vector<Learnable> out;
    for (int i = 0; i < 4; ++i)
        out.push_back ({ knobs[(size_t) i].getBounds().toFloat().expanded (4.0f), true, knobTarget (i) });
    for (int i = 0; i < 7; ++i)
        out.push_back ({ faders[(size_t) i].getBounds().toFloat().expanded (4.0f, 2.0f), false, faderTarget (i) });
    out.push_back ({ encoder.getBounds().toFloat().reduced (8.0f), true, "encoder" });

    auto button = [&out] (const panel::RoundButton& b, const juce::String& id)
    {
        out.push_back ({ b.circleBounds().translated ((float) b.getX(), (float) b.getY()).expanded (4.0f), true, "button:" + id });
    };
    for (int i = 0; i < 8; ++i)  button (selects[(size_t) i], "select" + juce::String (i));
    for (int i = 0; i < 4; ++i)  button (modes[(size_t) i], "mode" + juce::String (i));
    for (int i = 0; i < 7; ++i)  button (voices[(size_t) i], "voice" + juce::String (i));
    for (int i = 0; i < 16; ++i) button (steps[(size_t) i], "step" + juce::String (i));
    for (int i = 0; i < 4; ++i)  button (bars[(size_t) i], "bar" + juce::String (i));
    for (int i = 0; i < 8; ++i)
        out.push_back ({ fns[(size_t) i].getBounds().toFloat().expanded (3.0f), false, "button:fn" + juce::String (kFnSteps[i]) });
    button (shift, "shift");
    button (copy, "copy");
    button (rec, "rec");
    button (play, "play");
    return out;
}

juce::String PanelView::learnTargetAt (juce::Point<int> p) const
{
    for (const auto& l : learnables())
        if (l.area.contains (p.toFloat()))
            return l.target;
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
            if (target == knobTarget (i)) { owner.showKnobMenu (i); return; }
        for (int i = 0; i < 7; ++i)
            if (target == owner.faderTarget (i)) { owner.showFaderMenu (i); return; }
        owner.showLearnMenu (target);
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
    for (const auto& l : owner.learnables())
    {
        if (! l.target.startsWith ("button:") && l.target != "encoder")
            continue;
        outline (l.area, true, l.target);
        if (! mode) continue;
        const auto t = learn.tagFor (l.target);
        if (t.isNotEmpty())
            tag (l.area, t, theme::accent);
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

void PanelView::showLearnMenu (const juce::String& target)
{
    auto& learn = processor.midiLearn();
    const auto t = learn.tagFor (target);
    juce::PopupMenu m;
    m.addSectionHeader (learn.describe (target));
    m.addItem (1, "MIDI Learn");
    if (target == "encoder")
        m.addItem (3, "MIDI Learn the encoder's press (a button)");
    if (t.isNotEmpty())
        m.addItem (2, "Clear link (" + t + ")");
    const auto pressTag = learn.tagFor ("button:encoderclick");
    if (target == "encoder" && pressTag.isNotEmpty())
        m.addItem (4, "Clear encoder press link (" + pressTag + ")");
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, target] (int r)
    {
        auto& l = processor.midiLearn();
        if (r == 1) l.arm (target);
        if (r == 2) l.clear (target);
        if (r == 3) l.arm ("button:encoderclick");
        if (r == 4) l.clear ("button:encoderclick");
        refresh();
    });
}

void PanelView::showDisplayMenu()
{
    using K = ElixirProcessor::FileKind;
    const K kinds[] = { K::Kit, K::MorphKit, K::Patterns, K::Setup };
    const char* names[] = { "kit (.SND, also from an LXR SD card)", "morph kit (.SND)", "pattern set", "setup" };

    juce::PopupMenu m;
    juce::PopupMenu load, save;
    for (int i = 0; i < 4; ++i)
        load.addItem (10 + i, "Load " + juce::String (names[i]) + "...");
    for (int i : { 0, 2, 3 })
        save.addItem (20 + i, "Save " + juce::String (names[i]) + " as...");
    m.addSubMenu ("Load from a file", load);
    m.addSubMenu ("Save to a file", save);
    if (st.mode == PanelModes::Save)
        m.addItem (2, "Type the name...");
    m.addItem (3, "Open the Dzira folder");

    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, kinds] (int r)
    {
        if (r >= 10 && r < 14)
        {
            const auto kind = kinds[r - 10];
            chooser = std::make_unique<juce::FileChooser> ("Load", ElixirProcessor::folderFor (kind),
                                                           ElixirProcessor::wildcardFor (kind));
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this, kind] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (f == juce::File()) return;
                                      const bool ok = processor.loadFile (kind, f);
                                      model.flash = ok ? "LOADED " + f.getFileNameWithoutExtension().toUpperCase() : juce::String ("COULD NOT LOAD THAT FILE");
                                      model.messageTimer = 60;
                                      refresh();
                                  });
        }
        else if (r >= 20 && r < 24)
        {
            const auto kind = kinds[r - 20];
            chooser = std::make_unique<juce::FileChooser> ("Save", ElixirProcessor::folderFor (kind),
                                                           ElixirProcessor::wildcardFor (kind));
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [this, kind] (const juce::FileChooser& fc)
                                  {
                                      auto f = fc.getResult();
                                      if (f == juce::File()) return;
                                      f = f.withFileExtension (ElixirProcessor::extensionFor (kind));
                                      const bool ok = processor.saveFile (kind, f, f.getFileNameWithoutExtension().toUpperCase().substring (0, 8));
                                      model.flash = ok ? "SAVED " + f.getFileName() : juce::String ("COULD NOT SAVE");
                                      model.messageTimer = 60;
                                      model.refreshFiles();
                                      refresh();
                                  });
        }
        else if (r == 2)
        {
            auto* w = new juce::AlertWindow ("Name", "Up to 8 letters, numbers, - or _", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor ("name", model.saveName, "Name:");
            w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int result)
            {
                if (result == 1)
                {
                    auto name = w->getTextEditorContents ("name").toUpperCase().retainCharacters (PanelModel::kNameChars).substring (0, 8);
                    model.saveName = name;
                    model.overwriteArmed = false;
                    refresh();
                }
            }), true);
        }
        else if (r == 3)
        {
            const auto base = ElixirProcessor::folderFor (K::Kit).getParentDirectory();
            for (auto k : kinds) ElixirProcessor::folderFor (k).createDirectory();
            base.startAsProcess();
        }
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

namespace
{
    /** Line-art lab scene (Dzira's own drawing): a beaker bubbling on a burner and tripod, a flask on the
        left, a rack of test tubes on the right. Drawn in a 520 x 124 box and scaled into `area`. */
    void drawLabArt (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const float sc = juce::jmin (area.getWidth() / 520.0f, area.getHeight() / 124.0f);
        const auto tf = juce::AffineTransform::scale (sc).translated (area.getCentreX() - 260.0f * sc, area.getCentreY() - 62.0f * sc);
        const auto line = theme::accent.withAlpha (0.42f);
        const auto liquid = theme::accent.withAlpha (0.13f);
        const juce::PathStrokeType stroke (1.6f * juce::jmax (0.7f, sc), juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        juce::Path lines, fills, bubbles;

        // bench
        lines.startNewSubPath (70.0f, 120.0f);
        lines.lineTo (450.0f, 120.0f);

        // tripod with gauze
        lines.startNewSubPath (214.0f, 120.0f); lines.lineTo (228.0f, 66.0f);
        lines.startNewSubPath (306.0f, 120.0f); lines.lineTo (292.0f, 66.0f);
        lines.startNewSubPath (220.0f, 66.0f);  lines.lineTo (300.0f, 66.0f);
        lines.startNewSubPath (226.0f, 70.0f);  lines.lineTo (294.0f, 70.0f);

        // burner: foot, tube, air collar, flame
        lines.addRoundedRectangle (240.0f, 114.0f, 40.0f, 6.0f, 2.0f);
        lines.addRectangle (254.0f, 88.0f, 12.0f, 26.0f);
        lines.addRectangle (252.0f, 100.0f, 16.0f, 5.0f);
        juce::Path flame;
        flame.startNewSubPath (260.0f, 87.0f);
        flame.cubicTo (250.0f, 86.0f, 251.0f, 78.0f, 255.0f, 75.0f);
        flame.cubicTo (258.0f, 73.0f, 258.0f, 69.0f, 260.0f, 67.0f);
        flame.cubicTo (262.0f, 70.0f, 268.0f, 75.0f, 266.0f, 81.0f);
        flame.cubicTo (265.0f, 85.0f, 263.0f, 87.0f, 260.0f, 87.0f);
        lines.addPath (flame);
        juce::Path inner;
        inner.startNewSubPath (260.0f, 85.0f);
        inner.cubicTo (256.0f, 84.0f, 257.0f, 79.0f, 260.0f, 75.0f);
        inner.cubicTo (262.0f, 79.0f, 264.0f, 84.0f, 260.0f, 85.0f);
        lines.addPath (inner);

        // beaker on the gauze, with spout, marks and bubbling liquid
        lines.startNewSubPath (229.0f, 10.0f);
        lines.quadraticTo (234.0f, 11.0f, 235.0f, 16.0f);
        lines.lineTo (236.0f, 62.0f);
        lines.quadraticTo (236.0f, 65.0f, 239.0f, 65.0f);
        lines.lineTo (281.0f, 65.0f);
        lines.quadraticTo (284.0f, 65.0f, 284.0f, 62.0f);
        lines.lineTo (285.0f, 12.0f);
        for (float y : { 26.0f, 36.0f, 46.0f })
        {
            lines.startNewSubPath (277.0f, y);
            lines.lineTo (283.0f, y);
        }
        juce::Path beakerLiquid;
        beakerLiquid.startNewSubPath (235.6f, 38.0f);
        beakerLiquid.quadraticTo (247.0f, 34.0f, 259.0f, 38.0f);
        beakerLiquid.quadraticTo (271.0f, 42.0f, 284.4f, 38.0f);
        beakerLiquid.lineTo (284.0f, 62.0f);
        beakerLiquid.quadraticTo (284.0f, 64.0f, 281.0f, 64.0f);
        beakerLiquid.lineTo (239.0f, 64.0f);
        beakerLiquid.quadraticTo (236.0f, 64.0f, 236.0f, 62.0f);
        beakerLiquid.closeSubPath();
        fills.addPath (beakerLiquid);
        lines.startNewSubPath (235.6f, 38.0f);
        lines.quadraticTo (247.0f, 34.0f, 259.0f, 38.0f);
        lines.quadraticTo (271.0f, 42.0f, 284.4f, 38.0f);
        for (auto b : { juce::Point<float> (248.0f, 54.0f), { 262.0f, 49.0f }, { 271.0f, 57.0f }, { 255.0f, 44.0f } })
            bubbles.addEllipse (b.x - 2.5f, b.y - 2.5f, 5.0f, 5.0f);
        for (auto b : { juce::Point<float> (252.0f, 24.0f), { 264.0f, 14.0f }, { 258.0f, 2.0f } })
            bubbles.addEllipse (b.x - 2.0f, b.y - 2.0f, 4.0f, 4.0f);

        // flask on the left: neck, cone, liquid, a wisp above
        lines.startNewSubPath (142.0f, 40.0f);
        lines.lineTo (142.0f, 62.0f);
        lines.lineTo (118.0f, 112.0f);
        lines.quadraticTo (116.0f, 119.0f, 123.0f, 119.0f);
        lines.lineTo (177.0f, 119.0f);
        lines.quadraticTo (184.0f, 119.0f, 182.0f, 112.0f);
        lines.lineTo (158.0f, 62.0f);
        lines.lineTo (158.0f, 40.0f);
        lines.startNewSubPath (138.0f, 40.0f); lines.lineTo (162.0f, 40.0f);
        juce::Path flaskLiquid;
        flaskLiquid.startNewSubPath (130.5f, 92.0f);
        flaskLiquid.lineTo (169.5f, 92.0f);
        flaskLiquid.lineTo (181.0f, 113.0f);
        flaskLiquid.quadraticTo (182.0f, 118.0f, 177.0f, 118.0f);
        flaskLiquid.lineTo (123.0f, 118.0f);
        flaskLiquid.quadraticTo (118.0f, 118.0f, 119.0f, 113.0f);
        flaskLiquid.closeSubPath();
        fills.addPath (flaskLiquid);
        lines.startNewSubPath (130.5f, 92.0f); lines.lineTo (169.5f, 92.0f);
        lines.startNewSubPath (150.0f, 34.0f);
        lines.cubicTo (144.0f, 26.0f, 156.0f, 20.0f, 150.0f, 12.0f);
        for (auto b : { juce::Point<float> (142.0f, 104.0f), { 158.0f, 110.0f }, { 150.0f, 99.0f } })
            bubbles.addEllipse (b.x - 2.0f, b.y - 2.0f, 4.0f, 4.0f);

        // test tube rack on the right with three tubes
        lines.startNewSubPath (338.0f, 74.0f); lines.lineTo (432.0f, 74.0f);
        lines.startNewSubPath (338.0f, 96.0f); lines.lineTo (432.0f, 96.0f);
        lines.startNewSubPath (342.0f, 74.0f); lines.lineTo (342.0f, 120.0f);
        lines.startNewSubPath (428.0f, 74.0f); lines.lineTo (428.0f, 120.0f);
        const float tubeX[] = { 358.0f, 385.0f, 412.0f };
        const float tubeTop[] = { 40.0f, 30.0f, 46.0f };
        const float level[] = { 70.0f, 58.0f, 80.0f };
        for (int i = 0; i < 3; ++i)
        {
            const float x = tubeX[i], top = tubeTop[i], bottom = 108.0f;
            juce::Path tube;
            tube.startNewSubPath (x - 6.0f, top);
            tube.lineTo (x - 6.0f, bottom);
            tube.addCentredArc (x, bottom, 6.0f, 6.0f, 0.0f, 1.5f * juce::MathConstants<float>::pi, 0.5f * juce::MathConstants<float>::pi);   // round bottom (through 6 o'clock)
            tube.lineTo (x + 6.0f, top);
            lines.addPath (tube);
            lines.startNewSubPath (x - 8.0f, top); lines.lineTo (x + 8.0f, top);
            juce::Path fill;
            fill.startNewSubPath (x - 5.2f, level[i]);
            fill.lineTo (x + 5.2f, level[i]);
            fill.lineTo (x + 5.2f, bottom);
            fill.addCentredArc (x, bottom, 5.2f, 5.2f, 0.0f, 0.5f * juce::MathConstants<float>::pi, 1.5f * juce::MathConstants<float>::pi);
            fill.closeSubPath();
            fills.addPath (fill);
            lines.startNewSubPath (x - 5.2f, level[i]); lines.lineTo (x + 5.2f, level[i]);
        }

        g.setColour (liquid);
        g.fillPath (fills, tf);
        g.setColour (line);
        g.strokePath (lines, stroke, tf);
        g.strokePath (bubbles, stroke, tf);
    }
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

    // fills the space between the knobs and SELECT
    drawLabArt (g, juce::Rectangle<float> (22.0f, 392.0f, 520.0f, 118.0f));
    caption (fnCaption, "S H I F T   F U N C T I O N S   ( O N E   C L I C K )", juce::Justification::centredLeft);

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

    // one-click SHIFT functions, a plugin-only row under the panel's bottom row
    fnCaption = { x0, by + 94, 600, 14 };
    const int fy = by + 112, fw = getWidth() - 2 * x0;
    const float fnW = fw / 8.0f;
    for (int i = 0; i < 8; ++i)
        fns[(size_t) i].setBounds (x0 + juce::roundToInt (i * fnW), fy, juce::roundToInt (fnW) - 6, 40);
    learnOverlay.setBounds (getLocalBounds());
}
