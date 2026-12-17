"""The IID track of NIST SP 800-90B (January 2018), section 5, in plain Python.

    python3 tools/entropy/sp800_90b_iid.py samples.bin [bits_per_symbol] [--seed N]

The data is assumed independent and identically distributed only if it
passes all three groups of tests:

  - the permutation tests (5.1): 19 statistics of the data against the same
    statistics of up to 10,000 shuffles of it. A statistic fails when the
    original ranks among the top or bottom 6 of the shuffles;
  - the chi-square tests (5.2.1 to 5.2.4): independence of pairs, and
    goodness of fit across ten blocks, each failing below p = 0.001;
  - the longest-repeated-substring test (5.2.5).

If they pass, the estimate is the most-common-value estimator (6.3.1) alone,
taken over the symbols and over their bits, as NIST's ea_iid does. If any
fails, there is no IID estimate: use the non-IID one (sp800_90b.py).

The statistics follow NIST's tool (github.com/usnistgov/SP800-90B_EntropyAssessment,
cpp/iid), including its choices where the standard leaves room: binary data
goes through conversions I and II, covariance uses the raw samples, the
compression statistic is the bzip2 (level 5) length of the decimal samples.
tools/entropy/check_90b_iid.py compiles NIST's own statistic functions and
compares every value on NIST's sample files. The shuffles use Python's
generator with a recorded seed, not NIST's xoshiro, so the counts of a
permutation test differ from that tool's run by run; the verdicts are
statistical and agree in distribution, not shuffle by shuffle.

Passing says the tests found no dependence, not that the source is IID: the
standard also asks for a justification of the source, which no test supplies.
"""
import bz2
import math
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sp800_90b as e  # noqa: E402

PERMS = 10000
TEST_NAMES = ["excursion", "numDirectionalRuns", "lenDirectionalRuns", "numIncreasesDecreases",
              "numRunsMedian", "lenRunsMedian", "avgCollision", "maxCollision",
              "periodicity(1)", "periodicity(2)", "periodicity(8)", "periodicity(16)", "periodicity(32)",
              "covariance(1)", "covariance(2)", "covariance(8)", "covariance(16)", "covariance(32)",
              "compression"]
LAGS = (1, 2, 8, 16, 32)


class Data:
    """The samples as NIST's tool reads them: `raw` the bytes as given,
    `sym` masked to `width` bits and mapped down to 0..k-1 when fewer than
    max+1 values occur, `bits` the masked (unmapped) symbols, MSB first."""

    def __init__(self, raw, width):
        self.raw = list(raw)
        self.width = width
        masked = [v & ((1 << width) - 1) for v in self.raw]
        present = sorted(set(masked))
        self.k = len(present)
        self.map = {v: i for i, v in enumerate(present)} if self.k < max(masked) + 1 else {v: v for v in present}
        self.raw_to_sym = {r: self.map[r & ((1 << width) - 1)] for r in set(self.raw)}
        self.sym = [self.raw_to_sym[r] for r in self.raw]
        self.bits = [(v >> (width - 1 - j)) & 1 for v in masked for j in range(width)]
        self.mean = sum(self.raw) / len(self.raw)
        if self.k == 2:
            self.median = 0.5        # 5.1.5 and 5.1.6 ask for this whatever the data
        else:
            s, half = sorted(self.sym), len(self.sym) // 2
            self.median = float(s[half]) if len(s) & 1 else (s[half] + s[half - 1]) / 2.0


# --- 5.1: the permutation tests -------------------------------------------

def conversion1(d):
    """Conversion I: the number of ones in each 8-bit block."""
    return [sum(d[i:i + 8]) for i in range(0, len(d), 8)]


def conversion2(d):
    """Conversion II: each 8-bit block as a number, first bit highest."""
    out = []
    for i in range(0, len(d), 8):
        v = 0
        for j, b in enumerate(d[i:i + 8]):
            v |= b << (7 - j)
        out.append(v)
    return out


