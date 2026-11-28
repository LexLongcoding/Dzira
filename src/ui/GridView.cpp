#include "ui/GridView.h"

namespace
{
    const char* const kNames[] = { "DRUM 1", "DRUM 2", "DRUM 3", "SNARE", "CYM / CLAP", "CLOSED HAT", "OPEN HAT" };
    const char* const kKinds[] = { "Kick", "Tom", "Perc", "Snare", "Clap", "Hat", "Hat" };

    const juce::Colour kCellOffA { 0xff241f2e }, kCellOffB { 0xff2a2535 }, kCellEdge { 0xff3a3446 };
    const juce::Colour kCellOn { 0xff7b4fd0 }, kCellAccent { 0xffd3b0ff }, kCellOnEdge { 0xffb98cff };
    const juce::Colour kBarLines[] = { juce::Colour (0xff4a3570), juce::Colour (0xff5f4590),
                                       juce::Colour (0xff4a3570), juce::Colour (0xff5f4590) };

    juce::String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }

    /** Firmware shuffle 0-127 as a swing percentage: odd 16ths move up to 2/3 of a step (50% .. 83%). */
    int swingPercent (int shuffle) { return juce::roundToInt (50.0 * (1.0 + shuffle / 127.0 * 2.0 / 3.0)); }

    void pill (juce::Graphics& g, juce::Rectangle<float> r, bool on, const juce::String& text, bool hot = false)
    {
        g.setColour (on ? theme::accent : (hot ? theme::surface.brighter (0.15f) : theme::surface));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (on ? theme::accentRing : theme::ringOff);
        g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
        g.setColour (on ? juce::Colour (0xff120a1f) : theme::text);
        g.setFont (theme::ui (12.0f, true));
        g.drawText (text, r, juce::Justification::centred);
    }
}

GridView::GridView (ElixirProcessor& p) : processor (p), seq (p.sequencer), st (p.panelState)
{
    lastKeys.fill (-1);
    lastRecorded = processor.recordedHits.load();
    startTimerHz (30);
}

int GridView::viewedSlot() const
{
    // the grid follows a held trigger key, otherwise shows the selected slot
    const int held = seq.uiHeldSlot.load();
    if (held >= 0) return held;
    if (seq.songMode.load() && seq.uiPlayingSlot.load() >= 0) return seq.uiPlayingSlot.load();   // song plays
    return juce::jlimit (0, elixir::kPatternSlots - 1, seq.selectedSlot.load());
}

elixir::Pattern& GridView::pattern() const { return seq.patterns[(size_t) viewedSlot()]; }

// ---- layout ---------------------------------------------------------------------------------------

float GridView::columnX (int column) const
{
    const float x0 = kLeft + kNameW + kGap + kMuteW + kGap;
    const float w = (float) getWidth() - kLeft - kLenW - kGap - x0;
    const float cw = (w - 15.0f * kColGap) / 16.0f;
    return x0 + column * (cw + kColGap);
}

float GridView::rowY (int track) const { return kTop + track * kRowH; }

juce::Rectangle<float> GridView::cellRect (int track, int column) const
{
    return { columnX (column), rowY (track), columnX (1) - columnX (0) - kColGap, kCellH };
}

juce::Rectangle<float> GridView::slotRect (int slot) const
{
    return { columnX (slot), 74.0f, columnX (1) - columnX (0) - kColGap, 28.0f };
}

juce::Rectangle<float> GridView::barRect (int bar) const
{
    const float right = (float) getWidth() - kLeft - 80.0f - 8.0f - 72.0f - 8.0f - 128.0f - 14.0f;
    return { right - (4 - bar) * 50.0f, 20.0f, 46.0f, 34.0f };
}

juce::Rectangle<float> GridView::songRect (int pos) const
{
    const float x0 = columnX (0), x1 = cellRect (0, 15).getRight();
    const float w = (x1 - x0) / 32.0f;
    return { x0 + (float) (pos % 32) * w + 1.5f, kSongTop + (float) (pos / 32) * 32.0f, w - 3.0f, 26.0f };
}

juce::Rectangle<float> GridView::nameRect (int track) const { return { kLeft, rowY (track) + 10.0f, kNameW, 20.0f }; }
juce::Rectangle<float> GridView::noteRect (int track) const { return { kLeft, rowY (track) + 30.0f, kNameW, 18.0f }; }

juce::Rectangle<float> GridView::muteRect (int track) const
{
    return { kLeft + kNameW + kGap, rowY (track) + 10.0f, 40.0f, 40.0f };
}

juce::Rectangle<float> GridView::soloRect (int track) const { return muteRect (track).translated (48.0f, 0.0f); }
juce::Rectangle<float> GridView::swingRect (int track) const { return muteRect (track).translated (96.0f, 0.0f); }

juce::Rectangle<float> GridView::lengthRect (int track) const
{
    return { (float) getWidth() - kLeft - kLenW, rowY (track) + 12.0f, kLenW, 36.0f };
}

GridView::Hit GridView::hitAt (juce::Point<int> pi) const
{
    const auto p = pi.toFloat();
    for (int i = 0; i < elixir::kPatternSlots; ++i)
        if (slotRect (i).expanded (2.0f, 4.0f).withBottom (116.0f).contains (p)) return { Region::Slot, i };
    for (int i = 0; i < 4; ++i)
        if (barRect (i).contains (p)) return { Region::Bar, i };

    const float w = (float) getWidth();
    if (juce::Rectangle<float> (w - kLeft - 80.0f, 20.0f, 80.0f, 34.0f).contains (p)) return { Region::Clear };
    if (juce::Rectangle<float> (w - kLeft - 80.0f - 8.0f - 72.0f, 20.0f, 72.0f, 34.0f).contains (p)) return { Region::Play };
    if (juce::Rectangle<float> (w - kLeft - 80.0f - 8.0f - 72.0f - 8.0f - 128.0f, 20.0f, 128.0f, 34.0f).contains (p))
        return { Region::Swing };
    if (juce::Rectangle<float> (kLeft, kTop + 7 * kRowH + 14.0f, 150.0f, 22.0f).contains (p)) return { Region::ResetNotes };
    if (songToggleRect().contains (p)) return { Region::SongToggle };
    for (int i = 0; i < elixir::kSongLength; ++i)
        if (songRect (i).expanded (1.5f, 3.0f).contains (p)) return { Region::Song, i };

    for (int t = 0; t < elixir::kSeqTracks; ++t)
    {
        if (nameRect (t).contains (p)) return { Region::Name, t };
        if (noteRect (t).contains (p)) return { Region::Note, t };
        if (muteRect (t).contains (p)) return { Region::Mute, t };
        if (soloRect (t).contains (p)) return { Region::Solo, t };
        if (swingRect (t).contains (p)) return { Region::SwingOn, t };
        if (lengthRect (t).contains (p)) return { Region::Length, t };
        for (int c = 0; c < 16; ++c)
            if (cellRect (t, c).expanded (kColGap * 0.5f, 4.0f).contains (p)) return { Region::Cell, t, c };
    }
    return {};
}

