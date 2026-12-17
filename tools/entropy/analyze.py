"""Statistics of button-timing samples from the ROM's entropy lab.

    python3 tools/entropy/analyze.py build/rom_outputs.json        # harness export
    python3 tools/entropy/analyze.py --qr 'SKEY:...' 'SKEY:...'    # scanned pages (experimental ROM)

A sample is the time between two consecutive joypad state changes, in console
timer ticks (256 T-cycles, 30.5 us at double speed). The lab switches to
double speed itself. Builds up to v0.1.0 did not: their lab ran at whatever
speed HARDWARE INFO had set, so pages taken there after switching to normal
speed need --normal-speed (a tick is then 61 us). This reports structure
in the samples. It does not certify an entropy source, and the console never
shows an entropy figure.

The IID track (section 5, sp800_90b_iid.py) follows: it says whether the
standard's tests find dependence. Its own estimate is MCV alone and is
never used here when the non-IID one is lower.

The estimate printed is NIST SP 800-90B's non-IID assessment (section 6.3,
all ten estimators, tools/entropy/sp800_90b.py, which matches NIST's own
tool on its reference data). It makes no independence assumption, but the
standard still asks for 1,000,000 samples, restart tests and a model of the
noise source; a few hundred samples give an indication only, and estimators
that need more data are listed as skipped. It is computed twice: on the low
byte of each delta, and on the delta's phase within the 59.73 Hz video frame. The second matters: anything that
reads input once per frame (an emulator, a polling loop tied to VBlank)
leaves the sub-frame phase constant, so all the variation in the deltas
comes from how many whole frames passed, which a person controls and an
observer can often guess.
"""
import argparse
import json
import math
import struct
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sp800_90b  # noqa: E402
import sp800_90b_iid  # noqa: E402

IID_SEED = 1                     # the shuffles' seed, so a report can be rerun

TICKS_PER_SEC = 32768            # the lab runs in double speed
FRAME_TICKS = TICKS_PER_SEC / 59.7275


def set_normal_speed():
    """Pages from a v0.1.0 lab that ran at normal speed: 61 us ticks."""
    global TICKS_PER_SEC, FRAME_TICKS
    TICKS_PER_SEC = 16384
    FRAME_TICKS = TICKS_PER_SEC / 59.7275
B45 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:"


def base45_decode(t):
    out = bytearray()
    for i in range(0, len(t), 3):
        v = [B45.index(c) for c in t[i:i + 3]]
        out += sum(x * 45 ** k for k, x in enumerate(v)).to_bytes(2 if len(v) == 3 else 1, "big")
    return bytes(out)


def from_qr_pages(texts):
    """Frame 0x03: session, page, pages, count, count x u16 big-endian."""
    pages = {}
    for t in texts:
        f = base45_decode(t.strip()[5:])
        if not t.strip().startswith("SKEY:") or f[0] != 3:
            raise SystemExit("not an entropy page (frame 0x03)")
        n = f[4]
        pages[(f[1], f[2])] = (f[3], list(struct.unpack(f">{n}H", f[5:5 + 2 * n])))
    sessions = {s for s, _ in pages}
    deltas = []
    for s in sorted(sessions):
        got = sorted(p for (ss, p) in pages if ss == s)
        total = next(v[0] for (ss, _), v in pages.items() if ss == s)
        if got != list(range(total)):
            print(f"note: session {s} has pages {got} of {total}")
        for p in got:
            deltas += pages[(s, p)][1]
    return deltas


def assessment(values, width, name, of):
    """Print the non-IID assessment of one view of the samples."""
    r = sp800_90b.assess(values, width)
    est = r["estimates"]
    limit = min(est, key=lambda k: est[k] * (width if k[0] == "Bitstring" else 1))
    lim_name = f"{limit[0].lower()} {limit[1].replace(' Estimate', '')}"
    print(f"  {name}: {r['assessed']:.2f} bits/sample of {of} (lowest: {lim_name}; "
          f"{len(est)} estimates, {len(r['skipped'])} skipped for too few samples)")
    return r


