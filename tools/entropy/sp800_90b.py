"""Min-entropy estimators of NIST SP 800-90B (January 2018), section 6.3:
the non-IID track, in plain Python.

    python3 tools/entropy/sp800_90b.py samples.bin [bits_per_symbol]

A .bin file holds one sample a byte, like the inputs of NIST's own tool
(github.com/usnistgov/SP800-90B_EntropyAssessment, ea_non_iid). The output
names each value the way that tool's -vv output does, so the two can be
compared line by line; tools/entropy/check_90b.py does that against the
reference results NIST ships with its tool.

What this is: the estimators, written from the standard and checked against
NIST's reference results. What it is not: a certification. An estimate is
only as good as the data and the claims about the source: the standard also
asks for 1,000,000 samples, restart tests (3.1.4) and a justification of the
noise source, none of which software alone can supply. The IID track
(permutation tests, section 5) is not implemented: the non-IID track makes
no independence assumption and is never higher than the IID one would be
on the same data.

Every estimator returns a dict of its intermediate values, the last of which
is "min entropy", in bits a symbol.
"""
import math
import sys
from collections import Counter, defaultdict

class Short(Exception):
    """The data is too short for this estimator; it is skipped, not passed."""


Z = 2.5758293035489008   # the 99% two-sided normal quantile: the standard writes 2.576, NIST's tool uses this


def upper(p, n):
    """The standard's p_u: p plus Z standard errors, capped at 1."""
    return min(1.0, p + Z * math.sqrt(p * (1.0 - p) / (n - 1)))


def bisect(f, target, lo, hi, increasing):
    """The p in [lo, hi] where f(p) = target, for a monotone f; None if outside."""
    flo, fhi = f(lo), f(hi)
    if increasing and not (flo <= target <= fhi):
        return None
    if not increasing and not (fhi <= target <= flo):
        return None
    for _ in range(200):
        mid = (lo + hi) / 2
        if mid in (lo, hi):
            break
        if (f(mid) < target) == increasing:
            lo = mid
        else:
            hi = mid
    return (lo + hi) / 2


# ---------------------------------------------------------------- 6.3.1
def mcv(s):
    L = len(s)
    mode = max(Counter(s).values())
    p = mode / L
    pu = upper(p, L)
    return {"Mode count": mode, "p-hat": p, "p_u": pu, "min entropy": -math.log2(pu)}


# ---------------------------------------------------------------- 6.3.2 (binary)
def collision(b):
    L, i, t = len(b), 0, []
    while i < L - 1:
        if b[i] == b[i + 1]:
            t.append(2)
            i += 2
        elif i + 2 < L:
            t.append(3)
            i += 3
        else:
            break
    v = len(t)
    if v < 2:
        raise Short("needs at least two collisions")
    xbar = sum(t) / v
    sigma = math.sqrt(sum((x - xbar) ** 2 for x in t) / (v - 1))
    xp = xbar - Z * sigma / math.sqrt(v)
    # in binary data a collision is at 2 with probability p^2 + q^2, else at 3,
    # so E[t] = 2 + 2pq; solve for p >= 1/2
    p = bisect(lambda p: 2 + 2 * p * (1 - p), xp, 0.5, 1.0, increasing=False)
    out = {"v": v, "Sum t_i": sum(t), "X-bar": xbar, "sigma-hat": sigma, "X-bar'": xp}
    if p is None:
        out["min entropy"] = 1.0
    else:
        out["p"] = p
        out["min entropy"] = -math.log2(p)
    return out


