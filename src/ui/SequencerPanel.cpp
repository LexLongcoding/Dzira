#include "ui/SequencerPanel.h"
#include "plugin/PluginProcessor.h"

namespace
{
    const juce::Colour kSurface { 0xff26222f };
    const juce::Colour kAccent  { 0xffa066ff };
    const juce::Colour kText    { 0xffe9e6f0 };
    const juce::Colour kMuted   { 0xffa39db3 };
    const juce::Colour kDisplay { 0xff0d0716 };
    const juce::Colour kGlow    { 0xffc79bff };

    const char* const kTrackNames[] = { "D1", "D2", "D3", "SN", "CY", "CH", "OH" };

    juce::String noteName (int note)
    {
        return juce::MidiMessage::getMidiNoteName (note, true, true, 3);
    }

    void styleButton (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, kSurface.brighter (0.1f));
        b.setColour (juce::TextButton::buttonOnColourId, kAccent);
        b.setColour (juce::TextButton::textColourOffId, kMuted);
        b.setColour (juce::TextButton::textColourOnId, kText);
    }

    void styleCombo (juce::ComboBox& c)
    {
        c.setColour (juce::ComboBox::backgroundColourId, kDisplay);
        c.setColour (juce::ComboBox::textColourId, kGlow);
        c.setColour (juce::ComboBox::outlineColourId, kSurface.brighter (0.2f));
    }
}

