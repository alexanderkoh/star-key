"""Compare tools/entropy/sp800_90b.py with NIST's reference results.

    python3 tools/entropy/check_90b.py <NIST clone> [name ...]

<NIST clone> is a checkout of github.com/usnistgov/SP800-90B_EntropyAssessment
(it is not vendored here). Its cpp/selftest/refdata/*.res files are ea_non_iid
-vv runs over the sample files in bin/. Each value printed there, the
intermediate ones too, is compared with ours. The names default to the three
10,000-sample files; the 1,000,000-sample ones work but take a long time in
pure Python.
"""
import math
import re
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sp800_90b as e  # noqa: E402

TOL = 1e-9   # relative; NIST's own self-test allows 1e-10 between builds of its tool


def parse(path):
    vals = {}
    for line in Path(path).read_text().splitlines():
        m = re.match(r"(.+ Estimate): (.+?) = (\S+)$", line)
        if m:
            vals[m.group(1), m.group(2)] = float(m.group(3))
            continue
        m = re.match(r"(.+ Estimate): P_local can't change the result\.", line)
        if m:
            vals[m.group(1), "P_local"] = None
            continue
        m = re.match(r"(H_bitstring|H_original|Assessed min entropy)\s*[=:]\s*(\S+)", line)
        if m:
            vals["total", m.group(1)] = float(m.group(2))
    return vals


def main():
    root = Path(sys.argv[1])
    names = sys.argv[2:] or ["rand1_short", "rand4_short", "rand8_short"]
    worst_all, bad = 0.0, 0
    for name in names:
        ref = parse(root / "cpp/selftest/refdata" / f"{name}.res")
        data = list((root / "bin" / f"{name}.bin").read_bytes())
        ours = {}

        def say(label, est, key, val):
            ours[f"{label} {est}", key] = val

        t0 = time.time()
        r = e.assess(data, None, say)
        ours["total", "H_original"] = r["H_original"]
        ours["total", "Assessed min entropy"] = r["assessed"]
        if "H_bitstring" in r:
            ours["total", "H_bitstring"] = r["H_bitstring"]
        worst, missing = 0.0, []
        for key, want in ref.items():
            if key not in ours:
                missing.append(key)
                continue
            got = ours[key]
            if want is None or got is None:
                if want is not got:
                    print(f"  MISMATCH {name} {key}: NIST {want}, ours {got}")
                    bad += 1
                continue
            d = abs(got - want) / max(abs(want), abs(got)) if max(abs(want), abs(got)) else 0.0
            worst = max(worst, d)
            if d > TOL:
                print(f"  MISMATCH {name} {key}: NIST {want!r}, ours {got!r} (relative {d:.2e})")
                bad += 1
        for key in missing:
            print(f"  not produced by ours: {name} {key}")
            bad += 1
        worst_all = max(worst_all, worst)
        print(f"{name}: {len(ref)} NIST values compared, largest relative difference {worst:.1e}; "
              f"assessed {r['assessed']:.6f} bits a symbol ({time.time() - t0:.0f} s)")
    print(f"{'ALL MATCH' if not bad else f'{bad} MISMATCHES'} (tolerance {TOL:g} relative)")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