// ---- actions --------------------------------------------------------------------------------------

namespace
{
    /** Copied pattern or line. Static: shared by every Dzira instance in the DAW. */
    struct Clipboard
    {
        elixir::Pattern pattern;
        int kind = 0;       // 0 empty, 1 whole pattern, 2 one line (track)
        int track = 0;      // the line's track
        int slot = 0;       // copied from
    };
    Clipboard& clipboard() { static Clipboard c; return c; }
}

int GridView::columnAtX (float x) const
{
    for (int c = 0; c < 16; ++c)
    {
        const auto r = cellRect (0, c).expanded (kColGap * 0.5f, 0.0f);
        if (x >= r.getX() && x < r.getRight()) return c;
    }
    return x < columnX (0) ? 0 : 15;
}

int GridView::velocityAtY (juce::Rectangle<float> cell, float y)
{
    // the bar's top edge follows the mouse: top of the cell = 127, bottom = 1
    const float minH = 14.0f;
    const float h = juce::jlimit (minH, cell.getHeight(), cell.getBottom() - y);
    return juce::jlimit (1, 127, 1 + juce::roundToInt ((h - minH) / (cell.getHeight() - minH) * 126.0f));
}

float GridView::barTop (juce::Rectangle<float> cell, int velocity)
{
    const float minH = 14.0f;
    return cell.getBottom() - (minH + (cell.getHeight() - minH) * (float) (velocity - 1) / 126.0f);
}

void GridView::showLineMenu (int track)
{
    auto& clip = clipboard();
    juce::PopupMenu m;
    m.addSectionHeader (juce::String (kNames[track]) + ", pattern " + juce::String (viewedSlot() + 1));
    m.addItem (1, "Show on the PANEL");
    m.addSeparator();
    m.addItem (2, "Copy line");
    m.addItem (3, clip.kind == 2 ? "Paste line (" + juce::String (kNames[clip.track]) + ", pattern " + juce::String (clip.slot + 1) + ")"
                                 : juce::String ("Paste line"),
               clip.kind == 2);
    m.addItem (4, "Clear line");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (nameRect (track).toNearestInt())),
                     [this, track] (int r)
                     {
                         auto& c = clipboard();
                         if (r == 1)
                         {
                             st.voice = track;
                             if (st.mode != PanelModes::Voice && st.mode != PanelModes::Step) st.mode = PanelModes::Voice;
                         }
                         if (r == 2) { c.pattern.copyTrack (pattern(), track, c.track = track); c.kind = 2; c.slot = viewedSlot(); }
                         if (r == 3 && c.kind == 2) { pattern().copyTrack (c.pattern, c.track, track); changed(); }
                         if (r == 4) { pattern().clearTrack (track); changed(); }
                         repaint();
                     });
}

void GridView::setStep (int track, int step, uint8_t velocity)
{
    auto& cell = pattern().velocity[track][step];
    if (cell.load() != velocity)
    {
        cell = velocity;
        changed();
    }
}

bool GridView::paramOn (const char* id) const
{
    return processor.parameters.getRawParameterValue (id)->load() > 0.5f;
}

void GridView::toggleParam (const char* id)
{
    if (auto* prm = processor.parameters.getParameter (id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->getValue() > 0.5f ? 0.0f : 1.0f);
        prm->endChangeGesture();
    }
}

void GridView::setLength (int track, int length)
{
    length = juce::jlimit (1, elixir::kSeqSteps, length);
    if (pattern().length[track].load() != length)
    {
        pattern().length[track] = (uint8_t) length;
        changed();
    }
}

void GridView::showSlotMenu (int slot)
{
    const int owner = ElixirProcessor::slotOwner (slot);
    const int key = processor.getTrackNote (owner);
    juce::PopupMenu m;
    m.addSectionHeader ("Pattern " + juce::String (slot + 1) + ": trigger key " + juce::String (key) + " " + noteName (key));
    m.addItem (1, "Learn trigger key (play it next)");
    juce::PopupMenu keys;
    for (int n = 0; n < 128; ++n)
        keys.addItem (100 + n, juce::String (n) + "  " + noteName (n), true, key == n);
    m.addSubMenu ("Set trigger key", keys);
    m.addItem (2, "Reset all trigger keys (60-75)");
    m.addSeparator();
    auto& clip = clipboard();
    m.addItem (3, "Copy pattern");
    m.addItem (5, clip.kind == 1 ? "Paste pattern (from pattern " + juce::String (clip.slot + 1) + ")" : juce::String ("Paste pattern"),
               clip.kind == 1);
    juce::PopupMenu lines;
    if (clip.kind == 2)
        for (int t = 0; t < elixir::kSeqTracks; ++t)
            lines.addItem (200 + t, kNames[t], true, t == clip.track);
    m.addSubMenu (clip.kind == 2 ? "Paste line (" + juce::String (kNames[clip.track]) + ") into" : juce::String ("Paste line into"),
                  lines, clip.kind == 2);
    m.addItem (4, "Clear pattern");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (slotRect (slot).toNearestInt())),
                     [this, slot, owner] (int r)
                     {
                         if (r == 1) processor.startLearn (owner);
                         if (r == 2) processor.resetSlotKeys();
                         if (r >= 100) processor.assignNote (owner, r - 100);
                         auto& c = clipboard();
                         if (r == 3) { c.pattern.copyFrom (seq.patterns[(size_t) slot]); c.kind = 1; c.slot = slot; }
                         if (r == 5 && c.kind == 1) seq.patterns[(size_t) slot].copyFrom (c.pattern);
                         if (r >= 200 && r < 200 + elixir::kSeqTracks && c.kind == 2)
                             seq.patterns[(size_t) slot].copyTrack (c.pattern, c.track, r - 200);
                         if (r == 4) seq.patterns[(size_t) slot].clear();
                         if (r > 0) changed();
                         repaint();
                     });
}

