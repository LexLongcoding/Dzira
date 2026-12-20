#include "plugin/PluginProcessor.h"
#include "ui/PluginEditor.h"
#include <BinaryData.h>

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
    : AudioProcessor (BusesProperties()
                          .withOutput ("Main", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Out 2", juce::AudioChannelSet::stereo(), false)     // the LXR's St2
                          // multi-out: each voice on its own output when the DAW switches it on
                          .withOutput ("Drum 1", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Drum 2", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Drum 3", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Snare", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Cym-Clap", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("HiHat", juce::AudioChannelSet::stereo(), false)),
      parameters (*this, nullptr, "ElixirState", elixir::createParameterLayout())
{
    for (const auto& spec : elixir::soundParams())
        rawParams.push_back (parameters.getRawParameterValue (spec.id));
    sentValues.assign (rawParams.size(), -1);

    for (size_t i = 0; i < faders.size(); ++i)
        faders[i] = parameters.getRawParameterValue (elixir::kFaderIds[i]);

    sourceParam = parameters.getRawParameterValue (elixir::kSourceId);
    morphParam = parameters.getRawParameterValue (elixir::kMorphId);
    for (int i = 0; i < elixir::fwp::kNumSoundParams; ++i)
        kitExtras[(size_t) i] = elixir::fwp::kInitKit[i];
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
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    // second output ("St2" on the hardware) and the voices' own outputs: each off or stereo
    for (int b = 1; b < layouts.outputBuses.size(); ++b)
    {
        const auto& aux = layouts.outputBuses.getReference (b);
        if (! aux.isDisabled() && aux != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void ElixirProcessor::applyParameters() noexcept
{
    auto& engine = adapter.engine;
    const auto& specs = elixir::soundParams();
    const int morph = hasMorphKit.load (std::memory_order_relaxed)
                          ? juce::jlimit (0, 255, (int) std::lround (morphParam->load (std::memory_order_relaxed))) : 0;
    for (size_t i = 0; i < specs.size(); ++i)
    {
        int value = (int) std::lround (rawParams[i]->load (std::memory_order_relaxed));
        const auto par = specs[i].par;
        using namespace elixir::fwp;
        const bool isTarget = (par >= PAR_VEL_DEST_1 && par <= PAR_VEL_DEST_6) || (par >= PAR_TARGET_LFO1 && par <= PAR_TARGET_LFO6);
        if (morph > 0 && ! isTarget && ! (par >= PAR_AUDIO_OUT1 && par <= PAR_AUDIO_OUT6))
        {
            // the firmware's interpolate(): (a*256 + (b-a)*x) / 256, rounded half up
            const int a = value, b = morphKit[par].load (std::memory_order_relaxed);
            const int fixed = a * 256 + (b - a) * morph;
            const int result = fixed >= 0 ? fixed / 256 : -((-fixed + 255) / 256);
            value = (fixed & 0xff) < 0x7f ? result : result + 1;
            if (specs[i].kind == elixir::ParamSpec::Choice)
                value = juce::jlimit (0, specs[i].choices.size() - 1, value);
            else if (specs[i].kind == elixir::ParamSpec::Toggle)
                value = juce::jlimit (0, 1, value);
        }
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

    // the second output and the voices' own outputs, when the host has enabled them
    elixir::SoundEngine::OutputSet outs;
    const int numBuses = juce::jmin (getBusCount (false), elixir::SoundEngine::kNumOutputs);
    for (int b = 1; b < numBuses; ++b)
        if (auto* aux = getBus (false, b); aux != nullptr && aux->isEnabled() && aux->getNumberOfChannels() == 2)
        {
            const int c0 = getChannelIndexInProcessBlockBuffer (false, b, 0);
            if (c0 + 1 < buffer.getNumChannels())
            {
                outs.left[b] = buffer.getWritePointer (c0, start);
                outs.right[b] = buffer.getWritePointer (c0 + 1, start);
            }
        }

    auto* left = buffer.getWritePointer (0, start);
    auto* right = buffer.getNumChannels() > 1 && getMainBusNumOutputChannels() > 1 ? buffer.getWritePointer (1, start) : nullptr;

    if (right != nullptr)
    {
        outs.left[0] = left;
        outs.right[0] = right;
        adapter.render (outs, end - start);
        return;
    }

    // mono main output: render stereo and fold it down
    float tmp[512];
    for (int pos = 0; pos < end - start; pos += 512)
    {
        const int n = std::min (512, end - start - pos);
        auto part = outs;
        part.left[0] = left + pos;
        part.right[0] = tmp;
        for (int b = 1; b < elixir::SoundEngine::kNumOutputs; ++b)
            if (outs.has (b)) { part.left[b] += pos; part.right[b] += pos; }
        adapter.render (part, n);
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
        adapter.engine.releaseStepLocks();   // locked sounds go back to the knobs when playback starts / stops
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
    if (freeRunning && ! freeRun)
        adapter.engine.releaseStepLocks();   // Dzira's own clock stopped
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

    // live roll pressed while nothing plays: one hit each (firmware: one shot when stopped)
    if (const auto shots = rollShots.exchange (0); shots != 0 && ! transport.playing)
        for (int t = 0; t < elixir::kSeqTracks; ++t)
            if ((shots >> t) & 1u)
                adapter.trigger (t, 100);

    // Render up to each note or step, so every hit lands on its exact sample.
    int pos = 0;
    auto fire = [&] (int sample, int track, uint8_t velocity)
    {
        const int at = juce::jlimit (pos, numSamples, sample);
        renderSegment (buffer, pos, at);
        pos = at;
        const auto& locks = sequencer.firedLocks();
        adapter.trigger (track, velocity, locks.target, locks.value);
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
                playRequested = false;   // the key takes over from PLAY: its note-off stops the pattern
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
    if (sequencer.songFinished.exchange (false) && freeRun)
        playRequested = false;   // like the hardware: a song's END stops the sequencer
    renderSegment (buffer, pos, numSamples);


    // MAIN fader: both outputs (it's the hardware's master volume)
    const float main = faders[6]->load (std::memory_order_relaxed);
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        buffer.applyGain (ch, 0, numSamples, main);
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

// ---- patterns ------------------------------------------------------------------------------------

juce::ValueTree ElixirProcessor::patternsToTree() const
{
    // only slots that differ from empty; steps as hex pairs (velocity, probability)
    juce::ValueTree seq (kSequencerTag);
    seq.setProperty ("selected", sequencer.selectedSlot.load(), nullptr);
    {
        // song: entries as hex bytes (0-15 = pattern, fe = LOOP, ff = END), trailing ENDs left out
        const int end = sequencer.songEnd();
        juce::String song;
        for (int i = 0; i < juce::jmin (end + 1, elixir::kSongLength); ++i)
            song << juce::String::toHexString ((int) (uint8_t) sequencer.song[(size_t) i].load()).paddedLeft ('0', 2);
        seq.setProperty ("song", song, nullptr);
        seq.setProperty ("songMode", sequencer.songMode.load(), nullptr);
        seq.setProperty ("rollRate", sequencer.rollRate.load(), nullptr);
    }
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

            // roll + shift: one hex pair per step, (roll << 4) | (shift + 7); only if any is set
            juce::String timing;
            bool anyTiming = false;
            for (int s = 0; s < elixir::kSeqSteps; ++s)
            {
                const int r = p.roll[t][s].load(), sh = p.shift[t][s].load();
                anyTiming = anyTiming || r != 0 || sh != 0;
                timing << juce::String::toHexString ((r << 4) | (sh + elixir::kMaxShift)).paddedLeft ('0', 2);
            }
            if (anyTiming)
                pat.setProperty (juce::String (kTrackKeys[t]) + "_timing", timing, nullptr);

            // parameter locks: per step target1 value1 target2 value2 as hex pairs; only if any is set
            juce::String locks;
            bool anyLock = false;
            for (int s = 0; s < elixir::kSeqSteps; ++s)
                for (int k = 0; k < elixir::Pattern::kLocksPerStep; ++k)
                {
                    anyLock = anyLock || p.lockTarget[t][s][k].load() != 0;
                    locks << juce::String::toHexString ((int) p.lockTarget[t][s][k].load()).paddedLeft ('0', 2)
                          << juce::String::toHexString ((int) p.lockValue[t][s][k].load()).paddedLeft ('0', 2);
                }
            if (anyLock)
                pat.setProperty (juce::String (kTrackKeys[t]) + "_locks", locks, nullptr);
        }
        pat.setProperty ("lengths", lengths.joinIntoString (","), nullptr);
        int swingMask = 0;
        for (int t = 0; t < elixir::kSeqTracks; ++t)
            if (p.swing[t].load()) swingMask |= 1 << t;
        if (swingMask != (1 << elixir::kSeqTracks) - 1)
            pat.setProperty ("swingTracks", swingMask, nullptr);   // only written when a track has swing off
        seq.appendChild (pat, nullptr);
    }
    return seq;
}

void ElixirProcessor::patternsFromTree (const juce::ValueTree& seq)
{
    for (auto& p : sequencer.patterns)
        p.clear();
    sequencer.clearSong();
    sequencer.songMode = false;
    if (! seq.isValid())
        return;

    sequencer.selectedSlot = juce::jlimit (0, elixir::kPatternSlots - 1, (int) seq.getProperty ("selected", 0));
    sequencer.clearSong();
    if (seq.hasProperty ("song"))
    {
        const auto song = seq.getProperty ("song").toString();
        for (int i = 0; i < elixir::kSongLength; ++i)
        {
            int8_t e = elixir::kSongEnd;
            if ((i + 1) * 2 <= song.length())
            {
                const int b = song.substring (i * 2, i * 2 + 2).getHexValue32();
                e = b < elixir::kPatternSlots ? (int8_t) b : (b == 0xfe ? elixir::kSongLoop : elixir::kSongEnd);
            }
            sequencer.song[(size_t) i] = e;
        }
    }
    sequencer.songMode = (bool) seq.getProperty ("songMode", false);
    sequencer.rollRate = juce::jlimit (0, elixir::kLiveRollRates - 1, (int) seq.getProperty ("rollRate", 5));
    for (const auto& pat : seq)
    {
        if (! pat.hasType (kPatternTag))
            continue;
        const int slot = (int) pat.getProperty ("slot", -1);
        if (slot < 0 || slot >= elixir::kPatternSlots)
            continue;

        auto& p = sequencer.patterns[(size_t) slot];
        p.shuffle = (uint8_t) juce::jlimit (0, 127, (int) pat.getProperty ("swing", 0));
        const int swingMask = (int) pat.getProperty ("swingTracks", (1 << elixir::kSeqTracks) - 1);
        for (int t = 0; t < elixir::kSeqTracks; ++t)
            p.swing[t] = ((swingMask >> t) & 1) != 0;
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
            const auto locks = pat.getProperty (juce::String (kTrackKeys[t]) + "_locks").toString();
            for (int s = 0; s < elixir::kSeqSteps; ++s)
                for (int k = 0; k < elixir::Pattern::kLocksPerStep; ++k)
                {
                    const int at = (s * elixir::Pattern::kLocksPerStep + k) * 4;
                    if (at + 4 > locks.length()) break;
                    const int target = locks.substring (at, at + 2).getHexValue32();
                    p.lockTarget[t][s][k] = (uint8_t) (target < elixir::fwp::kNumModTargets ? target : 0);
                    p.lockValue[t][s][k] = (uint8_t) juce::jlimit (0, 127, locks.substring (at + 2, at + 4).getHexValue32());
                }
            const auto timing = pat.getProperty (juce::String (kTrackKeys[t]) + "_timing").toString();
            for (int s = 0; s < elixir::kSeqSteps && (s + 1) * 2 <= timing.length(); ++s)
            {
                const int b = timing.substring (s * 2, s * 2 + 2).getHexValue32();
                p.roll[t][s] = (uint8_t) juce::jlimit (0, elixir::kRollOptions - 1, b >> 4);
                p.shift[t][s] = (int8_t) juce::jlimit (-elixir::kMaxShift, elixir::kMaxShift, (b & 15) - elixir::kMaxShift);
            }
        }
    }
}

// ---- kits ----------------------------------------------------------------------------------------

juce::File ElixirProcessor::folderFor (FileKind kind)
{
    const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    const auto base = docs.getChildFile ("Dzira");
    // renamed from "Elixir": copy the old folder once so earlier kits, patterns and setups show up
    if (! base.isDirectory() && docs.getChildFile ("Elixir").isDirectory())
        docs.getChildFile ("Elixir").copyDirectoryTo (base);
    static bool starterChecked = false;   // once per session
    if (! starterChecked)
    {
        starterChecked = true;
        installFactoryContent (base);
    }
    switch (kind)
    {
        case FileKind::Kit:
        case FileKind::MorphKit: return base.getChildFile ("Kits");
        case FileKind::Patterns: return base.getChildFile ("Patterns");
        case FileKind::Setup:    return base.getChildFile ("Setups");
    }
    return base;
}

void ElixirProcessor::installFactoryContent (const juce::File& base)
{
    // the starter kits and pattern sets built into the plugin: written once per content version, never over
    // a file that exists, and not again after the user deletes one (the marker file remembers)
    const auto marker = base.getChildFile (".starter-content-1");
    if (marker.existsAsFile())
        return;
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        const juce::String name (BinaryData::originalFilenames[i]);
        const bool kit = name.endsWithIgnoreCase (".SND"), pat = name.endsWithIgnoreCase (".dzpat");
        if (! kit && ! pat)
            continue;
        const auto dest = base.getChildFile (kit ? "Kits" : "Patterns").getChildFile (name);
        if (dest.exists())
            continue;
        int size = 0;
        if (const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size))
        {
            dest.getParentDirectory().createDirectory();
            dest.replaceWithData (data, (size_t) size);
        }
    }
    base.createDirectory();
    marker.replaceWithText ("Dzira's starter kits and patterns were copied here. Delete this file to get any\n"
                            "deleted ones back (files you have are never overwritten).\n");
}

juce::String ElixirProcessor::extensionFor (FileKind kind)
{
    switch (kind)
    {
        case FileKind::Kit:
        case FileKind::MorphKit: return ".SND";
        case FileKind::Patterns: return ".dzpat";
        case FileKind::Setup:    return ".dzira";
    }
    return {};
}

juce::String ElixirProcessor::wildcardFor (FileKind kind)
{
    switch (kind)
    {
        case FileKind::Kit:
        case FileKind::MorphKit: return "*.SND";
        case FileKind::Patterns: return "*.dzpat;*.elxpat";
        case FileKind::Setup:    return "*.dzira;*.elixir";
    }
    return "*";
}

bool ElixirProcessor::readSnd (const juce::File& file, Kit& kit)
{
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data) || data.getSize() < 8)
        return false;
    const auto* bytes = static_cast<const uint8_t*> (data.getData());

    // 8-character name (space or zero padded), then one byte per sound parameter; the firmware
    // fills parameters missing from short (older) files with 0
    juce::String name;
    for (int i = 0; i < 8; ++i)
        if (bytes[i] >= 32 && bytes[i] < 127)
            name << (juce::juce_wchar) bytes[i];
    kit.name = name.trim().isEmpty() ? file.getFileNameWithoutExtension() : name.trim();
    for (int i = 0; i < elixir::fwp::kNumSoundParams; ++i)
        kit.values[(size_t) i] = (size_t) (8 + i) < data.getSize() ? bytes[8 + i] : 0;

    // like preset_readDrumsetData(): modulation targets past the table are reset to Off
    for (int v = 0; v < 6; ++v)
    {
        using namespace elixir::fwp;
        if (kit.values[(size_t) (PAR_VEL_DEST_1 + v)] >= kNumModTargets) kit.values[(size_t) (PAR_VEL_DEST_1 + v)] = 0;
        if (kit.values[(size_t) (PAR_TARGET_LFO1 + v)] >= kNumModTargets) kit.values[(size_t) (PAR_TARGET_LFO1 + v)] = 0;
    }
    return true;
}

bool ElixirProcessor::writeSnd (const juce::File& file, const Kit& kit)
{
    juce::MemoryBlock data;
    char name[8];
    const auto n = kit.name.toUpperCase().substring (0, 8).paddedRight (' ', 8);
    for (int i = 0; i < 8; ++i)
        name[i] = (char) n[i];
    data.append (name, 8);
    data.append (kit.values.data(), kit.values.size());
    file.getParentDirectory().createDirectory();
    return file.replaceWithData (data.getData(), data.getSize());
}

ElixirProcessor::Kit ElixirProcessor::currentKit() const
{
    Kit kit;
    kit.name = kitName;
    kit.values = kitExtras;
    const auto& specs = elixir::soundParams();
    for (size_t i = 0; i < specs.size(); ++i)
        kit.values[specs[i].par] = (uint8_t) juce::jlimit (0, 255, (int) std::lround (rawParams[i]->load()));

    // the LXR stores the LFO's target voice separately (1-6): derive it from the target
    using namespace elixir::fwp;
    for (int v = 0; v < 6; ++v)
    {
        const int target = kit.values[(size_t) (PAR_TARGET_LFO1 + v)];
        const int voice = kModTargets[juce::jlimit (0, kNumModTargets - 1, target)].voice;
        kit.values[(size_t) (PAR_VOICE_LFO1 + v)] = (uint8_t) (voice >= 0 ? voice + 1 : 1);
    }
    return kit;
}

void ElixirProcessor::applyKit (const Kit& kit)
{
    kitExtras = kit.values;
    kitName = kit.name;
    for (const auto& spec : elixir::soundParams())
        if (auto* prm = parameters.getParameter (spec.id))
        {
            const auto& range = prm->getNormalisableRange();
            const float v = juce::jlimit (range.start, range.end, (float) kit.values[spec.par]);
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 (v));
            prm->endChangeGesture();
        }
}

void ElixirProcessor::setMorphKit (const Kit& kit)
{
    for (int i = 0; i < elixir::fwp::kNumSoundParams; ++i)
        morphKit[(size_t) i] = kit.values[(size_t) i];
    morphKitName = kit.name;
    hasMorphKit = true;
}

bool ElixirProcessor::loadFile (FileKind kind, const juce::File& file)
{
    if (kind == FileKind::Kit || kind == FileKind::MorphKit)
    {
        Kit kit;
        if (! readSnd (file, kit))
            return false;
        if (kind == FileKind::Kit) { applyKit (kit); reloadPoint = kit; hasReloadPoint = true; }
        else setMorphKit (kit);
        markStateChanged();
        return true;
    }

    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr)
        return false;
    auto tree = juce::ValueTree::fromXml (*xml);
    if (kind == FileKind::Patterns && (tree.hasType ("DziraPatterns") || tree.hasType ("ElixirPatterns")))
    {
        patternsFromTree (tree.getChildWithName (kSequencerTag));
        markStateChanged();
        return true;
    }
    if (kind == FileKind::Setup && tree.hasType (parameters.state.getType()))
    {
        restoreState (tree);
        markStateChanged();
        return true;
    }
    return false;
}

