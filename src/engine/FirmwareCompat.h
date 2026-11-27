// Helpers that reproduce how the LXR-02's ARM Cortex-M7 does arithmetic, so the port matches
// the hardware rather than the PC. Ported from the LXR-02 firmware (GPL-3.0-only),
// Copyright (C) 2012-2026 Erica Synths. See docs/firmware-map.md.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace elixir::fw
{
    /** The firmware's real sample rate (REAL_FS in config.h). */
    constexpr float kFirmwareRate = 44140.0f;

    /** Samples per firmware audio block (OUTPUT_DMA_SIZE). Envelopes and LFOs tick once per block. */
    constexpr int kBlockSize = 64;

    /** The firmware's MIDI note that plays a voice at its tuned pitch (SEQ_DEFAULT_NOTE). */
    constexpr uint8_t kDefaultNote = 60;

    /** Saturate to 16 bits (__SSAT(x, 16)). */
    inline int16_t sat16 (int32_t v) noexcept { return (int16_t) std::clamp (v, -32768, 32767); }

    /** Saturating 16-bit add / subtract (__QADD16 / __QSUB16 on one lane). */
    inline int16_t qadd16 (int16_t a, int16_t b) noexcept { return sat16 ((int32_t) a + b); }
    inline int16_t qsub16 (int16_t a, int16_t b) noexcept { return sat16 ((int32_t) a - b); }

   #if ELIXIR_EMULATE_X86_CASTS
    // Comparison builds only (tools/render): convert like GCC on x86-64, so the port can be
    // checked sample-by-sample against the firmware code compiled on a PC.
    inline uint32_t toU32 (double x) noexcept
    {
        if (x != x || x >= 9.2233720368547758e18 || x < -9.2233720368547758e18) return 0u;
        return (uint32_t) (int64_t) x;
    }

    inline int32_t toI32 (double x) noexcept
    {
        if (x != x || x >= 2147483648.0 || x < -2147483648.0) return (int32_t) 0x80000000u;
        return (int32_t) x;
    }
   #else
    /** float -> uint32 as ARM VCVT does it: truncate, saturate, negative and NaN give 0.
        (On a PC this cast would wrap around instead, which changes the FM sound.) */
    inline uint32_t toU32 (double x) noexcept
    {
        if (! (x > 0.0)) return 0u;
        if (x >= 4294967295.0) return 0xffffffffu;
        return (uint32_t) x;
    }

    /** float -> int32 as ARM VCVT does it: truncate, saturate, NaN gives 0. */
    inline int32_t toI32 (double x) noexcept
    {
        if (x != x) return 0;
        if (x >= 2147483647.0) return 2147483647;
        if (x <= -2147483648.0) return (int32_t) -2147483647 - 1;
        return (int32_t) x;
    }
   #endif

    /** float -> int16_t store: VCVT to int32, then the low 16 bits are kept (wraps, doesn't clip). */
    inline int16_t toI16 (double x) noexcept { return (int16_t) toI32 (x); }

    /** Count leading zeros like ARM's CLZ (CLZ(0) == 32). */
    inline int clz32 (uint32_t v) noexcept
    {
        if (v == 0) return 32;
        int n = 0;
        while ((v & 0x80000000u) == 0) { v <<= 1; ++n; }
        return n;
    }

    /** fmaf (a * b + c, rounded once) done exactly. The ARM chip has a fused multiply-add and GCC's
        fmaf is correctly rounded; Microsoft's runtime may round twice, which differs by one step now
        and then. a * b is exact in double; the sum's rounding error is recovered (TwoSum) to settle
        halfway cases correctly. */
    inline float fmaExact (float a, float b, float c) noexcept
    {
        const double p = (double) a * (double) b;
        double s = p + (double) c;
        const double bb = s - p;
        const double e = (p - (s - bb)) + ((double) c - bb);
        uint64_t bits;
        std::memcpy (&bits, &s, 8);
        // exactly halfway between two floats (29 dropped bits = 1000...0) but not really: nudge
        if (e != 0.0 && (bits & 0x1fffffffull) == 0x10000000ull)
        {
            bits += ((e > 0.0) == (s > 0.0)) ? 1 : (uint64_t) -1;
            std::memcpy (&s, &bits, 8);
        }
        return (float) s;
    }

    /** One-pole smoother from 1PoleLp.c. calcOnePole() takes a double and uses fmaf. */
    struct OnePole
    {
        float b = 0.0f;
        float r = 0.01f;

        float process (double input) noexcept
        {
            b = fmaExact (r, (float) (input - b), b);
            return b;
        }
    };

    /** A small, real-time-safe stand-in for the chip's hardware random number generator. */
    struct Rng
    {
        uint32_t state = 0x12345678u;

        uint32_t next() noexcept
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return state;
        }
    };
}
