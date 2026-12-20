// Elixir's step sequencer: 16 pattern slots of 7 tracks x 64 steps (4 bars of 16ths), locked to the
// host's song position. Timing follows the LXR-02 firmware (sequencer.c / clockSync.c):
//  - swing ("shuffle", 0-127) delays every odd 16th by shuffle/127 x 16/24 of a step; each track can
//    switch swing off (Dzira addition, saved with the pattern; on for all tracks by default);
//  - probability: a step plays when a roll of 1-100 is <= its probability (0-100);
//  - each track has its own length (polymeter); there is no separate accent, a step's velocity
//    does that job (the GRID uses 100 for "on" and 127 for "accent");
//  - per step roll (the firmware calls it "flam": x2 x3 x4 x6 x8 hits in the step, same velocity) and
//    shift (-7..+7 eighths of a step), on the firmware's grid of 24 pulses per step. A step shifted
//    early is looked at one step ahead; when two hits of a track land on the same pulse, the later
//    step's wins (firmware priority next > current > prev);
//  - parameter locks (firmware Step param1/param2): two per step, a modulation-target index (0 = none)
//    and a value 0-127; handed out with each hit (firedLocks()) for the engine to apply;
//  - live roll (firmware seq_setRoll / seq_rollRate, PERF page): while a track's roll is held it is
//    triggered at the roll rate on the grid, velocity 100 (firmware ROLL_VOLUME), muted or not;
//  - song mode (firmware seq_activeSong): a list of up to 64 entries, each a pattern slot, END (stop) or
//    LOOP (back to the start). An entry lasts as long as its pattern's longest track. The song starts at
//    the song start (step 0), so the DAW's position picks the song position, like everything else.
// Steps are placed by absolute 16th number since the song start, so a track of length L plays step
// (n mod L): looping, jumping and pattern switching stay in time without any counters to reset.
//
// Pattern data is atomics so the editor can change steps while the audio thread plays them.
// No JUCE dependency, no allocation, no locks.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>

namespace elixir
{
    constexpr int kSeqTracks = 7;
    constexpr int kSeqSteps = 64;
    constexpr int kPatternSlots = 16;
    constexpr uint8_t kVelocityOn = 100;
    constexpr uint8_t kVelocityAccent = 127;

    struct Pattern
    {
        Pattern() { clear(); }

        void clear() noexcept
        {
            for (int t = 0; t < kSeqTracks; ++t)
            {
                clearTrack (t);
                length[t] = 16;
                swing[t] = true;
            }
            shuffle = 0;
        }

        void clearTrack (int t) noexcept
        {
            for (int s = 0; s < kSeqSteps; ++s)
                clearStep (t, s);
        }

        void clearStep (int t, int s) noexcept
        {
            velocity[t][s] = 0;
            probability[t][s] = 100;
            roll[t][s] = 0;
            shift[t][s] = 0;
            for (int k = 0; k < kLocksPerStep; ++k)
            {
                lockTarget[t][s][k] = 0;
                lockValue[t][s][k] = 0;
            }
        }

        bool hasLocks (int t, int s) const noexcept
        {
            for (int k = 0; k < kLocksPerStep; ++k)
                if (lockTarget[t][s][k] != 0)
                    return true;
            return false;
        }

        /** Copies one step (everything about it) from `from` (track ft, step fs) to track t, step s. */
        void copyStep (const Pattern& from, int ft, int fs, int t, int s) noexcept
        {
            velocity[t][s] = from.velocity[ft][fs].load();
            probability[t][s] = from.probability[ft][fs].load();
            roll[t][s] = from.roll[ft][fs].load();
            shift[t][s] = from.shift[ft][fs].load();
            for (int k = 0; k < kLocksPerStep; ++k)
            {
                lockTarget[t][s][k] = from.lockTarget[ft][fs][k].load();
                lockValue[t][s][k] = from.lockValue[ft][fs][k].load();
            }
        }