bool ElixirProcessor::saveFile (FileKind kind, const juce::File& file, const juce::String& name)
{
    file.getParentDirectory().createDirectory();
    if (kind == FileKind::Kit || kind == FileKind::MorphKit)
    {
        auto kit = currentKit();
        kit.name = name;
        if (! writeSnd (file, kit))
            return false;
        kitName = name;
        if (kind == FileKind::Kit) { reloadPoint = kit; hasReloadPoint = true; }
        return true;
    }
    juce::ValueTree tree;
    if (kind == FileKind::Patterns)
    {
        tree = juce::ValueTree ("DziraPatterns");
        tree.setProperty ("name", name, nullptr);
        tree.appendChild (patternsToTree(), nullptr);
    }
    else
    {
        tree = fullState();
        tree.setProperty ("setupName", name, nullptr);
    }
    if (auto xml = tree.createXml())
        return xml->writeTo (file);
    return false;
}

// ---- project state -------------------------------------------------------------------------------

juce::ValueTree ElixirProcessor::fullState()
{
    auto state = parameters.copyState();

    juce::ValueTree notes (kNoteMapTag);
    for (int o = 0; o < kNumKeyOwners; ++o)
        notes.setProperty (ownerKey (o), getTrackNote (o), nullptr);
    state.removeChild (state.getChildWithName (kNoteMapTag), nullptr);
    state.appendChild (notes, nullptr);

    state.removeChild (state.getChildWithName (kSequencerTag), nullptr);
    state.appendChild (patternsToTree(), nullptr);

    state.removeChild (state.getChildWithName ("MidiLearn"), nullptr);
    state.appendChild (learn->toState(), nullptr);

    // kit name, kit bytes Elixir doesn't use, and the morph kit
    juce::ValueTree kit ("Kit");
    kit.setProperty ("name", kitName, nullptr);
    kit.setProperty ("extras", juce::String::toHexString (kitExtras.data(), (int) kitExtras.size(), 0), nullptr);
    if (hasMorphKit.load())
    {
        std::array<uint8_t, elixir::fwp::kNumSoundParams> m {};
        for (size_t i = 0; i < m.size(); ++i) m[i] = morphKit[i].load();
        kit.setProperty ("morphName", morphKitName, nullptr);
        kit.setProperty ("morph", juce::String::toHexString (m.data(), (int) m.size(), 0), nullptr);
    }
    state.removeChild (state.getChildWithName ("Kit"), nullptr);
    state.appendChild (kit, nullptr);
    return state;
}

