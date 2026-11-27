#!/bin/sh
# Build the FX bus reference: the LXR-02 firmware's FxBus.c and FX/*.c compiled for the PC.
# Needs GCC (MSYS2 ucrt64). Output: build/reference/fx_reference.exe
set -e
cd "$(dirname "$0")/../.."
FW=third_party/lxr02-firmware/Core
SRC=$FW/Src/Soundengine
mkdir -p build/reference
gcc -std=gnu11 -O2 -ffp-contract=off -fno-strict-aliasing -w \
    -Itools/reference/shim -I$FW/Inc \
    tools/reference/fx_reference.c tools/reference/fx_stubs.c \
    $SRC/FxBus.c $SRC/DSPAudio/FX/Distortion.c $SRC/DSPAudio/FX/Ringmod.c $SRC/DSPAudio/FX/Compressor.c \
    $SRC/DSPAudio/FX/Delay.c $SRC/DSPAudio/FX/FxRamBuffer.c \
    $SRC/DSPAudio/Oscillator.c $SRC/DSPAudio/wavetable.c $SRC/DSPAudio/1PoleLp.c $SRC/DSPAudio/Samples.c \
    -lm -o build/reference/fx_reference.exe
echo "built build/reference/fx_reference.exe"