void GridView::showSongMenu (int pos)
{
    const int end = seq.songEnd();
    pos = juce::jmin (pos, end, elixir::kSongLength - 1);   // past the end: the entry after the last
    const int e = seq.song[(size_t) pos].load();
    juce::PopupMenu m;
    m.addSectionHeader ("Song entry " + juce::String (pos + 1));
    for (int i = 0; i < elixir::kPatternSlots; ++i)
        m.addItem (1 + i, "Pattern " + juce::String (i + 1) + (seq.patterns[(size_t) i].isEmpty() ? "  (empty)" : ""), true, e == i);
    m.addSeparator();
    m.addItem (30, "LOOP here (back to the start)", true, e == elixir::kSongLoop);
    m.addItem (31, "END here (stop)", true, e == elixir::kSongEnd);
    m.addSeparator();
    m.addItem (40, "Insert a copy before this", pos < end);
    m.addItem (41, "Delete this entry", pos < end);
    m.addItem (42, "Clear the song");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (songRect (pos).toNearestInt())),
                     [this, pos] (int r)
                     {
                         if (r >= 1 && r <= elixir::kPatternSlots) seq.song[(size_t) pos] = (int8_t) (r - 1);
                         if (r == 30) seq.song[(size_t) pos] = elixir::kSongLoop;
                         if (r == 31) seq.song[(size_t) pos] = elixir::kSongEnd;
                         if (r == 40) seq.songInsert (pos, seq.song[(size_t) pos].load());
                         if (r == 41) seq.songDelete (pos);
                         if (r == 42) seq.clearSong();
                         if (r > 0) changed();
                         repaint();
                     });
}

void GridView::showStepMenu (int track, int step)
{
    auto& p = pattern();
    const int vel = p.velocity[track][step].load();
    const int prob = p.probability[track][step].load();
    juce::PopupMenu m;
    m.addSectionHeader (juce::String (kNames[track]) + ", step " + juce::String (step + 1));
    m.addItem (1, "Off", true, vel == 0);
    m.addItem (2, "On", true, vel > 0 && vel < elixir::kVelocityAccent);
    m.addItem (3, "Accent", true, vel >= elixir::kVelocityAccent);
    m.addSeparator();
    const int probs[] = { 100, 75, 50, 25, 10 };
    for (int i = 0; i < 5; ++i)
        m.addItem (10 + i, "Probability " + juce::String (probs[i]) + "%", true, prob == probs[i]);

    // roll (the LXR's step "flam"): extra hits inside the step, at the same velocity
    const int roll = p.roll[track][step].load();
    juce::PopupMenu rolls;
    const char* rollNames[elixir::kRollOptions] = { "Off", "x2  (1/32)", "x3  (1/32 triplets)", "x4  (1/64)",
                                                    "x6  (1/64 triplets)", "x8  (1/128)" };
    for (int i = 0; i < elixir::kRollOptions; ++i)
        rolls.addItem (20 + i, rollNames[i], true, roll == i);
    m.addSeparator();
    m.addSubMenu ("Roll" + (roll > 0 ? "  (x" + juce::String (elixir::kRollHits[roll]) + ")" : juce::String()), rolls);

    // shift: play the step up to 7/8 of a step early or late
    const int sh = p.shift[track][step].load();
    juce::PopupMenu shifts;
    for (int v = -elixir::kMaxShift; v <= elixir::kMaxShift; ++v)
        shifts.addItem (40 + v + elixir::kMaxShift,
                        v == 0 ? juce::String ("On the beat")
                               : juce::String (std::abs (v)) + "/8 step " + (v < 0 ? "early" : "late"),
                        true, sh == v);
    m.addSubMenu ("Shift" + (sh != 0 ? "  (" + juce::String (sh > 0 ? "+" : "") + juce::String (sh) + "/8)" : juce::String()), shifts);

    // parameter locks (two per step, like the hardware): shown here, edited on the PANEL's STEP page 2/2
    juce::PopupMenu locks;
    auto& model = processor.panelModel();
    for (int k = 0; k < elixir::Pattern::kLocksPerStep; ++k)
        locks.addItem (70 + k, "Lock " + juce::String (k + 1) + ": " + model.lockText (track, step, k), false);
    locks.addSeparator();
    locks.addItem (60, "Edit on the PANEL (STEP page 2/2)");
    locks.addItem (61, "Clear locks", p.hasLocks (track, step));
    m.addSubMenu ("Parameter locks" + juce::String (p.hasLocks (track, step) ? "  (on)" : ""), locks);

    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, track, step, probs] (int r)
    {
        auto& pt = pattern();
        if (r == 60)
        {
            if (pt.velocity[track][step].load() == 0)
                pt.velocity[track][step] = elixir::kVelocityOn;
            st.voice = track;
            st.mode = PanelModes::Step;
            st.step = step;
            st.bar = step / 16;
            st.half = 1;
            st.cursor = 4;
            st.grid = false;   // the editor switches to the PANEL
            changed();
        }
        if (r == 61)
        {
            for (int k = 0; k < elixir::Pattern::kLocksPerStep; ++k)
                pt.lockTarget[track][step][k] = 0;
            changed();
        }
        if ((r >= 20 && r < 20 + elixir::kRollOptions) || (r >= 40 && r <= 40 + 2 * elixir::kMaxShift))
        {
            if (r < 40) pt.roll[track][step] = (uint8_t) (r - 20);
            else        pt.shift[track][step] = (int8_t) (r - 40 - elixir::kMaxShift);
            if (pt.velocity[track][step].load() == 0)
                pt.velocity[track][step] = elixir::kVelocityOn;   // choosing a roll / shift turns the step on
            changed();
        }
        if (r == 1) setStep (track, step, 0);
        if (r == 2) setStep (track, step, elixir::kVelocityOn);
        if (r == 3) setStep (track, step, elixir::kVelocityAccent);
        if (r >= 10 && r < 15)
        {
            auto& pat = pattern();
            pat.probability[track][step] = (uint8_t) probs[r - 10];
            if (pat.velocity[track][step].load() == 0)
                pat.velocity[track][step] = elixir::kVelocityOn;
            changed();
        }
        repaint();
    });
}

