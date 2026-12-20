// Sequencer timing tests: pretends to be a DAW (play, loop, jitter, late keys) and checks that every
// step lands on the right sample, once. Build target: elixir_seqtest. Prints PASS/FAIL per test.
#include "sequencer/Sequencer.h"

#include <cstdio>
#include <vector>
#include <functional>

using namespace elixir;

struct Hit { int64_t sample; int track; int vel; };

static int failures = 0;
static std::vector<Hit> lastHits;
static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok)
    {
        ++failures;
        for (size_t i = 0; i < lastHits.size() && i < 24; ++i)
            std::printf ("      hit at %lld  track %d  vel %d\n", (long long) lastHits[i].sample, lastHits[i].track, lastHits[i].vel);
    }
}

struct Host
{
    double rate = 48000.0, bpm = 120.0;
    int block = 512;
    bool looping = false;
    double loopStart = 0.0, loopEnd = 4.0;
    double jitter = 0.0;   // ppq error added to each reported position
    bool splitAtLoop = false;   // host splits blocks at the loop end (some do)

    // events: (absolute host sample, slot, down)
    struct Key { int64_t sample; int slot; bool down; };
    std::vector<Key> keys;

    std::vector<Hit> run (Sequencer& seq, int64_t totalSamples, Sequencer::Source src, uint32_t mutes = 0)
    {
        std::vector<Hit> hits;
        const double pps = bpm / 60.0 / rate;
        double ppq = 0.0;
        int64_t t = 0;
        size_t k = 0;
        int flip = 1;
        while (t < totalSamples)
        {
            int n = (int) std::min<int64_t> (block, totalSamples - t);
            if (splitAtLoop && looping && ppq < loopEnd)
            {
                const int toEnd = (int) std::ceil ((loopEnd - ppq) / pps - 1e-9);
                if (toEnd > 0 && toEnd < n) n = toEnd;
            }
            Sequencer::Transport tr;
            tr.playing = true;
            tr.ppq = ppq + jitter * flip;
            flip = -flip;
            tr.ppqPerSample = pps;
            tr.looping = looping;
            tr.loopStart = loopStart;
            tr.loopEnd = loopEnd;
            seq.beginBlock (tr, n, src, mutes);

            int pos = 0;
            auto fire = [&] (int s, int track, uint8_t v) { hits.push_back ({ t + s, track, v }); };
            while (k < keys.size() && keys[k].sample < t + n)
            {
                const int at = (int) std::max<int64_t> (0, keys[k].sample - t);
                seq.run (pos, at, fire);
                pos = at;
                if (keys[k].down) seq.keyDown (keys[k].slot, at, rate, fire);
                else seq.keyUp (keys[k].slot);
                ++k;
            }
            seq.run (pos, n, fire);

            ppq += n * pps;
            if (looping && ppq >= loopEnd)
                ppq = loopStart + (ppq - loopEnd);
            t += n;
        }
        lastHits = hits;
        return hits;
    }
};

static std::vector<int64_t> samplesOf (const std::vector<Hit>& h, int track)
{
    std::vector<int64_t> s;
    for (auto& x : h) if (x.track == track) s.push_back (x.sample);
    return s;
}

