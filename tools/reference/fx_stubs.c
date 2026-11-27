/* Stubs the FX reference needs: the chip's random number generator (same xorshift as Elixir's
 * fw::Rng and lxr_reference.c) and the detune helper from MidiParser.c (not used by the FX). */
#include <stdint.h>
static uint32_t rngState = 0x12345678u;
uint32_t GetRngValue (void)
{
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return rngState;
}
float midiParser_calcDetune (uint8_t value) { (void) value; return 1.0f; }
