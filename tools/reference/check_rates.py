"""Check the port sounds the same at DAW sample rates as at the firmware's 44,140 Hz.

    python tools/reference/check_rates.py build/compare 44100 48000 96000

For each case, compares <case>.port<rate>.raw with <case>.port.raw in 10 ms windows:
loudness over time (dB) and pitch, estimated from zero crossings (cents).
"""
import array
import math
import pathlib
import statistics
import sys

BASE_RATE = 44140
WINDOW_S = 0.010
SECONDS = 0.6          # compare the first 0.6 s after the hit


def load(path):
    """Left channel of a raw 16-bit stereo file."""
    a = array.array("h")
    a.frombytes(path.read_bytes())
    return a[0::2]


def windows(data, rate):
    n = int(rate * WINDOW_S)
    out = []
    for w in range(int(SECONDS / WINDOW_S)):
        seg = data[w * n : (w + 1) * n]
        if len(seg) < n:
            break
        rms = math.sqrt(sum(x * x for x in seg) / n)
        zc = sum(1 for i in range(1, n) if (seg[i - 1] < 0) != (seg[i] < 0))
        out.append((rms, zc / WINDOW_S))   # crossings per second
    return out


def main():
    folder = pathlib.Path(sys.argv[1])
    rates = sys.argv[2:] or ["44100", "48000", "96000"]
    print(f"{'case':18s} " + "  ".join(f"{r + ' Hz':>22s}" for r in rates))
    print(f"{'':18s} " + "  ".join(f"{'level dB / pitch ct':>22s}" for _ in rates))

    worst_level, worst_pitch = 0.0, 0.0
    for base_path in sorted(folder.glob("*.port.raw")):
        name = base_path.name[: -len(".port.raw")]
        base = windows(load(base_path), BASE_RATE)
        peak = max(r for r, _ in base) or 1.0
        cells = []
        for rate in rates:
            other = windows(load(folder / f"{name}.port{rate}.raw"), int(rate))
            level, cents = [], []
            for (r1, z1), (r2, z2) in zip(base, other):
                if r1 > peak * 0.05 and r2 > 0:          # ignore the quiet tail
                    level.append(abs(20 * math.log10(r2 / r1)))
                    if z1 > 0 and z2 > 0:
                        cents.append(1200 * math.log2(z2 / z1))
            lvl = max(level) if level else 0.0
            ct = statistics.median(cents) if cents else 0.0
            if "noise" not in name:
                worst_level, worst_pitch = max(worst_level, lvl), max(worst_pitch, abs(ct))
            cells.append(f"{lvl:9.2f} / {ct:+8.1f}")
        print(f"{name:18s} " + "  ".join(f"{c:>22s}" for c in cells))

    print(f"\nWorst (excluding noise): level {worst_level:.2f} dB, pitch {worst_pitch:.1f} cents")


if __name__ == "__main__":
    main()