        void copyTrack (const Pattern& from, int ft, int t) noexcept
        {
            for (int s = 0; s < kSeqSteps; ++s)
                copyStep (from, ft, s, t, s);
            length[t] = from.length[ft].load();
            swing[t] = from.swing[ft].load();
        }

        void copyFrom (const Pattern& from) noexcept
        {
            for (int t = 0; t < kSeqTracks; ++t)
                copyTrack (from, t, t);
            shuffle = from.shuffle.load();
        }

        bool isEmpty() const noexcept
        {
            for (int t = 0; t < kSeqTracks; ++t)
            {
                if (length[t] != 16 || ! swing[t])
                    return false;
                for (int s = 0; s < kSeqSteps; ++s)
                    if (velocity[t][s] != 0 || probability[t][s] != 100 || roll[t][s] != 0 || shift[t][s] != 0 || hasLocks (t, s))
                        return false;
            }
            return shuffle == 0;
        }

        std::atomic<uint8_t> velocity[kSeqTracks][kSeqSteps];     // 0 = off, 1-127
        std::atomic<uint8_t> probability[kSeqTracks][kSeqSteps];  // 0-100
        std::atomic<uint8_t> roll[kSeqTracks][kSeqSteps];         // firmware "flam": 0 off, 1 x2, 2 x3, 3 x4, 4 x6, 5 x8
        std::atomic<int8_t> shift[kSeqTracks][kSeqSteps];         // -7..+7 eighths of a step (firmware step shift)
        static constexpr int kLocksPerStep = 2;
        std::atomic<uint8_t> lockTarget[kSeqTracks][kSeqSteps][kLocksPerStep];   // kModTargets index, 0 = none
        std::atomic<uint8_t> lockValue[kSeqTracks][kSeqSteps][kLocksPerStep];    // 0-127
        std::atomic<uint8_t> length[kSeqTracks];                  // 1-64
        std::atomic<bool> swing[kSeqTracks];                      // this track follows the swing
        std::atomic<uint8_t> shuffle;                             // 0-127
    };

    constexpr int kSongLength = 64;
    constexpr int8_t kSongEnd = -1;
    constexpr int8_t kSongLoop = -2;

    /** Live roll rates (PERF RLL): 0 = one shot; then one hit every 16, 8, 4, 2, 1, 1/2, 1/4 steps. */
    constexpr int kLiveRollRates = 8;
    constexpr const char* kLiveRollNames[kLiveRollRates] = { "one", "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64" };

    constexpr int kRollOptions = 6;
    /** Hits per step for each roll setting. */
    constexpr int kRollHits[kRollOptions] = { 1, 2, 3, 4, 6, 8 };
    constexpr int kMaxShift = 7;

    class Sequencer
    {
    public:
        enum Source { SourceInternal = 0, SourceMidi = 1, SourceBoth = 2 };

        struct Transport
        {
            bool playing = false;
            double ppq = 0.0;            // quarter notes at the block's first sample
            double ppqPerSample = 0.0;
            bool looping = false;
            bool freeRunning = false;    // Elixir's own clock (DAW stopped): the selected slot plays
                                         // only if playSelected, whatever the SOURCE
            bool playSelected = false;
            double loopStart = 0.0, loopEnd = 0.0;
        };

        Sequencer()
        {
            for (auto& s : uiStep)
                s = -1;
            clearSong();
        }

        /** Firmware default: pattern 1, then END. */
        void clearSong() noexcept
        {
            for (auto& e : song)
                e = kSongEnd;
            song[0] = 0;
        }

        /** Index of the song's END / LOOP entry (or kSongLength if it has none). */
        int songEnd() const noexcept
        {
            for (int i = 0; i < kSongLength; ++i)
                if (song[(size_t) i].load() < 0)
                    return i;
            return kSongLength;
        }

        /** Removes entry pos; the rest moves up (firmware seq_deleteRow). */
        void songDelete (int pos) noexcept
        {
            if (pos < 0 || pos >= kSongLength) return;
            for (int i = pos; i < kSongLength - 1; ++i)
                song[(size_t) i] = song[(size_t) (i + 1)].load();
            song[kSongLength - 1] = kSongEnd;
        }