def iid_line(values, width, name):
    """Print the IID track's verdict on one view (section 5): which tests
    reject independence, and the MCV estimate if none does."""
    r = sp800_90b_iid.assess_iid(values, width, seed=IID_SEED)
    why = [f"chi-square {n}" for n, _, _, pv in r["chi square"] if pv < 0.001]
    why += ["longest repeat"] if not r["lrs"]["pass"] else []
    why += [sp800_90b_iid.TEST_NAMES[j] for j, c in enumerate(r["permutation"]["counts"])
            if not (c[0] + c[1] > 5 and c[1] + c[2] > 5)]
    vacuous = [n for n, _, df, _ in r["chi square"] if df <= 0]
    note = f"; chi-square {', '.join(vacuous)} has no degrees of freedom at this size, so cannot fail" if vacuous else ""
    if r["pass"]:
        print(f"  {name}: no test rejected independence; MCV {r['min entropy']:.2f} bits/sample{note}")
    else:
        print(f"  {name}: NOT IID ({', '.join(why[:5])}{', ...' if len(why) > 5 else ''}){note}")


def report(deltas, source):
    d = [x for x in deltas if x < 0xFFFF]     # 65535 means "65535 or more"
    n = len(d)
    print(f"source: {source}")
    if n < 8:
        print(f"only {n} usable samples: nothing to say")
        return
    s = sorted(d)
    print(f"samples: {n} deltas (of {len(deltas)}; capped ones dropped), "
          f"min {s[0]}, median {s[n // 2]}, max {s[-1]} ticks ({s[n // 2] / TICKS_PER_SEC * 1000:.0f} ms median)")

    phase = [(x % FRAME_TICKS) / FRAME_TICKS for x in d]
    c = sum(math.cos(2 * math.pi * p) for p in phase) / n
    si = sum(math.sin(2 * math.pi * p) for p in phase) / n
    r = math.hypot(c, si)
    rayleigh = math.exp(-n * r * r)          # first-order Rayleigh p-value
    locked = rayleigh < 1e-3
    print(f"frame phase: R = {r:.3f} (0 = spread over the frame, 1 = all at one phase), "
          f"Rayleigh p ~ {rayleigh:.1e} -> {'LOCKED to the video frame' if locked else 'no frame locking detected'}")

    low = [x & 0xFF for x in d]
    common = Counter(low).most_common(1)[0]
    print(f"low byte: {len(set(low))} distinct values; most common 0x{common[0]:02X} x{common[1]}")
    ones = [sum((x >> b) & 1 for x in d) / n for b in range(8)]
    print("bit balance (share of ones, bit 0 first): " + " ".join(f"{v:.2f}" for v in ones))

    print(f"SP 800-90B non-IID assessment (section 6.3; n = {n}, the standard asks 1,000,000; "
          f"no restart test; not a certification):")
    r = assessment(low, 8, "low byte of delta", "8")
    rp = assessment([int(p * 16) for p in phase], 4, "phase in frame   ", "4 (16 bins)")
    skipped = sorted({f"{lab.lower()} {nm.replace(' Estimate', '')}" for lab, nm in {**r["skipped"], **rp["skipped"]}})
    if skipped:
        print("  skipped (too few samples): " + ", ".join(skipped))
    print(f"SP 800-90B IID track (section 5; shuffle seed {IID_SEED}; an IID estimate is MCV alone, so it "
          f"counts only if the source is also argued independent):")
    iid_line(low, 8, "low byte of delta")
    iid_line([int(p * 16) for p in phase], 4, "phase in frame   ")
    if locked:
        print("reading: the sub-frame timing carries nothing; every bit above comes from whole-frame")
        print("counts, which a person sets and an observer can often guess. Not usable as a source.")
    else:
        print("reading: no frame locking at this sample size. That is necessary, not sufficient:")
        print("independence, bounce and the polling loop's own period still need study on hardware.")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("json", nargs="?", help="rom_test.py --entropy --export output")
    ap.add_argument("--qr", nargs="+", help="scanned SKEY: entropy pages")
    ap.add_argument("--normal-speed", action="store_true",
                    help="pages from a v0.1.0 lab run after HARDWARE INFO switched to normal speed")
    a = ap.parse_args()
    if a.normal_speed:
        set_normal_speed()
    if a.qr:
        report(from_qr_pages(a.qr), "scanned QR pages")
    elif a.json:
        e = json.loads(Path(a.json).read_text()).get("entropy") or {}
        if not e.get("deltas"):
            sys.exit("no raw samples in this file: they come only from the experimental ROM")
        report(e["deltas"], e.get("source", a.json))
    else:
        ap.error("give a JSON export or --qr pages")


if __name__ == "__main__":
    main()
