#include "plugin/PluginProcessor.h"
#include "ui/PanelView.h"

namespace
{
    using namespace elixir::fwp;
    #include "ui/MenuPages.inc"

    const char* const kVoiceShort[] = { "D1", "D2", "D3", "SN", "CY", "CH", "OH" };
    const char* const kVoiceLong[] = { "DRUM 1", "DRUM 2", "DRUM 3", "SNARE", "CYM/CLAP", "HH CLOSED", "HH OPEN" };
    const char* const kPageNames[] = { "OSC", "AEG", "MOD", "FM", "CLICK", "FIL", "LFO", "MIX" };
    const char* const kModeNames[] = { "VOICE", "PERF", "LOAD", "SAVE" };
    const char* const kFaderLabels[] = { "DRUM 1", "DRUM 2", "DRUM 3", "SNARE", "CYM/CL", "HIHAT", "MAIN" };
    const char* const kEngineVoiceShort[] = { "D1", "D2", "D3", "SN", "CY", "HH" };

    /** Sequencer track (0-6) to engine voice (0-5): CH and OH share the hihat voice. */
    int engineVoice (int track) { return track >= 6 ? 5 : track; }

    juce::String upper (const char* s) { return juce::String (s).toUpperCase(); }
}

PanelView::PanelView (ElixirProcessor& p) : processor (p), st (p.panelState)
{
    for (const auto& spec : elixir::soundParams())
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*> (p.parameters.getParameter (spec.id)))
            paramByPar[spec.par] = prm;
    tempoParam = p.parameters.getParameter (elixir::kTempoId);
    syncParam = p.parameters.getParameter (elixir::kSyncTempoId);
    sourceParam = p.parameters.getParameter (elixir::kSourceId);
    srrParam = p.parameters.getParameter ("glob_srr");
    for (int t = 0; t < 7; ++t)
        muteParams[(size_t) t] = p.parameters.getParameter (elixir::kMuteIds[t]);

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

    lastRecorded = processor.recordedHits.load();
    refresh();
    startTimerHz (30);
}

PanelView::~PanelView()
{
    for (auto& f : faders)
        f.setLookAndFeel (nullptr);
}

elixir::Sequencer& PanelView::seq() const { return processor.sequencer; }

int PanelView::activeSlot() const
{
    const int held = seq().uiHeldSlot.load();
    return held >= 0 ? held : juce::jlimit (0, elixir::kPatternSlots - 1, seq().selectedSlot.load());
}

elixir::Pattern& PanelView::pattern() const { return seq().patterns[(size_t) activeSlot()]; }

void PanelView::markChanged() { processor.markStateChanged(); }

// ---- targets ------------------------------------------------------------------------------------

PanelView::Target PanelView::targetFor (const MenuEntry& e) const
{
    Target t;
    if (e.par < 0)
        return t;
    t.label = upper (e.shortName);
    t.longName = juce::String (e.category) + " " + e.longName;
    t.dtype = e.dtype;

    if (e.par >= PAR_VOICE_LFO1 && e.par <= PAR_VOICE_LFO6)
    {
        t.kind = Target::LfoVoice;
        t.voice = e.par - PAR_VOICE_LFO1;
    }
    else if (e.par >= PAR_TARGET_LFO1 && e.par <= PAR_TARGET_LFO6)
    {
        t.kind = Target::LfoDest;
        t.voice = e.par - PAR_TARGET_LFO1;
        t.param = paramByPar.count (e.par) ? paramByPar.at (e.par) : nullptr;
    }
    else if (e.par == PAR_TRACK_LENGTH)
    {
        t.kind = Target::TrackLength;
        t.track = st.voice;
    }
    else if (e.par >= PAR_MIDI_NOTE1 && e.par <= PAR_MIDI_NOTE1 + 6)
    {
        t.kind = Target::TrackNote;
        t.track = e.par - PAR_MIDI_NOTE1;
    }
    else if (e.par >= PAR_MIDI_CHAN_1 && e.par <= PAR_MIDI_CHAN_1 + 6)
        t.kind = Target::Channel;
    else if (auto it = paramByPar.find (e.par); it != paramByPar.end())
    {
        t.kind = Target::Param;
        t.param = it->second;
    }
    else
        t.kind = Target::NotAvailable;   // e.g. audio out routing (multi-out comes later)
    return t;
}

