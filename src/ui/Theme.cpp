#include "ui/Theme.h"
#include <BinaryData.h>

namespace
{
    juce::Typeface::Ptr load (const char* data, int size)
    {
        return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
    }

    struct Faces
    {
        juce::Typeface::Ptr grotesk  = load (BinaryData::SpaceGroteskBold_ttf, BinaryData::SpaceGroteskBold_ttfSize);
        juce::Typeface::Ptr inter    = load (BinaryData::InterRegular_otf, BinaryData::InterRegular_otfSize);
        juce::Typeface::Ptr interSemi= load (BinaryData::InterSemiBold_otf, BinaryData::InterSemiBold_otfSize);
        juce::Typeface::Ptr interBold= load (BinaryData::InterBold_otf, BinaryData::InterBold_otfSize);
        juce::Typeface::Ptr mono     = load (BinaryData::JetBrainsMonoRegular_ttf, BinaryData::JetBrainsMonoRegular_ttfSize);
        juce::Typeface::Ptr monoSemi = load (BinaryData::JetBrainsMonoSemiBold_ttf, BinaryData::JetBrainsMonoSemiBold_ttfSize);
    };

    const Faces& faces()
    {
        static const Faces f;
        return f;
    }

    juce::Font make (const juce::Typeface::Ptr& face, float height)
    {
        return juce::Font (juce::FontOptions (face).withHeight (height));
    }
}

namespace theme
{
    juce::Font wordmark (float h)      { return make (faces().grotesk, h); }
    juce::Font ui (float h, bool bold) { return make (bold ? faces().interBold : faces().inter, h); }
    juce::Font uiSemi (float h)        { return make (faces().interSemi, h); }
    juce::Font mono (float h, bool s)  { return make (s ? faces().monoSemi : faces().mono, h); }
}
