"""Compare the FX bus port with the firmware reference (see README.md).

    python tools/reference/compare_fx.py build/fxcompare
"""
import array
import math
import pathlib
import sys

d = pathlib.Path(sys.argv[1])
ok = 0
total = 0
for ref in sorted(d.glob("*_fx_ref.raw")):
    name = ref.name[: -len("_fx_ref.raw")]
    port = d / (name + "_fx_port.raw")
    a = array.array("h", ref.read_bytes())
    b = array.array("h", port.read_bytes()) if port.exists() else array.array("h")
    total += 1
    if len(a) != len(b):
        print(f"{name:16s} length differs ({len(a)} vs {len(b)})")
        continue
    diffs = [abs(x - y) for x, y in zip(a, b)]
    n = sum(1 for x in diffs if x)
    worst = max(diffs) if diffs else 0
    peak = max(1, max(abs(x) for x in a))
    err = math.sqrt(sum(x * x for x in diffs) / len(diffs)) if diffs else 0.0
    rel = 20 * math.log10(err / peak) if err > 0 else -200.0
    verdict = "identical" if worst == 0 else ("matches (rounding only)" if worst <= 2 else ("close" if rel < -60 else "DIFFERENT"))
    if worst <= 2 or rel < -60:
        ok += 1
    print(f"{name:16s} peak {peak:6d}  differing {n:7d}  worst {worst:6d}  error {rel:7.1f} dB  {verdict}")
print(f"\n{ok} of {total} fx cases match.")
