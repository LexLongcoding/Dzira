#include "plugin/PluginProcessor.h"
#include "ui/PluginEditor.h"

namespace
{
    const char* const kNoteMapTag = "NoteMap";
    const char* const kSequencerTag = "Sequencer";
    const char* const kPatternTag = "Pattern";
    const char* const kTrackKeys[elixir::NumTracks] = { "d1", "d2", "d3", "sn", "cy", "ch", "oh" };

    juce::String ownerKey (int owner)
    {
        return owner < elixir::NumTracks ? juce::String (kTrackKeys[owner])
                                         : "s" + juce::String (owner - elixir::NumTracks + 1);
    }
}

ElixirProcessor::ElixirProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "ElixirState", elixir::createParameterLayout())
{
    for (const auto& spec : elixir::soundParams())
        rawParams.push_back (parameters.getRawParameterValue (spec.id));
    sentValues.assign (rawParams.size(), -1);

    for (size_t i = 0; i < faders.size(); ++i)
        faders[i] = parameters.getRawParameterValue (elixir::kFaderIds[i]);

    sourceParam = parameters.getRawParameterValue (elixir::kSourceId);
    tempoParam = parameters.getRawParameterValue (elixir::kTempoId);
    syncTempoParam = parameters.getRawParameterValue (elixir::kSyncTempoId);
    for (size_t i = 0; i < muteParams.size(); ++i)
        muteParams[i] = parameters.getRawParameterValue (elixir::kMuteIds[i]);
    for (size_t i = 0; i < soloParams.size(); ++i)
        soloParams[i] = parameters.getRawParameterValue (elixir::kSoloIds[i]);

    for (int o = 0; o < kNumKeyOwners; ++o)
        keyNotes[(size_t) o] = defaultNote (o);
    noteHolds.fill (-1);

    model = std::make_unique<PanelModel> (*this, panelState);
    learn = std::make_unique<MidiLearn> (*this);
    learn->loadDefault();   // a new instance starts with the saved default links (a project replaces them)
}

void ElixirProcessor::prepareToPlay (double sampleRate, int)
{
    currentRate = sampleRate;
    adapter.prepare (sampleRate);
    setLatencySamples (adapter.getLatencySamples());
    std::fill (sentValues.begin(), sentValues.end(), -1);   // re-send everything
    applyParameters();
}

bool ElixirProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void ElixirProcessor::applyParameters() noexcept
{
    auto& engine = adapter.engine;
    const auto& specs = elixir::soundParams();
    for (size_t i = 0; i < specs.size(); ++i)
    {
        const int value = (int) std::lround (rawParams[i]->load (std::memory_order_relaxed));
        if (value != sentValues[i])
        {
            sentValues[i] = value;
            engine.setParam (specs[i].par, value);
        }
    }

    for (int v = 0; v < elixir::SoundEngine::kNumVoices; ++v)
        engine.setFader (v, faders[(size_t) v]->load (std::memory_order_relaxed));
}

void ElixirProcessor::renderSegment (juce::AudioBuffer<float>& buffer, int start, int end) noexcept
{
    if (end <= start)
        return;

    auto* left = buffer.getWritePointer (0, start);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1, start) : nullptr;

    if (right != nullptr)
    {
        adapter.render (left, right, end - start);
        return;
    }

    float tmp[512];
    for (int pos = 0; pos < end - start; pos += 512)
    {
        const int n = std::min (512, end - start - pos);
        adapter.render (left + pos, tmp, n);
        for (int i = 0; i < n; ++i)
            left[pos + i] = 0.5f * (left[pos + i] + tmp[i]);
    }
}

int ElixirProcessor::ownerOfNote (int note) const noexcept
{
    for (int o = 0; o < kNumKeyOwners; ++o)
        if (keyNotes[(size_t) o].load (std::memory_order_relaxed) == note)
            return o;
    return -1;
}

void ElixirProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    elixir::Sequencer::Transport transport;
    if (auto* host = getPlayHead())
    {
        if (auto pos = host->getPosition())
        {
            if (auto bpm = pos->getBpm(); bpm && *bpm > 0.0)
            {
                hostBpm = *bpm;
                hostTempoKnown = true;
            }
            transport.playing = pos->getIsPlaying();
            if (auto ppq = pos->getPpqPosition())
                transport.ppq = *ppq;
            else
                transport.playing = false;
            transport.looping = pos->getIsLooping();
            if (auto loop = pos->getLoopPoints())
            {
                transport.loopStart = loop->ppqStart;
                transport.loopEnd = loop->ppqEnd;
            }
        }
    }

    // tempo: the DAW's while it plays (to stay on its bars); otherwise the DAW's if SYNC is on and it
    // reports one, else Elixir's own TEMPO
    const bool syncTempo = syncTempoParam->load() > 0.5f;
    const double tempo = (transport.playing || (syncTempo && hostTempoKnown)) ? hostBpm : (double) tempoParam->load();
    adapter.engine.setBpm ((float) tempo);
    transport.ppqPerSample = tempo / 60.0 / currentRate;
    uiTempo = tempo;
    uiHostTempoKnown = hostTempoKnown;

    // DAW start or stop takes over from the PLAY button; stopping also ends pattern play
    const bool hostPlaying = transport.playing;
    if (hostPlaying != wasTransportPlaying)
    {
        if (! hostPlaying)
        {
            sequencer.allKeysUp();
            noteHolds.fill (-1);
        }
        playRequested = false;
    }
    wasTransportPlaying = hostPlaying;

    // DAW stopped: run on Elixir's own clock while PLAY is on or a trigger key is held,
    // starting from step 1 each time it starts
    bool freeRun = false;
    if (! hostPlaying)
    {
        const bool play = playRequested.load();
        if (play || sequencer.hasHeldKeys())
        {
            if (! freeRunning)
                freePpq = 0.0;
            freeRun = true;
            transport.playing = true;
            transport.ppq = freePpq;
            transport.looping = false;
            transport.freeRunning = true;
            transport.playSelected = play;
            freePpq += numSamples * transport.ppqPerSample;
        }
    }
    freeRunning = freeRun;
    uiFreeRunning = freeRun;

    applyParameters();

    const auto source = (elixir::Sequencer::Source) juce::jlimit (0, 2, (int) std::lround (sourceParam->load()));
    uint32_t muteMask = 0, soloMask = 0;
    for (int t = 0; t < elixir::NumTracks; ++t)
    {
        if (muteParams[(size_t) t]->load (std::memory_order_relaxed) > 0.5f)
            muteMask |= 1u << t;
        if (soloParams[(size_t) t]->load (std::memory_order_relaxed) > 0.5f)
            soloMask |= 1u << t;
    }
    if (soloMask != 0)
        muteMask |= ~soloMask;   // any track soloed: only soloed tracks play (sequencer only, like mute)
    sequencer.beginBlock (transport, numSamples, source, muteMask);

    // Render up to each note or step, so every hit lands on its exact sample.
    int pos = 0;
    auto fire = [&] (int sample, int track, uint8_t velocity)
    {
        const int at = juce::jlimit (pos, numSamples, sample);
        renderSegment (buffer, pos, at);
        pos = at;
        adapter.trigger (track, velocity);
    };

    int seqPos = 0;
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        const int at = juce::jlimit (0, numSamples, metadata.samplePosition);

        // steps strictly before this event, then the event (so a key at a step's sample catches it)
        if (at > seqPos)
        {
            sequencer.run (seqPos, at, fire);
            seqPos = at;
        }

        if (msg.isNoteOn())
        {
            const int note = msg.getNoteNumber();
            int owner = -1;
            if (const int learning = learnOwner.exchange (-1); learning >= 0)
            {
                assignNote (learning, note);
                if (learning >= elixir::NumTracks)
                    continue;   // a learned trigger key doesn't start playing; its note-off does nothing
                owner = learning;
            }
            else
                owner = ownerOfNote (note);

            if (owner >= elixir::NumTracks)
            {
                const int slot = owner - elixir::NumTracks;
                noteHolds[(size_t) note] = (int8_t) slot;
                sequencer.keyDown (slot, at, currentRate, fire);
            }
            else if (owner >= 0 && source != elixir::Sequencer::SourceInternal)
            {
                renderSegment (buffer, pos, juce::jmax (pos, at));
                pos = juce::jmax (pos, at);
                adapter.trigger (owner, msg.getVelocity());
                if (recEnabled.load (std::memory_order_relaxed) && sequencer.recordHit (owner, at, msg.getVelocity()))
                    recordedHits.fetch_add (1, std::memory_order_relaxed);
            }
        }
        else if (msg.isNoteOff())
        {
            // undo exactly what this note's note-on did, even if the map changed in between
            auto& hold = noteHolds[(size_t) msg.getNoteNumber()];
            if (hold >= 0)
                sequencer.keyUp (hold);
            hold = -1;
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            sequencer.allKeysUp();
            noteHolds.fill (-1);
        }
        else if (msg.isController())
            learn->pushFromAudio (msg);   // MIDI Learn (applied on the message thread)
    }
    sequencer.run (seqPos, numSamples, fire);
    renderSegment (buffer, pos, numSamples);


    const float main = faders[6]->load (std::memory_order_relaxed);
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        if (ch < 2)
            buffer.applyGain (ch, 0, numSamples, main);
        else
            buffer.clear (ch, 0, numSamples);
    }
}

void ElixirProcessor::assignNote (int owner, int note) noexcept
{
    if (owner < 0 || owner >= kNumKeyOwners)
        return;
    note = juce::jlimit (0, 127, note);
    const int old = keyNotes[(size_t) owner].load();

    for (int o = 0; o < kNumKeyOwners; ++o)
        if (o != owner && keyNotes[(size_t) o].load() == note)
            keyNotes[(size_t) o] = old;   // swap with whoever had this note

    keyNotes[(size_t) owner] = note;
}

void ElixirProcessor::resetNotesToGM() noexcept
{
    for (int t = 0; t < elixir::NumTracks; ++t)
        assignNote (t, kDefaultNotes[t]);
}

