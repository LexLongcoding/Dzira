// LFO check through the whole plugin: sets Drum 1's LFO on the PANEL's LFO page (VOI, DST, MOD, FRQ,
// exactly as the knobs would) and measures whether the sound changes the way it should.
// Build target: elixir_lfotest.
#include "plugin/PluginProcessor.h"

#include <cmath>
#include <cstdio>
#include <vector>

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok) ++failures;
}

static void setParam (ElixirProcessor& p, const char* id, float value)
{
    auto* prm = p.parameters.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (value));
}

/** Plays note 36 and returns the left channel (seconds of audio). */
static std::vector<float> render (ElixirProcessor& p, double seconds)
{
    const int block = 512, total = (int) (44100.0 * seconds);
    std::vector<float> out;
    for (int pos = 0; pos < total; pos += block)
    {
        juce::AudioBuffer<float> buffer (2, block);
        buffer.clear();
        juce::MidiBuffer midi;
        if (pos == 0)
            midi.addEvent (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100), 0);
        p.processBlock (buffer, midi);
        out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + block);
    }
    return out;
}

/** Zero-crossing rate in each 50 ms window (a rough pitch track). */
static std::vector<int> pitchTrack (const std::vector<float>& x)
{
    std::vector<int> zc;
    const int win = 2205;
    for (size_t w = 0; w + win <= x.size(); w += win)
    {
        int n = 0;
        for (size_t i = w + 1; i < w + win; ++i)
            if ((x[i - 1] < 0.0f) != (x[i] < 0.0f)) ++n;
        zc.push_back (n);
    }
    return zc;
}

static void print (const char* name, const std::vector<int>& zc)
{
    std::printf ("  %-26s", name);
    for (size_t i = 0; i < zc.size() && i < 24; ++i) std::printf ("%4d", zc[i]);
    std::printf ("\n");
}

static std::unique_ptr<ElixirProcessor> makeDrone()
{
    auto p = std::make_unique<ElixirProcessor>();
    p->prepareToPlay (44100.0, 512);
    // a long, steady tone so pitch changes are easy to see: decay 127 = never ends, no pitch envelope
    setParam (*p, "d1_aeg_decay", 127.0f);
    setParam (*p, "d1_mod_amount", 0.0f);
    setParam (*p, "d1_osc_coarse", 60.0f);
    return p;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;

    std::vector<int> base;
    {
        auto p = makeDrone();
        base = pitchTrack (render (*p, 1.2));
        print ("no LFO", base);
    }

    {
        auto p = makeDrone();
        auto& model = p->panelModel();
        auto& st = p->panelState;
        st.voice = 0; st.page = 6; st.mode = PanelModes::Voice;

        // LFO page 1/2: FRQ, SNC, MOD, WAV / page 2/2: RTG, OFS, VOI, DST
        auto t = model.currentTargets();
        std::printf ("  LFO page: ");
        for (auto& x : t) std::printf ("%s=%s  ", x.label.toRawUTF8(), model.textOf (x).toRawUTF8());
        std::printf ("\n");

        model.setValue (t[6], 1);                 // VOI: D1
        t = model.currentTargets();
        model.setValue (t[7], 1);                 // DST: the 2nd D1 target
        t = model.currentTargets();
        std::printf ("  after VOI/DST: VOI=%s DST=%s\n", model.textOf (t[6]).toRawUTF8(), model.textOf (t[7]).toRawUTF8());
        model.setValue (t[2], 127);               // MOD (amount) all the way
        model.setValue (t[0], 90);                // FRQ: a few Hz

        // DST "Fine" is subtle: use Coarse (first D1 target) for a clear result
        model.setValue (t[7], 0);
        t = model.currentTargets();
        std::printf ("  using: VOI=%s DST=%s MOD=%s FRQ=%s WAV=%s\n", model.textOf (t[6]).toRawUTF8(), model.textOf (t[7]).toRawUTF8(),
                     model.textOf (t[2]).toRawUTF8(), model.textOf (t[0]).toRawUTF8(), model.textOf (t[3]).toRawUTF8());

        const auto lfo = pitchTrack (render (*p, 1.2));
        print ("LFO on D1 Coarse", lfo);

        int lo = 1 << 30, hi = 0;
        for (size_t i = 2; i < lfo.size(); ++i) { lo = std::min (lo, lfo[i]); hi = std::max (hi, lfo[i]); }
        int blo = 1 << 30, bhi = 0;
        for (size_t i = 2; i < base.size(); ++i) { blo = std::min (blo, base[i]); bhi = std::max (bhi, base[i]); }
        std::printf ("  pitch spread: no LFO %d..%d, with LFO %d..%d\n", blo, bhi, lo, hi);
        check (hi - lo > 3 * std::max (1, bhi - blo), "LFO set on the PANEL makes Drum 1's pitch move");

        // amount back to 0: the parameter must go back to its knob value (steady again)
        model.setValue (t[2], 0);
        const auto off = pitchTrack (render (*p, 1.2));
        int olo = 1 << 30, ohi = 0;
        for (size_t i = 2; i < off.size(); ++i) { olo = std::min (olo, off[i]); ohi = std::max (ohi, off[i]); }
        print ("MOD back to 0", off);
        check (ohi - olo <= std::max (2, bhi - blo + 1), "MOD 0 stops the wobble");
    }

    std::printf ("\n%s (%d failed)\n", failures == 0 ? "ALL PASS" : "SOME FAILED", failures);
    return failures == 0 ? 0 : 1;
}