SequencerPanel::SequencerPanel (ElixirProcessor& p) : processor (p), seq (p.sequencer)
{
    source.addItemList ({ "Internal", "MIDI", "Both" }, 1);
    styleCombo (source);
    source.setTooltip ("Internal: the selected pattern plays while the DAW plays; drum notes are ignored.\n"
                       "MIDI: drum notes play sounds; a pattern plays only while its trigger key is held.\n"
                       "Both: the selected pattern plays and drum notes play sounds too.\n"
                       "In every mode, holding a trigger key plays that slot instead.");
    addAndMakeVisible (source);
    sourceAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        p.parameters, elixir::kSourceId, source);

    swing.setSliderStyle (juce::Slider::LinearHorizontal);
    swing.setTextBoxStyle (juce::Slider::TextBoxRight, false, 36, 20);
    swing.setRange (0.0, 127.0, 1.0);
    swing.setColour (juce::Slider::trackColourId, kAccent);
    swing.setColour (juce::Slider::thumbColourId, kGlow);
    swing.setColour (juce::Slider::textBoxTextColourId, kGlow);
    swing.setColour (juce::Slider::textBoxBackgroundColourId, kDisplay);
    swing.setColour (juce::Slider::textBoxOutlineColourId, kSurface.brighter (0.2f));
    swing.setTooltip ("Swing for this pattern (the LXR's shuffle): delays every second 16th");
    swing.onValueChange = [this]
    {
        auto& pat = viewedPattern();
        const auto v = (uint8_t) juce::roundToInt (swing.getValue());
        if (pat.shuffle.load() != v)
        {
            pat.shuffle = v;
            processor.markStateChanged();
        }
    };
    addAndMakeVisible (swing);

    tempo.setSliderStyle (juce::Slider::LinearBar);
    tempo.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 84, 22);
    tempo.setColour (juce::Slider::trackColourId, kAccent.withAlpha (0.35f));
    tempo.setColour (juce::Slider::textBoxTextColourId, kGlow);
    tempo.setColour (juce::Slider::backgroundColourId, kDisplay);
    tempo.setColour (juce::Slider::textBoxOutlineColourId, kSurface.brighter (0.2f));
    tempo.setTooltip ("Tempo for PLAY when the DAW is stopped and SYNC is off. Drag, or double-click to type.");
    addAndMakeVisible (tempo);
    tempoAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.parameters, elixir::kTempoId, tempo);
    tempo.setTextValueSuffix (" BPM");
    tempo.setNumDecimalPlacesToDisplay (1);

    dawTempo.setColour (juce::Label::textColourId, kGlow);
    dawTempo.setColour (juce::Label::backgroundColourId, kDisplay);
    dawTempo.setColour (juce::Label::outlineColourId, kSurface.brighter (0.2f));
    dawTempo.setJustificationType (juce::Justification::centred);
    dawTempo.setFont (juce::FontOptions (13.0f));
    dawTempo.setTooltip ("Following the DAW's tempo (SYNC is on). Turn SYNC off to set your own.");
    addChildComponent (dawTempo);

    sync.setColour (juce::ToggleButton::textColourId, kMuted);
    sync.setColour (juce::ToggleButton::tickColourId, kGlow);
    sync.setColour (juce::ToggleButton::tickDisabledColourId, kMuted);
    sync.setTooltip ("Sync to DAW tempo: PLAY uses the DAW's tempo. Off: it uses the TEMPO box.\n"
                     "While the DAW is playing, its tempo is always used.");
    addAndMakeVisible (sync);
    syncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.parameters, elixir::kSyncTempoId, sync);

    styleButton (play);
    play.setTooltip ("Play the selected pattern without starting the DAW (uses the DAW's tempo).\n"
                     "Holding a trigger key while the DAW is stopped plays that slot too.\n"
                     "Pressing play or stop in the DAW takes over.");
    play.onClick = [this]
    {
        processor.playRequested = ! processor.playRequested.load();
        refresh();
    };
    addAndMakeVisible (play);

    styleButton (clear);
    clear.setTooltip ("Clear the steps, lengths and swing of the pattern shown (click twice)");
    clear.onClick = [this]
    {
        if (clearArmed > 0)
        {
            viewedPattern().clear();
            processor.markStateChanged();
            clearArmed = 0;
        }
        else
            clearArmed = 60;   // two seconds to confirm
        refresh();
    };
    addAndMakeVisible (clear);

    for (int b = 0; b < 4; ++b)
    {
        auto& btn = bars[(size_t) b];
        btn.setButtonText ("BAR " + juce::String (b + 1));
        styleButton (btn);
        btn.setClickingTogglesState (false);
        btn.onClick = [this, b] { bar = b; refresh(); };
        addAndMakeVisible (btn);
    }

    for (int s = 0; s < elixir::kPatternSlots; ++s)
    {
        auto& btn = slots[(size_t) s];
        btn.setButtonText (juce::String (s + 1));
        styleButton (btn);
        btn.onPress = [this, s] (bool popup)
        {
            if (popup)
                showSlotMenu (s);
            else
            {
                seq.selectedSlot = s;
                processor.markStateChanged();
                refresh();
            }
        };
        addAndMakeVisible (btn);
    }

    for (int t = 0; t < elixir::kSeqTracks; ++t)
    {
        auto& name = names[(size_t) t];
        name.setText (kTrackNames[t], juce::dontSendNotification);
        name.setColour (juce::Label::textColourId, kText);
        name.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        name.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (name);

        auto& m = mutes[(size_t) t];
        m.setButtonText ("M");
        styleButton (m);
        m.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffd9534f));
        m.setClickingTogglesState (true);
        m.setTooltip ("Mute " + juce::String (kTrackNames[t]) + " in the sequencer");
        addAndMakeVisible (m);
        muteAttachments[(size_t) t] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            p.parameters, elixir::kMuteIds[t], m);

        auto& len = lengths[(size_t) t];
        for (int n = 1; n <= elixir::kSeqSteps; ++n)
            len.addItem (juce::String (n), n);
        styleCombo (len);
        len.setTooltip ("Track length in steps (tracks can differ: polymeter)");
        len.onChange = [this, t]
        {
            const int id = lengths[(size_t) t].getSelectedId();
            auto& pat = viewedPattern();
            if (id > 0 && pat.length[t].load() != id)
            {
                pat.length[t] = (uint8_t) id;
                processor.markStateChanged();
            }
        };
        addAndMakeVisible (len);
    }

    addAndMakeVisible (grid);
    lastKeys.fill (-1);
    refresh();
    startTimerHz (30);
}

SequencerPanel::~SequencerPanel()
{
    if (processor.getLearnTrack() >= elixir::NumTracks)
        processor.startLearn (-1);
}

