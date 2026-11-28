#include "ui/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include <BinaryData.h>

void ElixirEditor::Segment::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    if (outlined && ! selected)
    {
        g.setColour (theme::surface);
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (theme::ringOff);
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
    }
    if (selected)
    {
        g.setColour (theme::accent);
        g.fillRoundedRectangle (r, 8.0f);
    }
    else if (isMouseOver())
    {
        g.setColour (theme::surface);
        g.fillRoundedRectangle (r, 8.0f);
    }
    g.setColour (selected ? juce::Colour (0xff120a1f) : theme::label);
    g.setFont (theme::ui (12.0f, true));
    g.drawText (text, getLocalBounds(), juce::Justification::centred);
}

void ElixirEditor::Root::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);

    if (icon != nullptr)
        icon->drawWithin (g, { 24.0f, 21.0f, 34.0f, 38.0f }, juce::RectanglePlacement::centred, 1.0f);

    g.setColour (juce::Colour (0xfff1ecfa));
    g.setFont (theme::wordmark (24.0f));
    g.drawText ("D Z I R A", 70, 22, 200, 24, juce::Justification::centredLeft);
    g.setColour (theme::muted);
    g.setFont (theme::ui (10.0f));
    g.drawText ("D I G I T A L   D R U M   S Y N T H E S I Z E R", 70, 46, 320, 12, juce::Justification::centredLeft);

    for (auto box : { tabsBox, sourceBox })
    {
        g.setColour (juce::Colour (0xff15121b));
        g.fillRoundedRectangle (box.toFloat(), 10.0f);
        g.setColour (theme::panelEdge);
        g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 10.0f, 1.0f);
    }

    g.setColour (juce::Colour (0xff120a1f));
    g.fillRoundedRectangle (tempoBox.toFloat(), 8.0f);
    g.setColour (theme::panelEdge);
    g.drawRoundedRectangle (tempoBox.toFloat().reduced (0.5f), 8.0f, 1.0f);
    g.setColour (theme::glow);
    g.setFont (theme::mono (13.0f));
    g.drawText (tempoText, tempoBox, juce::Justification::centred);

    g.setColour (theme::section);
    g.setFont (theme::ui (10.0f));
    g.drawText ("SOURCE", sourceBox.getX() - 56, sourceBox.getY(), 50, sourceBox.getHeight(), juce::Justification::centredRight);
}

ElixirEditor::ElixirEditor (ElixirProcessor& p)
    : AudioProcessorEditor (p), processor (p), panelView (p), gridView (p)
{
    root.icon = juce::Drawable::createFromImageData (BinaryData::elixiricon_svg, BinaryData::elixiricon_svgSize);
    addAndMakeVisible (root);
    root.setBounds (0, 0, kWidth, kHeight);

    root.addAndMakeVisible (panelView);
    root.addChildComponent (gridView);
    panelView.setBounds (16, 78, kWidth - 32, kHeight - 94);
    gridView.setBounds (panelView.getBounds());

    // tabs
    root.tabsBox = { 560, 22, 150, 36 };
    tabPanel.text = "PANEL";
    tabGrid.text = "GRID";
    tabPanel.onClick = [this] { showGrid (false); };
    tabGrid.onClick = [this] { showGrid (true); };
    tabPanel.setBounds (563, 25, 72, 30);
    tabGrid.setBounds (635, 25, 72, 30);
    root.addAndMakeVisible (tabPanel);
    root.addAndMakeVisible (tabGrid);

    // SOURCE
    root.sourceBox = { 784, 22, 210, 36 };
    const char* names[] = { "INTERNAL", "MIDI", "BOTH" };
    for (int i = 0; i < 3; ++i)
    {
        auto& s = source[(size_t) i];
        s.text = names[i];
        s.setBounds (787 + i * 68, 25, i == 0 ? 72 : 64, 30);
        s.onClick = [this, i]
        {
            if (auto* prm = processor.parameters.getParameter (elixir::kSourceId))
            {
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (prm->convertTo0to1 ((float) i));
                prm->endChangeGesture();
            }
        };
        root.addAndMakeVisible (s);
    }
    source[0].setTooltip ("Internal: the selected pattern plays with the transport; drum notes are ignored.");
    source[1].setTooltip ("MIDI: drum notes play sounds; a pattern plays while its trigger key is held.");
    source[2].setTooltip ("Both: the selected pattern plays and drum notes play sounds too.");

    midiLearn.text = "MIDI LEARN";
    midiLearn.outlined = true;
    midiLearn.setBounds (1008, 22, 122, 36);
    midiLearn.setTooltip ("MIDI LEARN: click a knob, fader or button, then move or press a control on your MIDI controller.\n"
                          "Right-click for: save these links as the default for new Dzira instances, load it, clear all.");
    midiLearn.onClick = [this]
    {
        auto& l = processor.midiLearn();
        l.setLearnMode (! l.isLearnMode());
    };
    midiLearn.onRightClick = [this]
    {
        juce::PopupMenu m;
        m.addSectionHeader ("MIDI Learn links");
        m.addItem (1, "Save as default for new Dzira instances");
        m.addItem (2, "Load the default", MidiLearn::defaultFile().existsAsFile());
        m.addSeparator();
        m.addItem (3, "Clear all links in this project");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&midiLearn), [this] (int r)
        {
            auto& l = processor.midiLearn();
            if (r == 1) l.saveAsDefault();
            if (r == 2 && l.loadDefault()) processor.markStateChanged();
            if (r == 3) l.clearAll();
        });
    };
    root.addAndMakeVisible (midiLearn);

    root.tempoBox = { 1142, 22, 122, 36 };

    logo.setBounds (20, 16, 300, 48);
    logo.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    logo.setTooltip ("About Dzira");
    logo.onClick = [this] { showAbout(); };
    root.addAndMakeVisible (logo);

    showGrid (processor.panelState.grid);

    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) kWidth / kHeight);
    setResizeLimits (800, 570, 2560, 1824);
    setSize (kWidth, kHeight);
    startTimerHz (10);
}