        /** Inserts `value` at pos; the rest moves down (the last entry drops off). */
        void songInsert (int pos, int8_t value) noexcept
        {
            if (pos < 0 || pos >= kSongLength) return;
            for (int i = kSongLength - 1; i > pos; --i)
                song[(size_t) i] = song[(size_t) (i - 1)].load();
            song[(size_t) pos] = value;
        }

        /** Steps a pattern lasts in a song: its longest track (firmware seq_getLongestTrack). */
        int patternSteps (int slot) const noexcept
        {
            int n = 1;
            for (int t = 0; t < kSeqTracks; ++t)
                n = std::max (n, std::min ((int) patterns[(size_t) slot].length[t].load (std::memory_order_relaxed), kSeqSteps));
            return n;
        }

        /** Song entry playing at absolute step n, and the step within it. Returns the entry index, or
            -1 when the song has ended (or n is before the start). */
        int songEntryAt (int64_t n, int64_t& local) const noexcept
        {
            local = 0;
            if (n < 0)
                return -1;
            int64_t start = 0;
            for (int pass = 0; pass < 2; ++pass)
            {
                start = 0;
                for (int pos = 0; pos < kSongLength; ++pos)
                {
                    const int e = song[(size_t) pos].load (std::memory_order_relaxed);
                    if (e == kSongEnd || e < kSongLoop || e >= kPatternSlots)
                        return -1;
                    if (e == kSongLoop)
                    {
                        if (start == 0 || pass == 1)
                            return -1;
                        n %= start;     // back to the start of the song
                        break;
                    }
                    const int len = patternSteps (e);
                    if (n < start + len)
                    {
                        local = n - start;
                        return pos;
                    }
                    start += len;
                }
                if (pass == 0 && start > 0 && n >= start)
                {
                    // 64 entries without END / LOOP: firmware wraps to the start
                    n %= start;
                    continue;
                }
            }
            return -1;
        }

        /** Call once per block, before run() / keyDown(). */
        void beginBlock (const Transport& tr, int numSamples, Source src, uint32_t muteMask) noexcept
        {
            source = src;
            freeRun = tr.freeRunning;
            freeRunSelected = tr.playSelected;
            mutes = muteMask;
            transport = tr;
            blockSamples = numSamples;

            const bool usable = tr.playing && tr.ppqPerSample > 0.0;
            if (! usable)
            {
                if (wasPlaying)
                    stop();
                wasPlaying = false;
                publish();
                return;
            }

            // continuous with the previous block? then cover from where it ended, so a step that
            // falls between the two (rounding in the host's position) is neither lost nor doubled
            const double tolerance = 2.0 * tr.ppqPerSample + 1.0e-9;
            if (wasPlaying && std::abs (tr.ppq - expectedPpq) <= tolerance)
                blockStartPpq = std::min (tr.ppq, expectedPpq);
            else
            {
                blockStartPpq = tr.ppq;
                lastFired = kNone;   // started, located or looped by the host
                clearPending();
            }

            wrapSample = -1.0;
            if (tr.looping && tr.loopEnd > tr.loopStart && tr.ppq < tr.loopEnd)
            {
                const double s = (tr.loopEnd - tr.ppq) / tr.ppqPerSample;
                if (s < (double) numSamples)
                    wrapSample = std::max (0.0, s);
            }

            const double rawEnd = tr.ppq + numSamples * tr.ppqPerSample;
            expectedPpq = wrapSample >= 0.0 ? tr.loopStart + (rawEnd - tr.loopEnd) : rawEnd;
            wasPlaying = true;
            publish();
        }

        /** Plays every step that falls in samples [from, to) of the current block.
            fire (sample, track, velocity) is called in time order. */
        template <typename Fire>
        void run (int from, int to, Fire&& fire) noexcept
        {
            if (! wasPlaying || to <= from)
                return;

            const double a = (double) from, b = (double) to;
            lastFireSample = from;

            if (wrapSample >= 0.0 && wrapSample < b && wrapSample >= a)
            {
                scan (a, wrapSample, fire);
                lastFired = kNone;   // the host's loop restarts here
                clearPending();      // rolls / shifts running past the loop end are cut
                scan (wrapSample, b, fire);
            }
            else
                scan (a, b, fire);
            publish();
        }

