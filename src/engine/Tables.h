// Lookup tables copied from the LXR-02 firmware (GPL-3.0-only),
// Copyright (C) 2012-2026 Erica Synths. Regenerate with tools/extract_firmware_tables.py.
#pragma once

#include <cstdint>

namespace elixir::tables
{
    constexpr int kSineSize = 4096;              // TABLESIZE
    constexpr int kWaveBands = 11;               // band-limited tables, one per octave
    constexpr int kWaveSize = 1024;
    constexpr int kNumTransients = 12;           // NUM_TRANSIENTS
    constexpr int kTransientLength = 2205;       // TRANSIENT_SAMPLE_LENGTH

    extern const int16_t sine[kSineSize + 1];
    extern const int16_t saw[kWaveBands][kWaveSize];
    extern const int16_t rec[kWaveBands][kWaveSize];
    extern const int16_t tri[kWaveBands][kWaveSize];

    /** Signed 8-bit PCM, stored as raw bytes. Read with transientSample(). */
    extern const uint8_t transientRaw[kNumTransients][kTransientLength];
    inline int8_t transientSample (int wave, int index) noexcept
    {
        return (int8_t) transientRaw[wave][index];
    }

    extern const float midiNoteFrequencies[128];
}
