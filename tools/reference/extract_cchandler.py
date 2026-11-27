"""Copy midiParser_ccHandler() (the firmware's knob-value -> DSP conversion) out of MidiParser.c.

MidiParser.c as a whole depends on the menu, UART, USB and sequencer code, so the reference
renderer compiles just these functions, unchanged, with stand-ins for the rest (shim/harness_stubs.h).

    python tools/reference/extract_cchandler.py <output.c>
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / "third_party/lxr02-firmware/Core/Src/Soundengine/MIDI/MidiParser.c"


def extract_function(text: str, signature_regex: str) -> str:
    m = re.search(signature_regex, text)
    if not m:
        raise SystemExit(f"not found: {signature_regex}")
    start = m.start()
    brace = text.index("{", m.end() - 1)
    depth = 0
    for i in range(brace, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[start : i + 1]
    raise SystemExit("unbalanced braces")


def main() -> None:
    text = SRC.read_text(encoding="utf-8", errors="replace")
    funcs = [
        extract_function(text, r"static inline float calcPitchModAmount\s*\([^)]*\)\s*\{"),
        extract_function(text, r"static void midiParser_nrpnHandler\s*\([^)]*\)\s*\{"),
        extract_function(text, r"void midiParser_ccHandler\s*\([^)]*\)\s*\{"),
    ]
    out = pathlib.Path(sys.argv[1])
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(
        "/* Extracted unchanged from LXR-02 firmware MidiParser.c (GPL-3.0-only,\n"
        " * Copyright (C) 2012-2026 Erica Synths) by tools/reference/extract_cchandler.py. */\n"
        '#include "harness_stubs.h"\n'
        "static uint16_t midiParser_activeNrpnNumber = 0;\n"
        "uint8_t midiParser_originalCcValues[0xff];\n"
        "void midiParser_ccHandler(MidiMsg msg, uint8_t updateOriginalValue, uint8_t isFloatModulator, float v);\n\n"
        + "\n\n".join(funcs) + "\n",
        encoding="utf-8",
    )
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
