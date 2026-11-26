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

ElixirEditor::ElixirEditor (ElixirProcessor& p)
    : AudioProcessorEditor (p)
{
    icon = juce::Drawable::createFromImageData (BinaryData::elixiricon_svg,
                                                BinaryData::elixiricon_svgSize);
    setSize (900, 560);
}

void ElixirEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);

    auto area = getLocalBounds().reduced (40);

    if (icon != nullptr)
        icon->drawWithin (g, area.removeFromTop (220).toFloat(),
                          juce::RectanglePlacement::centred, 1.0f);

    area.removeFromTop (20);
    g.setColour (colours::text);
    g.setFont (juce::FontOptions (48.0f, juce::Font::bold));
    g.drawText ("ELIXIR", area.removeFromTop (60), juce::Justification::centred);

    g.setColour (colours::accent);
    g.setFont (juce::FontOptions (16.0f));
    g.drawText ("drum synthesizer", area.removeFromTop (26), juce::Justification::centred);

    g.setColour (colours::muted);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("v" JucePlugin_VersionString "  -  empty build, no sound yet",
                area.removeFromBottom (20), juce::Justification::centred);
}
