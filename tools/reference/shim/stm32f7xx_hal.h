/* Stand-in for the STM32 HAL so the LXR-02 firmware's sound code compiles on a PC with GCC.
 * Only what the Drum voice needs. Part of Elixir's reference renderer (GPL-3.0). */
#ifndef ELIXIR_SHIM_STM32F7XX_HAL_H
#define ELIXIR_SHIM_STM32F7XX_HAL_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

#define I2S_AUDIOFREQ_44K 44100u
#define __fp16 _Float16   /* ARM half float; only used by reverb buffers */

/* ARM DSP intrinsics, emulated */
static inline int32_t shim_sat16 (int32_t v) { return v > 32767 ? 32767 : (v < -32768 ? -32768 : v); }

static inline int32_t __SSAT (int32_t v, int bits)
{
    const int32_t hi = (1 << (bits - 1)) - 1, lo = -(1 << (bits - 1));
    return v > hi ? hi : (v < lo ? lo : v);
}

static inline uint32_t __QADD16 (uint32_t a, uint32_t b)
{
    const int32_t lo = shim_sat16 ((int16_t) (a & 0xffff) + (int16_t) (b & 0xffff));
    const int32_t hi = shim_sat16 ((int16_t) (a >> 16) + (int16_t) (b >> 16));
    return ((uint32_t) hi << 16) | ((uint32_t) lo & 0xffff);
}

static inline uint32_t __QSUB16 (uint32_t a, uint32_t b)
{
    const int32_t lo = shim_sat16 ((int16_t) (a & 0xffff) - (int16_t) (b & 0xffff));
    const int32_t hi = shim_sat16 ((int16_t) (a >> 16) - (int16_t) (b >> 16));
    return ((uint32_t) hi << 16) | ((uint32_t) lo & 0xffff);
}

static inline uint32_t __PKHBT (uint32_t a, uint32_t b, int shift)
{
    return (a & 0xffffu) | ((b << shift) & 0xffff0000u);
}

static inline uint32_t __CLZ (uint32_t v) { return v ? (uint32_t) __builtin_clz (v) : 32u; }

/* Types referenced by code the Drum voice doesn't call (calcNoise, the RNG handle). */
typedef struct { int unused; } RNG_HandleTypeDef;
typedef union { struct { uint32_t reserved : 28; uint32_t V : 1, C : 1, Z : 1, N : 1; } b; uint32_t w; } APSR_Type;
static inline uint32_t __get_APSR (void) { return 0; }

#endif