def runs(alt):
    """(number of runs, longest run) of a +1/-1 sequence, as NIST counts them."""
    if not alt:
        return 0, 1
    n, longest, run = 1, 0, 1
    for a, b in zip(alt, alt[1:]):
        if a == b:
            run += 1
        else:
            n += 1
            longest = max(longest, run)
            run = 1
    return n, max(longest, run)


def collisions(d):
    """The lengths of successive segments that end at their first repeat."""
    out, n, i, j = [], len(d), 0, 0
    while i + j < n:
        seen = set()
        while i + j < n:
            v = d[i + j]
            if v in seen:
                out.append(j + 1)
                i += j
                j = 0
                break
            seen.add(v)
            j += 1
        i += 1
    return out


def statistics(sym, raw, data, want):
    """The 19 statistics, those flagged in `want` (None where not computed)."""
    t = [None] * 19
    binary = data.k == 2
    if want[0]:
        s, top = 0.0, 0.0
        for i, v in enumerate(raw):
            s += v
            top = max(top, abs(s - (i + 1) * data.mean))
        t[0] = top
    cs1 = conversion1(sym) if binary and any(want[1:4] + want[8:18]) else None
    if any(want[1:4]):
        d = cs1 if binary else sym
        alt = [-1 if a > b else 1 for a, b in zip(d, d[1:])]
        n, longest = runs(alt)
        pos = alt.count(1)
        t[1], t[2], t[3] = n, longest, max(pos, len(alt) - pos)
    if want[4] or want[5]:
        t[4], t[5] = runs([-1 if v < data.median else 1 for v in sym])
    if want[6] or want[7]:
        col = collisions(conversion2(sym) if binary else sym)
        t[6] = sum(col) / len(col) if col else float("nan")
        t[7] = max(col) if col else 0
    d = cs1 if binary else sym
    for i, p in enumerate(LAGS):
        if want[8 + i]:
            t[8 + i] = sum(1 for a, b in zip(d, d[p:]) if a == b)
    d = cs1 if binary else raw
    for i, p in enumerate(LAGS):
        if want[13 + i]:
            t[13 + i] = sum(a * b for a, b in zip(d, d[p:]))
    if want[18]:
        t[18] = len(bz2.compress(" ".join(str(v) for v in raw).encode(), 5))
    return t


def permutation_tests(data, perms=PERMS, seed=None):
    """Counts (greater, equal, less) for each statistic over the shuffles;
    a statistic stops once both C0+C1 and C1+C2 exceed 5 (NIST's rule)."""
    rng = random.Random(seed)
    t = statistics(data.sym, data.raw, data, [True] * 19)
    C = [[0, 0, 0] for _ in range(19)]
    active = [True] * 19
    raw = list(data.raw)
    done = 0
    while done < perms and any(active):
        rng.shuffle(raw)
        sym = [data.raw_to_sym[r] for r in raw]
        tp = statistics(sym, raw, data, active)
        for j in range(19):
            if not active[j]:
                continue
            if tp[j] > t[j]:
                C[j][0] += 1
            elif tp[j] == t[j]:
                C[j][1] += 1
            else:
                C[j][2] += 1
            if C[j][0] + C[j][1] > 5 and C[j][1] + C[j][2] > 5:
                active[j] = False
        done += 1
    passed = all(c[0] + c[1] > 5 and c[1] + c[2] > 5 for c in C)
    return {"statistics": t, "counts": C, "shuffles": done, "pass": passed}


# --- 5.2: chi-square and the longest repeated substring ---------------------

