#!/bin/sh
# Build the reference renderer: the original LXR-02 firmware sound engine, compiled for the PC.
# Needs GCC (MSYS2 ucrt64 on Windows) and Python. Output: build/reference/lxr_reference.exe
set -e
cd "$(dirname "$0")/../.."
FW=third_party/lxr02-firmware/Core
SRC=$FW/Src/Soundengine
mkdir -p build/reference
python tools/reference/extract_cchandler.py build/reference/cchandler.c
gcc -std=gnu11 -O2 -ffp-contract=off -fno-strict-aliasing -w \
    -Itools/reference/shim -I$FW/Inc \
    tools/reference/lxr_reference.c build/reference/cchandler.c \
    $SRC/DSPAudio/DrumVoice.c $SRC/DSPAudio/Snare.c $SRC/DSPAudio/CymbalVoice.c $SRC/DSPAudio/HiHat.c \
    $SRC/DSPAudio/Oscillator.c $SRC/DSPAudio/ResonantFilter.c $SRC/DSPAudio/SlopeEg2.c $SRC/DSPAudio/Decay.c \
    $SRC/DSPAudio/snapEg.c $SRC/DSPAudio/transientGenerator.c $SRC/DSPAudio/transientTables.c \
    $SRC/DSPAudio/distortion.c $SRC/DSPAudio/1PoleLp.c $SRC/DSPAudio/wavetable.c $SRC/DSPAudio/Samples.c \
    $SRC/DSPAudio/lfo.c $SRC/DSPAudio/modulationNode.c $SRC/MIDI/ParameterArray.c \
    -lm -o build/reference/lxr_reference.exe
echo "built build/reference/lxr_reference.exe"