        /** A slot's trigger key went down at this sample. If no pattern played the most recent step
            and that step began within the grace window (one block, at least 20 ms), it plays now,
            so a key that arrives a little late at a loop restart still catches the downbeat. */
        template <typename Fire>
        void keyDown (int slot, int sample, double sampleRate, Fire&& fire) noexcept
        {
            if (slot < 0 || slot >= kPatternSlots)
                return;
            const int heardBefore = playingSlotBase();
            removeHeld (slot);
            if (numHeld < kPatternSlots)
                held[numHeld++] = slot;
            keysTookOver = true;   // from now until the DAW stops, patterns play only while a key is held
            if (playingSlotBase() != heardBefore)
                dropPatternHits();

            if (wasPlaying && lastFired != kNone && ! lastFiredPlayed)
            {
                const double q = ppqAt ((double) sample);
                const double grace = std::max ((double) blockSamples, 0.020 * sampleRate) * transport.ppqPerSample;
                const double dt = q - stepTime (lastFired, 0);
                if (dt >= 0.0 && dt <= grace + 1.0e-9)
                {
                    playStep (lastFired);
                    lastFireSample = sample;
                    flush ((double) sample, q, (double) sample + kSlack, fire);
                }
            }
            publish();
        }

        void keyUp (int slot) noexcept
        {
            // the key's pattern stops at its note-off: nothing it scheduled (swung / rolled / shifted hits)
            // plays after it, and no other pattern takes over (see keysTookOver)
            const int heardBefore = playingSlotBase();
            removeHeld (slot);
            if (playingSlotBase() != heardBefore)
                dropPatternHits();
            publish();
        }

        bool hasHeldKeys() const noexcept { return numHeld > 0; }

        /** REC: write a played hit into the playing pattern at the nearest step (the firmware's
            quantised recording). If that step is still to come, it's skipped once so the hit isn't
            heard twice. Returns true if a step was written. */
        bool recordHit (int track, int sample, uint8_t velocity) noexcept
        {
            const int slot = playingSlot();
            if (! wasPlaying || slot < 0 || track < 0 || track >= kSeqTracks)
                return false;
            const int64_t n = (int64_t) std::llround (ppqAt ((double) sample) / kStep);
            int rs = slot;
            const int64_t local = resolve (n, rs);
            if (rs < 0)
                return false;
            auto& p = patterns[(size_t) rs];
            const int len = std::max (1, std::min ((int) p.length[track].load (std::memory_order_relaxed), kSeqSteps));
            const int idx = (int) (((local % len) + len) % len);
            p.velocity[track][idx].store (std::max<uint8_t> (1, velocity), std::memory_order_relaxed);
            if (lastFired == kNone || n > lastFired)
                skipStep[(size_t) track] = n;
            return true;
        }

        void allKeysUp() noexcept
        {
            numHeld = 0;
            dropPatternHits();
            publish();
        }

        /** Slot heard right now: the newest held key, else (Internal / Both) the selected slot. */
        int playingSlot() const noexcept
        {
            if (numHeld > 0)
                return held[numHeld - 1];
            if (freeRun ? freeRunSelected : (source != SourceMidi && ! keysTookOver))
                return songMode.load (std::memory_order_relaxed) ? songSlot : selectedSlot.load (std::memory_order_relaxed);
            return -1;
        }

        /** Song mode: the list, on/off, and where it is (read by the editor). */
        std::array<std::atomic<int8_t>, kSongLength> song;
        std::atomic<bool> songMode { false };
        std::atomic<int> uiSongPos { -1 };
        std::atomic<bool> songFinished { false };   // set when a song reaches END (the processor stops PLAY)