int SequencerPanel::viewedSlot() const
{
    // the grid follows a held trigger key, otherwise shows the selected slot
    const int held = seq.uiHeldSlot.load();
    return held >= 0 ? held : juce::jlimit (0, elixir::kPatternSlots - 1, seq.selectedSlot.load());
}

elixir::Pattern& SequencerPanel::viewedPattern() const
{
    return seq.patterns[(size_t) viewedSlot()];
}

void SequencerPanel::setStep (int track, int step, uint8_t velocity)
{
    auto& cell = viewedPattern().velocity[track][step];
    if (cell.load() != velocity)
    {
        cell = velocity;
        processor.markStateChanged();
    }
}

void SequencerPanel::showSlotMenu (int slot)
{
    const int owner = ElixirProcessor::slotOwner (slot);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Slot " + juce::String (slot + 1) + ": trigger key "
                           + juce::String (processor.getTrackNote (owner)) + " " + noteName (processor.getTrackNote (owner)));
    menu.addItem (1, "Learn trigger key");
    juce::PopupMenu keys;
    for (int n = 0; n < 128; ++n)
        keys.addItem (100 + n, juce::String (n) + "  " + noteName (n), true, processor.getTrackNote (owner) == n);
    menu.addSubMenu ("Set trigger key", keys);
    menu.addSeparator();
    menu.addItem (2, "Reset all trigger keys (60-75)");
    menu.addSeparator();
    menu.addItem (3, "Copy pattern to the next slot");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&slots[(size_t) slot]),
                        [this, slot, owner] (int result)
                        {
                            if (result == 1)
                                processor.startLearn (owner);
                            else if (result == 2)
                                processor.resetSlotKeys();
                            else if (result == 3 && slot + 1 < elixir::kPatternSlots)
                            {
                                const auto& from = seq.patterns[(size_t) slot];
                                auto& to = seq.patterns[(size_t) slot + 1];
                                for (int t = 0; t < elixir::kSeqTracks; ++t)
                                {
                                    for (int s = 0; s < elixir::kSeqSteps; ++s)
                                    {
                                        to.velocity[t][s] = from.velocity[t][s].load();
                                        to.probability[t][s] = from.probability[t][s].load();
                                    }
                                    to.length[t] = from.length[t].load();
                                }
                                to.shuffle = from.shuffle.load();
                                processor.markStateChanged();
                            }
                            else if (result >= 100)
                                processor.assignNote (owner, result - 100);
                            refresh();
                        });
}

void SequencerPanel::showStepMenu (int track, int step)
{
    auto& pat = viewedPattern();
    const int vel = pat.velocity[track][step].load();
    const int prob = pat.probability[track][step].load();

    juce::PopupMenu menu;
    menu.addSectionHeader (juce::String (kTrackNames[track]) + " step " + juce::String (step + 1));
    menu.addItem (1, "Off", true, vel == 0);
    menu.addItem (2, "On", true, vel > 0 && vel < elixir::kVelocityAccent);
    menu.addItem (3, "Accent", true, vel >= elixir::kVelocityAccent);
    menu.addSeparator();
    const int probs[] = { 100, 75, 50, 25, 10 };
    for (int i = 0; i < 5; ++i)
        menu.addItem (10 + i, "Probability " + juce::String (probs[i]) + "%", true, prob == probs[i]);

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [this, track, step, probs] (int result)
                        {
                            if (result == 1) setStep (track, step, 0);
                            if (result == 2) setStep (track, step, elixir::kVelocityOn);
                            if (result == 3) setStep (track, step, elixir::kVelocityAccent);
                            if (result >= 10 && result < 15)
                            {
                                auto& p = viewedPattern();
                                p.probability[track][step] = (uint8_t) probs[result - 10];
                                if (p.velocity[track][step].load() == 0)
                                    p.velocity[track][step] = elixir::kVelocityOn;
                                processor.markStateChanged();
                            }
                            grid.repaint();
                        });
}

