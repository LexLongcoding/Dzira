#pragma once

#include "engine/RateAdapter.h"
#include "plugin/Parameters.h"
#include <juce_audio_processors/juce_audio_processors.h>

// Milestone 4: all six voices on seven MIDI notes (General MIDI drum map, saved with the project),
// LFOs and velocity modulation. The internal sequencer arrives in Milestone 5.
class ElixirProcessor final : public juce::AudioProcessor
{
public:
    /** Default note for each track: D1 kick, D2 tom, D3 perc, SN snare, CY clap, CH, OH. */
    static constexpr int kDefaultNotes[elixir::NumTracks] = { 36, 50, 54, 38, 39, 42, 46 };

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

    /** MIDI note that triggers each track (saved with the project). */
    int getTrackNote (int track) const noexcept { return trackNotes[(size_t) track].load(); }

    /** Give a track a note. If another track had that note, the two swap, so notes stay unique. */
    void assignNote (int track, int note) noexcept;
    void resetNotesToGM() noexcept;

    /** LEARN: the next note played on the controller is assigned to this track (-1 = off). */
    void startLearn (int track) noexcept { learnTrack = track; }
    int getLearnTrack() const noexcept { return learnTrack.load(); }

    juce::AudioProcessorValueTreeState parameters;

private:
    void applyParameters() noexcept;
    void renderSegment (juce::AudioBuffer<float>& buffer, int start, int end) noexcept;

    elixir::RateAdapter adapter;
    std::vector<std::atomic<float>*> rawParams;
    std::vector<int> sentValues;
    std::array<std::atomic<float>*, 7> faders {};
    std::array<std::atomic<int>, elixir::NumTracks> trackNotes;
    std::atomic<int> learnTrack { -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElixirProcessor)
};