void GridView::showNoteMenu (int track)
{
    const int note = processor.getTrackNote (track);
    juce::PopupMenu m;
    m.addSectionHeader (juce::String (kNames[track]) + ": MIDI note " + juce::String (note) + " " + noteName (note));
    m.addItem (1, "LEARN: hit a pad or key next");
    juce::PopupMenu notes;
    for (int n = 0; n < 128; ++n)
        notes.addItem (100 + n, juce::String (n) + "  " + noteName (n), true, note == n);
    m.addSubMenu ("Set note", notes);
    m.addSeparator();
    m.addItem (2, "Reset all drum notes to General MIDI");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (noteRect (track).toNearestInt())),
                     [this, track] (int r)
                     {
                         if (r == 1) processor.startLearn (processor.getLearnTrack() == track ? -1 : track);
                         if (r == 2) processor.resetNotesToGM();
                         if (r >= 100) processor.assignNote (track, r - 100);
                         repaint();
                     });
}

void GridView::showLengthMenu (int track)
{
    const int len = pattern().length[track].load();
    juce::PopupMenu m;
    m.addSectionHeader (juce::String (kNames[track]) + ": length");
    const int common[] = { 3, 4, 5, 6, 7, 8, 12, 16, 24, 32, 48, 64 };
    for (int n : common)
        m.addItem (n, juce::String (n) + " steps", true, len == n);
    juce::PopupMenu all;
    for (int n = 1; n <= elixir::kSeqSteps; ++n)
        all.addItem (n, juce::String (n), true, len == n);
    m.addSubMenu ("Other", all);
    m.addSeparator();
    m.addItem (1000, "Set all tracks to " + juce::String (len));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (lengthRect (track).toNearestInt())),
                     [this, track, len] (int r)
                     {
                         if (r == 1000)
                             for (int t = 0; t < elixir::kSeqTracks; ++t) setLength (t, len);
                         else if (r > 0)
                             setLength (track, r);
                         repaint();
                     });
}

// ---- mouse ----------------------------------------------------------------------------------------

void GridView::mouseDown (const juce::MouseEvent& e)
{
    drag = hitAt (e.getPosition());
    lastDragY = e.position.y;
    dragAccum = 0.0f;
    const bool popup = e.mods.isPopupMenu();

    switch (drag.region)
    {
        case Region::Slot:
            if (popup) showSlotMenu (drag.index);
            else { seq.selectedSlot = drag.index; changed(); }
            break;
        case Region::Bar: st.bar = drag.index; break;
        case Region::Play: processor.playRequested = ! processor.playRequested.load(); break;
        case Region::Clear:
            if (clearArmed > 0) { pattern().clear(); changed(); clearArmed = 0; }
            else clearArmed = 60;
            break;
        case Region::Name:
            if (popup) { showLineMenu (drag.index); break; }
            st.voice = drag.index;   // shown on the PANEL
            if (st.mode != PanelModes::Voice && st.mode != PanelModes::Step) st.mode = PanelModes::Voice;
            break;
        case Region::Note: showNoteMenu (drag.index); break;
        case Region::ResetNotes: processor.resetNotesToGM(); break;
        case Region::SongToggle: seq.songMode = ! seq.songMode.load(); changed(); break;
        case Region::Song:
        {
            const int end = seq.songEnd();
            if (! popup && drag.index >= end && end < elixir::kSongLength)
            {
                // click past the end: add the pattern shown (like pressing a step button on the SONG page)
                const bool wasLoop = seq.song[(size_t) end].load() == elixir::kSongLoop;
                seq.song[(size_t) end] = (int8_t) viewedSlot();
                if (wasLoop && end + 1 < elixir::kSongLength) seq.songInsert (end + 1, elixir::kSongLoop);
                changed();
            }
            else
                showSongMenu (drag.index);
            break;
        }
        case Region::Mute: toggleParam (elixir::kMuteIds[drag.index]); break;
        case Region::Solo: toggleParam (elixir::kSoloIds[drag.index]); break;
        case Region::SwingOn:
        {
            auto& sw = pattern().swing[drag.index];
            sw = ! sw.load();
            changed();
            break;
        }
        case Region::Length: if (popup) showLengthMenu (drag.index); break;
        case Region::Cell:
        {
            const int step = st.bar * 16 + drag.column;
            if (popup) { showStepMenu (drag.index, step); drag = {}; break; }
            const int vel = pattern().velocity[drag.index][step].load();
            paintVelocity = vel == 0 ? elixir::kVelocityOn : (vel < elixir::kVelocityAccent ? elixir::kVelocityAccent : 0);
            downPos = e.position;
            cellDrag = CellDrag::Undecided;
            turnedOn = vel == 0;
            if (turnedOn)
                setStep (drag.index, step, paintVelocity);   // an empty cell comes on straight away
            break;
        }
        default: break;
    }
    repaint();
}

