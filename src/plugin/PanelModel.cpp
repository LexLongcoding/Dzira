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

const MenuEntry& PanelModel::fxEntry (int type, int slot)
{
    return kFxPages[juce::jlimit (0, 4, type)][slot];
}

int PanelModel::fxType() const
{
    auto it = paramByPar.find (elixir::fwp::PAR_FX_TYPE);
    return it == paramByPar.end() ? 0 : juce::roundToInt (it->second->convertFrom0to1 (it->second->getValue()));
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
    if (held >= 0) return held;
    if (seq().songMode.load() && seq().uiPlayingSlot.load() >= 0) return seq().uiPlayingSlot.load();   // song plays
    return juce::jlimit (0, elixir::kPatternSlots - 1, seq().selectedSlot.load());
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
    else if (e.par >= PAR_VEL_DEST_1 && e.par <= PAR_VEL_DEST_6)
    {
        // like the firmware's menu: only "Off" or one of this voice's own parameters
        t.kind = Target::VeloDest;
        t.voice = e.par - PAR_VEL_DEST_1;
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
            // 1/2: the step; 2/2: its two parameter locks (firmware step page 2: DST VAL DST VAL)
            out[0] = make (Target::StepVelocity, "VEL", "Step Velocity");
            out[1] = make (Target::StepProbability, "PRB", "Step Probability");
            out[2] = make (Target::StepRoll, "FLM", "Step Roll (flam)");
            out[3] = make (Target::StepShift, "SHF", "Step Shift");
            for (int k = 0; k < 2; ++k)
            {
                out[(size_t) (4 + 2 * k)] = make (Target::StepLockDest, k == 0 ? "DS1" : "DS2", k == 0 ? "Lock 1 Parameter" : "Lock 2 Parameter");
                out[(size_t) (5 + 2 * k)] = make (Target::StepLockVal, k == 0 ? "VA1" : "VA2", k == 0 ? "Lock 1 Value" : "Lock 2 Value");
                out[(size_t) (4 + 2 * k)].track = out[(size_t) (5 + 2 * k)].track = k;
            }
            break;
        case Perf:
            out[0] = make (Target::Tempo, "BPM", "Sequencr Tempo");
            out[1] = make (Target::RollRate, "RLL", "Sequencr Roll");
            out[2] = make (Target::Param, "XFD", "Sound Morph");
            out[2].param = processor.parameters.getParameter (elixir::kMorphId);
            out[3] = make (Target::Param, "SRT", "Global Sample Rate");
            out[3].param = srrParam;
            out[4] = make (Target::Swing, "SHF", "Sequencr Shuffle");
            break;
        case Fx:
            for (int i = 0; i < 8; ++i)
                out[(size_t) i] = targetFor (fxEntry (fxType(), i));
            break;
        case Load:
            out[0] = make (Target::FileKind, "TYP", "Load Type");
            out[1] = make (Target::FileIndex, "NUM", "Load Entry");
            break;
        case Save:
            out[0] = make (Target::FileKind, "TYP", "Save Type");
            out[1] = make (Target::SaveCursor, "POS", "Name Position");
            out[2] = make (Target::SaveChar, "CHR", "Name Letter");
            break;
        case Song:
            out[0] = make (Target::SongPos, "POS", "Song Position");
            out[1] = make (Target::SongEntry, "PAT", "Song Pattern");
            out[2] = make (Target::SongOn, "SNG", "Song Mode");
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
        case Target::VeloDest:
            for (int i = 0; i < elixir::fwp::kNumModTargets; ++i)
                if (kModTargets[i].voice == t.voice) ++hi;     // 0 = off, 1..n = this voice's targets
            break;
        case Target::TrackLength: lo = 1; hi = elixir::kSeqSteps; break;
        case Target::TrackNote: hi = 127; break;
        case Target::StepVelocity: hi = 127; break;
        case Target::StepProbability: hi = 100; break;
        case Target::StepRoll: hi = elixir::kRollOptions - 1; break;
        case Target::RollRate: hi = elixir::kLiveRollRates - 1; break;
        case Target::StepLockDest:
        {
            const int voice = st.voice < 5 ? st.voice : 5;
            for (int i = 0; i < elixir::fwp::kNumModTargets; ++i)
                if (kModTargets[i].voice == voice) ++hi;     // 0 = off, 1..n = this voice's parameters
            break;
        }
        case Target::StepLockVal:
            if (auto* prm = lockParam (pattern().lockTarget[st.voice][st.step][t.track].load()))
            {
                const auto& r = prm->getNormalisableRange();
                lo = juce::jmax (0, (int) r.start);
                hi = juce::jmin (127, (int) r.end);
            }
            break;
        case Target::StepShift: lo = -elixir::kMaxShift; hi = elixir::kMaxShift; break;
        case Target::Tempo: lo = 40; hi = 300; break;
        case Target::Sync: hi = 1; break;
        case Target::Source: hi = 2; break;
        case Target::Swing: hi = 127; break;
        case Target::FileKind: hi = 3; break;
        case Target::FileIndex: hi = juce::jmax (0, numEntries() - 1); break;
        case Target::SaveCursor: hi = 7; break;
        case Target::SongPos: hi = elixir::kSongLength - 1; break;
        case Target::SongEntry: hi = elixir::kPatternSlots + 1; break;   // 1-16, LOOP, END
        case Target::SongOn: hi = 1; break;
        case Target::SaveChar: hi = (int) std::strlen (kNameChars) - 1; break;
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
        case Target::VeloDest:
        {
            const int idx = t.param != nullptr ? juce::roundToInt (t.param->convertFrom0to1 (t.param->getValue())) : 0;
            if (idx <= 0 || idx >= elixir::fwp::kNumModTargets || kModTargets[idx].voice != t.voice)
                return 0;
            int pos = 1;
            for (int i = 0; i < idx; ++i)
                if (kModTargets[i].voice == t.voice) ++pos;
            return pos;
        }
        case Target::TrackLength: return pattern().length[t.track].load();
        case Target::TrackNote: return processor.getTrackNote (t.track);
        case Target::StepVelocity: return pattern().velocity[st.voice][st.step].load();
        case Target::StepProbability: return pattern().probability[st.voice][st.step].load();
        case Target::StepRoll: return pattern().roll[st.voice][st.step].load();
        case Target::RollRate: return seq().rollRate.load();
        case Target::StepLockDest:
        {
            const int idx = pattern().lockTarget[st.voice][st.step][t.track].load();
            const int voice = st.voice < 5 ? st.voice : 5;
            if (idx <= 0 || idx >= elixir::fwp::kNumModTargets || kModTargets[idx].voice != voice)
                return 0;
            int pos = 1;
            for (int i = 0; i < idx; ++i)
                if (kModTargets[i].voice == voice) ++pos;
            return pos;
        }
        case Target::StepLockVal: return pattern().lockValue[st.voice][st.step][t.track].load();
        case Target::StepShift: return pattern().shift[st.voice][st.step].load();
        case Target::Tempo: return juce::roundToInt (processor.uiTempo.load());
        case Target::Sync: return syncParam != nullptr && syncParam->getValue() > 0.5f ? 1 : 0;
        case Target::Source: return sourceParam != nullptr ? juce::roundToInt (sourceParam->convertFrom0to1 (sourceParam->getValue())) : 2;
        case Target::Swing: return pattern().shuffle.load();
        case Target::FileKind: return fileKind;
        case Target::FileIndex: return fileIndex;
        case Target::SaveCursor: return saveCursor;
        case Target::SongPos: return songCursor;
        case Target::SongEntry:
        {
            const int e = seq().song[(size_t) songCursor].load();
            return e >= 0 ? e : (e == elixir::kSongLoop ? elixir::kPatternSlots : elixir::kPatternSlots + 1);
        }
        case Target::SongOn: return seq().songMode.load() ? 1 : 0;
        case Target::SaveChar:
        {
            const auto c = saveName.paddedRight (' ', 8)[saveCursor];
            const int i = juce::String (kNameChars).indexOfChar (c);
            return juce::jmax (0, i);
        }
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
        case Target::VeloDest:
        {
            if (v == 0) return "Off";
            int pos = 0;
            for (int i = 0; i < elixir::fwp::kNumModTargets; ++i)
                if (kModTargets[i].voice == t.voice && ++pos == v)
                {
                    const juce::String s (kModTargets[i].label);
                    return s.fromFirstOccurrenceOf (" ", false, false);   // "D1 Coarse" -> "Coarse"
                }
            return "Off";
        }
        case Target::TrackNote: return juce::MidiMessage::getMidiNoteName (v, true, true, 3) + " " + juce::String (v);
        case Target::StepVelocity: return v == 0 ? "off" : juce::String (v);
        case Target::StepProbability: return juce::String (v) + "%";
        case Target::StepRoll: return v == 0 ? juce::String ("off") : "x" + juce::String (elixir::kRollHits[v]);
        case Target::RollRate: return elixir::kLiveRollNames[juce::jlimit (0, elixir::kLiveRollRates - 1, v)];
        case Target::StepLockDest:
        {
            const int idx = pattern().lockTarget[st.voice][st.step][t.track].load();
            if (v == 0 || idx <= 0) return "off";
            return juce::String (kModTargets[idx].label).fromFirstOccurrenceOf (" ", false, false);
        }
        case Target::StepLockVal:
        {
            auto* prm = lockParam (pattern().lockTarget[st.voice][st.step][t.track].load());
            if (prm == nullptr) return "---";
            return prm->getText (prm->convertTo0to1 ((float) v), 8);
        }
        case Target::StepShift: return v > 0 ? "+" + juce::String (v) : juce::String (v);
        case Target::Tempo: return juce::String (processor.uiTempo.load(), 1);
        case Target::Sync: return v != 0 ? "on" : "off";
        case Target::Source: return juce::StringArray { "int", "midi", "both" }[v];
        case Target::FileKind: return juce::StringArray { "kit", "morph", "pat", "setup" }[v];
        case Target::FileIndex: return juce::String (v + 1);
        case Target::SaveCursor: return juce::String (v + 1);
        case Target::SongPos: return juce::String (v + 1);
        case Target::SongEntry: return v < elixir::kPatternSlots ? juce::String (v + 1) : (v == elixir::kPatternSlots ? juce::String ("lp") : juce::String ("end"));
        case Target::SongOn: return v != 0 ? "on" : "off";
        case Target::SaveChar: { const char c = kNameChars[v]; return c == ' ' ? juce::String ("spc") : juce::String::charToString (c); }
        default: return juce::String (v);
    }
}

