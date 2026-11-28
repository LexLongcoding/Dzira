#!/bin/bash
# Builds, tests and packages Dzira for Linux (x86-64): VST3 + standalone in Dzira-Linux.tar.gz.
# Run on Linux (or WSL) from a checkout of the project:  bash tools/make_linux.sh [output folder]
# Needs: build-essential cmake git pkg-config libasound2-dev libjack-jackd2-dev libfreetype6-dev
#        libfontconfig1-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev
#        libgl1-mesa-dev
# Optional: JUCE_SRC=<folder with JUCE 8.0.17-security> skips the download.
set -e
OUT="${1:-$PWD}"
cd "$(dirname "$0")/.."

EXTRA=()
[ -n "$JUCE_SRC" ] && EXTRA+=("-DFETCHCONTENT_SOURCE_DIR_JUCE=$JUCE_SRC")
cmake -B build-linux -DCMAKE_BUILD_TYPE=Release "${EXTRA[@]}"
cmake --build build-linux -j"$(nproc)"

for t in seqtest learntest lfotest kittest; do
    ./build-linux/elixir_$t | tail -1 | grep -q "ALL PASS" || { echo "elixir_$t failed"; exit 1; }
done
echo "tests: all pass"

REL=build-linux/Elixir_artefacts/Release
STAGE=$(mktemp -d)
mkdir -p "$STAGE/Dzira-Linux"
cp -r "$REL/VST3/Dzira.vst3" "$STAGE/Dzira-Linux/"
cp "$REL/Standalone/Dzira" "$STAGE/Dzira-Linux/"
cp LICENSE "$STAGE/Dzira-Linux/LICENSE.txt"
if [ -f docs/manual/Dzira-Manual.pdf ]; then cp docs/manual/Dzira-Manual.pdf "$STAGE/Dzira-Linux/"; fi
cat > "$STAGE/Dzira-Linux/INSTALL.txt" <<'TXT'
Dzira - drum synthesizer for Linux (x86-64): VST3 plugin + standalone app.

Install the plugin (for your user):
    mkdir -p ~/.vst3 && cp -r Dzira.vst3 ~/.vst3/
or for everyone:
    sudo cp -r Dzira.vst3 /usr/lib/vst3/
Then rescan plugins in your DAW (Bitwig, Reaper, Ardour, ...).

Standalone app: ./Dzira  (uses ALSA or JACK).
Needs the usual desktop libraries (ALSA, X11, FreeType, fontconfig, OpenGL), present on any desktop Linux.
Built on Ubuntu 22.04 (glibc 2.35): works on that and newer distributions.

Dzira is free software under the GNU GPL v3 (LICENSE.txt). Its sound engine is a port of the open-source
LXR-02 drum machine firmware by Erica Synths / Sonic Potions. Dzira is not affiliated with or endorsed by
Erica Synths.
TXT
tar -C "$STAGE" -czf "$OUT/Dzira-Linux.tar.gz" Dzira-Linux
rm -rf "$STAGE"
echo "made $OUT/Dzira-Linux.tar.gz"