void ElixirProcessor::resetSlotKeys() noexcept
{
    for (int s = 0; s < elixir::kPatternSlots; ++s)
        assignNote (slotOwner (s), defaultNote (slotOwner (s)));
}

void ElixirProcessor::markStateChanged()
{
    updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
}

juce::AudioProcessorEditor* ElixirProcessor::createEditor()
{
    return new ElixirEditor (*this);
}

void ElixirProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();

    juce::ValueTree notes (kNoteMapTag);
    for (int o = 0; o < kNumKeyOwners; ++o)
        notes.setProperty (ownerKey (o), getTrackNote (o), nullptr);
    state.removeChild (state.getChildWithName (kNoteMapTag), nullptr);
    state.appendChild (notes, nullptr);

    // patterns: only slots that differ from empty; steps as hex pairs (velocity, probability)
    juce::ValueTree seq (kSequencerTag);
    seq.setProperty ("selected", sequencer.selectedSlot.load(), nullptr);
    for (int slot = 0; slot < elixir::kPatternSlots; ++slot)
    {
        const auto& p = sequencer.patterns[(size_t) slot];
        if (p.isEmpty())
            continue;

        juce::ValueTree pat (kPatternTag);
        pat.setProperty ("slot", slot, nullptr);
        pat.setProperty ("swing", (int) p.shuffle.load(), nullptr);
        juce::StringArray lengths;
        for (int t = 0; t < elixir::kSeqTracks; ++t)
        {
            lengths.add (juce::String ((int) p.length[t].load()));
            juce::String steps;
            steps.preallocateBytes ((size_t) elixir::kSeqSteps * 4 + 1);
            for (int s = 0; s < elixir::kSeqSteps; ++s)
                steps << juce::String::toHexString ((int) p.velocity[t][s].load()).paddedLeft ('0', 2)
                      << juce::String::toHexString ((int) p.probability[t][s].load()).paddedLeft ('0', 2);
            pat.setProperty (kTrackKeys[t], steps, nullptr);
        }
        pat.setProperty ("lengths", lengths.joinIntoString (","), nullptr);
        seq.appendChild (pat, nullptr);
    }
    state.removeChild (state.getChildWithName (kSequencerTag), nullptr);
    state.appendChild (seq, nullptr);

    state.removeChild (state.getChildWithName ("MidiLearn"), nullptr);
    state.appendChild (learn->toState(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void ElixirProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;

    auto state = juce::ValueTree::fromXml (*xml);

    // note map: start from the defaults, then apply what was saved one by one (keeps notes unique)
    for (int o = 0; o < kNumKeyOwners; ++o)
        keyNotes[(size_t) o] = defaultNote (o);
    const auto notes = state.getChildWithName (kNoteMapTag);
    if (notes.isValid())
        for (int o = 0; o < kNumKeyOwners; ++o)
            if (notes.hasProperty (ownerKey (o)))
                assignNote (o, (int) notes.getProperty (ownerKey (o)));

    for (auto& p : sequencer.patterns)
        p.clear();
    const auto seq = state.getChildWithName (kSequencerTag);
    if (seq.isValid())
    {
        sequencer.selectedSlot = juce::jlimit (0, elixir::kPatternSlots - 1, (int) seq.getProperty ("selected", 0));
        for (const auto& pat : seq)
        {
            if (! pat.hasType (kPatternTag))
                continue;
            const int slot = (int) pat.getProperty ("slot", -1);
            if (slot < 0 || slot >= elixir::kPatternSlots)
                continue;

            auto& p = sequencer.patterns[(size_t) slot];
            p.shuffle = (uint8_t) juce::jlimit (0, 127, (int) pat.getProperty ("swing", 0));
            const auto lengths = juce::StringArray::fromTokens (pat.getProperty ("lengths").toString(), ",", "");
            for (int t = 0; t < elixir::kSeqTracks; ++t)
            {
                if (t < lengths.size())
                    p.length[t] = (uint8_t) juce::jlimit (1, elixir::kSeqSteps, lengths[t].getIntValue());
                const auto steps = pat.getProperty (kTrackKeys[t]).toString();
                for (int s = 0; s < elixir::kSeqSteps && (s + 1) * 4 <= steps.length(); ++s)
                {
                    p.velocity[t][s] = (uint8_t) juce::jlimit (0, 127, steps.substring (s * 4, s * 4 + 2).getHexValue32());
                    p.probability[t][s] = (uint8_t) juce::jlimit (0, 100, steps.substring (s * 4 + 2, s * 4 + 4).getHexValue32());
                }
            }
        }
    }

    // MIDI Learn links: a project saved with them replaces the defaults
    if (const auto links = state.getChildWithName ("MidiLearn"); links.isValid())
        learn->fromState (links);

    state.removeChild (state.getChildWithName (kSequencerTag), nullptr);
    state.removeChild (state.getChildWithName ("MidiLearn"), nullptr);
    parameters.replaceState (state);
}

// JUCE calls this to create the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ElixirProcessor();
}