# ---------------------------------------------------------------- 6.3.3 (binary)
def markov(b):
    L = len(b)
    if L < 2:
        raise Short("needs two bits")
    p1 = sum(b) / L
    p0 = 1 - p1
    o = Counter(zip(b, b[1:]))
    n0, n1 = o[0, 0] + o[0, 1], o[1, 0] + o[1, 1]
    p00 = o[0, 0] / n0 if n0 else 0.0
    p01 = o[0, 1] / n0 if n0 else 0.0
    p10 = o[1, 0] / n1 if n1 else 0.0
    p11 = o[1, 1] / n1 if n1 else 0.0
    seqs = [p0 * p00 ** 127, p0 * p01 ** 64 * p10 ** 63, p0 * p01 * p11 ** 126,
            p1 * p10 * p00 ** 126, p1 * p10 ** 64 * p01 ** 63, p1 * p11 ** 127]
    pmax = max(seqs)
    h = min(-math.log2(pmax) / 128, 1.0) if pmax > 0 else 1.0
    return {"P_0": p0, "P_1": p1, "P_{0,0}": p00, "P_{0,1}": p01, "P_{1,0}": p10, "P_{1,1}": p11,
            "p-hat_max": pmax, "min entropy": h}


# ---------------------------------------------------------------- 6.3.4 (binary)
def compression(b, bits=6, d=1000):
    nb = len(b) // bits
    if nb - d < 2:
        raise Short(f"needs more than {d + 1} blocks of {bits} bits ({(d + 2) * bits} bits)")
    blocks = [int("".join(map(str, b[i * bits:(i + 1) * bits])), 2) for i in range(nb)]
    v = nb - d
    last = [0] * (1 << bits)
    for i in range(1, d + 1):
        last[blocks[i - 1]] = i
    logs, sq = 0.0, 0.0
    for i in range(d + 1, nb + 1):
        x = blocks[i - 1]
        dist = i - last[x] if last[x] else i
        last[x] = i
        lg = math.log2(dist)
        logs += lg
        sq += lg * lg
    xbar = logs / v
    sigma = 0.5907 * math.sqrt(sq / (v - 1) - xbar * xbar)
    xp = xbar - Z * sigma / math.sqrt(v)
    k = (1 << bits) - 1

    def G(z):
        # (1/v) sum_{t=d+1}^{nb} sum_{u=1}^{t} log2(u) F(z, t, u), with
        # F = z^2 (1-z)^(u-1) for u < t and z (1-z)^(t-1) for u = t. Summed by u:
        # a term with u < t counts for every t in (max(u, d), nb]. The terms fade
        # geometrically, so the sum stops once they no longer change it.
        if z <= 0.0:
            return 0.0
        w, part = 1.0, 0.0
        tail = math.log2(nb) * (z * z * nb + z) / z   # what is left is under tail * w
        for u in range(1, nb + 1):
            lg = math.log2(u) if u > 1 else 0.0
            span = nb - max(u, d)
            if span > 0:
                part += lg * z * z * w * span
            if u > d:
                part += lg * z * w
            w *= 1.0 - z
            if part > 0 and tail * w < 1e-17 * part:
                break
        return part / v

    def expected(p):
        return G(p) + k * G((1 - p) / k)

    p = bisect(expected, xp, 1.0 / (1 << bits), 1.0, increasing=False)
    out = {"X-bar": xbar, "sigma-hat": sigma, "X-bar'": xp}
    if p is None:
        out["min entropy"] = 1.0
    else:
        out["p"] = p
        out["min entropy"] = -math.log2(p) / bits
    return out


# ---------------------------------------------------------------- 6.3.5 and 6.3.6
def suffix_array(s):
    """Suffix array by prefix doubling, O(n log^2 n): fine for the sizes here."""
    n = len(s)
    sa, rank, k = list(range(n)), list(s), 1
    while True:
        key = [(rank[i], rank[i + k] if i + k < n else -1) for i in range(n)]
        sa.sort(key=key.__getitem__)
        new = [0] * n
        for a in range(1, n):
            new[sa[a]] = new[sa[a - 1]] + (key[sa[a - 1]] != key[sa[a]])
        rank = new
        if rank[sa[-1]] == n - 1 or k >= n:
            return sa
        k <<= 1