def igamc(a, x):
    """The regularised upper incomplete gamma Q(a, x), Cephes's conventions
    for the edges (1 when a <= 0 or x <= 0)."""
    if x <= 0 or a <= 0:
        return 1.0
    lg = a * math.log(x) - x - math.lgamma(a)
    if x < 1.0 or x < a:              # the series for P, then 1 - P
        term = total = 1.0 / a
        n = a
        while abs(term) > abs(total) * 1e-17:
            n += 1
            term *= x / n
            total += term
        return 1.0 - math.exp(lg) * total
    tiny = 1e-300                     # Lentz's continued fraction for Q
    b = x + 1.0 - a
    c, d = 1.0 / tiny, 1.0 / b
    h = d
    i = 1
    while True:
        an = -i * (i - a)
        b += 2.0
        d = an * d + b
        d = tiny if abs(d) < tiny else d
        c = b + an / c
        c = tiny if abs(c) < tiny else c
        d = 1.0 / d
        delta = d * c
        h *= delta
        if abs(delta - 1.0) < 1e-17 or i > 10000:
            break
        i += 1
    return math.exp(lg) * h


def proportions(d, k):
    p = [0.0] * k
    for v in d:
        p[v] += 1
    return [c / len(d) for c in p]


def allocate_bins(entries):
    """entries: [tuple, expectation] sorted by (expectation, tuple). Groups
    them into bins of expectation >= 5 (the last one merged back if short);
    returns (bin of each tuple, expectation of each bin)."""
    bins, exp, cur_bin, cur = {}, [], 0, 0.0
    for tup, x in entries:
        if cur >= 5.0:
            exp.append(cur)
            cur_bin += 1
            cur = 0.0
        bins[tup] = cur_bin
        cur += x
    if cur_bin != 0 and cur < 5.0:
        for tup, _ in reversed(entries):
            if bins[tup] != cur_bin:
                break
            bins[tup] = cur_bin - 1
        exp[cur_bin - 1] += cur
    else:
        exp.append(cur)
    return bins, exp


def chi_t(exp, obs):
    return sum((o - x) ** 2 / x for o, x in zip(obs, exp))


