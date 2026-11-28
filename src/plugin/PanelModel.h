// The PANEL's logic without the drawing: which parameters the display and the 4 knobs are on (from
// the firmware's menu pages and the panel's mode), reading, showing and changing their values.
// The processor owns it so MIDI-learned knobs keep working while the plugin window is closed.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <map>

class ElixirProcessor;
namespace elixir { class Sequencer; struct Pattern; }

struct MenuEntry
{
    int par;                    // firmware parameter number, -1 = empty slot
    const char* shortName;
    const char* category;
    const char* longName;
    int dtype;                  // firmware display type
};

/** Where the PANEL is (voice, page, mode...). Kept by the processor so it reopens the same way. */
struct PanelState
{
    int voice = 0, page = 0, half = 0, cursor = 0;   // cursor 0-7 within the page
    bool edit = false;
    int mode = 0;            // PanelModes::Mode
    int bar = 0;
    int step = 0;            // STEP mode: selected step (0-63)
    bool grid = false;       // GRID tab shown
};

struct PanelModes
{
    enum Mode { Voice, Step, Perf, Load, Save, Pattern, LastStep, LastStepAll, Config, Clear, NotYet, Fx, Song };

    /** What a knob / cursor slot controls. */
    struct Target
    {
        enum Kind { None, Param, LfoVoice, LfoDest, TrackLength, TrackNote, Channel, NotAvailable,
                    StepVelocity, StepProbability, StepRoll, StepShift, StepLockDest, StepLockVal, RollRate, Tempo, Sync, Source, Swing, Info, VeloDest,
                    FileKind, FileIndex, SaveCursor, SaveChar, SongPos, SongEntry, SongOn } kind = None;
        juce::RangedAudioParameter* param = nullptr;
        int voice = 0;          // engine voice 0-5 (LfoVoice / LfoDest)
        int track = 0;          // sequencer track 0-6
        juce::String label;     // short name on the display
        juce::String longName;  // shown in edit mode
        int dtype = 1;
    };
};

class PanelModel : public PanelModes
{
public:
    PanelModel (ElixirProcessor&, PanelState&);

    static const MenuEntry& menuEntry (int voice, int page, int slot);
    static const MenuEntry& fxEntry (int fxType, int slot);
    int fxType() const;           // current FX type (0 off .. 4 delay)

    std::array<Target, 8> currentTargets() const;
    Target targetFor (const MenuEntry&) const;
    int valueOf (const Target&) const;
    void rangeOf (const Target&, int& lo, int& hi) const;
    juce::String textOf (const Target&) const;
    void setValue (const Target&, int value);
    void nudge (const Target&, int delta);
    void beginGesture (const Target&);
    void endGesture (const Target&);
    bool pageHasSecondHalf (int page) const;

    /** The target knob 0-3 is on right now. */
    Target knobTarget (int knob) const { return currentTargets()[(size_t) (st.half * 4 + knob)]; }

    // buttons, encoder and cursor: the same for mouse clicks and MIDI-learned controls
    void selectPressed (int page);
    void modePressed (int mode);
    void voicePressed (int voice);
    bool stepPressed (int index, bool popup);   // true: the view should show the slot's key menu
    void stepReleased (int index);              // PERF: lets go of a live roll
    void barPressed (int bar);
    void shiftPressed();
    /** SHIFT + step 8-16 (KIT, MORPH, SONG, PROJECT, CONFIG, -, LAST STEP, FX, PATTERN). */
    void shiftFunction (int stepNumber);
    /** True while the page that SHIFT + step `stepNumber` opens is shown. */
    bool shiftFunctionActive (int stepNumber) const;
    void copyPressed();
    void recPressed();
    void playPressed();
    void encoderTurn (int dir);
    void encoderClick();
    void moveCursor (int inc);
    void executeClear();
    void showNotYet (const juce::String& what);
    bool lfoUnrouted() const;     // this voice's LFO has DST "Off"
    /** The parameter a step lock's target index points at (nullptr for none). */
    juce::RangedAudioParameter* lockParam (int targetIndex) const;
    /** "Coarse 64" style text for a lock, or "off". */
    juce::String lockText (int track, int step, int slot) const;
    bool veloUnrouted() const;    // this voice's velocity has DST "Off"
    void hintIfUnrouted (int slot);

    // LOAD / SAVE (kits are LXR .SND files; also the morph kit, pattern sets and whole setups)
    static constexpr const char* kNameChars = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_";
    void refreshFiles();
    juce::String entryName (int index) const;     // display name of a LOAD list entry
    int numEntries() const;
    bool executeLoad();
    bool executeSave (bool confirmed = false);
    juce::File saveTarget() const;
    int fileKind = 0;             // 0 kit, 1 morph kit, 2 patterns, 3 setup
    int fileIndex = 0;
    juce::Array<juce::File> files;
    juce::String saveName { "NEW KIT" };
    int saveCursor = 0;
    bool overwriteArmed = false;
    int songCursor = 0;           // SONG page: the entry being edited (0-63)
    bool reloadArmed = false;     // SHIFT+13 pressed once: again reloads the kit

    bool shiftOn = false;
    int copyStage = 0;            // 0 off, 1 waiting for source, 2 waiting for target
    int copySource = -1;
    int clearTarget = 0;          // 0 track, 1 pattern
    juce::String notYetText;
    juce::String flash;           // short message on the display (e.g. "COPIED")
    int messageTimer = 0;

    int activeSlot() const;      // pattern slot shown (held key, else selected)
    elixir::Sequencer& seq() const;
    elixir::Pattern& pattern() const;
    void markChanged();

    ElixirProcessor& processor;
    PanelState& st;

    std::map<int, juce::RangedAudioParameter*> paramByPar;
    juce::RangedAudioParameter* tempoParam = nullptr;
    juce::RangedAudioParameter* syncParam = nullptr;
    juce::RangedAudioParameter* sourceParam = nullptr;
    juce::RangedAudioParameter* srrParam = nullptr;
    std::array<juce::RangedAudioParameter*, 7> muteParams {};
};