void SequencerPanel::paint (juce::Graphics& g)
{
    g.setColour (kSurface);
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (8.0f, 2.0f), 6.0f);

    auto top = getLocalBounds().reduced (18, 8).removeFromTop (24);
    g.setColour (kAccent);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("SEQUENCER", top, juce::Justification::centredLeft);

    g.setColour (kMuted);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("SOURCE", source.getBounds().withX (source.getX() - 52).withWidth (48), juce::Justification::centredRight);
    g.drawText ("SWING", swing.getBounds().withX (swing.getX() - 48).withWidth (44), juce::Justification::centredRight);
    g.drawText ("TEMPO", tempo.getBounds().withX (tempo.getX() - 50).withWidth (46), juce::Justification::centredRight);

    // trigger key under each slot
    g.setFont (juce::FontOptions (10.0f));
    const int learning = processor.getLearnTrack();
    for (int s = 0; s < elixir::kPatternSlots; ++s)
    {
        const auto b = slots[(size_t) s].getBounds();
        const int owner = ElixirProcessor::slotOwner (s);
        const bool isLearning = learning == owner;
        g.setColour (isLearning ? (blink ? kText : kAccent) : kMuted);
        g.drawText (isLearning ? "HIT KEY" : juce::String (processor.getTrackNote (owner)) + " " + noteName (processor.getTrackNote (owner)),
                    juce::Rectangle<int> (b.getX() - 4, keyRow.getY(), b.getWidth() + 8, keyRow.getHeight()),
                    juce::Justification::centred);
    }

    // step numbers for the bar shown
    const auto gb = grid.getBounds();
    const float cw = gb.getWidth() / 16.0f;
    for (int c = 0; c < 16; ++c)
    {
        g.setColour (c % 4 == 0 ? kText : kMuted);
        g.drawText (juce::String (bar * 16 + c + 1),
                    juce::Rectangle<float> (gb.getX() + c * cw, (float) numberRow.getY(), cw, (float) numberRow.getHeight()),
                    juce::Justification::centred);
    }
}

void SequencerPanel::resized()
{
    auto area = getLocalBounds().reduced (18, 8);

    auto top = area.removeFromTop (24);
    top.removeFromLeft (90);
    top.removeFromLeft (52);
    source.setBounds (top.removeFromLeft (100).reduced (0, 1));
    top.removeFromLeft (60);
    swing.setBounds (top.removeFromLeft (110));
    top.removeFromLeft (52);
    tempo.setBounds (top.removeFromLeft (90).reduced (0, 1));
    dawTempo.setBounds (tempo.getBounds());
    top.removeFromLeft (6);
    sync.setBounds (top.removeFromLeft (60));
    clear.setBounds (top.removeFromRight (64).reduced (0, 1));
    top.removeFromRight (8);
    play.setBounds (top.removeFromRight (72).reduced (0, 1));
    area.removeFromTop (6);

    auto slotRow = area.removeFromTop (24);
    const float sw = slotRow.getWidth() / (float) elixir::kPatternSlots;
    for (int s = 0; s < elixir::kPatternSlots; ++s)
        slots[(size_t) s].setBounds (juce::Rectangle<float> (slotRow.getX() + s * sw, (float) slotRow.getY(), sw, 24.0f)
                                         .reduced (2.0f, 0.0f).toNearestInt());
    keyRow = area.removeFromTop (14);
    area.removeFromTop (4);

    auto barRow = area.removeFromTop (22);
    barRow.removeFromLeft (barRow.getWidth() - 4 * 64);
    for (int b = 0; b < 4; ++b)
        bars[(size_t) b].setBounds (barRow.removeFromLeft (64).reduced (2, 0));
    area.removeFromTop (4);

    constexpr int left = 130;
    numberRow = area.removeFromTop (14).withTrimmedLeft (left);
    area.removeFromTop (2);

    const int rowH = area.getHeight() / elixir::kSeqTracks;
    for (int t = 0; t < elixir::kSeqTracks; ++t)
    {
        auto row = juce::Rectangle<int> (area.getX(), area.getY() + t * rowH, left, rowH).reduced (0, 2);
        names[(size_t) t].setBounds (row.removeFromLeft (34));
        mutes[(size_t) t].setBounds (row.removeFromLeft (28).reduced (2, 0));
        row.removeFromLeft (6);
        lengths[(size_t) t].setBounds (row.removeFromLeft (56));
    }
    grid.setBounds (area.withTrimmedLeft (left).withHeight (rowH * elixir::kSeqTracks));
}

