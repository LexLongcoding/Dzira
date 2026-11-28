// Screenshot tool: opens the editor off-screen with a few steps set (rolls, shifts, probability) and
// saves PANEL and GRID as PNGs, to check the look without a DAW.
// Also checks the GRID's mouse handling (click cycles, drag up/down sets velocity, drag sideways paints).
// Usage: elixir_uishot <output folder>                       test pattern: panel / grid / song + mouse checks
//        elixir_uishot <output folder> <kit.SND> <set.dzpat>  manual screenshots with a starter kit and set
// Build target: elixir_uishot.
#include "plugin/PluginProcessor.h"
#include "ui/GridView.h"

#include <cstdio>
#include <functional>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File out (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    out.createDirectory();

    if (argc > 3)
    {
        // screenshots for the user manual: a starter kit + pattern set, several pages
        ElixirProcessor m;
        m.loadFile (ElixirProcessor::FileKind::Kit, juce::File { juce::String (argv[2]) });
        m.loadFile (ElixirProcessor::FileKind::Patterns, juce::File { juce::String (argv[3]) });
        m.sequencer.selectedSlot = 2;
        auto& model = m.panelModel();
        auto shot = [&] (const char* name, bool grid, std::function<void()> setup)
        {
            m.panelState = PanelState();
            model.shiftOn = false;
            m.panelState.grid = grid;
            if (setup) setup();
            std::unique_ptr<juce::AudioProcessorEditor> ed (m.createEditor());
            ed->setSize (1280, 912);
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            juce::FileOutputStream os (out.getChildFile (name));
            os.setPosition (0); os.truncate();
            juce::PNGImageFormat().writeImageToStream (img, os);
        };
        shot ("manual-panel.png", false, {});
        shot ("manual-grid.png", true, {});
        shot ("manual-step.png", false, [&] { model.voicePressed (0); model.modePressed (0); model.stepPressed (4, false); });
        shot ("manual-locks.png", false, [&]
        {
            model.voicePressed (0); model.modePressed (0); model.stepPressed (4, false); model.stepPressed (4, false);
            const auto t = model.currentTargets();
            model.setValue (t[4], 1);  model.setValue (t[5], 52);    // lock 1: Coarse
            model.setValue (t[6], 6);  model.setValue (t[7], 20);    // lock 2: another D1 parameter
        });
        shot ("manual-perf.png", false, [&] { model.modePressed (1); });
        shot ("manual-fx.png", false, [&] { model.shiftFunction (15); });
        shot ("manual-song.png", false, [&] { model.shiftFunction (10); });
        shot ("manual-load.png", false, [&] { model.shiftFunction (8); });
        shot ("manual-lfo.png", false, [&] { model.selectPressed (6); });
        std::printf ("manual screenshots written\n");
        return 0;
    }

    ElixirProcessor p;
    auto& pat = p.sequencer.patterns[0];
    for (int s = 0; s < 16; s += 4) pat.velocity[0][s] = 100;
    pat.velocity[0][14] = 127; pat.roll[0][14] = 2;            // accent + x3
    pat.velocity[3][4] = 100;  pat.velocity[3][12] = 100;
    pat.swing[5] = false;
    pat.lockTarget[0][4][0] = 2; pat.lockValue[0][4][0] = 90;   // D1 step 5: Coarse locked
    for (int s = 0; s < 16; ++s) pat.velocity[6][s] = (uint8_t) (8 + s * 8);   // velocity ramp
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
    // ---- GRID mouse checks on a fresh processor (layout: column 0 starts at x 346, track t at y 164 + 70 t)
    int failures = 0;
    auto check = [&failures] (bool ok, const char* what)
    {
        std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
        if (! ok) ++failures;
    };
    ElixirProcessor q;
    GridView grid (q);
    grid.setBounds (0, 0, 1248, 818);
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    juce::Point<float> down;
    auto event = [&] (juce::Point<float> at, bool dragged)
    {
        return juce::MouseEvent (source, at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                 &grid, &grid, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, dragged);
    };
    auto press = [&] (float x, float y) { down = { x, y }; grid.mouseDown (event (down, false)); };
    auto move = [&] (float x, float y) { grid.mouseDrag (event ({ x, y }, true)); };
    auto release = [&] (float x, float y) { grid.mouseUp (event ({ x, y }, false)); };
    auto rowY = [] (int t) { return 164.0f + 70.0f * (float) t; };
    auto& qp = q.sequencer.patterns[0];

    // clicks: off -> on (100) -> accent (127) -> off
    int seen[3] {};
    for (int i = 0; i < 3; ++i) { press (364, rowY (1) + 30); release (364, rowY (1) + 30); seen[i] = qp.velocity[1][0].load(); }
    check (seen[0] == elixir::kVelocityOn && seen[1] == elixir::kVelocityAccent && seen[2] == 0, "GRID click cycles off > on > accent > off");

    // drag up from an on step: velocity follows the mouse; top = 127, bottom = 1
    qp.velocity[2][0] = 100;
    press (364, rowY (2) + 30); move (364, rowY (2) + 20); move (364, rowY (2) - 30);
    const int top = qp.velocity[2][0].load();
    move (364, rowY (2) + 80);
    const int bottom = qp.velocity[2][0].load();
    move (364, rowY (2) + 30);
    const int middle = qp.velocity[2][0].load();
    release (364, rowY (2) + 30);
    check (top == 127 && bottom == 1 && middle > 40 && middle < 90 && qp.velocity[2][0].load() == middle,
           "GRID drag up/down sets the step's velocity (top 127, bottom 1), release keeps it");

    // keep dragging sideways: draws velocities over the row's on steps, leaves off steps alone
    for (int s = 0; s < 4; ++s) qp.velocity[3][s] = (uint8_t) (s == 2 ? 0 : 100);
    press (364, rowY (3) + 30); move (364, rowY (3) + 50);
    for (float x = 364; x < 346 + 4 * 50.0f; x += 10) move (x, rowY (3) + 50);
    release (524, rowY (3) + 50);
    check (qp.velocity[3][0].load() < 50 && qp.velocity[3][1].load() < 50 && qp.velocity[3][3].load() < 50
               && qp.velocity[3][2].load() == 0,
           "GRID velocity drag across the row changes the on steps only");

    // drag sideways from an empty step paints the row on
    press (364, rowY (4) + 30);
    for (float x = 364; x < 346 + 3 * 50.0f; x += 10) move (x, rowY (4) + 31);
    release (484, rowY (4) + 31);
    check (qp.velocity[4][0].load() == 100 && qp.velocity[4][1].load() == 100 && qp.velocity[4][2].load() == 100,
           "GRID drag sideways still paints steps on");

    std::printf ("\n%s (%d failed)\n", failures == 0 ? "ALL PASS" : "SOME FAILED", failures);
    return failures == 0 ? 0 : 1;
}
