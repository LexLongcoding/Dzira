#include "plugin/PanelModel.h"
#include "plugin/PluginProcessor.h"
#include "sequencer/Sequencer.h"

namespace
{
    using namespace elixir::fwp;
    #include "ui/MenuPages.inc"

    const char* const kEngineVoiceShort[] = { "D1", "D2", "D3", "SN", "CY", "HH" };
    const char* const kVoiceShort[] = { "D1", "D2", "D3", "SN", "CY", "CH", "OH" };
    juce::String upper (const char* s) { return juce::String (s).toUpperCase(); }
}

const MenuEntry& PanelModel::menuEntry (int voice, int page, int slot)
{
    return kMenuPages[voice][page][slot];
}

PanelModel::PanelModel (ElixirProcessor& p, PanelState& state) : processor (p), st (state)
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
}

elixir::Sequencer& PanelModel::seq() const { return processor.sequencer; }

int PanelModel::activeSlot() const
{
    const int held = seq().uiHeldSlot.load();
    return held >= 0 ? held : juce::jlimit (0, elixir::kPatternSlots - 1, seq().selectedSlot.load());
}

elixir::Pattern& PanelModel::pattern() const { return seq().patterns[(size_t) activeSlot()]; }

void PanelModel::markChanged() { processor.markStateChanged(); }

// ---- targets ------------------------------------------------------------------------------------

PanelModel::Target PanelModel::targetFor (const MenuEntry& e) const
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

std::array<PanelModel::Target, 8> PanelModel::currentTargets() const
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

void PanelModel::rangeOf (const Target& t, int& lo, int& hi) const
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

int PanelModel::valueOf (const Target& t) const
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

juce::String PanelModel::textOf (const Target& t) const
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

void PanelModel::beginGesture (const Target& t)
{
    juce::RangedAudioParameter* prm = t.param;
    if (t.kind == Target::Tempo) prm = tempoParam;
    if (t.kind == Target::LfoVoice || t.kind == Target::LfoDest)
        prm = paramByPar.count (PAR_TARGET_LFO1 + t.voice) ? paramByPar.at (PAR_TARGET_LFO1 + t.voice) : nullptr;
    if (prm != nullptr && (t.kind == Target::Param || t.kind == Target::Tempo || t.kind == Target::LfoVoice || t.kind == Target::LfoDest))
        prm->beginChangeGesture();
}

void PanelModel::endGesture (const Target& t)
{
    juce::RangedAudioParameter* prm = t.param;
    if (t.kind == Target::Tempo) prm = tempoParam;
    if (t.kind == Target::LfoVoice || t.kind == Target::LfoDest)
        prm = paramByPar.count (PAR_TARGET_LFO1 + t.voice) ? paramByPar.at (PAR_TARGET_LFO1 + t.voice) : nullptr;
    if (prm != nullptr && (t.kind == Target::Param || t.kind == Target::Tempo || t.kind == Target::LfoVoice || t.kind == Target::LfoDest))
        prm->endChangeGesture();
}

void PanelModel::nudge (const Target& t, int delta)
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

void PanelModel::setValue (const Target& t, int v)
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


bool PanelModel::pageHasSecondHalf (int page) const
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


// ---- buttons, encoder and cursor (the same for mouse clicks and MIDI-learned controls) ----------

void PanelModel::encoderTurn (int dir)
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
}

void PanelModel::encoderClick()
{
    if (st.mode == Clear)
        executeClear();
    else if (st.mode == Voice || st.mode == Step || st.mode == Perf || st.mode == Config)
        st.edit = ! st.edit;
}

void PanelModel::recPressed() { processor.recEnabled = ! processor.recEnabled.load(); }
void PanelModel::playPressed() { processor.playRequested = ! processor.playRequested.load(); }

void PanelModel::moveCursor (int inc)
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

void PanelModel::selectPressed (int page)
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
}

void PanelModel::modePressed (int mode)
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
}

void PanelModel::voicePressed (int voice)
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
}

bool PanelModel::stepPressed (int index, bool popup)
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
        return false;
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
            if (popup)
                return true;   // the view shows the trigger-key menu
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
            if (popup)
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
    return false;
}

void PanelModel::barPressed (int bar)
{
    st.bar = bar;
}

void PanelModel::shiftPressed()
{
    shiftOn = ! shiftOn;
}

void PanelModel::copyPressed()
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
}

void PanelModel::executeClear()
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

bool PanelModel::lfoUnrouted() const
{
    const int voice = st.voice >= 6 ? 5 : st.voice;   // CH and OH share the hihat's LFO
    const auto it = paramByPar.find (elixir::fwp::PAR_TARGET_LFO1 + voice);
    return it != paramByPar.end() && juce::roundToInt (it->second->convertFrom0to1 (it->second->getValue())) == 0;
}

bool PanelModel::veloUnrouted() const
{
    const int voice = st.voice >= 6 ? 5 : st.voice;
    const auto it = paramByPar.find (elixir::fwp::PAR_VEL_DEST_1 + voice);
    return it != paramByPar.end() && juce::roundToInt (it->second->convertFrom0to1 (it->second->getValue())) == 0;
}

void PanelModel::hintIfUnrouted (int slot)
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

void PanelModel::showNotYet (const juce::String& what)
{
    notYetText = what;
    st.mode = NotYet;
}

