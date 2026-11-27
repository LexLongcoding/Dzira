#include "plugin/PluginProcessor.h"
#include "ui/PluginEditor.h"

namespace
{
    const char* const kNoteMapTag = "NoteMap";
    const char* const kTrackKeys[elixir::NumTracks] = { "d1", "d2", "d3", "sn", "cy", "ch", "oh" };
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

    for (int t = 0; t < elixir::NumTracks; ++t)
        trackNotes[(size_t) t] = kDefaultNotes[t];
}

void ElixirProcessor::prepareToPlay (double sampleRate, int)
{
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

void ElixirProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    if (auto* host = getPlayHead())
        if (auto pos = host->getPosition())
            if (auto bpm = pos->getBpm())
                adapter.engine.setBpm ((float) *bpm);

    applyParameters();

    // Render up to each note, so hits land on the exact sample.
    int pos = 0;
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        if (! msg.isNoteOn())
            continue;

        const int at = juce::jlimit (pos, buffer.getNumSamples(), metadata.samplePosition);
        renderSegment (buffer, pos, at);
        pos = at;

        if (const int learn = learnTrack.exchange (-1); learn >= 0)
            assignNote (learn, msg.getNoteNumber());

        for (int t = 0; t < elixir::NumTracks; ++t)
            if (msg.getNoteNumber() == trackNotes[(size_t) t].load())
                adapter.trigger (t, msg.getVelocity());
    }
    renderSegment (buffer, pos, buffer.getNumSamples());

    const float main = faders[6]->load (std::memory_order_relaxed);
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        if (ch < 2)
            buffer.applyGain (ch, 0, buffer.getNumSamples(), main);
        else
            buffer.clear (ch, 0, buffer.getNumSamples());
    }
}

void ElixirProcessor::assignNote (int track, int note) noexcept
{
    if (track < 0 || track >= elixir::NumTracks)
        return;
    note = juce::jlimit (0, 127, note);
    const int old = trackNotes[(size_t) track].load();

    for (int t = 0; t < elixir::NumTracks; ++t)
        if (t != track && trackNotes[(size_t) t].load() == note)
            trackNotes[(size_t) t] = old;   // swap with the track that had this note

    trackNotes[(size_t) track] = note;
}

void ElixirProcessor::resetNotesToGM() noexcept
{
    for (int t = 0; t < elixir::NumTracks; ++t)
        trackNotes[(size_t) t] = kDefaultNotes[t];
}

juce::AudioProcessorEditor* ElixirProcessor::createEditor()
{
    return new ElixirEditor (*this);
}

void ElixirProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();

    juce::ValueTree notes (kNoteMapTag);
    for (int t = 0; t < elixir::NumTracks; ++t)
        notes.setProperty (kTrackKeys[t], getTrackNote (t), nullptr);
    state.removeChild (state.getChildWithName (kNoteMapTag), nullptr);
    state.appendChild (notes, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void ElixirProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;

    auto state = juce::ValueTree::fromXml (*xml);
    const auto notes = state.getChildWithName (kNoteMapTag);
    for (int t = 0; t < elixir::NumTracks; ++t)
    {
        const int note = notes.isValid() ? (int) notes.getProperty (kTrackKeys[t], kDefaultNotes[t]) : kDefaultNotes[t];
        trackNotes[(size_t) t] = juce::jlimit (0, 127, note);
    }

    parameters.replaceState (state);
}

// JUCE calls this to create the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ElixirProcessor();
}
