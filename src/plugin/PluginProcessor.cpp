#include "plugin/PluginProcessor.h"
#include "ui/PluginEditor.h"

ElixirProcessor::ElixirProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true))
{
}

void ElixirProcessor::prepareToPlay (double, int)
{
}

bool ElixirProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void ElixirProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    juce::ignoreUnused (midi);
    buffer.clear();
}

juce::AudioProcessorEditor* ElixirProcessor::createEditor()
{
    return new ElixirEditor (*this);
}

void ElixirProcessor::getStateInformation (juce::MemoryBlock&)
{
}

void ElixirProcessor::setStateInformation (const void*, int)
{
}

// JUCE calls this to create the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ElixirProcessor();
}
