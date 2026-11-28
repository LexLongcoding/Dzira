#pragma once

#include "engine/RateAdapter.h"
#include "plugin/Parameters.h"
#include "sequencer/Sequencer.h"
#include "plugin/PanelModel.h"
#include "plugin/MidiLearn.h"
#include <juce_audio_processors/juce_audio_processors.h>

// All six voices, played by MIDI notes (NOTE MAP) and by the internal sequencer (Milestone 5).
// One note table covers both: each MIDI note plays a track, holds a pattern slot, or does nothing.
class ElixirProcessor final : public juce::AudioProcessor
{
public:
    /** Default note for each track: D1 kick, D2 tom, D3 perc, SN snare, CY clap, CH, OH. */
    static constexpr int kDefaultNotes[elixir::NumTracks] = { 36, 50, 54, 38, 39, 42, 46 };

    /** Things a note can be given to: the 7 tracks, then the 16 pattern slots' trigger keys. */
    static constexpr int kNumKeyOwners = elixir::NumTracks + elixir::kPatternSlots;
    static constexpr int slotOwner (int slot) noexcept { return elixir::NumTracks + slot; }

    /** Default trigger keys: notes 60-75 (C3-D#4 with middle C = C3), clear of the drum map. */
    static constexpr int kFirstSlotNote = 60;
    static int defaultNote (int owner) noexcept
    {
        return owner < elixir::NumTracks ? kDefaultNotes[owner] : kFirstSlotNote + owner - elixir::NumTracks;
    }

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

    /** MIDI note of a track (0-6) or pattern slot key (slotOwner (0-15)); saved with the project. */
    int getTrackNote (int owner) const noexcept { return keyNotes[(size_t) owner].load(); }

    /** Give a track or slot a note. If another one had that note, the two swap, so notes stay unique. */
    void assignNote (int owner, int note) noexcept;
    void resetNotesToGM() noexcept;         // the 7 tracks
    void resetSlotKeys() noexcept;          // the 16 trigger keys

    /** LEARN: the next note played on the controller is assigned to this owner (-1 = off). */
    void startLearn (int owner) noexcept { learnOwner = owner; }
    int getLearnTrack() const noexcept { return learnOwner.load(); }

    // ---- kits (LXR .SND files), pattern sets, whole setups, morph kit -------------------------
    struct Kit
    {
        juce::String name;
        std::array<uint8_t, elixir::fwp::kNumSoundParams> values {};
    };
    enum class FileKind { Kit, MorphKit, Patterns, Setup };

    static juce::File folderFor (FileKind);           // Documents/Elixir/Kits, Patterns, Setups
    static juce::String extensionFor (FileKind);      // .SND, .dzpat, .dzira (what new files get)
    static juce::String wildcardFor (FileKind);
    /** Copies the built-in starter kits and pattern sets into Documents/Dzira (once; see the .cpp). */
    static void installFactoryContent (const juce::File& dziraFolder);       // also finds files saved as "Elixir" (.elxpat, .elixir)
    static bool readSnd (const juce::File&, Kit&);    // the LXR's kit file: 8-char name + 247 bytes
    static bool writeSnd (const juce::File&, const Kit&);

    Kit currentKit() const;                           // the sound parameters as an LXR kit
    void applyKit (const Kit&);                       // load a kit into the sound parameters
    /** RELOAD (SHIFT+13): back to the kit as it was when last loaded, saved or opened with the project. */
    void reloadKit();
    /** Live roll pressed while nothing plays: one hit (bit per track), played at the next block. */
    std::atomic<uint32_t> rollShots { 0 };
    void setMorphKit (const Kit&);
    juce::String getMorphKitName() const { return morphKitName; }
    bool hasMorph() const noexcept { return hasMorphKit.load(); }
    juce::String getKitName() const { return kitName; }
    void setKitName (const juce::String& n) { kitName = n; }

    bool loadFile (FileKind, const juce::File&);
    bool saveFile (FileKind, const juce::File&, const juce::String& name);

    juce::ValueTree patternsToTree() const;
    void patternsFromTree (const juce::ValueTree&);

    /** Tell the host the project changed (pattern edits and note maps aren't DAW parameters). */
    void markStateChanged();

    /** PLAY button: run the sequencer on Elixir's own clock while the DAW is stopped. */
    std::atomic<bool> playRequested { false };
    std::atomic<bool> uiFreeRunning { false };   // true while that clock is running
    std::atomic<double> uiTempo { 120.0 };       // tempo in use
    std::atomic<bool> uiHostTempoKnown { false };

    /** REC: notes played while the sequencer runs are written into the playing pattern. */
    std::atomic<bool> recEnabled { false };
    std::atomic<int> recordedHits { 0 };        // bumped on each recorded hit (editor marks the project changed)

    /** Where the PANEL was (voice, page, mode...), so it reopens the same way. Message thread only. */
    PanelState panelState;
    PanelModel& panelModel() { return *model; }
    MidiLearn& midiLearn() { return *learn; }

    juce::AudioProcessorValueTreeState parameters;
    elixir::Sequencer sequencer;

private:
    void applyParameters() noexcept;
    void renderSegment (juce::AudioBuffer<float>& buffer, int start, int end) noexcept;
    int ownerOfNote (int note) const noexcept;

    elixir::RateAdapter adapter;
    std::vector<std::atomic<float>*> rawParams;
    std::vector<int> sentValues;
    std::array<std::atomic<float>*, 7> faders {};
    std::atomic<float>* sourceParam = nullptr;
    std::atomic<float>* tempoParam = nullptr;
    std::atomic<float>* syncTempoParam = nullptr;
    bool hostTempoKnown = false;
    std::array<std::atomic<float>*, elixir::NumTracks> muteParams {};
    std::array<std::atomic<float>*, elixir::NumTracks> soloParams {};
    std::array<std::atomic<int>, kNumKeyOwners> keyNotes;
    std::atomic<int> learnOwner { -1 };
    std::array<int8_t, 128> noteHolds {};   // audio thread: slot each held note started (-1 none)
    double currentRate = 44100.0;
    bool wasTransportPlaying = false;
    std::unique_ptr<PanelModel> model;
    std::array<std::atomic<uint8_t>, elixir::fwp::kNumSoundParams> morphKit {};
    std::atomic<bool> hasMorphKit { false };
    std::atomic<float>* morphParam = nullptr;
    juce::String morphKitName, kitName { "INIT" };
    Kit reloadPoint;   // what RELOAD goes back to
    bool hasReloadPoint = false;
    std::array<uint8_t, elixir::fwp::kNumSoundParams> kitExtras {};   // kit bytes Elixir doesn't use (kept for saving)
    juce::ValueTree fullState();
    void restoreState (juce::ValueTree);
    std::unique_ptr<MidiLearn> learn;
    bool freeRunning = false;
    double freePpq = 0.0;
    double hostBpm = 120.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElixirProcessor)
};