def chi_square(data):
    """[(name, score, df, p-value)] for the independence and goodness-of-fit tests."""
    d, n, k = data.sym, len(data.sym), data.k
    out = []
    if k == 2:
        p1 = sum(d) / n
        p0 = 1.0 - p1
        m = 11
        while m > 1 and not (min(p0, p1) ** m * (n // m) >= 5):
            m -= 1
        if m < 2:
            score, df = 0.0, 0
        else:
            occ = [0] * (1 << m)
            blocks = n // m
            for i in range(blocks):
                s = 0
                for j in range(m):
                    s = (s << 1) | d[i * m + j]
                occ[s] += 1
            score = 0.0
            for i, o in enumerate(occ):
                w = bin(i).count("1")
                x = p1 ** w * p0 ** (m - w) * blocks
                score += (o - x) ** 2 / x
            df = 2 ** m - 2
    else:
        p = proportions(d, k)
        entries = sorted(((i * k + j, p[i] * p[j] * math.floor(n * 0.5)) for i in range(k) for j in range(k)),
                         key=lambda t: (t[1], t[0]))
        bins, exp = allocate_bins(entries)
        obs = [0] * len(exp)
        for j in range(0, n - 1, 2):
            obs[bins[d[j] * k + d[j + 1]]] += 1
        score, df = chi_t(exp, obs), len(exp) - k
    out.append(("independence", score, df, igamc(df / 2.0, score / 2.0)))
    if k == 2:
        sub = n // 10
        p = sum(d) / n
        e0, e1 = (1.0 - p) * sub, p * sub
        score = 0.0
        for i in range(10):
            o1 = sum(d[i * sub:(i + 1) * sub])
            o0 = sub - o1
            score += (o0 - e0) ** 2 / e0 + (o1 - e1) ** 2 / e1
        df = 9
    else:
        p = proportions(d, k)
        entries = sorted(((j, p[j] * math.floor(n / 10.0)) for j in range(k)), key=lambda t: (t[1], t[0]))
        bins, exp = allocate_bins(entries)
        block = n // 10
        score = 0.0
        for j in range(10):
            obs = [0] * len(exp)
            for v in d[j * block:(j + 1) * block]:
                obs[bins[v]] += 1
            score += chi_t(exp, obs)
        df = 9 * (len(exp) - 1)
    out.append(("goodness of fit", score, df, igamc(df / 2.0, score / 2.0)))
    return out


def lrs_test(data):
    """5.2.5: is a repeat as long as the longest one plausible for IID data?
    Returns (W, probability of at least one such repeat, pass)."""
    d, n = data.sym, len(data.sym)
    p_col = sum(x * x for x in proportions(d, data.k))
    if p_col > 1.0 - sys.float_info.epsilon:
        return 0, 1.0, True
    _, _, W = e.tuple_stats(d)
    pairs = (n - W + 1) * (n - W) // 2
    log_none = pairs * math.log1p(-(p_col ** W))
    return W, -math.expm1(log_none), math.log(0.999) >= log_none


# --- the assessment ------------------------------------------------------------

def assess_iid(raw, width, perms=PERMS, seed=None, report=None):
    """Runs the IID track. Returns a dict: the test results, whether all
    passed, and the IID min-entropy (None unless they all passed)."""
    say = report or (lambda *_: None)
    data = Data(raw, width)
    if data.k < 2:
        return {"pass": False, "min entropy": 0.0, "note": "one symbol"}
    h_orig = e.mcv(data.sym)["min entropy"]
    h_bits = e.mcv(data.bits)["min entropy"] if data.k > 2 else 1.0
    h = min(width, h_orig, width * h_bits) if data.k > 2 else min(width, h_orig)
    chi = chi_square(data)
    chi_ok = all(pv >= 0.001 for *_, pv in chi)
    for name, score, df, pv in chi:
        say(f"Chi square {name}: score {score:.6g}, df {df}, p-value {pv:.6g}: {'pass' if pv >= 0.001 else 'FAIL'}")
    W, prob, lrs_ok = lrs_test(data)
    say(f"Longest repeated substring: W = {W}, P(X >= 1) = {prob:.6g}: {'pass' if lrs_ok else 'FAIL'}")
    perm = permutation_tests(data, perms, seed)
    for name, t, c in zip(TEST_NAMES, perm["statistics"], perm["counts"]):
        ok = c[0] + c[1] > 5 and c[1] + c[2] > 5
        say(f"  {name:>22}: {t:.17g}  C0 {c[0]} C1 {c[1]} C2 {c[2]}  {'pass' if ok else 'FAIL'}")
    say(f"Permutation tests: {perm['shuffles']} shuffles, {'pass' if perm['pass'] else 'FAIL'}")
    ok = chi_ok and lrs_ok and perm["pass"]
    return {"chi square": chi, "lrs": {"W": W, "P": prob, "pass": lrs_ok}, "permutation": perm,
            "H_original": h_orig, "H_bitstring": h_bits, "pass": ok, "min entropy": h if ok else None}


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    seed = None
    if "--seed" in sys.argv:
        seed = int(sys.argv[sys.argv.index("--seed") + 1])
        args.remove(str(seed))
    if not args:
        raise SystemExit(__doc__)
    raw = Path(args[0]).read_bytes()
    width = int(args[1]) if len(args) > 1 else 8
    seed = seed if seed is not None else random.SystemRandom().randrange(1 << 32)
    print(f"{len(raw)} samples, {width} bits a symbol, shuffle seed {seed}")
    r = assess_iid(raw, width, seed=seed, report=print)
    print(f"H_original = {r['H_original']:.17g}, H_bitstring = {r['H_bitstring']:.17g}")
    if r["pass"]:
        print(f"IID min-entropy: {r['min entropy']:.17g} bits a symbol")
    else:
        print("Not IID by these tests: use the non-IID estimate")


if __name__ == "__main__":
    main()