void SequencerPanel::timerCallback()
{
    if (++blinkCounter >= 8)
    {
        blinkCounter = 0;
        blink = ! blink;
    }
    if (clearArmed > 0)
        --clearArmed;
    refresh();
}

void SequencerPanel::refresh()
{
    const int viewed = viewedSlot();
    const int selected = seq.selectedSlot.load();
    const int playing = seq.uiPlayingSlot.load();
    auto& pat = seq.patterns[(size_t) viewed];

    for (int s = 0; s < elixir::kPatternSlots; ++s)
    {
        auto& btn = slots[(size_t) s];
        const bool isPlaying = playing == s;
        const bool isSelected = selected == s;
        btn.setColour (juce::TextButton::buttonColourId,
                       isPlaying ? kAccent : (isSelected ? kAccent.withAlpha (0.35f) : kSurface.brighter (0.1f)));
        const bool hasSteps = ! seq.patterns[(size_t) s].isEmpty();
        btn.setColour (juce::TextButton::textColourOffId, isPlaying || isSelected || hasSteps ? kText : kMuted.withAlpha (0.6f));
        btn.setTooltip ("Slot " + juce::String (s + 1) + ". Click to show and select it. Hold its trigger key ("
                        + juce::String (processor.getTrackNote (ElixirProcessor::slotOwner (s)))
                        + ") to play it. Right-click: learn or set the key, reset keys, copy.");
    }

    for (int b = 0; b < 4; ++b)
        bars[(size_t) b].setColour (juce::TextButton::buttonColourId,
                                    b == bar ? kAccent.withAlpha (0.6f) : kSurface.brighter (0.1f));

    if (! swing.isMouseButtonDown() && juce::roundToInt (swing.getValue()) != pat.shuffle.load())
        swing.setValue (pat.shuffle.load(), juce::dontSendNotification);

    for (int t = 0; t < elixir::kSeqTracks; ++t)
        if (lengths[(size_t) t].getSelectedId() != pat.length[t].load())
            lengths[(size_t) t].setSelectedId (pat.length[t].load(), juce::dontSendNotification);

    // with SYNC on, show the DAW's tempo instead of the TEMPO box
    const bool followDaw = sync.getToggleState() && processor.uiHostTempoKnown.load();
    tempo.setVisible (! followDaw);
    dawTempo.setVisible (followDaw);
    if (followDaw)
        dawTempo.setText (juce::String (processor.uiTempo.load(), 1) + " BPM", juce::dontSendNotification);

    const bool running = processor.uiFreeRunning.load();
    const bool requested = processor.playRequested.load();
    play.setButtonText (requested ? "STOP" : "PLAY");
    play.setColour (juce::TextButton::buttonColourId,
                    running ? kAccent : (requested ? kAccent.withAlpha (0.4f) : kSurface.brighter (0.1f)));
    play.setColour (juce::TextButton::textColourOffId, running || requested ? kText : kMuted);

    clear.setButtonText (clearArmed > 0 ? "SURE?" : "CLEAR");
    clear.setColour (juce::TextButton::buttonColourId, clearArmed > 0 ? juce::Colour (0xffd9534f) : kSurface.brighter (0.1f));

    // trigger keys aren't DAW parameters: tell the host when one changes
    bool keysChanged = false;
    for (int s = 0; s < elixir::kPatternSlots; ++s)
    {
        const int key = processor.getTrackNote (ElixirProcessor::slotOwner (s));
        if (lastKeys[(size_t) s] >= 0 && lastKeys[(size_t) s] != key)
            keysChanged = true;
        lastKeys[(size_t) s] = key;
    }
    if (keysChanged)
        processor.markStateChanged();

    lastViewed = viewed;
    grid.repaint();
    repaint (keyRow.withX (0).withWidth (getWidth()));
}

// ---- step grid ---------------------------------------------------------------------------------