int main()
{
    const double sps = 48000.0 * 60.0 / 120.0 / 4.0;   // samples per 16th at 120 BPM, 48 kHz = 6000

    {   // 1: every step on its sample, once
        Sequencer seq;
        for (int s = 0; s < 16; ++s) seq.patterns[0].velocity[0][s] = 100;
        Host h;
        auto hits = h.run (seq, (int64_t) (sps * 32), Sequencer::SourceInternal);
        auto s = samplesOf (hits, 0);
        bool ok = s.size() == 32;
        for (size_t i = 0; ok && i < s.size(); ++i) ok = std::llabs (s[i] - (int64_t) (i * sps)) <= 1;
        check (ok, "16ths at 120 BPM land on the right samples (2 bars, block 512)");
    }
    {   // 2: odd block size + jitter: no doubles, no misses
        Sequencer seq;
        for (int s = 0; s < 16; ++s) seq.patterns[0].velocity[1][s] = 100;
        Host h; h.block = 441; h.jitter = 1.0e-7;
        auto s = samplesOf (h.run (seq, (int64_t) (sps * 64), Sequencer::SourceInternal), 1);
        check (s.size() == 64, "block 441 with position jitter: 64 steps, none doubled or lost");
    }
    {   // 3: swing
        Sequencer seq;
        seq.patterns[0].velocity[0][0] = 100;
        seq.patterns[0].velocity[0][1] = 100;
        seq.patterns[0].shuffle = 127;
        Host h;
        auto s = samplesOf (h.run (seq, (int64_t) (sps * 16), Sequencer::SourceInternal), 0);
        const int64_t expect = (int64_t) (sps + sps * 16.0 / 24.0);
        check (s.size() == 2 && s[0] == 0 && std::llabs (s[1] - expect) <= 1, "swing 127 delays step 2 by 2/3 of a 16th");
    }
    {   // 4: host loop 0-4 ppq (1 bar), block straddles the loop end
        Sequencer seq;
        seq.patterns[0].velocity[0][0] = 100;   // downbeat only
        Host h; h.looping = true; h.block = 700;
        auto s = samplesOf (h.run (seq, (int64_t) (sps * 16 * 3), Sequencer::SourceInternal), 0);
        bool ok = s.size() == 3;
        for (size_t i = 0; ok && i < s.size(); ++i) ok = std::llabs (s[i] - (int64_t) (i * sps * 16)) <= 1;
        check (ok, "loop wraps exactly at the loop end (block straddling it)");
    }
    {   // 5: same, host splits blocks at the loop end
        Sequencer seq;
        seq.patterns[0].velocity[0][0] = 100;
        Host h; h.looping = true; h.splitAtLoop = true; h.block = 700;
        auto s = samplesOf (h.run (seq, (int64_t) (sps * 16 * 3), Sequencer::SourceInternal), 0);
        bool ok = s.size() == 3;
        for (size_t i = 0; ok && i < s.size(); ++i) ok = std::llabs (s[i] - (int64_t) (i * sps * 16)) <= 1;
        check (ok, "loop wraps exactly at the loop end (host splits the block)");
    }
    {   // 6: MIDI mode: nothing plays without a key; key held for one bar plays one bar
        Sequencer seq;
        for (int s = 0; s < 16; ++s) seq.patterns[3].velocity[0][s] = 100;
        Host h;
        h.keys = { { (int64_t) (sps * 16), 3, true }, { (int64_t) (sps * 32) - 10, 3, false } };
        auto s = samplesOf (h.run (seq, (int64_t) (sps * 48), Sequencer::SourceMidi), 0);
        check (s.size() == 16 && s.front() == (int64_t) (sps * 16), "MIDI mode: hold a key for a bar, hear exactly that bar");
    }
    {   // 7: key arrives late (300 samples) at a loop restart: the downbeat still plays, at the key
        Sequencer seq;
        seq.patterns[2].velocity[0][0] = 100;
        Host h; h.looping = true;
        const int64_t bar = (int64_t) (sps * 16);
        h.keys = { { bar + 300, 2, true } };
        auto s = samplesOf (h.run (seq, bar * 2 - 100, Sequencer::SourceMidi), 0);
        check (s.size() == 1 && s[0] == bar + 300, "late key at a loop restart still catches the downbeat");
    }
    {   // 8: key in the middle of a step: no catch-up hit
        Sequencer seq;
        seq.patterns[2].velocity[0][0] = 100;
        Host h;
        h.keys = { { (int64_t) (sps * 0.5), 2, true } };
        auto s = samplesOf (h.run (seq, (int64_t) (sps * 8), Sequencer::SourceMidi), 0);
        check (s.empty(), "key pressed half a step late doesn't fire a stale step");
    }
    {   // 9: Both mode: a held key replaces the selected pattern; its note-off stops it (no hand-back)
        Sequencer seq;
        for (int s = 0; s < 16; ++s) { seq.patterns[0].velocity[0][s] = 100; seq.patterns[5].velocity[1][s] = 100; }
        Host h;
        h.keys = { { (int64_t) (sps * 4), 5, true }, { (int64_t) (sps * 8), 5, false } };
        auto hits = h.run (seq, (int64_t) (sps * 16), Sequencer::SourceBoth);
        check (samplesOf (hits, 0).size() == 4 && samplesOf (hits, 1).size() == 4, "held key overrides the selected pattern; its note-off stops it");
        // the DAW stops and plays again: Both plays the selected pattern again until a key is used
        Sequencer::Transport stopped;
        seq.beginBlock (stopped, h.block, Sequencer::SourceBoth, 0);
        Host h2;
        check (samplesOf (h2.run (seq, (int64_t) (sps * 16), Sequencer::SourceBoth), 0).size() == 16,
               "next DAW run: the selected pattern plays again");
    }
    {   // 9b: a swung hit still to come when the key goes up is dropped (the note-off cuts it)
        Sequencer seq;
        seq.patterns[5].shuffle = 127;                                   // odd steps 2/3 of a step late
        for (int s = 0; s < 16; ++s) seq.patterns[5].velocity[1][s] = 100;
        Host h;
        h.keys = { { 0, 5, true }, { (int64_t) (sps * 1.2), 5, false } };   // up after step 2 began, before its swung hit
        auto hits = h.run (seq, (int64_t) (sps * 8), Sequencer::SourceMidi);
        check (samplesOf (hits, 1).size() == 1, "a swung hit after the key's note-off doesn't play");
    }
    {   // 10: polymeter + mute
        Sequencer seq;
        seq.patterns[0].velocity[0][0] = 100;
        seq.patterns[0].length[0] = 3;
        seq.patterns[0].velocity[1][0] = 100;
        Host h;
        auto hits = h.run (seq, (int64_t) (sps * 12), Sequencer::SourceInternal, 1u << 1);
        auto s = samplesOf (hits, 0);
        check (s.size() == 4 && s[1] == (int64_t) (sps * 3) && samplesOf (hits, 1).empty(), "length-3 track repeats every 3 steps; muted track silent");
    }
    {   // 11: probability 50 plays roughly half the time
        Sequencer seq;
        for (int s = 0; s < 16; ++s) { seq.patterns[0].velocity[0][s] = 100; seq.patterns[0].probability[0][s] = 50; }
        Host h;
        auto n = samplesOf (h.run (seq, (int64_t) (sps * 1600), Sequencer::SourceInternal), 0).size();
        check (n > 700 && n < 900, "probability 50%: about half the steps play");
    }
    {   // 12: transport stop releases held keys
        Sequencer seq;
        seq.patterns[1].velocity[0][0] = 100;
        Sequencer::Transport tr; tr.playing = true; tr.ppqPerSample = 120.0 / 60.0 / 48000.0;
        seq.beginBlock (tr, 512, Sequencer::SourceMidi, 0);
        auto none = [] (int, int, uint8_t) {};
        seq.keyDown (1, 0, 48000.0, none);
        tr.playing = false;
        seq.beginBlock (tr, 512, Sequencer::SourceMidi, 0);
        check (seq.playingSlot() == -1 && seq.uiHeldSlot.load() == -1, "stopping the DAW ends pattern play");
    }
    {   // 13: 44.1 kHz, 97 BPM, block 128, 4 bars of a 64-step pattern
        Sequencer seq;
        for (int s = 0; s < 64; ++s) seq.patterns[0].velocity[0][s] = (uint8_t) (s + 1);
        for (int t = 0; t < 7; ++t) seq.patterns[0].length[t] = 64;
        Host h; h.rate = 44100.0; h.bpm = 97.0; h.block = 128;
        auto hits = h.run (seq, (int64_t) (44100.0 * 60.0 / 97.0 * 16) - 50, Sequencer::SourceInternal);
        bool ok = hits.size() == 64;
        for (size_t i = 0; ok && i < hits.size(); ++i) ok = hits[i].vel == (int) i + 1;
        check (ok, "64-step pattern plays all 4 bars in order (97 BPM, 44.1k, block 128)");
    }

    {   // 14: REC: a hit just before step 5 lands on step 5, and isn't heard twice
        Sequencer seq;
        Sequencer::Transport tr; tr.playing = true; tr.ppqPerSample = 120.0 / 60.0 / 48000.0;
        std::vector<Hit> hits;
        auto fire = [&] (int s, int t, uint8_t v) { hits.push_back ({ s, t, v }); };
        int64_t total = 0;
        bool wrote = false;
        for (int b = 0; b < 400; ++b)   // ~4 s: the first time through and once more
        {
            tr.ppq = total * tr.ppqPerSample;
            seq.beginBlock (tr, 512, Sequencer::SourceInternal, 0);
            const int64_t at = (int64_t) (sps * 3.8);   // 0.2 of a step before step 5 (index 4)
            if (! wrote && at >= total && at < total + 512)
            {
                seq.run (0, (int) (at - total), fire);
                wrote = seq.recordHit (2, (int) (at - total), 110);
                seq.run ((int) (at - total), 512, [&] (int s, int t, uint8_t v) { hits.push_back ({ total + s, t, v }); });
            }
            else
                seq.run (0, 512, [&] (int s, int t, uint8_t v) { hits.push_back ({ total + s, t, v }); });
            total += 512;
        }
        lastHits = hits;
        check (wrote && seq.patterns[0].velocity[2][4] == 110 && hits.size() == 1
                   && std::llabs (hits[0].sample - (int64_t) (sps * 20)) <= 1,
               "REC writes the nearest step and skips it once (heard live, then next bar)");
    }

    {   // 15: roll x3 on step 1: 3 hits a third of a step apart, same velocity, every bar
        Sequencer seq;
        seq.patterns[0].velocity[2][0] = 111;
        seq.patterns[0].roll[2][0] = 2;   // x3
        Host h; h.block = 441;
        auto hits = h.run (seq, (int64_t) (sps * 32), Sequencer::SourceInternal);
        auto s = samplesOf (hits, 2);
        bool ok = s.size() == 6;
        for (size_t i = 0; ok && i < s.size(); ++i)
            ok = std::llabs (s[i] - (int64_t) ((i / 3) * 16 * sps + (i % 3) * sps / 3.0)) <= 1;
        for (auto& x : hits) ok = ok && x.vel == 111;
        check (ok, "roll x3: three hits per step, a third of a step apart, same velocity");
    }
    {   // 16: every roll setting gives its number of hits; x8 with tiny blocks keeps time order
        bool ok = true;
        for (int r = 0; r < kRollOptions; ++r)
        {
            Sequencer seq;
            seq.patterns[0].velocity[0][3] = 100;
            seq.patterns[0].velocity[1][3] = 100;
            seq.patterns[0].roll[0][3] = (uint8_t) r;
            Host h; h.block = 37;
            auto hits = h.run (seq, (int64_t) (sps * 16), Sequencer::SourceInternal);
            ok = ok && (int) samplesOf (hits, 0).size() == kRollHits[r] && samplesOf (hits, 1).size() == 1;
            for (size_t i = 1; i < hits.size(); ++i) ok = ok && hits[i].sample >= hits[i - 1].sample;
        }
        check (ok, "roll off/x2/x3/x4/x6/x8 = 1/2/3/4/6/8 hits, in time order (block 37)");
    }
    {   // 17: shift +4 (half a step late) and -4 (half a step early, looked at one step ahead)
        Sequencer seq;
        seq.patterns[0].velocity[0][2] = 100;
        seq.patterns[0].shift[0][2] = 4;
        seq.patterns[0].velocity[1][8] = 100;
        seq.patterns[0].shift[1][8] = -4;
        Host h;
        auto hits = h.run (seq, (int64_t) (sps * 32), Sequencer::SourceInternal);
        auto late = samplesOf (hits, 0), early = samplesOf (hits, 1);
        const double half = sps * 12.0 / 24.0;
        check (late.size() == 2 && early.size() == 2
                   && std::llabs (late[0] - (int64_t) (2 * sps + half)) <= 1
                   && std::llabs (late[1] - (int64_t) (18 * sps + half)) <= 1
                   && std::llabs (early[0] - (int64_t) (8 * sps - half)) <= 1
                   && std::llabs (early[1] - (int64_t) (24 * sps - half)) <= 1,
               "step shift: +4 plays half a step late, -4 half a step early, every bar");
    }
    {   // 18: a roll shifted late runs into the next step: all hits play; a mute silences them all
        Sequencer seq;
        seq.patterns[0].velocity[0][0] = 100;
        seq.patterns[0].roll[0][0] = 3;    // x4
        seq.patterns[0].shift[0][0] = 7;   // 7/8 late
        Host h;
        auto hits = h.run (seq, (int64_t) (sps * 16), Sequencer::SourceInternal);
        auto muted = Host().run (seq, (int64_t) (sps * 16), Sequencer::SourceInternal, 1u);
        check (samplesOf (hits, 0).size() == 4 && std::llabs (samplesOf (hits, 0)[0] - (int64_t) (sps * 21 / 24.0)) <= 1
                   && muted.empty(),
               "a late-shifted roll keeps all its hits; muting the track silences them");
    }
    {   // 19: host loop end cuts a roll that runs past it, then the loop plays it again
        Sequencer seq;
        seq.patterns[0].velocity[0][15] = 100;
        seq.patterns[0].roll[0][15] = 5;   // x8
        seq.patterns[0].shift[0][15] = 4;  // half of it after the loop end
        Host h; h.looping = true; h.loopStart = 0.0; h.loopEnd = 4.0;
        auto s = samplesOf (h.run (seq, (int64_t) (sps * 32), Sequencer::SourceInternal), 0);
        check (s.size() == 8, "loop end cuts the part of a roll past it (4 + 4 hits over two loops)");
    }

    {   // 20: song: pattern 1 (16 steps), pattern 2 (longest track 8), LOOP
        Sequencer seq;
        seq.patterns[0].velocity[0][0] = 100;
        seq.patterns[1].velocity[1][0] = 100;
        seq.patterns[1].velocity[1][4] = 100;
        for (int t = 0; t < kSeqTracks; ++t) seq.patterns[1].length[t] = (uint8_t) (t == 3 ? 8 : 5);
        seq.song[0] = 0; seq.song[1] = 1; seq.song[2] = kSongLoop;
        seq.songMode = true;
        Host h; h.block = 300;
        auto hits = h.run (seq, (int64_t) (sps * 50), Sequencer::SourceInternal);
        auto a = samplesOf (hits, 0), b = samplesOf (hits, 1);
        auto at = [&] (int step) { return (int64_t) (step * sps); };
        // pattern 2's track 2 has length 5 (steps 0 and 4 on) inside its 8-step entry (16..23):
        // local steps 0, 4 and 5 (= its step 0 again)
        check (a.size() == 3 && a[0] == at (0) && a[1] == at (24) && a[2] == at (48)
                   && b.size() == 6 && b[0] == at (16) && b[1] == at (20) && b[2] == at (21)
                   && b[3] == at (40) && b[4] == at (44) && b[5] == at (45),
               "song 1 > 2 > LOOP: each entry lasts its longest track, then the song starts over");
    }
    {   // 21: song END stops it (and flags it); a DAW start in the middle picks up the song position
        Sequencer seq;
        seq.patterns[0].velocity[0][0] = 100;
        seq.patterns[2].velocity[0][0] = 90;
        seq.song[0] = 0; seq.song[1] = 2; seq.song[2] = kSongEnd;
        seq.songMode = true;
        Host h;
        auto hits = h.run (seq, (int64_t) (sps * 64), Sequencer::SourceInternal);
        bool ok = hits.size() == 2 && hits[1].vel == 90 && seq.songFinished.load();

        Sequencer seq2;
        seq2.patterns[0].velocity[0][0] = 100;
        seq2.patterns[2].velocity[0][3] = 77;
        seq2.song[0] = 0; seq2.song[1] = 2; seq2.song[2] = kSongEnd;
        seq2.songMode = true;
        Host h2; h2.looping = true; h2.loopStart = 4.0; h2.loopEnd = 8.0;   // DAW loops bar 2 = song entry 2
        auto hits2 = h2.run (seq2, (int64_t) (sps * 64), Sequencer::SourceInternal);
        // bar 1 = entry 1, bar 2 = entry 2 (step 4 of it), then the DAW loops bar 2 twice: entry 2 again
        ok = ok && hits2.size() == 4 && hits2[0].vel == 100 && hits2[1].vel == 77 && hits2[3].vel == 77
                && std::llabs (hits2[2].sample - (int64_t) (35 * sps)) <= 1;
        check (ok, "song END stops; a DAW loop on bar 2 keeps playing song entry 2");
    }

    {   // 22: per-track swing: a track with swing off plays straight, the others swing
        Sequencer seq;
        for (int t = 0; t < 2; ++t) { seq.patterns[0].velocity[t][0] = 100; seq.patterns[0].velocity[t][1] = 100; }
        seq.patterns[0].shuffle = 127;
        seq.patterns[0].swing[1] = false;
        Host h; h.block = 333;
        auto hits = h.run (seq, (int64_t) (sps * 4), Sequencer::SourceInternal);
        auto a = samplesOf (hits, 0), b = samplesOf (hits, 1);
        check (a.size() == 2 && b.size() == 2 && a[0] == 0 && b[0] == 0
                   && std::llabs (a[1] - (int64_t) (sps + sps * 16.0 / 24.0)) <= 1 && std::llabs (b[1] - (int64_t) sps) <= 1,
               "per-track swing: swing-off track plays the odd 16th straight, the other swings");
    }

    {   // 23: live roll (PERF): held track plays at the roll rate on the grid, velocity 100, even muted
        bool ok = true;
        const int expect[kLiveRollRates] = { 0, 1, 2, 4, 8, 16, 32, 64 };   // hits in one 16-step bar
        for (int rate = 0; rate < kLiveRollRates; ++rate)
        {
            Sequencer seq;
            seq.rollHeld = 1u << 2;
            seq.rollRate = rate;
            Host h; h.block = 256;
            auto hits = h.run (seq, (int64_t) (sps * 16), Sequencer::SourceInternal, 1u << 2);   // track 3 muted
            auto s = samplesOf (hits, 2);
            ok = ok && (int) s.size() == expect[rate];
            for (auto& x : hits) ok = ok && x.vel == 100;
            if (rate == 4 && s.size() == 8) ok = ok && std::llabs (s[1] - (int64_t) (2 * sps)) <= 1;
        }
        Sequencer seq;
        seq.rollRate = 5;
        Host h;
        ok = ok && h.run (seq, (int64_t) (sps * 16), Sequencer::SourceInternal).empty();   // nothing held: no hits
        check (ok, "live roll: 1/1 ... 1/64 give 1 ... 64 hits per bar on the grid, velocity 100, only while held");
    }

    std::printf ("\n%s (%d failed)\n", failures == 0 ? "ALL PASS" : "SOME FAILED", failures);
    return failures == 0 ? 0 : 1;
}
