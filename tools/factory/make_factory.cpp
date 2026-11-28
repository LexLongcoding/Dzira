// Factory content generator: builds Dzira's starter kits (.SND) and pattern sets (.dzpat) from plain text
// specs, and renders every voice of every kit so the sounds can be checked without a DAW.
//
//   elixir_factory dump                          print the init kit's parameter values (id = value  text)
//   elixir_factory build <kits.txt> <patterns.txt> <out folder>
//        writes <out>/Kits/*.SND, <out>/Patterns/*.dzpat, <out>/Renders/<KIT>_<voice>.wav and prints
//        per-voice measurements: peak, length (to -40 dB), brightness (zero crossings / s), pitch
//
// kits.txt:      "kit NAME" (8 chars, LXR charset), then "param_id = value" lines (raw 0-127 values as the
//                plugin's parameters store them; choices by index). Everything else keeps the init kit's value.
// patterns.txt:  "set NAME", "pattern SLOT [swing=N]" (slot 1-16), then track lines
//                "d1|d2|d3|sn|cy|ch|oh: x...X...x.o.<roll>..." one char per step (16, 32 or 64 chars):
//                  .  off      x  on (100)    X  accent (127)    o  soft (60)
//                  r  on with roll x2   t  on with roll x3   R  on with roll x4
//                  ?  on, 50% probability   -  on, 25% probability
//                "len TRACK N" sets a track length, "nosw d1 sn" plays those tracks straight (no swing),
//                "song 1 1 2 1 loop" sets the song (end / loop).
#include "plugin/PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace
{
    const char* const kTrackNames[7] = { "d1", "d2", "d3", "sn", "cy", "ch", "oh" };
    const int kGmNotes[7] = { 36, 50, 54, 38, 39, 42, 46 };

    void writeWav (const juce::File& f, const std::vector<float>& x, double rate)
    {
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), rate, 1, 16, {}, 0));
        if (w == nullptr) return;
        const float* ch[] = { x.data() };
        w->writeFromFloatArrays (ch, 1, (int) x.size());
    }

    struct Measure { double peakDb, lengthMs, zcPerSec, pitchHz; };

    Measure measure (const std::vector<float>& x, double rate)
    {
        Measure m {};
        float peak = 0.0f;
        for (float v : x) peak = std::max (peak, std::abs (v));
        m.peakDb = 20.0 * std::log10 (std::max (1.0e-9f, peak));
        // length: last 5 ms window whose RMS is above -40 dB re peak
        const int win = (int) (0.005 * rate);
        int last = 0;
        for (int i = 0; i + win < (int) x.size(); i += win)
        {
            double e = 0;
            for (int k = 0; k < win; ++k) e += x[(size_t) (i + k)] * (double) x[(size_t) (i + k)];
            if (std::sqrt (e / win) > peak * 0.01) last = i + win;
        }
        m.lengthMs = 1000.0 * last / rate;
        // brightness: zero crossings per second over the first 60 ms
        const int n = std::min ((int) x.size(), (int) (0.06 * rate));
        int zc = 0;
        for (int i = 1; i < n; ++i) if ((x[(size_t) i - 1] < 0) != (x[(size_t) i] < 0)) ++zc;
        m.zcPerSec = zc / 0.06;
        // pitch: autocorrelation over 15-75 ms (40-1000 Hz)
        const int a = (int) (0.015 * rate), b = std::min ((int) x.size(), (int) (0.075 * rate));
        double best = 0; int bestLag = 0;
        for (int lag = (int) (rate / 1000); lag < (int) (rate / 40); ++lag)
        {
            double c = 0, e1 = 0, e2 = 0;
            for (int i = a; i + lag < b; ++i)
            {
                c += x[(size_t) i] * (double) x[(size_t) (i + lag)];
                e1 += x[(size_t) i] * (double) x[(size_t) i];
                e2 += x[(size_t) (i + lag)] * (double) x[(size_t) (i + lag)];
            }
            const double r = c / std::sqrt (std::max (1e-12, e1 * e2));
            if (r > best) { best = r; bestLag = lag; }
        }
        m.pitchHz = best > 0.6 && bestLag > 0 ? rate / bestLag : 0.0;
        return m;
    }

    std::vector<float> renderVoice (ElixirProcessor& p, int track, double rate)
    {
        p.prepareToPlay (rate, 512);
        std::vector<float> out;
        const int blocks = (int) (1.6 * rate / 512);
        for (int b = 0; b < blocks; ++b)
        {
            juce::AudioBuffer<float> buf (2, 512);
            buf.clear();
            juce::MidiBuffer midi;
            if (b == 2) midi.addEvent (juce::MidiMessage::noteOn (10, kGmNotes[track], (juce::uint8) 110), 0);
            p.processBlock (buf, midi);
            for (int i = 0; i < 512; ++i)
                if (b >= 2) out.push_back (0.5f * (buf.getSample (0, i) + buf.getSample (1, i)));
        }
        return out;
    }

    juce::StringArray readLines (const juce::File& f)
    {
        juce::StringArray lines;
        lines.addLines (f.loadFileAsString());
        for (auto& l : lines) l = l.upToFirstOccurrenceOf ("#", false, false).trim();
        return lines;
    }

    bool setParam (ElixirProcessor& p, const juce::String& id, float value)
    {
        auto* prm = p.parameters.getParameter (id);
        if (prm == nullptr) return false;
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
        return true;
    }

    int buildKits (const juce::File& spec, const juce::File& out)
    {
        const auto kitsDir = out.getChildFile ("Kits"), renders = out.getChildFile ("Renders");
        kitsDir.createDirectory(); renders.createDirectory();
        struct Kit { juce::String name; std::vector<std::pair<juce::String, float>> values; };
        std::vector<Kit> kits;
        for (const auto& l : readLines (spec))
        {
            if (l.isEmpty()) continue;
            if (l.startsWith ("kit ")) { kits.push_back ({ l.substring (4).trim().toUpperCase(), {} }); continue; }
            if (kits.empty() || ! l.contains ("=")) { std::printf ("bad line: %s\n", l.toRawUTF8()); return 1; }
            kits.back().values.push_back ({ l.upToFirstOccurrenceOf ("=", false, false).trim(),
                                            l.fromFirstOccurrenceOf ("=", false, false).trim().getFloatValue() });
        }
        int errors = 0;
        for (const auto& k : kits)
        {
            auto p = std::make_unique<ElixirProcessor>();
            for (const auto& [id, v] : k.values)
                if (! setParam (*p, id, v)) { std::printf ("%s: unknown parameter %s\n", k.name.toRawUTF8(), id.toRawUTF8()); ++errors; }
            if (! p->saveFile (ElixirProcessor::FileKind::Kit, kitsDir.getChildFile (k.name + ".SND"), k.name))
            { std::printf ("could not save %s\n", k.name.toRawUTF8()); ++errors; }
            std::printf ("\n%s\n", k.name.toRawUTF8());
            for (int t = 0; t < 7; ++t)
            {
                auto q = std::make_unique<ElixirProcessor>();
                q->loadFile (ElixirProcessor::FileKind::Kit, kitsDir.getChildFile (k.name + ".SND"));
                const auto x = renderVoice (*q, t, 44100.0);
                writeWav (renders.getChildFile (k.name + "_" + kTrackNames[t] + ".wav"), x, 44100.0);
                const auto m = measure (x, 44100.0);
                std::printf ("  %s  peak %6.1f dB  length %5.0f ms  zc %6.0f/s  pitch %6.1f Hz%s\n", kTrackNames[t],
                             m.peakDb, m.lengthMs, m.zcPerSec, m.pitchHz,
                             m.peakDb > -0.3 ? "  CLIPS?" : (m.peakDb < -30 ? "  QUIET?" : ""));
            }
        }
        return errors;
    }

    int buildPatterns (const juce::File& spec, const juce::File& out)
    {
        const auto dir = out.getChildFile ("Patterns");
        dir.createDirectory();
        std::unique_ptr<ElixirProcessor> p;
        juce::String setName;
        int slot = 0, errors = 0;
        auto save = [&]
        {
            if (p != nullptr && ! p->saveFile (ElixirProcessor::FileKind::Patterns, dir.getChildFile (setName + ".dzpat"), setName))
                ++errors;
        };
        for (const auto& l : readLines (spec))
        {
            if (l.isEmpty()) continue;
            if (l.startsWith ("set "))
            {
                save();
                p = std::make_unique<ElixirProcessor>();
                setName = l.substring (4).trim().toUpperCase();
                p->sequencer.song[0] = elixir::kSongEnd;
                continue;
            }
            if (p == nullptr) { std::printf ("pattern line before 'set': %s\n", l.toRawUTF8()); return 1; }
            auto& seq = p->sequencer;
            if (l.startsWith ("pattern "))
            {
                auto words = juce::StringArray::fromTokens (l, " ", "");
                slot = juce::jlimit (1, 16, words[1].getIntValue()) - 1;
                for (auto& w : words)
                    if (w.startsWith ("swing=")) seq.patterns[(size_t) slot].shuffle = (uint8_t) w.substring (6).getIntValue();
                continue;
            }
            if (l.startsWith ("nosw "))   // tracks that play straight: "nosw d1 sn"
            {
                for (auto& w : juce::StringArray::fromTokens (l.substring (5), " ", ""))
                    for (int t = 0; t < 7; ++t) if (w == kTrackNames[t]) seq.patterns[(size_t) slot].swing[t] = false;
                continue;
            }
            if (l.startsWith ("len "))
            {
                auto w = juce::StringArray::fromTokens (l, " ", "");
                for (int t = 0; t < 7; ++t)
                    if (w[1] == kTrackNames[t]) seq.patterns[(size_t) slot].length[t] = (uint8_t) juce::jlimit (1, 64, w[2].getIntValue());
                continue;
            }
            if (l.startsWith ("song "))
            {
                auto w = juce::StringArray::fromTokens (l.substring (5), " ", "");
                int i = 0;
                for (auto& e : w)
                    seq.song[(size_t) i++] = e == "loop" ? elixir::kSongLoop : (e == "end" ? elixir::kSongEnd : (int8_t) (e.getIntValue() - 1));
                continue;
            }
            const auto name = l.upToFirstOccurrenceOf (":", false, false).trim();
            const auto steps = l.fromFirstOccurrenceOf (":", false, false).removeCharacters (" |");
            int track = -1;
            for (int t = 0; t < 7; ++t) if (name == kTrackNames[t]) track = t;
            if (track < 0) { std::printf ("bad line: %s\n", l.toRawUTF8()); ++errors; continue; }
            auto& pat = seq.patterns[(size_t) slot];
            const int n = juce::jmin (64, steps.length());
            for (int s = 0; s < n; ++s)
            {
                const auto c = steps[s];
                uint8_t vel = 0, prob = 100, roll = 0;
                switch (c)
                {
                    case 'x': vel = 100; break;
                    case 'X': vel = 127; break;
                    case 'o': vel = 60; break;
                    case 'r': vel = 100; roll = 1; break;
                    case 't': vel = 100; roll = 2; break;
                    case 'R': vel = 100; roll = 3; break;
                    case '?': vel = 100; prob = 50; break;
                    case '-': vel = 90; prob = 25; break;
                    default: break;
                }
                pat.velocity[track][s] = vel;
                pat.probability[track][s] = prob;
                pat.roll[track][s] = roll;
            }
            if (n == 32 || n == 64 || n == 16)
                pat.length[track] = (uint8_t) n;
        }
        save();
        return errors;
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String mode = argc > 1 ? argv[1] : "";
    if (mode == "dump")
    {
        ElixirProcessor p;
        for (const auto& spec : elixir::soundParams())
            if (auto* prm = p.parameters.getParameter (spec.id))
                std::printf ("%-18s = %4d   %s\n", spec.id.toRawUTF8(), juce::roundToInt (prm->convertFrom0to1 (prm->getValue())),
                             prm->getCurrentValueAsText().toRawUTF8());
        return 0;
    }
    if (mode == "build" && argc > 4)
    {
        const juce::File out { juce::String (argv[4]) };
        out.createDirectory();
        const int e = buildKits (juce::File { juce::String (argv[2]) }, out) + buildPatterns (juce::File { juce::String (argv[3]) }, out);
        std::printf ("\n%s\n", e == 0 ? "done" : "ERRORS");
        return e == 0 ? 0 : 1;
    }
    if (mode == "demo" && argc > 5)
    {
        // plays a pattern set's song with a kit on Dzira's own clock: elixir_factory demo KIT.SND SET.dzpat BPM out.wav
        ElixirProcessor p;
        const bool ok = p.loadFile (ElixirProcessor::FileKind::Kit, juce::File { juce::String (argv[2]) })
                     && p.loadFile (ElixirProcessor::FileKind::Patterns, juce::File { juce::String (argv[3]) });
        setParam (p, "seq_sync_tempo", 0.0f);
        setParam (p, "seq_tempo", juce::String (argv[4]).getFloatValue());
        p.sequencer.songMode = true;
        const double rate = 44100.0;
        p.prepareToPlay (rate, 512);
        p.playRequested = true;
        const double bars = 8.0, seconds = bars * 4.0 * 60.0 / juce::String (argv[4]).getDoubleValue();
        std::vector<float> l, r;
        for (int b = 0; b < (int) (seconds * rate / 512) + 20; ++b)
        {
            juce::AudioBuffer<float> buf (2, 512);
            buf.clear();
            juce::MidiBuffer midi;
            p.processBlock (buf, midi);
            for (int i = 0; i < 512; ++i) { l.push_back (buf.getSample (0, i)); r.push_back (buf.getSample (1, i)); }
        }
        float peak = 0; double e = 0;
        for (size_t i = 0; i < l.size(); ++i) { peak = std::max ({ peak, std::abs (l[i]), std::abs (r[i]) }); e += l[i] * (double) l[i]; }
        std::printf ("%-12s %-14s peak %6.1f dB  rms %6.1f dB%s\n", juce::File (juce::String (argv[2])).getFileName().toRawUTF8(),
                     juce::File (juce::String (argv[3])).getFileName().toRawUTF8(), 20 * std::log10 (std::max (1e-9f, peak)),
                     10 * std::log10 (std::max (1e-12, e / (double) l.size())), ok ? (peak >= 0.999f ? "  CLIPS" : "") : "  LOAD FAILED");
        const juce::File out { juce::String (argv[5]) };
        out.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (out), rate, 2, 16, {}, 0));
        if (w != nullptr) { const float* ch[] = { l.data(), r.data() }; w->writeFromFloatArrays (ch, 2, (int) l.size()); }
        return ok ? 0 : 1;
    }
    std::printf ("usage: elixir_factory dump | build <kits.txt> <patterns.txt> <out folder> | demo <kit> <set> <bpm> <out.wav>\n");
    return 1;
}
