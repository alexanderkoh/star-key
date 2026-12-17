"""Known-answer checks for tools/entropy/sp800_90b.py, with no outside data.

    python3 tools/entropy/test_90b.py

Each source below has a min-entropy we know exactly. An estimator for a
lower bound may come out under the truth (that is its job), but it must
never come out materially over it. How far under is the standard's design,
not a fault: NIST's own tool assesses its biased-bits reference file at
0.0178 bits against a true 0.0291 (61%), and here the compression and
collision estimates land near half the truth. The floors (40% of the truth)
only show that an estimate is not stuck at zero.

Two sources show why the full non-IID assessment replaced the single MCV
figure: a sticky source and a cycle both look nearly perfect to MCV, and
the other estimators see through them.

The IID track (sp800_90b_iid.py) gets its own sources: independent data it
must accept, and three kinds of dependence it must reject. With fewer
shuffles than the standard's 10,000 for the rejections, to keep this quick:
a statistic that never ranks inside the shuffles fails at any count.

NIST's reference data is checked separately by check_90b.py and
check_90b_iid.py, which need a clone of NIST's tool.
"""
import math
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sp800_90b as e  # noqa: E402
import sp800_90b_iid as iid  # noqa: E402

SLACK = 0.02   # bits a symbol an estimate may exceed the truth by, for rounding


def sticky(n, stay, rng):
    out, b = [], rng.randrange(2)
    for _ in range(n):
        out.append(b)
        if rng.random() >= stay:
            b ^= 1
    return out


def main():
    rng = random.Random(90)
    frame = 32768 / 59.7275
    cases = [
        # name, samples, width, true min-entropy a symbol, lowest acceptable estimate
        ("uniform 8-bit", [rng.randrange(256) for _ in range(8000)], 8, 8.0, 5.0),
        ("biased bits, P(1) = 0.2", [int(rng.random() < 0.2) for _ in range(20000)], 1, -math.log2(0.8),
         0.4 * -math.log2(0.8)),
        ("one symbol only", [7] * 5000, 3, 0.0, 0.0),
        ("sticky bits, P(repeat) = 0.9", sticky(20000, 0.9, rng), 1, -math.log2(0.9), 0.4 * -math.log2(0.9)),
        ("a cycle of 7", [i % 7 for i in range(8000)], 3, 0.0, 0.0),
        # an emulator's frame-locked deltas: whole frames only, so the phase never moves
        ("frame-locked phase", [int(((rng.randrange(1, 40) * frame) % frame) / frame * 16) for _ in range(3000)],
         4, 0.0, 0.0),
    ]
    bad = 0
    for name, s, width, truth, floor in cases:
        r = e.assess(s, width)
        mcv = e.mcv(s)["min entropy"]
        ok = floor - 1e-12 <= r["assessed"] <= truth + SLACK
        bad += not ok
        est = r["estimates"]
        low = min(est, key=lambda k: est[k] * (width if k[0] == "Bitstring" else 1))
        print(f"{'ok  ' if ok else 'FAIL'} {name}: true {truth:.3f}, assessed {r['assessed']:.3f} "
              f"(allowed {floor:.3f} to {truth + SLACK:.3f}; lowest {low[1].replace(' Estimate', '')}); "
              f"MCV alone would say {mcv:.3f}")
    # the point of the full set: MCV alone overstates these two badly
    s = sticky(20000, 0.9, random.Random(7))
    c = [i % 7 for i in range(8000)]
    shown = e.mcv(s)["min entropy"] > 0.9 and e.mcv(c)["min entropy"] > 2.5
    print(f"{'ok  ' if shown else 'FAIL'} MCV alone overstates the sticky source and the cycle "
          f"({e.mcv(s)['min entropy']:.2f} and {e.mcv(c)['min entropy']:.2f} bits)")
    bad += not shown

    # the IID track: accept independent data, reject dependence
    r = random.Random(5)
    planted = [r.randrange(16) for _ in range(2000)]
    planted[1500:1540] = planted[200:240]          # one 40-symbol repeat
    iid_cases = [
        # name, samples, width, should pass, shuffles
        ("independent 4-bit", [r.randrange(16) for _ in range(3000)], 4, True, iid.PERMS),
        ("independent bits", [r.randrange(2) for _ in range(8000)], 1, True, iid.PERMS),
        ("sticky bits, P(repeat) = 0.9", sticky(4000, 0.9, r), 1, False, 300),
        ("a cycle of 7", [i % 7 for i in range(1400)], 3, False, 300),
        ("a planted 40-symbol repeat", planted, 4, False, 300),
    ]
    for name, s, width, want, perms in iid_cases:
        res = iid.assess_iid(s, width, perms=perms, seed=11)
        got = res["pass"]
        h_ok = not got or res["min entropy"] <= width + SLACK
        ok = got == want and h_ok
        bad += not ok
        why = [n for n, _, _, pv in res["chi square"] if pv < 0.001]
        why += ["longest repeat"] if not res["lrs"]["pass"] else []
        why += [iid.TEST_NAMES[j] for j, c in enumerate(res["permutation"]["counts"])
                if not (c[0] + c[1] > 5 and c[1] + c[2] > 5)]
        print(f"{'ok  ' if ok else 'FAIL'} IID track, {name}: "
              + (f"passed, estimate {res['min entropy']:.3f} bits" if got else
                 f"rejected ({', '.join(why[:4])}{', ...' if len(why) > 4 else ''})"))
    print("ENTROPY ESTIMATOR TESTS " + ("PASSED" if not bad else f"FAILED ({bad})"))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
