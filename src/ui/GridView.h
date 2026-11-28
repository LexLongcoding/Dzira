// GRID view (design canvas "Grid view"): a 909-style grid, one row per instrument with its note,
// mute / solo and track length, one column per step of the bar shown. Above it: the 16 pattern slots
// (aligned with the columns, trigger key under each), BAR 1-4, SWING, PLAY and CLEAR.
//  - cell: click cycles off -> on -> accent, drag sideways paints along the row, drag up / down sets the
//    velocity (the coloured bar's height; keep dragging sideways to draw velocities across the row),
//    right-click: probability, roll, shift
//  - copy / paste: right-click a slot (whole pattern) or an instrument name (one line); the clipboard is
//    shared by every Dzira in the project
//  - instrument name: shows that voice on the PANEL; its note: pick a note or LEARN it from a pad
//  - M / S / SW: mute, solo, swing (this line follows the pattern's swing; saved with the pattern)
//  - length: drag up/down, mouse wheel or right-click for a list
//  - slot: click selects it, right-click for its trigger key, copy, clear
//  - SONG strip at the bottom: the song list (64 entries); click past the end adds the pattern shown,
//    click an entry for pattern / LOOP / END / insert / delete; SONG MODE switches it on
// Everything is painted by this one component and hit-tested by region.
#pragma once

#include "plugin/PluginProcessor.h"
#include "ui/Theme.h"

class GridView final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit GridView (ElixirProcessor&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class Region { None, Slot, Bar, Swing, Play, Clear, Name, Note, Mute, Solo, SwingOn, Cell, Length, ResetNotes, Song, SongToggle };
    struct Hit { Region region = Region::None; int index = -1, column = -1; };

    void timerCallback() override;
    Hit hitAt (juce::Point<int>) const;
    juce::Rectangle<float> cellRect (int track, int column) const;
    juce::Rectangle<float> slotRect (int slot) const;
    juce::Rectangle<float> barRect (int bar) const;
    juce::Rectangle<float> muteRect (int track) const;
    juce::Rectangle<float> soloRect (int track) const;
    juce::Rectangle<float> swingRect (int track) const;
    juce::Rectangle<float> nameRect (int track) const;
    juce::Rectangle<float> noteRect (int track) const;
    juce::Rectangle<float> lengthRect (int track) const;
    juce::Rectangle<float> songRect (int pos) const;
    juce::Rectangle<float> songToggleRect() const { return { kLeft, kSongTop, kNameW + kMuteW - 20.0f, 26.0f }; }
    void showSongMenu (int pos);
    float columnX (int column) const;
    float rowY (int track) const;

    int viewedSlot() const;
    elixir::Pattern& pattern() const;
    void setStep (int track, int step, uint8_t velocity);
    void toggleParam (const char* id);
    bool paramOn (const char* id) const;
    void setLength (int track, int length);
    void showSlotMenu (int slot);
    void showStepMenu (int track, int step);
    void showNoteMenu (int track);
    void showLengthMenu (int track);
    void showLineMenu (int track);
    int columnAtX (float x) const;
    static int velocityAtY (juce::Rectangle<float> cell, float y);
    static float barTop (juce::Rectangle<float> cell, int velocity);
    void changed() { processor.markStateChanged(); }

    ElixirProcessor& processor;
    elixir::Sequencer& seq;
    PanelState& st;

    Hit hover, drag;
    uint8_t paintVelocity = 0;
    enum class CellDrag { Undecided, Paint, Velocity } cellDrag = CellDrag::Undecided;
    juce::Point<float> downPos;
    bool turnedOn = false;
    int velEditColumn = -1;     // cell whose velocity is being dragged (shows the number)
    float dragAccum = 0.0f;
    float lastDragY = 0.0f;
    int clearArmed = 0;
    bool blink = false;
    int blinkCounter = 0;
    int lastRecorded = 0;
    std::array<int, ElixirProcessor::kNumKeyOwners> lastKeys {};

    // layout (local coordinates, 1248 x 746)
    static constexpr float kLeft = 28.0f, kNameW = 150.0f, kMuteW = 144.0f, kLenW = 64.0f, kGap = 12.0f;
    static constexpr float kColGap = 6.0f, kTop = 164.0f, kRowH = 70.0f, kCellH = 60.0f;
    static constexpr float kSongTop = kTop + 7 * kRowH + 56.0f;   // two rows of 32 entries
};
