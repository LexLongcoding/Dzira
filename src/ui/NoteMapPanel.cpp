#include "ui/NoteMapPanel.h"
#include "plugin/PluginProcessor.h"

namespace
{
    const juce::Colour kSurface { 0xff26222f };
    const juce::Colour kAccent  { 0xffa066ff };
    const juce::Colour kText    { 0xffe9e6f0 };
    const juce::Colour kMuted   { 0xffa39db3 };
    const juce::Colour kDisplay { 0xff0d0716 };

    const char* const kTrackNames[] = { "D1", "D2", "D3", "SN", "CY", "CH", "OH" };

    /** "36  C1": note number first (DAWs disagree on octave names), name with middle C = C3. */
    juce::String noteText (int note)
    {
        return juce::String (note) + "  " + juce::MidiMessage::getMidiNoteName (note, true, true, 3);
    }
}

NoteMapPanel::NoteMapPanel (ElixirProcessor& p) : processor (p)
{
    for (int t = 0; t < kTracks; ++t)
    {
        auto& name = names[(size_t) t];
        name.setText (kTrackNames[t], juce::dontSendNotification);
        name.setJustificationType (juce::Justification::centred);
        name.setColour (juce::Label::textColourId, kText);
        name.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        addAndMakeVisible (name);

        auto& box = notes[(size_t) t];
        for (int n = 0; n < 128; ++n)
            box.addItem (noteText (n), n + 1);
        box.setColour (juce::ComboBox::backgroundColourId, kDisplay);
        box.setColour (juce::ComboBox::textColourId, juce::Colour (0xffc79bff));
        box.setColour (juce::ComboBox::outlineColourId, kSurface.brighter (0.2f));
        box.setTooltip ("MIDI note that plays " + juce::String (kTrackNames[t]) + " (names use C3 = middle C)");
        box.onChange = [this, t]
        {
            const int id = notes[(size_t) t].getSelectedId();
            if (id > 0 && id - 1 != processor.getTrackNote (t))
            {
                processor.assignNote (t, id - 1);
                refresh();
            }
        };
        addAndMakeVisible (box);

        auto& btn = learn[(size_t) t];
        btn.setButtonText ("LEARN");
        btn.setTooltip ("Click, then hit a pad or key on your controller");
        btn.setColour (juce::TextButton::buttonColourId, kSurface.brighter (0.1f));
        btn.setColour (juce::TextButton::textColourOffId, kMuted);
        btn.onClick = [this, t]
        {
            processor.startLearn (processor.getLearnTrack() == t ? -1 : t);
            refresh();
        };
        addAndMakeVisible (btn);
    }

    reset.setColour (juce::TextButton::buttonColourId, kSurface.brighter (0.1f));
    reset.setColour (juce::TextButton::textColourOffId, kMuted);
    reset.setTooltip ("Back to the General MIDI drum map");
    reset.onClick = [this]
    {
        processor.startLearn (-1);
        processor.resetNotesToGM();
        refresh();
    };
    addAndMakeVisible (reset);

    refresh();
    startTimerHz (15);
}

void NoteMapPanel::paint (juce::Graphics& g)
{
    g.setColour (kSurface);
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (8.0f, 2.0f), 6.0f);

    g.setColour (kAccent);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("NOTE MAP", getLocalBounds().reduced (18, 6).removeFromTop (16), juce::Justification::centredLeft);
}

void NoteMapPanel::resized()
{
    auto area = getLocalBounds().reduced (16, 6);
    auto top = area.removeFromTop (18);
    reset.setBounds (top.removeFromRight (90).withHeight (18));
    area.removeFromTop (4);

    const int w = area.getWidth() / kTracks;
    for (int t = 0; t < kTracks; ++t)
    {
        auto col = area.removeFromLeft (w).reduced (3, 0);
        names[(size_t) t].setBounds (col.removeFromTop (18));
        notes[(size_t) t].setBounds (col.removeFromTop (24));
        col.removeFromTop (4);
        learn[(size_t) t].setBounds (col.removeFromTop (22));
    }
}

void NoteMapPanel::timerCallback()
{
    if (++blinkCounter >= 4)
    {
        blinkCounter = 0;
        blink = ! blink;
    }
    refresh();
}

void NoteMapPanel::refresh()
{
    const int learning = processor.getLearnTrack();
    bool changed = false;
    for (int t = 0; t < kTracks; ++t)
    {
        const int note = processor.getTrackNote (t);
        if (lastNotes[(size_t) t] >= 0 && lastNotes[(size_t) t] != note)
            changed = true;
        lastNotes[(size_t) t] = note;

        if (notes[(size_t) t].getSelectedId() != note + 1)
            notes[(size_t) t].setSelectedId (note + 1, juce::dontSendNotification);

        auto& btn = learn[(size_t) t];
        const bool on = learning == t;
        btn.setButtonText (on ? "HIT PAD" : "LEARN");
        btn.setColour (juce::TextButton::buttonColourId, on && blink ? kAccent : kSurface.brighter (0.1f));
        btn.setColour (juce::TextButton::textColourOffId, on ? kText : kMuted);
    }

    // the note map isn't a DAW parameter: tell the host so it knows the project changed
    if (changed)
        processor.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
}