std::array<PanelView::Target, 8> PanelView::currentTargets() const
{
    std::array<Target, 8> out;
    auto make = [] (Target::Kind k, const char* label, const char* longName, int dtype = 1)
    {
        Target t;
        t.kind = k;
        t.label = label;
        t.longName = longName;
        t.dtype = dtype;
        return t;
    };

    switch (st.mode)
    {
        case Step:
            out[0] = make (Target::StepVelocity, "VEL", "Step Velocity");
            out[1] = make (Target::NotAvailable, "NTE", "Step Note");
            out[2] = make (Target::StepProbability, "PRB", "Step Probability");
            out[4] = make (Target::NotAvailable, "FLM", "Step Flam");
            out[5] = make (Target::NotAvailable, "SHF", "Step Shift");
            break;
        case Perf:
            out[0] = make (Target::Tempo, "BPM", "Sequencr Tempo");
            out[1] = make (Target::NotAvailable, "RLL", "Sequencr Roll");
            out[2] = make (Target::NotAvailable, "XFD", "Sound Morph");
            out[3] = make (Target::Param, "SRT", "Global Sample Rate");
            out[3].param = srrParam;
            out[4] = make (Target::Swing, "SHF", "Sequencr Shuffle");
            break;
        case Config:
            out[0] = make (Target::Tempo, "BPM", "Sequencr Tempo");
            out[1] = make (Target::Swing, "SHF", "Sequencr Shuffle");
            out[2] = make (Target::Sync, "SNC", "Sync To DAW Tempo");
            out[3] = make (Target::Source, "SRC", "Trigger Source");
            break;
        default:
            for (int i = 0; i < 8; ++i)
                out[(size_t) i] = targetFor (kMenuPages[st.voice][st.page][i]);
            break;
    }
    return out;
}

void PanelView::rangeOf (const Target& t, int& lo, int& hi) const
{
    lo = 0;
    hi = 0;
    switch (t.kind)
    {
        case Target::Param:
            if (t.param != nullptr)
            {
                const auto& r = t.param->getNormalisableRange();
                lo = (int) r.start;
                hi = (int) r.end;
            }
            break;
        case Target::LfoVoice: hi = 6; break;
        case Target::LfoDest:
        {
            const int voice = valueOf ([&] { Target v = t; v.kind = Target::LfoVoice; return v; }()) - 1;
            int n = 0;
            for (int i = 0; i < elixir::fwp::kNumModTargets; ++i)
                if (kModTargets[i].voice == voice) ++n;
            hi = juce::jmax (0, n - 1);
            break;
        }
        case Target::TrackLength: lo = 1; hi = elixir::kSeqSteps; break;
        case Target::TrackNote: hi = 127; break;
        case Target::StepVelocity: hi = 127; break;
        case Target::StepProbability: hi = 100; break;
        case Target::Tempo: lo = 40; hi = 300; break;
        case Target::Sync: hi = 1; break;
        case Target::Source: hi = 2; break;
        case Target::Swing: hi = 127; break;
        default: break;
    }
}

int PanelView::valueOf (const Target& t) const
{
    switch (t.kind)
    {
        case Target::Param:
            return t.param != nullptr ? juce::roundToInt (t.param->convertFrom0to1 (t.param->getValue())) : 0;
        case Target::LfoVoice:
        case Target::LfoDest:
        {
            auto* target = paramByPar.count (PAR_TARGET_LFO1 + t.voice) ? paramByPar.at (PAR_TARGET_LFO1 + t.voice) : nullptr;
            const int idx = target != nullptr ? juce::roundToInt (target->convertFrom0to1 (target->getValue())) : 0;
            const int voice = kModTargets[juce::jlimit (0, elixir::fwp::kNumModTargets - 1, idx)].voice;
            if (t.kind == Target::LfoVoice)
                return voice + 1;   // 0 = global targets
            int pos = 0;
            for (int i = 0; i < idx; ++i)
                if (kModTargets[i].voice == voice) ++pos;
            return pos;
        }
        case Target::TrackLength: return pattern().length[t.track].load();
        case Target::TrackNote: return processor.getTrackNote (t.track);
        case Target::StepVelocity: return pattern().velocity[st.voice][st.step].load();
        case Target::StepProbability: return pattern().probability[st.voice][st.step].load();
        case Target::Tempo: return juce::roundToInt (processor.uiTempo.load());
        case Target::Sync: return syncParam != nullptr && syncParam->getValue() > 0.5f ? 1 : 0;
        case Target::Source: return sourceParam != nullptr ? juce::roundToInt (sourceParam->convertFrom0to1 (sourceParam->getValue())) : 2;
        case Target::Swing: return pattern().shuffle.load();
        default: return 0;
    }
}