juce::Rectangle<float> SequencerPanel::StepGrid::cellBounds (int track, int column) const
{
    const float cw = getWidth() / 16.0f;
    const float ch = getHeight() / (float) elixir::kSeqTracks;
    return { column * cw, track * ch, cw, ch };
}

bool SequencerPanel::StepGrid::cellAt (juce::Point<int> p, int& track, int& column) const
{
    if (! getLocalBounds().contains (p))
        return false;
    column = juce::jlimit (0, 15, (int) (p.x * 16 / juce::jmax (1, getWidth())));
    track = juce::jlimit (0, elixir::kSeqTracks - 1, (int) (p.y * elixir::kSeqTracks / juce::jmax (1, getHeight())));
    return true;
}

void SequencerPanel::StepGrid::paint (juce::Graphics& g)
{
    const auto& pat = owner.viewedPattern();
    const int viewed = owner.viewedSlot();
    const bool showPlayhead = owner.seq.uiPlayingSlot.load() == viewed;

    for (int t = 0; t < elixir::kSeqTracks; ++t)
    {
        const int len = pat.length[t].load();
        const int playStep = showPlayhead ? owner.seq.uiStep[(size_t) t].load() : -1;

        for (int c = 0; c < 16; ++c)
        {
            const int step = owner.bar * 16 + c;
            auto r = cellBounds (t, c).reduced (2.0f);
            const bool inside = step < len;
            const int vel = pat.velocity[t][step].load();
            const int prob = pat.probability[t][step].load();

            // 909-style groups of four: dark / lighter, so beats are easy to count
            const auto base = (c / 4) % 2 == 0 ? kDisplay : juce::Colour (0xff3a3150);
            g.setColour (inside ? base : base.withAlpha (0.3f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (juce::Colour (0xff4a4260).withAlpha (inside ? 1.0f : 0.3f));
            g.drawRoundedRectangle (r, 3.0f, 1.0f);

            if (vel > 0)
            {
                const bool accent = vel >= elixir::kVelocityAccent;
                auto fill = accent ? kGlow : kAccent.withAlpha (0.75f);
                if (! inside)
                    fill = fill.withAlpha (0.25f);
                g.setColour (fill);
                g.fillRoundedRectangle (r.reduced (2.0f), 2.5f);

                if (prob < 100)
                {
                    // probability: dark band from the top, the lit part shows the chance
                    auto dark = r.reduced (2.0f);
                    g.setColour (kDisplay.withAlpha (0.65f));
                    g.fillRect (dark.removeFromTop (dark.getHeight() * (1.0f - prob / 100.0f)));
                    g.setColour (kText);
                    g.setFont (juce::FontOptions (9.0f));
                    g.drawText (juce::String (prob), r, juce::Justification::centredTop);
                }
                if (accent)
                {
                    g.setColour (kDisplay);
                    g.fillEllipse (r.getCentreX() - 2.5f, r.getCentreY() - 2.5f, 5.0f, 5.0f);
                }
            }

            if (playStep == step)
            {
                g.setColour (kText);
                g.drawRoundedRectangle (r, 3.0f, 1.6f);
            }
        }
    }
}

void SequencerPanel::StepGrid::mouseDown (const juce::MouseEvent& e)
{
    int t = 0, c = 0;
    if (! cellAt (e.getPosition(), t, c))
        return;
    const int step = owner.bar * 16 + c;

    if (e.mods.isPopupMenu())
    {
        owner.showStepMenu (t, step);
        return;
    }

    // off -> on -> accent -> off; dragging along the row paints the same state
    const int vel = owner.viewedPattern().velocity[t][step].load();
    dragVelocity = vel == 0 ? elixir::kVelocityOn : (vel < elixir::kVelocityAccent ? elixir::kVelocityAccent : 0);
    dragTrack = t;
    owner.setStep (t, step, dragVelocity);
    repaint();
}

void SequencerPanel::StepGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (dragTrack < 0 || e.mods.isPopupMenu())
        return;
    int t = 0, c = 0;
    if (cellAt (e.getPosition(), t, c) && t == dragTrack)
    {
        owner.setStep (t, owner.bar * 16 + c, dragVelocity);
        repaint();
    }
}