void PanelModel::beginGesture (const Target& t)
{
    juce::RangedAudioParameter* prm = t.param;
    if (t.kind == Target::Tempo) prm = tempoParam;
    if (t.kind == Target::LfoVoice || t.kind == Target::LfoDest)
        prm = paramByPar.count (PAR_TARGET_LFO1 + t.voice) ? paramByPar.at (PAR_TARGET_LFO1 + t.voice) : nullptr;
    if (prm != nullptr && (t.kind == Target::Param || t.kind == Target::Tempo || t.kind == Target::LfoVoice || t.kind == Target::LfoDest
                           || t.kind == Target::VeloDest))
        prm->beginChangeGesture();
}

void PanelModel::endGesture (const Target& t)
{
    juce::RangedAudioParameter* prm = t.param;
    if (t.kind == Target::Tempo) prm = tempoParam;
    if (t.kind == Target::LfoVoice || t.kind == Target::LfoDest)
        prm = paramByPar.count (PAR_TARGET_LFO1 + t.voice) ? paramByPar.at (PAR_TARGET_LFO1 + t.voice) : nullptr;
    if (prm != nullptr && (t.kind == Target::Param || t.kind == Target::Tempo || t.kind == Target::LfoVoice || t.kind == Target::LfoDest
                           || t.kind == Target::VeloDest))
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
        case Target::VeloDest:
        {
            if (t.param == nullptr) break;
            int idx = 0, pos = 0;
            if (v > 0)
                for (int i = 0; i < elixir::fwp::kNumModTargets; ++i)
                    if (kModTargets[i].voice == t.voice && ++pos == v) { idx = i; break; }
            t.param->setValueNotifyingHost (t.param->convertTo0to1 ((float) idx));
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
        case Target::SongPos:
            songCursor = juce::jlimit (0, elixir::kSongLength - 1, v);
            break;
        case Target::SongEntry:
            seq().song[(size_t) songCursor] = (int8_t) (v < elixir::kPatternSlots ? v : (v == elixir::kPatternSlots ? elixir::kSongLoop : elixir::kSongEnd));
            markChanged();
            break;
        case Target::SongOn:
            seq().songMode = v != 0;
            markChanged();
            break;
        case Target::StepRoll:
            pattern().roll[st.voice][st.step] = (uint8_t) v;
            markChanged();
            break;
        case Target::RollRate:
            seq().rollRate = juce::jlimit (0, elixir::kLiveRollRates - 1, v);
            markChanged();
            break;
        case Target::StepLockDest:
        {
            const int voice = st.voice < 5 ? st.voice : 5;
            int idx = 0, pos = 0;
            if (v > 0)
                for (int i = 0; i < elixir::fwp::kNumModTargets; ++i)
                    if (kModTargets[i].voice == voice && ++pos == v) { idx = i; break; }
            auto& p = pattern();
            p.lockTarget[st.voice][st.step][t.track] = (uint8_t) idx;
            // start from the parameter's current value, so picking it doesn't change the sound yet
            if (auto* prm = lockParam (idx))
                p.lockValue[st.voice][st.step][t.track] = (uint8_t) juce::jlimit (0, 127, juce::roundToInt (prm->convertFrom0to1 (prm->getValue())));
            markChanged();
            break;
        }
        case Target::StepLockVal:
            pattern().lockValue[st.voice][st.step][t.track] = (uint8_t) juce::jlimit (0, 127, v);
            markChanged();
            break;
        case Target::StepShift:
            pattern().shift[st.voice][st.step] = (int8_t) v;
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
        case Target::FileKind:
            // the morph kit is loaded, not saved: SAVE steps over it in the direction the knob turns
            // (kit -> pat, pat -> kit), instead of bouncing back to kit, which froze the knob
            if (st.mode == Save && v == 1)
                v = fileKind == 0 ? 2 : 0;
            fileKind = v;
            fileIndex = 0;
            overwriteArmed = false;
            refreshFiles();
            if (st.mode == Save)
                saveName = fileKind == 0 ? processor.getKitName() : (fileKind == 2 ? juce::String ("PATTERNS") : juce::String ("SETUP"));
            break;
        case Target::FileIndex:
            fileIndex = v;
            break;
        case Target::SaveCursor:
            saveCursor = v;
            break;
        case Target::SaveChar:
        {
            auto name = saveName.paddedRight (' ', 8).substring (0, 8);
            name = name.replaceSection (saveCursor, 1, juce::String::charToString (kNameChars[v]));
            saveName = name.trimEnd();
            overwriteArmed = false;
            break;
        }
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
    if (st.mode == Fx)
    {
        for (int i = 4; i < 8; ++i)
            if (fxEntry (fxType(), i).par >= 0)
                return true;
        return false;
    }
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
    else if (st.mode == Load)
        fileIndex = juce::jlimit (0, juce::jmax (0, numEntries() - 1), fileIndex + dir);
    else if (st.mode == Save)
    {
        Target t;
        t.kind = Target::SaveChar;
        nudge (t, dir);
    }
    else if (st.mode == Pattern)
        seq().selectedSlot = juce::jlimit (0, elixir::kPatternSlots - 1, seq().selectedSlot.load() + dir);
    else if (st.mode == Song)
        songCursor = juce::jlimit (0, elixir::kSongLength - 1, songCursor + dir);   // firmware: encoder scrolls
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
    else if (st.mode == Load)
        executeLoad();
    else if (st.mode == Save)
        executeSave();
    else if (st.mode == Voice || st.mode == Step || st.mode == Perf || st.mode == Config || st.mode == Fx)
        st.edit = ! st.edit;
}

void PanelModel::recPressed() { processor.recEnabled = ! processor.recEnabled.load(); }
void PanelModel::playPressed()
{
    if (shiftOn)
    {
        // firmware: SHIFT+PLAY starts in song mode
        shiftOn = false;
        seq().songMode = true;
        processor.playRequested = true;
        markChanged();
        return;
    }
    processor.playRequested = ! processor.playRequested.load();
}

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
    seq().rollHeld = 0;   // leaving PERF: no roll stays on
    st.edit = false;
    const int previousMode = st.mode;
    juce::ignoreUnused (previousMode);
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
        case 2:   // LOAD; pressed again: load the entry shown
            if (st.mode == Load) { executeLoad(); break; }
            st.mode = Load;
            st.half = 0;      // the 4 knobs must be on TYP/NUM, not the second half of the last page
            st.cursor = 0;
            if (fileKind > 3) fileKind = 0;
            refreshFiles();
            break;
        case 3:   // SAVE; pressed again: save
            if (st.mode == Save) { executeSave(); break; }
            st.mode = Save;
            st.half = 0;      // the 4 knobs must be on TYP/POS/CHR, not the second half of the last page
            st.cursor = 0;
            if (fileKind == 1) fileKind = 0;
            saveName = fileKind == 0 ? processor.getKitName() : (fileKind == 2 ? juce::String ("PATTERNS") : juce::String ("SETUP"));
            saveCursor = 0;
            overwriteArmed = false;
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
            p.copyTrack (p, copySource, voice);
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

void PanelModel::shiftFunction (int stepNumber)
{
    shiftOn = false;
    switch (stepNumber)
    {
        case 8:  st.mode = Load; st.half = 0; st.cursor = 0; fileKind = 0; refreshFiles(); break;   // KIT: the kit list
        case 10: st.mode = Song; st.half = 0; st.cursor = 0; st.edit = false; break;   // SONG: the song list
        case 9:  st.mode = Load; st.half = 0; st.cursor = 0; fileKind = 1; fileIndex = 0; refreshFiles(); break;   // MORPH: the morph kit list
        case 11: st.mode = Load; st.half = 0; st.cursor = 0; fileKind = 3; fileIndex = 0; refreshFiles(); break;   // PROJECT: setups
        case 12: st.mode = Config; st.cursor = 0; st.half = 0; st.edit = false; break;
        case 15:   // FX page; pressed again: its other 4 parameters
            if (st.mode == Fx && pageHasSecondHalf (0)) { st.half = 1 - st.half; st.cursor = st.half * 4; }
            else { st.mode = Fx; st.half = 0; st.cursor = 0; }
            st.edit = false;
            break;
        case 14: st.mode = st.mode == LastStep ? LastStepAll : LastStep; break;
        case 16: st.mode = Pattern; break;
        case 13:   // RELOAD: undo sound edits since the kit was loaded / saved (asks first)
            if (reloadArmed)
            {
                reloadArmed = false;
                processor.reloadKit();
                flash = "RELOADED KIT " + processor.getKitName().toUpperCase();
                messageTimer = 45;
            }
            else
            {
                reloadArmed = true;
                flash = "RELOAD: SHIFT+13 again undoes\nyour sound edits since " + processor.getKitName().toUpperCase() + "\nwas loaded or saved";
                messageTimer = 90;
            }
            return;
        default: break;
    }
    reloadArmed = false;
}

bool PanelModel::shiftFunctionActive (int stepNumber) const
{
    switch (stepNumber)
    {
        case 8:  return st.mode == Load && fileKind == 0;
        case 9:  return st.mode == Load && fileKind == 1;
        case 11: return st.mode == Load && fileKind == 3;
        case 10: return st.mode == Song;
        case 12: return st.mode == Config;
        case 14: return st.mode == LastStep || st.mode == LastStepAll;
        case 15: return st.mode == Fx;
        case 16: return st.mode == Pattern;
        default: return false;
    }
}

void PanelModel::stepReleased (int index)
{
    if (index >= 0 && index < elixir::kSeqTracks)
        seq().rollHeld = seq().rollHeld.load() & ~(1u << index);
}

bool PanelModel::stepPressed (int index, bool popup)
{
    const int step = st.bar * 16 + index;

    if (shiftOn)
    {
        shiftFunction (index + 1);
        return false;
    }

    switch (st.mode)
    {
        case Perf:
            // firmware: in PERF mode step buttons 1-7 hold a live roll of that track
            if (index < elixir::kSeqTracks)
            {
                seq().rollHeld = seq().rollHeld.load() | (1u << index);
                processor.rollShots = processor.rollShots.load() | (1u << index);   // one hit if nothing plays
            }
            break;
        case Song:
            seq().song[(size_t) songCursor] = (int8_t) index;
            if (songCursor < elixir::kSongLength - 1)
                ++songCursor;
            markChanged();
            break;
        case Pattern:
        {
            if (copyStage == 1) { copySource = index; copyStage = 2; break; }
            if (copyStage == 2)
            {
                seq().patterns[(size_t) index].copyFrom (seq().patterns[(size_t) copySource]);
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
            if (st.step == step)
                st.half = 1 - st.half;    // the selected step again: 1/2 <-> 2/2 (parameter locks)
            else
                st.step = step;
            break;
        default:
        {
            if (copyStage == 1) { copySource = step; copyStage = 2; break; }
            if (copyStage == 2)
            {
                auto& p = pattern();
                p.copyStep (p, st.voice, copySource, st.voice, step);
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
    if (shiftOn && st.mode == Song)
    {
        // firmware: in song mode SHIFT+COPY = CLEAR removes the current row
        shiftOn = false;
        seq().songDelete (songCursor);
        flash = "DELETED ROW " + juce::String (songCursor + 1);
        messageTimer = 45;
        markChanged();
    }
    else if (shiftOn)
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
        p.clearTrack (st.voice);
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

juce::RangedAudioParameter* PanelModel::lockParam (int targetIndex) const
{
    if (targetIndex <= 0 || targetIndex >= elixir::fwp::kNumModTargets)
        return nullptr;
    const auto it = paramByPar.find (kModTargets[targetIndex].param);
    return it != paramByPar.end() ? it->second : nullptr;
}

juce::String PanelModel::lockText (int track, int step, int slot) const
{
    const auto& p = pattern();
    const int idx = p.lockTarget[track][step][slot].load();
    auto* prm = lockParam (idx);
    if (prm == nullptr) return "off";
    return juce::String (kModTargets[idx].label) + " = " + prm->getText (prm->convertTo0to1 ((float) p.lockValue[track][step][slot].load()), 8);
}

bool PanelModel::lfoUnrouted() const
{
    const int voice = st.voice >= 6 ? 5 : st.voice;   // CH and OH share the hihat's LFO
    const auto it = paramByPar.find (elixir::fwp::PAR_TARGET_LFO1 + voice);
    if (it == paramByPar.end()) return false;
    const int idx = juce::roundToInt (it->second->convertFrom0to1 (it->second->getValue()));
    return idx <= 0 || idx >= elixir::fwp::kNumModTargets || kModTargets[idx].voice != voice;   // other voices' targets do nothing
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


// ---- LOAD / SAVE ----------------------------------------------------------------------------------

namespace
{
    ElixirProcessor::FileKind kindOf (int k)
    {
        using K = ElixirProcessor::FileKind;
        return k == 1 ? K::MorphKit : (k == 2 ? K::Patterns : (k == 3 ? K::Setup : K::Kit));
    }
}

void PanelModel::refreshFiles()
{
    files.clear();
    const auto kind = kindOf (fileKind);
    const auto folder = ElixirProcessor::folderFor (kind);
    if (folder.isDirectory())
    {
        files = folder.findChildFiles (juce::File::findFiles, false, ElixirProcessor::wildcardFor (kind));
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
                   { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    }
    fileIndex = juce::jlimit (0, juce::jmax (0, numEntries() - 1), fileIndex);
}

int PanelModel::numEntries() const
{
    // kits start with the init kit; the morph list also offers "this kit" (morph from the current sound)
    return files.size() + (fileKind == 0 ? 1 : (fileKind == 1 ? 2 : 0));
}

juce::String PanelModel::entryName (int index) const
{
    const int fixed = fileKind == 0 ? 1 : (fileKind == 1 ? 2 : 0);
    if (fileKind == 0 && index == 0) return "INIT KIT";
    if (fileKind == 1 && index == 0) return "INIT KIT";
    if (fileKind == 1 && index == 1) return "THIS KIT (copy)";
    const int f = index - fixed;
    if (f < 0 || f >= files.size())
        return {};
    if (fileKind <= 1)
    {
        ElixirProcessor::Kit kit;
        if (ElixirProcessor::readSnd (files[f], kit))
            return kit.name;
    }
    return files[f].getFileNameWithoutExtension();
}

bool PanelModel::executeLoad()
{
    const int fixed = fileKind == 0 ? 1 : (fileKind == 1 ? 2 : 0);
    bool ok = false;
    if (fileKind <= 1 && fileIndex == 0)
    {
        ElixirProcessor::Kit init;
        init.name = "INIT";
        for (int i = 0; i < elixir::fwp::kNumSoundParams; ++i)
            init.values[(size_t) i] = elixir::fwp::kInitKit[i];
        init.values[elixir::fwp::PAR_VOLUME_MOD_ON_OFF1] = 1;   // Elixir's default: velocity > volume on
        for (int v = 1; v < 6; ++v)
            init.values[(size_t) (elixir::fwp::PAR_VOLUME_MOD_ON_OFF1 + v)] = 1;
        if (fileKind == 0) processor.applyKit (init); else processor.setMorphKit (init);
        ok = true;
    }
    else if (fileKind == 1 && fileIndex == 1)
    {
        processor.setMorphKit (processor.currentKit());
        ok = true;
    }
    else
    {
        const int f = fileIndex - fixed;
        if (f >= 0 && f < files.size())
            ok = processor.loadFile (kindOf (fileKind), files[f]);
    }
    flash = ok ? "LOADED " + entryName (fileIndex).toUpperCase() : juce::String ("COULD NOT LOAD THAT FILE");
    messageTimer = 60;
    if (ok) markChanged();
    return ok;
}

juce::File PanelModel::saveTarget() const
{
    auto name = saveName.trim().isEmpty() ? juce::String ("UNNAMED") : saveName.trim();
    name = juce::File::createLegalFileName (name);
    return ElixirProcessor::folderFor (kindOf (fileKind)).getChildFile (name + ElixirProcessor::extensionFor (kindOf (fileKind)));
}

bool PanelModel::executeSave (bool confirmed)
{
    const auto file = saveTarget();
    if (file.existsAsFile() && ! overwriteArmed && ! confirmed)
    {
        overwriteArmed = true;   // the display asks; press again to overwrite
        return false;
    }
    overwriteArmed = false;
    const bool ok = processor.saveFile (kindOf (fileKind), file, saveName.trim().isEmpty() ? juce::String ("UNNAMED") : saveName.trim());
    flash = ok ? "SAVED " + file.getFileName() : juce::String ("COULD NOT SAVE");
    messageTimer = 60;
    if (ok)
    {
        refreshFiles();
        markChanged();
    }
    return ok;
}
