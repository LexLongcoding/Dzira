#include "plugin/PluginProcessor.h"
#include "ui/PluginEditor.h"

ElixirProcessor::ElixirProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "ElixirState", elixir::createParameterLayout())
{
    for (const auto& spec : elixir::drum1Params())
        rawParams.push_back (parameters.getRawParameterValue (spec.id));
    sentValues.assign (rawParams.size(), -1);
}

void ElixirProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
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
    const auto& specs = elixir::drum1Params();
    for (size_t i = 0; i < specs.size(); ++i)
    {
        const int value = (int) std::lround (rawParams[i]->load (std::memory_order_relaxed));
        if (value != sentValues[i])
        {
            sentValues[i] = value;
            engine.drum1.setParam (specs[i].param, value);
        }
    }
}

void ElixirProcessor::renderSegment (juce::AudioBuffer<float>& buffer, int start, int end) noexcept
{
    if (end <= start)
        return;

    auto* left = buffer.getWritePointer (0, start);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1, start) : nullptr;

    if (right != nullptr)
    {
        engine.render (left, right, end - start);
    }
    else
    {
        float tmp[512];
        for (int pos = 0; pos < end - start; pos += 512)
        {
            const int n = std::min (512, end - start - pos);
            engine.render (left + pos, tmp, n);
            for (int i = 0; i < n; ++i)
                left[pos + i] = 0.5f * (left[pos + i] + tmp[i]);
        }
    }
}

void ElixirProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    applyParameters();

    // Render up to each MIDI event, so hits land on the exact sample.
    int pos = 0;
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn() && msg.getNoteNumber() == kDrum1Note)
        {
            const int at = juce::jlimit (pos, buffer.getNumSamples(), metadata.samplePosition);
            renderSegment (buffer, pos, at);
            pos = at;
            engine.triggerDrum1 (msg.getVelocity());
        }
    }
    renderSegment (buffer, pos, buffer.getNumSamples());

    for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());
}

juce::AudioProcessorEditor* ElixirProcessor::createEditor()
{
    return new ElixirEditor (*this);
}

void ElixirProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ElixirProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

// JUCE calls this to create the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ElixirProcessor();
}
