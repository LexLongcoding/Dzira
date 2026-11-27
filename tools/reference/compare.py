"""Compare Elixir's port against the original firmware code, case by case.

    python tools/reference/compare.py build/compare

Reads <case>.ref.raw (firmware) and <case>.port.raw (Elixir), both 16-bit stereo at 44,140 Hz,
and prints how close they are. Also writes <case>.ref.wav / .port.wav so you can listen.
"""
import array
import math
import pathlib
import sys
import wave

RATE = 44140


def load(path: pathlib.Path) -> array.array:
    a = array.array("h")
    a.frombytes(path.read_bytes())
    return a


def write_wav(path: pathlib.Path, data: array.array) -> None:
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(data.tobytes())


def main() -> None:
    folder = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "build/compare")
    refs = sorted(folder.glob("*.ref.raw"))
    if not refs:
        raise SystemExit(f"no *.ref.raw files in {folder}")

    print(f"{'case':18s} {'peak':>6s} {'max diff':>9s} {'diff samples':>13s} {'error vs signal':>16s}  result")
    failures = 0
    for ref_path in refs:
        name = ref_path.name[: -len(".ref.raw")]
        port_path = folder / f"{name}.port.raw"
        if not port_path.exists():
            print(f"{name:18s} missing port output")
            failures += 1
            continue

        ref, port = load(ref_path), load(port_path)
        n = min(len(ref), len(port))
        diffs = [abs(ref[i] - port[i]) for i in range(n)]
        max_diff = max(diffs)
        differing = sum(1 for d in diffs if d)
        sig = math.sqrt(sum(x * x for x in ref[:n]) / n) or 1.0
        err = math.sqrt(sum(d * d for d in diffs) / n)
        db = -200.0 if err == 0 else 20 * math.log10(err / sig)
        peak = max(abs(x) for x in ref[:n])

        if max_diff == 0:
            result = "identical"
        elif db < -80:
            result = "matches (rounding only)"
        else:
            result = "DIFFERENT"
            failures += 1

        print(f"{name:18s} {peak:6d} {max_diff:9d} {differing:13d} {db:13.1f} dB  {result}")
        write_wav(folder / f"{name}.ref.wav", ref)
        write_wav(folder / f"{name}.port.wav", port)

    print(f"\n{len(refs) - failures} of {len(refs)} cases match.")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