void ElixirEditor::showAbout()
{
    juce::AlertWindow::showMessageBoxAsync (
        juce::MessageBoxIconType::NoIcon, "Dzira " JucePlugin_VersionString,
        "A drum synthesizer.\n\n"
        "Dzira's sound engine, sequencer timing, kits and FX are a port of the open-source LXR-02 "
        "drum machine firmware by Erica Synths and Sonic Potions, used under the GNU "
        "General Public License v3. Dzira is a separate, modified program: it is not made, affiliated "
        "with or endorsed by Erica Synths. It loads and saves kit files (.SND) in the LXR-02's format.\n\n"
        "Dzira is free software under the GNU GPL v3; the source code is published with it. "
        "Built with JUCE (AGPLv3). Fonts: Space Grotesk, Inter and JetBrains Mono (SIL Open Font License).\n\n"
        "Your kits, patterns and setups are in Documents\\Dzira.",
        "OK", this);
}

void ElixirEditor::showGrid (bool grid)
{
    processor.panelState.grid = grid;
    panelView.setVisible (! grid);
    gridView.setVisible (grid);
    tabPanel.selected = ! grid;
    tabGrid.selected = grid;
    tabPanel.repaint();
    tabGrid.repaint();
}

void ElixirEditor::timerCallback()
{
    if (processor.panelState.grid != gridView.isVisible())
        showGrid (processor.panelState.grid);   // e.g. the GRID's "edit locks on the PANEL"
    const int src = juce::roundToInt (processor.parameters.getRawParameterValue (elixir::kSourceId)->load());
    for (int i = 0; i < 3; ++i)
        if (source[(size_t) i].selected != (src == i))
        {
            source[(size_t) i].selected = src == i;
            source[(size_t) i].repaint();
        }

    const bool learning = processor.midiLearn().isLearnMode();
    if (midiLearn.selected != learning)
    {
        midiLearn.selected = learning;
        midiLearn.repaint();
    }

    const bool sync = processor.parameters.getRawParameterValue (elixir::kSyncTempoId)->load() > 0.5f;
    const auto text = juce::String (sync && processor.uiHostTempoKnown.load() ? "SYNC " : "")
                      + juce::String (processor.uiTempo.load(), 1) + " BPM";
    if (text != root.tempoText)
    {
        root.tempoText = text;
        root.repaint (root.tempoBox);
    }
}

void ElixirEditor::resized()
{
    root.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kWidth));
}
