#include "ui/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include <BinaryData.h>

namespace colours
{
    const juce::Colour panel   { 0xff1d1a25 };
    const juce::Colour accent  { 0xffa066ff };
    const juce::Colour text    { 0xffe9e6f0 };
    const juce::Colour muted   { 0xffa39db3 };
}

namespace
{
    constexpr int kHeaderHeight = 72;
}

ElixirEditor::ElixirEditor (ElixirProcessor& p)
    : AudioProcessorEditor (p), noteMap (p), sequencer (p), generic (p)
{
    icon = juce::Drawable::createFromImageData (BinaryData::elixiricon_svg,
                                                BinaryData::elixiricon_svgSize);
    addAndMakeVisible (noteMap);
    addAndMakeVisible (sequencer);
    addAndMakeVisible (generic);
    setResizable (true, true);
    setResizeLimits (720, 700, 2400, 2400);
    setSize (800, 960);
}

void ElixirEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);

    auto header = getLocalBounds().removeFromTop (kHeaderHeight).reduced (16, 10);

    if (icon != nullptr)
        icon->drawWithin (g, header.removeFromLeft (48).toFloat(), juce::RectanglePlacement::centred, 1.0f);

    header.removeFromLeft (12);
    g.setColour (colours::text);
    g.setFont (juce::FontOptions (28.0f, juce::Font::bold));
    g.drawText ("ELIXIR", header.removeFromLeft (140), juce::Justification::centredLeft);

    g.setColour (colours::muted);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("v" JucePlugin_VersionString, header, juce::Justification::centredRight);
}

void ElixirEditor::resized()
{
    auto area = getLocalBounds().withTrimmedTop (kHeaderHeight);
    noteMap.setBounds (area.removeFromTop (100));
    sequencer.setBounds (area.removeFromTop (390).withTrimmedTop (4));
    generic.setBounds (area.withTrimmedTop (6));
}