def tuple_stats(s):
    """For every length w: the count of the most common w-substring, and the
    number of pairs of equal w-substrings. Suffixes sharing a prefix of w sit
    together in the suffix array, so both come from merging neighbours whose
    common prefix (Kasai's LCP) is at least w, longest first."""
    n = len(s)
    sa = suffix_array(s)
    rank = [0] * n
    for a, i in enumerate(sa):
        rank[i] = a
    lcp = [0] * n            # lcp[a]: common prefix of sa[a-1] and sa[a]
    h = 0
    for i in range(n):
        if rank[i]:
            j = sa[rank[i] - 1]
            while i + h < n and j + h < n and s[i + h] == s[j + h]:
                h += 1
            lcp[rank[i]] = h
            if h:
                h -= 1
        else:
            h = 0
    top = max(lcp) if n > 1 else 0
    at = [[] for _ in range(top + 1)]
    for a in range(1, n):
        at[lcp[a]].append(a)
    parent, size = list(range(n)), [1] * n

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    biggest, pairs = 1, 0
    most, eq = [0] * (top + 2), [0] * (top + 2)   # index w; w > top: no repeats
    for w in range(top, 0, -1):
        for a in at[w]:
            x, y = find(a - 1), find(a)
            pairs += size[x] * size[y]
            if size[x] < size[y]:
                x, y = y, x
            parent[y] = x
            size[x] += size[y]
            biggest = max(biggest, size[x])
        most[w], eq[w] = biggest, pairs
    most[top + 1] = 1
    return most, eq, top


def t_tuple(s, stats, cutoff=35):
    L = len(s)
    most = stats[0]
    best, t = 0.0, 0
    for w in range(1, len(most)):
        if most[w] < cutoff:
            break
        t = w
        best = max(best, (most[w] / (L - w + 1)) ** (1.0 / w))
    if t == 0:
        return None, 0   # no symbol occurs 35 times: the estimate does not apply
    pu = upper(best, L)
    return {"t": t, "p-hat_max": best, "p_u": pu, "min entropy": -math.log2(pu)}, t


def lrs(s, t, stats):
    """u = t + 1; v = the longest length that repeats; over u..v, the chance
    that two substrings of a length are equal, to the 1/W power."""
    L = len(s)
    _, eq, v = stats
    u, best = t + 1, 0.0
    for w in range(u, v + 1):
        total = (L - w + 1) * (L - w) // 2
        best = max(best, (eq[w] / total) ** (1.0 / w))
    if v < u:   # nothing of length u repeats: the estimate has nothing to say
        return {"u": u, "v": v, "min entropy": float("inf")}
    pu = upper(best, L)
    return {"u": u, "v": v, "p-hat": best, "p_u": pu, "min entropy": -math.log2(pu)}


# ---------------------------------------------------------------- 6.3.7 to 6.3.10
def run_prob(p, r, n):
    """Probability that n trials of success chance p hold no run of r successes."""
    q = 1.0 - p
    x = 1.0
    try:
        for _ in range(10):
            x = 1.0 + q * p ** r * x ** (r + 1)
        return (1.0 - p * x) / ((r + 1.0 - r * x) * q) * math.exp(-(n + 1) * math.log(x))
    except (OverflowError, ZeroDivisionError):
        return 0.0   # p so close to 1 that a run of r is all but certain


def prediction(C, N, run, k):
    """6.3.7 steps 8 to 10, shared by the four predictors. run: longest run of
    correct predictions; the standard's r is one more."""
    r = run + 1
    pg = C / N
    pgp = upper(pg, N) if pg > 0 else 1.0 - 0.01 ** (1.0 / N)
    out = {"C": C, "r": r, "N": N, "P_global": pg, "P_global'": pgp}
    cur = max(1.0 / k, pgp)
    # run_prob falls as p rises, so P_local, where it is 0.99, lies above the
    # bound so far only if run_prob is still over 0.99 there
    if cur < 1.0 and run_prob(cur, r, N) < 0.99:
        out["P_local"] = None    # it cannot raise the bound
    else:
        lo = cur if cur < 1.0 else 0.0
        pl = bisect(lambda p: run_prob(p, r, N), 0.99, lo, 1.0 - 1e-15, increasing=False)
        pl = 1.0 if pl is None else pl
        out["P_local"] = pl
        cur = max(cur, pl)
    out["min entropy"] = -math.log2(cur)
    return out