void GridView::mouseDrag (const juce::MouseEvent& e)
{
    const float dy = lastDragY - e.position.y;
    lastDragY = e.position.y;

    if (drag.region == Region::Cell)
    {
        if (cellDrag == CellDrag::Undecided)
        {
            const auto d = e.position - downPos;
            if (std::abs (d.x) < 4.0f && std::abs (d.y) < 4.0f)
                return;
            // up / down first: velocity; sideways first: paint along the row
            cellDrag = std::abs (d.y) > std::abs (d.x) ? CellDrag::Velocity : CellDrag::Paint;
            if (cellDrag == CellDrag::Paint && ! turnedOn)
                setStep (drag.index, st.bar * 16 + drag.column, paintVelocity);
        }
        if (cellDrag == CellDrag::Paint)
        {
            const auto h = hitAt (e.getPosition());
            if (h.region == Region::Cell && h.index == drag.index)
                setStep (h.index, st.bar * 16 + h.column, paintVelocity);
        }
        else
        {
            // the cell under the mouse (in this row) that is on gets the velocity of the mouse height
            const int c = columnAtX (e.position.x);
            const int step = st.bar * 16 + c;
            if (pattern().velocity[drag.index][step].load() > 0)
            {
                setStep (drag.index, step, (uint8_t) velocityAtY (cellRect (drag.index, c), e.position.y));
                velEditColumn = c;
            }
        }
    }
    else if (drag.region == Region::Length || drag.region == Region::Swing)
    {
        dragAccum += dy;
        const float perStep = drag.region == Region::Length ? 6.0f : 2.0f;
        int steps = 0;
        while (dragAccum >= perStep) { dragAccum -= perStep; ++steps; }
        while (dragAccum <= -perStep) { dragAccum += perStep; --steps; }
        if (steps != 0)
        {
            if (drag.region == Region::Length)
                setLength (drag.index, pattern().length[drag.index].load() + steps);
            else
            {
                pattern().shuffle = (uint8_t) juce::jlimit (0, 127, (int) pattern().shuffle.load() + steps);
                changed();
            }
        }
    }
    repaint();
}

void GridView::mouseUp (const juce::MouseEvent&)
{
    // a click (no drag) on a cell that was on: on -> accent -> off
    if (drag.region == Region::Cell && cellDrag == CellDrag::Undecided && ! turnedOn)
        setStep (drag.index, st.bar * 16 + drag.column, paintVelocity);
    drag = {};
    velEditColumn = -1;
    repaint();
}

void GridView::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitAt (e.getPosition());
    if (h.region != hover.region || h.index != hover.index || h.column != hover.column)
    {
        hover = h;
        const bool hand = h.region != Region::None;
        setMouseCursor (h.region == Region::Length || h.region == Region::Swing ? juce::MouseCursor::UpDownResizeCursor
                        : hand ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        switch (h.region)
        {
            case Region::Slot:   setTooltip ("Pattern " + juce::String (h.index + 1) + ": click to show and select it, hold its trigger key to play it. Right-click: key, copy / paste, clear."); break;
            case Region::Cell:   setTooltip ("Click: off > on > accent. Drag sideways to paint, up/down for velocity. Right-click: probability, roll, shift."); break;
            case Region::Length: setTooltip ("Track length: drag up/down or use the mouse wheel. Right-click for a list."); break;
            case Region::Swing:  setTooltip ("Swing (the LXR's shuffle): drag up/down or use the mouse wheel."); break;
            case Region::Name:   setTooltip ("Click: show this voice on the PANEL. Right-click: copy / paste / clear this line."); break;
            case Region::Note:   setTooltip ("MIDI note that plays this voice: click to learn it from a pad or pick one"); break;
            case Region::Mute:   setTooltip ("Mute in the sequencer"); break;
            case Region::Solo:   setTooltip ("Solo in the sequencer (only soloed tracks play)"); break;
            case Region::SwingOn: setTooltip ("Swing: lit = this line follows the pattern's SWING, off = it plays straight. Saved with the pattern."); break;
            case Region::Play:   setTooltip ("Play the pattern without starting the DAW"); break;
            case Region::Clear:  setTooltip ("Clear this pattern (click twice)"); break;
            case Region::Song:   setTooltip ("Song: click past the end to add the pattern shown; click an entry to change, insert or delete it"); break;
            case Region::SongToggle: setTooltip ("Song mode: the DAW (or PLAY) plays the song list instead of one pattern. SHIFT+PLAY on the PANEL starts it too."); break;
            default:             setTooltip ({}); break;
        }
        repaint();
    }
}

void GridView::mouseExit (const juce::MouseEvent&)
{
    hover = {};
    repaint();
}

void GridView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto h = hitAt (e.getPosition());
    const int dir = w.deltaY > 0 ? 1 : -1;
    if (h.region == Region::Length)
        setLength (h.index, pattern().length[h.index].load() + dir);
    else if (h.region == Region::Swing)
    {
        pattern().shuffle = (uint8_t) juce::jlimit (0, 127, (int) pattern().shuffle.load() + dir * 2);
        changed();
    }
    repaint();
}

void GridView::timerCallback()
{
    if (++blinkCounter >= 8)
    {
        blinkCounter = 0;
        blink = ! blink;
    }
    if (clearArmed > 0)
        --clearArmed;

    // keys and notes aren't DAW parameters: tell the host when one changes (LEARN happens on the audio thread)
    bool keysChanged = false;
    for (int o = 0; o < ElixirProcessor::kNumKeyOwners; ++o)
    {
        const int k = processor.getTrackNote (o);
        if (lastKeys[(size_t) o] >= 0 && lastKeys[(size_t) o] != k)
            keysChanged = true;
        lastKeys[(size_t) o] = k;
    }
    if (const int n = processor.recordedHits.load(); n != lastRecorded)
    {
        lastRecorded = n;
        keysChanged = true;
    }
    if (keysChanged)
        changed();
    if (isShowing())
        repaint();
}

// ---- drawing --------------------------------------------------------------------------------------