        /** Live roll: bit per track held down, and the rate (kLiveRollNames, default 1/16). */
        std::atomic<uint32_t> rollHeld { 0 };
        std::atomic<int> rollRate { 5 };

        /** The parameter locks of the hit being fired (valid inside the fire callback). */
        struct StepLocks { uint8_t target[2] {}; uint8_t value[2] {}; };
        const StepLocks& firedLocks() const noexcept { return fired; }

        std::array<Pattern, kPatternSlots> patterns;
        std::atomic<int> selectedSlot { 0 };

        // read by the editor
        std::atomic<int> uiPlayingSlot { -1 };   // -1 when nothing plays (stopped, or MIDI with no key)
        std::atomic<int> uiHeldSlot { -1 };      // newest held trigger key's slot, or -1
        std::array<std::atomic<int>, kSeqTracks> uiStep;   // step each track is on in that slot

    private:
        static constexpr int64_t kNone = std::numeric_limits<int64_t>::min();
        static constexpr double kStep = 0.25;            // a 16th note, in quarter notes
        static constexpr double kSlack = 1.0e-3;         // samples
        static constexpr int kPulses = 24;               // firmware: 24 pulses per step
        static constexpr int kMaxPending = 32;           // scheduled hits per track

        static double stepTime (int64_t n, int shuffle) noexcept
        {
            double t = (double) n * kStep;
            if ((n & 1) != 0)
                t += (shuffle / 127.0) * (16.0 / 24.0) * kStep;   // firmware: shuffle x 16 of 24 pulses
            return t;
        }

        /** Song position (quarter notes) at a sample of the current block, after any loop wrap. */
        double ppqAt (double sample) const noexcept
        {
            if (wrapSample >= 0.0 && sample >= wrapSample)
                return transport.loopStart + (sample - wrapSample) * transport.ppqPerSample;
            if (sample <= 0.0)
                return blockStartPpq;
            return transport.ppq + sample * transport.ppqPerSample;
        }

        template <typename Fire>
        void scan (double a, double b, Fire& fire) noexcept
        {
            if (b <= a)
                return;
            // run() never passes a range that straddles the loop wrap
            const double qa = ppqAt (a);
            const double qb = (wrapSample >= 0.0 && b <= wrapSample) ? transport.ppq + b * transport.ppqPerSample
                                                                     : ppqAt (b);
            if (qb <= qa)
                return;


            // decide by sample position (rounded with a little slack), not by comparing positions in
            // quarter notes, so float rounding can't push a step one sample early or across a block edge;
            // lastFired stops a step that was already played from playing twice
            const double early = 0.5;      // a step up to half a sample before the range still counts
                                           // (hosts round their start position)
            const int64_t first = (int64_t) std::floor (qa / kStep) - 1;
            const int64_t last = (int64_t) std::floor (qb / kStep) + 1;
            for (int64_t n = first; n <= last; ++n)
            {
                if (lastFired != kNone && n <= lastFired)
                    continue;
                // steps begin on the straight 16th; swung tracks' hits are scheduled later (per track)
                const double x = a + (stepTime (n, 0) - qa) / transport.ppqPerSample;
                if (x < a - early || x >= b - kSlack)
                    continue;
                flush (a, qa, std::max (a, x), fire);     // rolls / shifted hits before this step
                playStep (n);
                flush (a, qa, std::max (a, x) + kSlack, fire);   // the step itself
            }
            flush (a, qa, b - kSlack, fire);
        }

        /** The slot that plays absolute step n (song mode aware; a held key wins) and the step within
            it. slot is -1 if nothing plays. */
        int64_t resolve (int64_t n, int& slot) const noexcept
        {
            slot = playingSlotBase();
            if (slot == kSongSlot)
            {
                int64_t local = 0;
                const int pos = songEntryAt (n, local);
                slot = pos >= 0 ? (int) song[(size_t) pos].load (std::memory_order_relaxed) : -1;
                return local;
            }
            return n;
        }

        static constexpr int kSongSlot = -100;