def score(correct):
    C, run, best = 0, 0, 0
    for c in correct:
        if c:
            C += 1
            run += 1
            best = max(best, run)
        else:
            run = 0
    return C, best


def multi_mcw(s, k, windows=(63, 255, 1023, 4095)):
    L = len(s)
    if L < windows[0] + 2:
        raise Short(f"needs more than {windows[0] + 1} samples")
    counts = [Counter() for _ in windows]
    last_seen = {}
    board = [0] * len(windows)
    winner = 0
    correct = []

    def frequent(j):
        c = counts[j]
        top = max(c.values())
        tied = [y for y, n in c.items() if n == top]
        return max(tied, key=lambda y: last_seen[y]) if len(tied) > 1 else tied[0]

    for i in range(L):
        if i >= windows[0]:
            preds = [frequent(j) if i >= w else None for j, w in enumerate(windows)]
            correct.append(preds[winner] == s[i])
            for j, y in enumerate(preds):
                if y == s[i]:
                    board[j] += 1
                    if board[j] >= board[winner]:
                        winner = j
        for j, w in enumerate(windows):   # slide every window over s[i]
            counts[j][s[i]] += 1
            if i - w >= 0:
                old = s[i - w]
                counts[j][old] -= 1
                if counts[j][old] == 0:
                    del counts[j][old]
        last_seen[s[i]] = i
    C, run = score(correct)
    return prediction(C, len(correct), run, k)


def lag(s, k, D=128):
    L = len(s)
    if L < 3:
        raise Short("needs three samples")
    board = [0] * D
    winner = 0
    correct = []
    for i in range(1, L):
        x = s[i]
        correct.append(s[i - 1 - winner] == x if winner < i else False)
        for d in range(min(D, i)):
            if s[i - 1 - d] == x:
                board[d] += 1
                if board[d] >= board[winner]:
                    winner = d
    C, run = score(correct)
    return prediction(C, len(correct), run, k)


def argmax_count(m):
    """The most frequent next symbol; on a tie the larger symbol."""
    top = max(m.values())
    return max(y for y, n in m.items() if n == top)


def multi_mmc(s, k, D=16, max_entries=100000):
    L, s = len(s), bytes(s)
    if L < 4:
        raise Short("needs four samples")
    M = [dict() for _ in range(D)]
    board = [0] * D
    winner = 0
    correct = []
    for i in range(2, L):
        for d in range(D):        # learn: the context of d+1 symbols before s[i-1]
            if d + 1 <= i - 1:
                x = s[i - d - 2:i - 1]
                m = M[d].get(x)
                if m is None:
                    if len(M[d]) >= max_entries:
                        continue
                    m = M[d][x] = defaultdict(int)
                m[s[i - 1]] += 1
        preds = [None] * D
        for d in range(D):
            if d + 1 <= i:
                m = M[d].get(s[i - d - 1:i])
                if m:
                    preds[d] = argmax_count(m)
        correct.append(preds[winner] is not None and preds[winner] == s[i])
        for d in range(D):
            if preds[d] is not None and preds[d] == s[i]:
                board[d] += 1
                if board[d] >= board[winner]:
                    winner = d
    C, run = score(correct)
    return prediction(C, len(correct), run, k)


def lz78y(s, k, B=16, max_size=65536):
    L, s = len(s), bytes(s)
    if L < B + 3:
        raise Short(f"needs more than {B + 2} samples")
    Dct = {}
    correct = []
    for i in range(B + 1, L):
        for j in range(B, 0, -1):
            x = s[i - j - 1:i - 1]
            m = Dct.get(x)
            if m is None:
                if len(Dct) >= max_size:
                    continue
                m = Dct[x] = defaultdict(int)
            m[s[i - 1]] += 1
        pred, top = None, 0
        for j in range(B, 0, -1):
            m = Dct.get(s[i - j:i])
            if m:
                y = argmax_count(m)
                if m[y] > top:
                    pred, top = y, m[y]
        correct.append(pred is not None and pred == s[i])
    C, run = score(correct)
    return prediction(C, len(correct), run, k)