void ElixirProcessor::restoreState (juce::ValueTree state)
{
    // note map: start from the defaults, then apply what was saved one by one (keeps notes unique)
    for (int o = 0; o < kNumKeyOwners; ++o)
        keyNotes[(size_t) o] = defaultNote (o);
    const auto notes = state.getChildWithName (kNoteMapTag);
    if (notes.isValid())
        for (int o = 0; o < kNumKeyOwners; ++o)
            if (notes.hasProperty (ownerKey (o)))
                assignNote (o, (int) notes.getProperty (ownerKey (o)));

    patternsFromTree (state.getChildWithName (kSequencerTag));

    // MIDI Learn links: a project saved with them replaces the defaults
    if (const auto links = state.getChildWithName ("MidiLearn"); links.isValid())
        learn->fromState (links);

    hasMorphKit = false;
    morphKitName.clear();
    kitName = "INIT";
    if (const auto kit = state.getChildWithName ("Kit"); kit.isValid())
    {
        kitName = kit.getProperty ("name", "INIT").toString();
        auto readHex = [] (const juce::String& hex, uint8_t* out, size_t n)
        {
            juce::MemoryBlock mb;
            mb.loadFromHexString (hex);
            if (mb.getSize() != n) return false;
            std::memcpy (out, mb.getData(), n);
            return true;
        };
        readHex (kit.getProperty ("extras").toString(), kitExtras.data(), kitExtras.size());
        std::array<uint8_t, elixir::fwp::kNumSoundParams> m {};
        if (kit.hasProperty ("morph") && readHex (kit.getProperty ("morph").toString(), m.data(), m.size()))
        {
            for (size_t i = 0; i < m.size(); ++i) morphKit[i] = m[i];
            morphKitName = kit.getProperty ("morphName").toString();
            hasMorphKit = true;
        }
    }

    for (const char* tag : { kSequencerTag, "MidiLearn", "Kit" })
        state.removeChild (state.getChildWithName (tag), nullptr);
    state.removeProperty ("setupName", nullptr);
    parameters.replaceState (state);
    reloadPoint = currentKit();   // RELOAD goes back to the sound as the project was opened
    hasReloadPoint = true;
}

void ElixirProcessor::reloadKit()
{
    if (! hasReloadPoint)
    {
        reloadPoint = currentKit();
        hasReloadPoint = true;
        return;
    }
    applyKit (reloadPoint);
    markStateChanged();
}

void ElixirProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = fullState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ElixirProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;
    restoreState (juce::ValueTree::fromXml (*xml));
}

// JUCE calls this to create the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ElixirProcessor();
}