void GridView::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (theme::panel);
    g.fillRoundedRectangle (bounds, 16.0f);
    g.setColour (theme::panelEdge);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 16.0f, 1.0f);

    auto& pat = pattern();
    const int viewed = viewedSlot();
    const int playing = seq.uiPlayingSlot.load();
    const int learning = processor.getLearnTrack();

    // --- header
    g.setColour (juce::Colour (0xfff1ecfa));
    g.setFont (theme::wordmark (24.0f));
    g.drawText ("PATTERN " + juce::String (viewed + 1).paddedLeft ('0', 2), (int) kLeft, 18, 200, 30, juce::Justification::centredLeft);
    g.setColour (theme::muted);
    g.setFont (theme::ui (12.0f));
    const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
    juce::String sub = "BAR " + juce::String (st.bar + 1) + " OF 4";
    if (seq.uiHeldSlot.load() >= 0) sub << dot << "KEY HELD";
    else if (playing >= 0) sub << dot << "PLAYING " << juce::String (playing + 1).paddedLeft ('0', 2);
    if (processor.recEnabled.load()) sub << dot << "REC";
    g.drawText (sub, (int) kLeft + 180, 22, 360, 24, juce::Justification::centredLeft);

    // BAR 1-4
    for (int b = 0; b < 4; ++b)
        pill (g, barRect (b), st.bar == b, "BAR " + juce::String (b + 1), hover.region == Region::Bar && hover.index == b);

    // SWING / PLAY / CLEAR
    const float w = (float) getWidth();
    const auto swingBox = juce::Rectangle<float> (w - kLeft - 80.0f - 8.0f - 72.0f - 8.0f - 128.0f, 20.0f, 128.0f, 34.0f);
    g.setColour (juce::Colour (0xff120a1f));
    g.fillRoundedRectangle (swingBox, 8.0f);
    g.setColour (hover.region == Region::Swing ? theme::accent : theme::panelEdge);
    g.drawRoundedRectangle (swingBox.reduced (0.5f), 8.0f, 1.0f);
    g.setColour (theme::glow);
    g.setFont (theme::mono (13.0f));
    g.drawText ("SWING " + juce::String (swingPercent (pat.shuffle.load())) + "%", swingBox, juce::Justification::centred);

    const bool running = playing >= 0 || processor.uiFreeRunning.load();
    const auto playBox = juce::Rectangle<float> (w - kLeft - 80.0f - 8.0f - 72.0f, 20.0f, 72.0f, 34.0f);
    g.setColour (running ? theme::play : (processor.playRequested.load() ? theme::play.withAlpha (0.4f) : theme::surface));
    g.fillRoundedRectangle (playBox, 8.0f);
    g.setColour (running ? theme::playRing : theme::ringOff);
    g.drawRoundedRectangle (playBox.reduced (0.5f), 8.0f, 1.0f);
    g.setColour (running ? juce::Colour (0xff0d2016) : theme::text);
    g.setFont (theme::ui (12.0f, true));
    g.drawText (processor.playRequested.load() ? "STOP" : "PLAY", playBox, juce::Justification::centred);

    const auto clearBox = juce::Rectangle<float> (w - kLeft - 80.0f, 20.0f, 80.0f, 34.0f);
    g.setColour (clearArmed > 0 ? theme::danger : theme::surface);
    g.fillRoundedRectangle (clearBox, 8.0f);
    g.setColour (theme::ringOff);
    g.drawRoundedRectangle (clearBox.reduced (0.5f), 8.0f, 1.0f);
    g.setColour (theme::text);
    g.drawText (clearArmed > 0 ? "SURE?" : "CLEAR", clearBox, juce::Justification::centred);

    // --- pattern slots, one above each column, trigger key under each
    g.setColour (theme::muted);
    g.setFont (theme::ui (11.0f));
    g.drawText ("PATTERN SLOTS", (int) kLeft, 74, 200, 14, juce::Justification::centredLeft);
    g.setColour (theme::section);
    g.setFont (theme::ui (10.0f));
    g.drawText ("hold a slot's key to play it", (int) kLeft, 90, 240, 12, juce::Justification::centredLeft);
    for (int s = 0; s < elixir::kPatternSlots; ++s)
    {
        const auto r = slotRect (s);
        const bool sel = seq.selectedSlot.load() == s;
        const bool isPlaying = playing == s;
        const bool used = ! seq.patterns[(size_t) s].isEmpty();
        g.setColour (isPlaying ? theme::accent : (sel ? theme::accent.withAlpha (0.35f) : theme::buttonOff));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (s == viewed ? theme::text : (isPlaying ? theme::accentRing : theme::ringOff));
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, s == viewed ? 1.6f : 1.0f);
        g.setColour (isPlaying ? juce::Colour (0xff120a1f) : (used || sel ? theme::text : theme::muted.withAlpha (0.6f)));
        g.setFont (theme::mono (12.0f, used));
        g.drawText (juce::String (s + 1), r, juce::Justification::centred);

        const int owner = ElixirProcessor::slotOwner (s);
        const bool slotLearning = learning == owner;
        const int key = processor.getTrackNote (owner);
        g.setColour (slotLearning ? (blink ? theme::text : theme::accent) : theme::section);
        g.setFont (theme::mono (10.0f));
        g.drawText (slotLearning ? "KEY?" : noteName (key), r.withY (r.getBottom() + 2.0f).withHeight (12.0f).expanded (4.0f, 0.0f),
                    juce::Justification::centred);
    }

    // --- column header
    g.setColour (theme::muted);
    g.setFont (theme::ui (11.0f));
    g.drawText ("INSTRUMENT", (int) kLeft, 136, (int) kNameW, 16, juce::Justification::centredLeft);
    g.drawText ("MUTE / SOLO / SWING", (int) (kLeft + kNameW + kGap), 136, (int) kMuteW, 16, juce::Justification::centredLeft);
    g.drawText ("LENGTH", (int) (w - kLeft - kLenW), 136, (int) kLenW, 16, juce::Justification::centred);
    for (int c = 0; c < 16; ++c)
    {
        const auto r = cellRect (0, c).withY (132.0f).withHeight (18.0f);
        g.setColour (c % 4 == 0 ? theme::text : theme::muted);
        g.setFont (theme::mono (11.0f));
        g.drawText (juce::String (st.bar * 16 + c + 1), r, juce::Justification::centred);
        g.setColour (kBarLines[c / 4]);
        g.fillRect (r.getX(), r.getBottom() + 3.0f, r.getWidth(), 3.0f);
    }

    // --- rows
    for (int t = 0; t < elixir::kSeqTracks; ++t)
    {
        const int len = pat.length[t].load();
        const int playStep = playing == viewed ? seq.uiStep[(size_t) t].load() : -1;
        const bool muted = paramOn (elixir::kMuteIds[t]);
        const bool soloed = paramOn (elixir::kSoloIds[t]);
        const int note = processor.getTrackNote (t);

        const bool selectedVoice = st.voice == t;
        g.setColour (selectedVoice ? juce::Colour (0xfff1ecfa) : theme::text.withAlpha (0.92f));
        g.setFont (theme::ui (14.0f, true));
        g.drawText (kNames[t], nameRect (t), juce::Justification::centredLeft);
        if (selectedVoice)
        {
            g.setColour (theme::accent);
            g.fillEllipse (kLeft - 14.0f, rowY (t) + 17.0f, 6.0f, 6.0f);
        }
        const bool noteLearning = learning == t;
        g.setColour (noteLearning ? (blink ? theme::text : theme::accent)
                                  : (hover.region == Region::Note && hover.index == t ? theme::glow : theme::muted));
        g.setFont (theme::ui (11.0f));
        g.drawText (noteLearning ? juce::String ("LEARN: hit a pad...")
                                 : juce::String (kKinds[t]) + juce::String::fromUTF8 (" \xc2\xb7 MIDI ") + noteName (note) + " (" + juce::String (note) + ")",
                    noteRect (t), juce::Justification::centredLeft);

        auto roundButton = [&g] (juce::Rectangle<float> r, bool on, juce::Colour onColour, const char* text, bool hot)
        {
            g.setColour (on ? onColour : (hot ? theme::buttonOff.brighter (0.15f) : theme::buttonOff));
            g.fillEllipse (r);
            g.setColour (on ? onColour.brighter (0.4f) : theme::ringOff);
            g.drawEllipse (r.reduced (1.0f), 2.0f);
            g.setColour (on ? juce::Colour (0xff120a1f) : theme::text);
            g.setFont (theme::ui (12.0f, true));
            g.drawText (text, r, juce::Justification::centred);
        };
        roundButton (muteRect (t), muted, theme::danger, "M", hover.region == Region::Mute && hover.index == t);
        roundButton (soloRect (t), soloed, juce::Colour (0xffe8c547), "S", hover.region == Region::Solo && hover.index == t);
        roundButton (swingRect (t), pat.swing[t].load(), theme::accent, "SW", hover.region == Region::SwingOn && hover.index == t);

        for (int c = 0; c < 16; ++c)
        {
            const int step = st.bar * 16 + c;
            const auto r = cellRect (t, c);
            const bool inside = step < len;
            const int vel = pat.velocity[t][step].load();
            const int prob = pat.probability[t][step].load();
            const float alpha = inside ? 1.0f : 0.3f;

            if (vel >= elixir::kVelocityAccent && inside)
                for (int i = 3; i >= 1; --i)
                {
                    g.setColour (theme::accent.withAlpha (0.10f));
                    g.fillRoundedRectangle (r.expanded ((float) i * 2.0f), 8.0f);
                }

            const auto off = (c / 4) % 2 ? kCellOffB : kCellOffA;
            g.setColour (off.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (r, 6.0f);
            const float top = vel > 0 ? barTop (r, vel) : r.getBottom();
            if (vel > 0)
            {
                // velocity = the coloured bar's height (and brightness); accent fills the cell
                const auto colour = vel >= elixir::kVelocityAccent ? kCellAccent
                                                                   : kCellOn.darker (0.35f).interpolatedWith (kCellOn.brighter (0.25f), (float) vel / 126.0f);
                g.setColour (colour.withMultipliedAlpha (alpha));
                g.fillRoundedRectangle (r.withTop (top), 6.0f);
            }

            // dark ink on the bar, light ink above it
            auto inkAt = [&] (float y) { return (y >= top ? juce::Colour (0xff120a1f).withAlpha (0.88f) : theme::text.withAlpha (0.85f)).withMultipliedAlpha (alpha); };

            if (vel > 0 && prob < 100)
            {
                g.setColour (inkAt (r.getY() + 7.0f));
                g.setFont (theme::mono (10.0f));
                g.drawText (juce::String (prob) + "%", r.reduced (2.0f), juce::Justification::centredTop);
            }
            if (vel > 0 && drag.region == Region::Cell && cellDrag == CellDrag::Velocity && drag.index == t && velEditColumn == c)
            {
                // the number while dragging
                g.setColour (inkAt (r.getCentreY()));
                g.setFont (theme::mono (15.0f, true));
                g.drawText (juce::String (vel), r, juce::Justification::centred);
            }

            if (vel > 0 && pat.hasLocks (t, step))
            {
                // parameter lock: a small badge in the top-left corner
                const auto badge = juce::Rectangle<float> (r.getX() + 3.0f, r.getY() + 3.0f, 13.0f, 13.0f);
                g.setColour (theme::text.withAlpha (0.92f * alpha));
                g.fillRoundedRectangle (badge, 3.0f);
                g.setColour (juce::Colour (0xff120a1f).withAlpha (alpha));
                g.setFont (theme::mono (10.0f, true));
                g.drawText ("P", badge, juce::Justification::centred);
            }

            const int roll = pat.roll[t][step].load();
            const int sh = pat.shift[t][step].load();
            const auto ink = inkAt (r.getBottom() - 8.0f);
            if (vel > 0 && roll > 0)
            {
                // roll: one bar per hit along the bottom, and "x3" etc. in the middle
                const int hits = elixir::kRollHits[roll];
                const auto strip = r.reduced (7.0f, 0.0f).removeFromBottom (13.0f).withTrimmedBottom (6.0f);
                const float gap = strip.getWidth() / (float) hits;
                g.setColour (ink);
                for (int h = 0; h < hits; ++h)
                    g.fillRoundedRectangle (strip.getX() + h * gap + 0.5f, strip.getY(), juce::jmax (2.0f, gap - 2.5f), strip.getHeight(), 1.5f);
                g.setFont (theme::mono (15.0f, true));
                g.setColour (inkAt (r.getCentreY() - 5.0f));
                if (! (drag.region == Region::Cell && cellDrag == CellDrag::Velocity && drag.index == t && velEditColumn == c))
                    g.drawText ("x" + juce::String (hits), r.withTrimmedBottom (10.0f).withTrimmedTop (prob < 100 ? 10.0f : 0.0f),
                                juce::Justification::centred);
            }
            if (vel > 0 && sh != 0)
            {
                // shift: an arrow at the side the step moves to, with the amount (eighths of a step)
                const float d = sh < 0 ? -1.0f : 1.0f;
                const float cx = sh < 0 ? r.getX() + 9.0f : r.getRight() - 9.0f;
                const float cy = r.getCentreY() - (roll > 0 ? 6.0f : 4.0f);
                juce::Path arrow;
                arrow.addTriangle (cx + 6.0f * d, cy, cx - 4.0f * d, cy - 6.5f, cx - 4.0f * d, cy + 6.5f);
                g.setColour (inkAt (cy));
                g.fillPath (arrow);
                g.setFont (theme::mono (12.0f, true));
                g.drawText (juce::String (std::abs (sh)), juce::Rectangle<float> (cx - 9.0f, cy + 7.0f, 18.0f, 14.0f),
                            juce::Justification::centred);
            }

            g.setColour ((vel > 0 ? kCellOnEdge : kCellEdge).withMultipliedAlpha (alpha));
            g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);

            if (step == playStep)
            {
                g.setColour (theme::text);
                g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, 2.0f);
            }
            else if (hover.region == Region::Cell && hover.index == t && hover.column == c)
            {
                g.setColour (theme::glow.withAlpha (0.6f));
                g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, 1.5f);
            }
        }

        const auto lr = lengthRect (t);
        if (hover.region == Region::Length && hover.index == t)
        {
            g.setColour (juce::Colour (0xff120a1f));
            g.fillRoundedRectangle (lr, 8.0f);
            g.setColour (theme::accent);
            g.drawRoundedRectangle (lr.reduced (0.5f), 8.0f, 1.0f);
        }
        g.setColour (theme::glow);
        g.setFont (theme::mono (14.0f));
        g.drawText (juce::String (len), lr, juce::Justification::centred);
    }

    // --- legend
    const float ly = kTop + 7 * kRowH + 16.0f;
    g.setColour (hover.region == Region::ResetNotes ? theme::glow : theme::muted);
    g.setFont (theme::ui (12.0f));
    g.drawText ("Reset notes to GM", (int) kLeft, (int) ly, 150, 18, juce::Justification::centredLeft);

    float x = kLeft + kNameW + kGap;
    auto swatch = [&] (juce::Colour fill, juce::Colour edge, const char* text)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (x, ly + 1.0f, 16.0f, 16.0f, 4.0f);
        g.setColour (edge);
        g.drawRoundedRectangle (x, ly + 1.0f, 16.0f, 16.0f, 4.0f, 1.0f);
        g.setColour (theme::muted);
        g.drawText (text, (int) x + 24, (int) ly, 70, 18, juce::Justification::centredLeft);
        x += 84.0f;
    };
    swatch (kCellOffA, kCellEdge, "Off");
    swatch (kCellOn, kCellOn, "On");
    swatch (kCellAccent, kCellAccent, "Accent");
    g.setColour (theme::muted);
    g.drawText ("Click a cell to cycle, drag sideways to paint, up/down for velocity. Right-click a cell, a name or a slot for more.",
                (int) x + 8, (int) ly, (int) (w - x - kLeft), 18, juce::Justification::centredLeft);

    // --- song strip
    {
        const bool on = seq.songMode.load();
        const auto tr = songToggleRect();
        const bool hot = hover.region == Region::SongToggle;
        g.setColour (on ? theme::accent : (hot ? theme::buttonOff.brighter (0.15f) : theme::buttonOff));
        g.fillRoundedRectangle (tr, 8.0f);
        g.setColour (on ? theme::accentRing : theme::ringOff);
        g.drawRoundedRectangle (tr.reduced (0.5f), 8.0f, 1.0f);
        g.setColour (on ? juce::Colour (0xff120a1f) : theme::text);
        g.setFont (theme::ui (12.0f, true));
        g.drawText (on ? "SONG MODE  ON" : "SONG MODE  OFF", tr, juce::Justification::centred);

        const int end = seq.songEnd();
        const int playPos = on ? seq.uiSongPos.load() : -1;
        g.setFont (theme::ui (11.0f));
        g.setColour (theme::muted);
        int steps = 0;
        for (int k = 0; k < end; ++k) steps += seq.patternSteps (seq.song[(size_t) k].load());
        const bool loops = end < elixir::kSongLength && seq.song[(size_t) end].load() == elixir::kSongLoop;
        g.drawText (juce::String (end) + (end == 1 ? " entry, " : " entries, ") + juce::String (steps / 16.0, steps % 16 == 0 ? 0 : 2)
                        + " bars" + (loops ? ", loops" : ", then stops"),
                    juce::Rectangle<float> (kLeft, kSongTop + 32.0f, kNameW + kMuteW, 26.0f), juce::Justification::centredLeft);

        for (int k = 0; k < elixir::kSongLength; ++k)
        {
            const auto r = songRect (k);
            const int e = seq.song[(size_t) k].load();
            const bool hotK = hover.region == Region::Song && hover.index == k;
            juce::String text;
            juce::Colour fill = kCellOffA, ink = theme::muted;
            if (k < end)
            {
                fill = e == viewedSlot() ? kCellAccent : kCellOn;
                ink = juce::Colour (0xff120a1f);
                text = juce::String (e + 1);
            }
            else if (k == end)
            {
                fill = e == elixir::kSongLoop ? juce::Colour (0xffe8c547) : kCellOffB;
                ink = e == elixir::kSongLoop ? juce::Colour (0xff120a1f) : theme::glow;
                text = e == elixir::kSongLoop ? "LP" : "END";
            }
            else
                fill = kCellOffA.withMultipliedAlpha (0.45f);
            g.setColour (hotK ? fill.brighter (0.25f) : fill);
            g.fillRoundedRectangle (r, 4.0f);
            if (k == playPos)
            {
                g.setColour (theme::text);
                g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 2.0f);
            }
            else if (hotK)
            {
                g.setColour (theme::glow.withAlpha (0.7f));
                g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
            }
            if (text.isNotEmpty())
            {
                g.setColour (ink);
                g.setFont (theme::mono (text.length() > 2 ? 10.0f : 12.0f, true));
                g.drawText (text, r, juce::Justification::centred);
            }
        }
        g.setColour (theme::section);
        g.setFont (theme::ui (11.0f));
        g.drawText ("S O N G", juce::Rectangle<float> (columnX (0), kSongTop - 20.0f, 200.0f, 14.0f), juce::Justification::centredLeft);
    }
}