# ---------------------------------------------------------------- 6.3, all of it
def to_bits(s, width):
    return [(x >> (width - 1 - j)) & 1 for x in s for j in range(width)]


def assess(s, width=None, report=None):
    """The non-IID assessment of section 6.3: H_original over the symbols and
    H_bitstring over their bits; the result is min(H_original, width x
    H_bitstring). report(label, name, value) sees every intermediate value."""
    if width is None:
        width = max(1, max(s).bit_length())
    elif max(s) >> width:
        raise ValueError(f"a symbol is wider than {width} bits")
    k = len(set(s))
    say = report or (lambda *a: None)
    results, skipped = {}, {}

    def run(label, name, out):
        if callable(out):   # deferred, so a Short from it is caught here
            try:
                out = out()
            except Short as why:
                skipped[label, name] = str(why)
                return
        if out is None:
            skipped[label, name] = "no symbol occurs 35 times"
            return
        for key, val in out.items():
            say(label, name, key, val)
        results[label, name] = out["min entropy"]

    b = to_bits(s, width) if width > 1 else list(s)
    bl = "Bitstring" if width > 1 else "Literal"   # 1-bit data is only literal
    if width > 1:
        run("Bitstring", "Most Common Value Estimate", mcv(b))
    run("Literal", "Most Common Value Estimate", mcv(s))
    run(bl, "Collision Estimate", lambda: collision(b))
    run(bl, "Markov Estimate", lambda: markov(b))
    run(bl, "Compression Estimate", lambda: compression(b))
    for label, seq in ((("Bitstring", b), ("Literal", s)) if width > 1 else (("Literal", s),)):
        stats = tuple_stats(seq)
        out, t = t_tuple(seq, stats)
        run(label, "t-Tuple Estimate", out)
        run(label, "LRS Estimate", lrs(seq, t, stats))
    for name, fn in (("MultiMCW Prediction Estimate", multi_mcw), ("Lag Prediction Estimate", lag),
                     ("MultiMMC Prediction Estimate", multi_mmc), ("LZ78Y Prediction Estimate", lz78y)):
        for label, seq, kk in ((("Bitstring", b, 2), ("Literal", s, k)) if width > 1 else (("Literal", s, k),)):
            run(label, name, lambda: fn(seq, kk))
    h_orig = min(v for (lab, _), v in results.items() if lab == "Literal")
    if width > 1:
        h_bits = min(v for (lab, _), v in results.items() if lab == "Bitstring")
        return {"H_bitstring": h_bits, "H_original": h_orig, "assessed": min(h_orig, width * h_bits),
                "width": width, "symbols": k, "estimates": results, "skipped": skipped}
    return {"H_original": h_orig, "assessed": h_orig, "width": 1, "symbols": k, "estimates": results,
            "skipped": skipped}


def main():
    path = sys.argv[1]
    s = list(open(path, "rb").read())
    width = int(sys.argv[2]) if len(sys.argv) > 2 else None

    def say(label, name, key, val):
        if val is None and key == "P_local":
            print(f"{label + ' ' if label else ''}{name}: P_local can't change the result.")
        else:
            print(f"{label + ' ' if label else ''}{name}: {key} = {val!r}")

    r = assess(s, width, say)
    print(f"Loaded {len(s)} samples of {r['symbols']} distinct {r['width']}-bit-wide symbols")
    if "H_bitstring" in r:
        print(f"H_bitstring = {r['H_bitstring']!r}")
    print(f"H_original: {r['H_original']!r}")
    print(f"Assessed min entropy: {r['assessed']!r}")


if __name__ == "__main__":
    main()