        /** Like playingSlot(), but kSongSlot when the song decides. */
        int playingSlotBase() const noexcept
        {
            if (numHeld > 0)
                return held[numHeld - 1];
            if (freeRun ? freeRunSelected : (source != SourceMidi && ! keysTookOver))
                return songMode.load (std::memory_order_relaxed) ? kSongSlot : selectedSlot.load (std::memory_order_relaxed);
            return -1;
        }

        /** Fires the scheduled hits (all tracks, in time order) that fall before sample `limit`.
            a / qa: a sample of this block and its song position, to place hits. */
        template <typename Fire>
        void flush (double a, double qa, double limit, Fire& fire) noexcept
        {
            for (;;)
            {
                int bt = -1, bi = -1;
                double bq = 0.0;
                for (int t = 0; t < kSeqTracks; ++t)
                    for (int i = 0; i < numPending[(size_t) t]; ++i)
                        if (bt < 0 || pending[(size_t) t][(size_t) i].ppq < bq)
                        {
                            bt = t; bi = i;
                            bq = pending[(size_t) t][(size_t) i].ppq;
                        }
                if (bt < 0)
                    return;
                const double x = a + (bq - qa) / transport.ppqPerSample;
                if (x >= limit)
                    return;
                const uint8_t vel = pending[(size_t) bt][(size_t) bi].velocity;
                fired = pending[(size_t) bt][(size_t) bi].locks;
                const bool ignoresMute = pending[(size_t) bt][(size_t) bi].liveRoll;
                auto& list = pending[(size_t) bt];
                list[(size_t) bi] = list[(size_t) (numPending[(size_t) bt] - 1)];
                --numPending[(size_t) bt];
                if (((mutes >> bt) & 1u) && ! ignoresMute)
                    continue;
                const int sample = std::max (lastFireSample, std::max ((int) a, (int) std::floor (x + kSlack)));
                lastFireSample = sample;
                fire (sample, bt, vel);
            }
        }

        /** Puts a hit on a track's list; a hit already on that pulse is replaced (the later step wins). */
        void schedule (int t, double q, uint8_t vel, const StepLocks& locks, bool liveRoll = false) noexcept
        {
            auto& list = pending[(size_t) t];
            const double tol = kStep / (2.0 * kPulses);
            for (int i = 0; i < numPending[(size_t) t]; ++i)
                if (std::abs (list[(size_t) i].ppq - q) < tol)
                {
                    list[(size_t) i].velocity = vel;
                    list[(size_t) i].locks = locks;
                    list[(size_t) i].liveRoll = list[(size_t) i].liveRoll || liveRoll;
                    return;
                }
            if (numPending[(size_t) t] < kMaxPending)
                list[(size_t) (numPending[(size_t) t]++)] = { q, vel, locks, liveRoll };
        }

        /** Schedules a step's hits. part < 0: only the ones shifted before the step (looked at one step
            early), part > 0: only the rest, 0: all (shift before the step clamped to the step). Hits
            are never placed before `notBefore`. */
        void scheduleStep (int t, const Pattern& p, int idx, int64_t n, int shuffle, int part, double notBefore) noexcept
        {
            const uint8_t vel = p.velocity[t][idx].load (std::memory_order_relaxed);
            const int rollSetting = std::min ((int) p.roll[t][idx].load (std::memory_order_relaxed), kRollOptions - 1);
            const int hits = kRollHits[rollSetting];
            const int sh = std::max (-kMaxShift, std::min (kMaxShift, (int) p.shift[t][idx].load (std::memory_order_relaxed)));
            const double start = stepTime (n, shuffle);
            StepLocks locks;
            for (int k = 0; k < 2; ++k)
            {
                locks.target[k] = p.lockTarget[t][idx][k].load (std::memory_order_relaxed);
                locks.value[k] = p.lockValue[t][idx][k].load (std::memory_order_relaxed);
            }
            for (int h = 0; h < hits; ++h)
            {
                const int pulse = h * (kPulses / hits) + 3 * sh;   // firmware: shift x 3 pulses
                if (part < 0 && pulse >= 0) continue;
                if (part > 0 && pulse < 0) continue;
                const double q = (part == 0 && pulse < 0) ? start : start + (double) pulse * (kStep / kPulses);
                schedule (t, std::max (q, notBefore), vel, locks);
            }
        }