juce::String PanelView::textOf (const Target& t) const
{
    if (t.kind == Target::None)
        return {};
    if (t.kind == Target::NotAvailable)
        return "---";
    if (t.kind == Target::Channel)
        return "all";
    const int v = valueOf (t);
    switch (t.kind)
    {
        case Target::Param:
        {
            if (t.param == nullptr) return "---";
            if (dynamic_cast<juce::AudioParameterBool*> (t.param) != nullptr)
                return v != 0 ? "on" : "off";
            if (dynamic_cast<juce::AudioParameterChoice*> (t.param) != nullptr)
            {
                auto s = t.param->getCurrentValueAsText();
                // target names repeat the voice ("D1 Coarse"): the voice is already on screen
                for (auto* pre : kEngineVoiceShort)
                    if (s.startsWith (juce::String (pre) + " "))
                        return s.fromFirstOccurrenceOf (" ", false, false);
                return s;
            }
            if (t.dtype == kDtypePm63)
                return (v - 63 > 0 ? "+" : "") + juce::String (v - 63);
            return juce::String (v);
        }
        case Target::LfoVoice: return v == 0 ? "all" : juce::String (kEngineVoiceShort[v - 1]);
        case Target::LfoDest:
        {
            auto* target = paramByPar.count (PAR_TARGET_LFO1 + t.voice) ? paramByPar.at (PAR_TARGET_LFO1 + t.voice) : nullptr;
            if (target == nullptr) return "---";
            auto s = target->getCurrentValueAsText();
            for (auto* pre : kEngineVoiceShort)
                if (s.startsWith (juce::String (pre) + " "))
                    return s.fromFirstOccurrenceOf (" ", false, false);
            return s;
        }
        case Target::TrackNote: return juce::MidiMessage::getMidiNoteName (v, true, true, 3) + " " + juce::String (v);
        case Target::StepVelocity: return v == 0 ? "off" : juce::String (v);
        case Target::StepProbability: return juce::String (v) + "%";
        case Target::Tempo: return juce::String (processor.uiTempo.load(), 1);
        case Target::Sync: return v != 0 ? "on" : "off";
        case Target::Source: return juce::StringArray { "int", "midi", "both" }[v];
        default: return juce::String (v);
    }
}

void PanelView::beginGesture (const Target& t)
{
    juce::RangedAudioParameter* prm = t.param;
    if (t.kind == Target::Tempo) prm = tempoParam;
    if (t.kind == Target::LfoVoice || t.kind == Target::LfoDest)
        prm = paramByPar.count (PAR_TARGET_LFO1 + t.voice) ? paramByPar.at (PAR_TARGET_LFO1 + t.voice) : nullptr;
    if (prm != nullptr && (t.kind == Target::Param || t.kind == Target::Tempo || t.kind == Target::LfoVoice || t.kind == Target::LfoDest))
        prm->beginChangeGesture();
}

void PanelView::endGesture (const Target& t)
{
    juce::RangedAudioParameter* prm = t.param;
    if (t.kind == Target::Tempo) prm = tempoParam;
    if (t.kind == Target::LfoVoice || t.kind == Target::LfoDest)
        prm = paramByPar.count (PAR_TARGET_LFO1 + t.voice) ? paramByPar.at (PAR_TARGET_LFO1 + t.voice) : nullptr;
    if (prm != nullptr && (t.kind == Target::Param || t.kind == Target::Tempo || t.kind == Target::LfoVoice || t.kind == Target::LfoDest))
        prm->endChangeGesture();
}

