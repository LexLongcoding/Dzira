#include "plugin/PanelModel.h"
#include "plugin/PluginProcessor.h"
#include "sequencer/Sequencer.h"

namespace
{
    using namespace elixir::fwp;
    #include "ui/MenuPages.inc"

    const char* const kEngineVoiceShort[] = { "D1", "D2", "D3", "SN", "CY", "HH" };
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