        bool decide (const Pattern& p, int t, int idx) noexcept
        {
            if (p.velocity[t][idx].load (std::memory_order_relaxed) == 0)
                return false;
            const int prob = p.probability[t][idx].load (std::memory_order_relaxed);
            return prob >= 100 || (int) (nextRandom() % 100u) + 1 <= prob;
        }

        void clearPending() noexcept
        {
            numPending.fill (0);
            lookaheadStep.fill (kNone);
        }


        /** Drops the hits a pattern already scheduled (swung, rolled or shifted hits still to come). Live-roll

            hits stay: they belong to the roll buttons, not the pattern. */

        void dropPatternHits() noexcept

        {

            for (int t = 0; t < kSeqTracks; ++t)

            {

                auto& list = pending[(size_t) t];

                int w = 0;

                for (int i = 0; i < numPending[(size_t) t]; ++i)

                    if (list[(size_t) i].liveRoll)

                        list[(size_t) (w++)] = list[(size_t) i];

                numPending[(size_t) t] = w;

            }

            lookaheadStep.fill (kNone);

        }

        /** Step n begins: schedules its hits (and the early-shifted hits of step n + 1). */
        void playStep (int64_t n) noexcept
        {
            lastFired = n;
            int slot = -1;
            const int64_t local = resolve (n, slot);
            if (playingSlotBase() == kSongSlot)
            {
                int64_t dummy = 0;
                const int pos = songEntryAt (n, dummy);
                uiSongPos.store (pos, std::memory_order_relaxed);
                if (pos < 0 && n >= 0)
                    songFinished.store (true, std::memory_order_relaxed);
                songSlot = slot;
            }
            lastFiredPlayed = slot >= 0;
            if (slot < 0)
                return;

            auto& p = patterns[(size_t) slot];
            const int patternShuffle = p.shuffle.load (std::memory_order_relaxed);
            const double now = stepTime (n, 0);

            // the next step may be in another song entry
            int nextSlot = -1;
            const int64_t nextLocal = resolve (n + 1, nextSlot);
            auto& np = patterns[(size_t) (nextSlot >= 0 ? nextSlot : slot)];

            for (int t = 0; t < kSeqTracks; ++t)
            {
                const int len = std::max (1, std::min ((int) p.length[t].load (std::memory_order_relaxed), kSeqSteps));
                const int idx = (int) (((local % len) + len) % len);
                stepIndex[t] = idx;
                const int shuffle = p.swing[t].load (std::memory_order_relaxed) ? patternShuffle : 0;

                // this step: its early part was scheduled one step ago (if it was looked at)
                const bool lookedAt = lookaheadStep[(size_t) t] == n;
                lookaheadStep[(size_t) t] = kNone;
                const bool plays = lookedAt ? lookaheadPlays[(size_t) t] : decide (p, t, idx);
                if (skipStep[(size_t) t] == n)
                    skipStep[(size_t) t] = kNone;   // just recorded live: already heard
                else if (plays && ! ((mutes >> t) & 1u))
                    scheduleStep (t, p, idx, n, shuffle, lookedAt ? 1 : 0, now);

                // live roll held on this track: hits on the grid at the roll rate
                if ((rollHeld.load (std::memory_order_relaxed) >> t) & 1u)
                {
                    const int rate = std::clamp (rollRate.load (std::memory_order_relaxed), 0, kLiveRollRates - 1);
                    if (rate > 0)
                    {
                        const int every = rate <= 5 ? (16 >> (rate - 1)) : 1;      // steps between hits
                        const int perStep = rate <= 5 ? 1 : (rate == 6 ? 2 : 4);   // hits inside a step
                        if (((n % every) + every) % every == 0)
                        {
                            StepLocks locks;
                            for (int k = 0; k < 2; ++k)
                            {
                                locks.target[k] = p.lockTarget[t][idx][k].load (std::memory_order_relaxed);
                                locks.value[k] = p.lockValue[t][idx][k].load (std::memory_order_relaxed);
                            }
                            for (int h = 0; h < perStep; ++h)
                                schedule (t, now + h * (kStep / perStep), 100, locks, true);   // plays even when muted
                        }
                    }
                }

                // next step shifted early: its first hits fall inside this step
                const int nlen = std::max (1, std::min ((int) np.length[t].load (std::memory_order_relaxed), kSeqSteps));
                const int nextIdx = (int) (((nextLocal % nlen) + nlen) % nlen);
                if (nextSlot >= 0 && np.velocity[t][nextIdx].load (std::memory_order_relaxed) != 0
                    && np.shift[t][nextIdx].load (std::memory_order_relaxed) < 0)
                {
                    lookaheadStep[(size_t) t] = n + 1;
                    lookaheadPlays[(size_t) t] = decide (np, t, nextIdx);
                    if (lookaheadPlays[(size_t) t] && ! ((mutes >> t) & 1u))
                        scheduleStep (t, np, nextIdx, n + 1,
                                      np.swing[t].load (std::memory_order_relaxed) ? np.shuffle.load (std::memory_order_relaxed) : 0,
                                      -1, now);
                }
            }
            stepSlot = slot;
        }