void PanelView::nudge (const Target& t, int delta)
{
    int lo = 0, hi = 0;
    rangeOf (t, lo, hi);
    if (hi <= lo && t.kind != Target::Tempo)
        return;
    if (t.kind == Target::Tempo)
    {
        // turning the tempo means setting your own: SYNC goes off
        if (syncParam != nullptr && syncParam->getValue() > 0.5f)
        {
            syncParam->beginChangeGesture();
            syncParam->setValueNotifyingHost (0.0f);
            syncParam->endChangeGesture();
        }
        const float now = tempoParam->convertFrom0to1 (tempoParam->getValue());
        tempoParam->setValueNotifyingHost (tempoParam->convertTo0to1 (juce::jlimit (40.0f, 300.0f, std::round (now) + (float) delta)));
        return;
    }
    setValue (t, juce::jlimit (lo, hi, valueOf (t) + delta));
}

void PanelView::setValue (const Target& t, int v)
{
    switch (t.kind)
    {
        case Target::Param:
            if (t.param != nullptr)
                t.param->setValueNotifyingHost (t.param->convertTo0to1 ((float) v));
            break;
        case Target::LfoVoice:
        case Target::LfoDest:
        {
            auto* target = paramByPar.count (PAR_TARGET_LFO1 + t.voice) ? paramByPar.at (PAR_TARGET_LFO1 + t.voice) : nullptr;
            if (target == nullptr) break;
            int voice = t.kind == Target::LfoVoice ? v - 1 : valueOf ([&] { Target x = t; x.kind = Target::LfoVoice; return x; }()) - 1;
            const int wantPos = t.kind == Target::LfoVoice ? (voice < 0 ? 0 : 0) : v;
            int pos = 0, idx = 0;
            for (int i = 0; i < elixir::fwp::kNumModTargets; ++i)
                if (kModTargets[i].voice == voice)
                {
                    if (pos == wantPos) { idx = i; break; }
                    ++pos;
                }
            target->setValueNotifyingHost (target->convertTo0to1 ((float) idx));
            break;
        }
        case Target::TrackLength:
            pattern().length[t.track] = (uint8_t) v;
            markChanged();
            break;
        case Target::TrackNote:
            processor.assignNote (t.track, v);
            markChanged();
            break;
        case Target::StepVelocity:
            pattern().velocity[st.voice][st.step] = (uint8_t) v;
            markChanged();
            break;
        case Target::StepProbability:
            pattern().probability[st.voice][st.step] = (uint8_t) v;
            markChanged();
            break;
        case Target::Sync:
            syncParam->beginChangeGesture();
            syncParam->setValueNotifyingHost (v != 0 ? 1.0f : 0.0f);
            syncParam->endChangeGesture();
            break;
        case Target::Source:
            sourceParam->beginChangeGesture();
            sourceParam->setValueNotifyingHost (sourceParam->convertTo0to1 ((float) v));
            sourceParam->endChangeGesture();
            break;
        case Target::Swing:
            pattern().shuffle = (uint8_t) v;
            markChanged();
            break;
        default:
            break;
    }
}

// ---- cursor and pages ---------------------------------------------------------------------------

bool PanelView::pageHasSecondHalf (int page) const
{
    if (st.mode == Step || st.mode == Perf)
        return true;
    if (st.mode == Config)
        return false;
    for (int i = 4; i < 8; ++i)
        if (kMenuPages[st.voice][page][i].par >= 0)
            return true;
    return false;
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
            if (kMenuPages[st.voice][p][i].par >= 0)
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
        if (auto* m = muteParams[(size_t) voice])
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
    if (kMenuPages[voice][st.page][st.cursor].par < 0)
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
    const int src = sourceParam != nullptr ? juce::roundToInt (sourceParam->convertFrom0to1 (sourceParam->getValue())) : 2;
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
        const bool muted = muteParams[(size_t) v] != nullptr && muteParams[(size_t) v]->getValue() > 0.5f;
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
}
