#!/bin/sh
# Build the reference renderer: the original LXR-02 firmware sound code, compiled for the PC.
# Needs GCC (MSYS2 ucrt64 on Windows). Output: build/reference/lxr_reference.exe
set -e
cd "$(dirname "$0")/../.."
FW=third_party/lxr02-firmware/Core
SRC=$FW/Src/Soundengine/DSPAudio
mkdir -p build/reference
gcc -std=gnu11 -O2 -ffp-contract=off -fno-strict-aliasing -w \
    -Itools/reference/shim -I$FW/Inc \
    tools/reference/lxr_reference.c \
    $SRC/DrumVoice.c $SRC/Oscillator.c $SRC/ResonantFilter.c $SRC/SlopeEg2.c $SRC/Decay.c \
    $SRC/snapEg.c $SRC/transientGenerator.c $SRC/transientTables.c $SRC/distortion.c \
    $SRC/1PoleLp.c $SRC/wavetable.c $SRC/Samples.c \
    -lm -o build/reference/lxr_reference.exe
echo "built build/reference/lxr_reference.exe"