        void stop() noexcept
        {
            numHeld = 0;   // stopping the DAW ends pattern play
            keysTookOver = false;   // the next DAW run starts with the selected slot again (Internal / Both)
            lastFired = kNone;
            lastFiredPlayed = false;
            stepSlot = -1;
            clearPending();
            songSlot = song[0].load (std::memory_order_relaxed);
            uiSongPos.store (-1, std::memory_order_relaxed);
        }

        void removeHeld (int slot) noexcept
        {
            int w = 0;
            for (int i = 0; i < numHeld; ++i)
                if (held[i] != slot)
                    held[w++] = held[i];
            numHeld = w;
        }

        void publish() noexcept
        {
            const int playing = wasPlaying ? playingSlot() : -1;
            uiPlayingSlot.store (playing, std::memory_order_relaxed);
            uiHeldSlot.store (numHeld > 0 ? held[numHeld - 1] : -1, std::memory_order_relaxed);
            for (int t = 0; t < kSeqTracks; ++t)
                uiStep[(size_t) t].store (playing >= 0 && playing == stepSlot ? stepIndex[t] : -1,
                                          std::memory_order_relaxed);
        }

        uint32_t nextRandom() noexcept
        {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            return rng;
        }

        Source source = SourceBoth;
        bool freeRun = false, freeRunSelected = false;
        uint32_t mutes = 0;
        Transport transport;
        int blockSamples = 0;
        bool wasPlaying = false;
        double expectedPpq = 0.0;
        double blockStartPpq = 0.0;
        double wrapSample = -1.0;
        int64_t lastFired = kNone;
        bool lastFiredPlayed = false;
        bool keysTookOver = false;   // a trigger key was used since the DAW started: no auto-play of the selected slot
        std::array<int, kPatternSlots> held {};
        int numHeld = 0;
        std::array<int, kSeqTracks> stepIndex {};
        std::array<int64_t, kSeqTracks> skipStep { kNone, kNone, kNone, kNone, kNone, kNone, kNone };
        int stepSlot = -1;
        uint32_t rng = 0x2545F491u;

        struct Hit { double ppq; uint8_t velocity; StepLocks locks; bool liveRoll = false; };
        StepLocks fired;
        std::array<std::array<Hit, kMaxPending>, kSeqTracks> pending {};
        std::array<int, kSeqTracks> numPending {};
        std::array<int64_t, kSeqTracks> lookaheadStep { kNone, kNone, kNone, kNone, kNone, kNone, kNone };
        std::array<bool, kSeqTracks> lookaheadPlays {};
        int lastFireSample = 0;
        int songSlot = 0;          // song mode: slot of the entry playing
    };
}
