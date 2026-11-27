// Elixir's look: colours from the design canvas, and the three fonts (bundled, all SIL OFL):
// Space Grotesk (wordmark), Inter (UI), JetBrains Mono (display).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace theme
{
    const juce::Colour background { 0xff100e15 };   // around the faceplate
    const juce::Colour panel      { 0xff1d1a25 };   // the faceplate
    const juce::Colour panelEdge  { 0xff34303f };
    const juce::Colour surface    { 0xff26222f };
    const juce::Colour well       { 0xff18151f };   // fader bay
    const juce::Colour wellEdge   { 0xff2c2837 };
    const juce::Colour accent     { 0xffa066ff };
    const juce::Colour accentRing { 0xffd3b0ff };
    const juce::Colour display    { 0xff0d0716 };
    const juce::Colour displayEdge{ 0xff2c2539 };
    const juce::Colour glow       { 0xffc79bff };   // display text
    const juce::Colour glowDim    { 0xff8f6cc4 };   // display labels
    const juce::Colour text       { 0xffe9e6f0 };
    const juce::Colour label      { 0xffcfc9dc };   // labels under buttons
    const juce::Colour muted      { 0xffa39db3 };
    const juce::Colour section    { 0xff7d7690 };   // SELECT / MODE / VOLUME captions
    const juce::Colour buttonOff  { 0xff2b2735 };
    const juce::Colour ringOff    { 0xff3e3849 };
    const juce::Colour play       { 0xff5fd38a };
    const juce::Colour playRing   { 0xffa8f0c2 };
    const juce::Colour rec        { 0xffff5577 };
    const juce::Colour danger     { 0xffd9534f };

    juce::Font wordmark (float height);
    juce::Font ui (float height, bool bold = false);
    juce::Font uiSemi (float height);
    juce::Font mono (float height, bool semiBold = false);
}
