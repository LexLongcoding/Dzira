// Screenshot tool: opens the editor off-screen with a few steps set (rolls, shifts, probability) and
// saves PANEL and GRID as PNGs, to check the look without a DAW.
// Usage: elixir_uishot <output folder>. Build target: elixir_uishot.
#include "plugin/PluginProcessor.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File out (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    out.createDirectory();

    ElixirProcessor p;
    auto& pat = p.sequencer.patterns[0];
    for (int s = 0; s < 16; s += 4) pat.velocity[0][s] = 100;
    pat.velocity[0][14] = 127; pat.roll[0][14] = 2;            // accent + x3
    pat.velocity[3][4] = 100;  pat.velocity[3][12] = 100;
    pat.velocity[3][15] = 100; pat.roll[3][15] = 5;            // x8
    pat.velocity[5][2] = 100;  pat.shift[5][2] = 3;            // late
    pat.velocity[5][6] = 100;  pat.shift[5][6] = -5;           // early
    pat.velocity[5][10] = 100; pat.roll[5][10] = 1; pat.shift[5][10] = 2; pat.probability[5][10] = 50;

    p.sequencer.patterns[1].velocity[0][0] = 100;
    p.sequencer.song[0] = 0; p.sequencer.song[1] = 0; p.sequencer.song[2] = 1; p.sequencer.song[3] = 0;
    p.sequencer.song[4] = elixir::kSongLoop;
    p.sequencer.songMode = true;

    for (int view = 0; view < 3; ++view)
    {
        p.panelState.grid = view == 1;
        if (view == 2) { p.panelModel().shiftFunction (10); }   // SONG page
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        ed->setSize (1280, 912);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream os (out.getChildFile (view == 1 ? "grid.png" : (view == 2 ? "song.png" : "panel.png")));
        os.setPosition (0); os.truncate();
        juce::PNGImageFormat().writeImageToStream (img, os);
    }
    return 0;
}
