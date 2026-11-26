#pragma once

#include "engine/SoundEngine.h"
#include "plugin/Parameters.h"
#include <juce_audio_processors/juce_audio_processors.h>

// Milestone 3: Drum 1 (kick) plays from MIDI note 36. The other voices come in Milestone 4.
class ElixirProcessor final : public juce::AudioProcessor
{
public:
    static constexpr int kDrum1Note = 36;   // General MIDI bass drum

    ElixirProcessor();
    ~ElixirProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState parameters;

private:
    void applyParameters() noexcept;
    void renderSegment (juce::AudioBuffer<float>& buffer, int start, int end) noexcept;

    elixir::SoundEngine engine;
    std::vector<std::atomic<float>*> rawParams;
    std::vector<int> sentValues;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElixirProcessor)
};
