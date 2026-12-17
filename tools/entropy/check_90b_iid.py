"""Compare tools/entropy/sp800_90b_iid.py with NIST's own IID code.

    python3 tools/entropy/check_90b_iid.py <NIST clone> [name ...]

NIST ships no reference outputs for its IID tool, and the whole tool needs
libraries this machine lacks (jsoncpp, OpenSSL, divsufsort, OpenMP). Its
statistics, though, are plain functions: this script copies them out of the
clone (cpp/iid/permutation_tests.h up to the permutation loop,
cpp/iid/chi_square_tests.h, and relEpsilonEqual from cpp/shared/utils.h),
compiles them with a small driver against the
system's libbz2, and runs both on NIST's sample files (bin/*.bin). Every one
of the 19 permutation statistics on the unshuffled data, and every
chi-square score, degree of freedom and p-value, is compared. The counts
over shuffles are not: they depend on the generator.

<NIST clone> is a checkout of github.com/usnistgov/SP800-90B_EntropyAssessment
(not vendored here). The build goes to a temporary folder, deleted after.
"""
import math
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sp800_90b_iid as iid  # noqa: E402

TOL = 1e-9
DEFAULT = [("rand1_short", 1), ("rand4_short", 4), ("rand8_short", 8),
           ("biased-random-bytes", 8), ("truerand_4bit", 4), ("normal", 8)]

PRELUDE = r"""
#include <vector>
#include <string>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cassert>
#include <cfloat>
#include <bzlib.h>
using namespace std;
double divide(const int a, const int b) { return ((double)a / (double)b); }
template <typename T> T sum(const vector<T> &v) { T s = 0; for (auto x : v) s += x; return s; }
void calc_proportions(const uint8_t data[], vector<double> &p, const int sample_size) {
    for (int i = 0; i < sample_size; i++) p[data[i]]++;
    for (unsigned i = 0; i < p.size(); i++) p[i] /= (double)sample_size;
}
"""

DRIVER = r"""
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    int width = atoi(argv[2]);
    vector<uint8_t> raw;
    int c;
    while ((c = fgetc(f)) != EOF) raw.push_back((uint8_t)c);
    fclose(f);
    int n = raw.size(), mask = (1 << width) - 1, k = 0, maxsym = 0;
    vector<uint8_t> sym(n);
    vector<int> table(256, 0);
    for (int i = 0; i < n; i++) { sym[i] = raw[i] & mask; if (sym[i] > maxsym) maxsym = sym[i]; table[sym[i]] = 1; }
    for (int i = 0; i <= mask; i++) if (table[i]) table[i] = k++;
    if (k < maxsym + 1) for (int i = 0; i < n; i++) sym[i] = table[sym[i]];
    double mean = 0; for (int i = 0; i < n; i++) mean += raw[i]; mean /= n;
    vector<uint8_t> v(sym); sort(v.begin(), v.end());
    double median = k == 2 ? 0.5 : ((n & 1) ? v[n / 2] : (v[n / 2] + v[n / 2 - 1]) / 2.0);
    long double t[19]; bool st[19];
    for (int i = 0; i < 19; i++) st[i] = true;
    excursion_test(raw.data(), mean, n, t, st);
    directional_tests(sym.data(), k, n, t, st);
    consecutive_runs_tests(sym.data(), median, k, n, t, st);
    collision_tests(sym.data(), k, n, t, st);
    periodicity_tests(sym.data(), k, n, t, st);
    if (k == 2) covariance_tests(sym.data(), k, n, t, st); else covariance_tests(raw.data(), k, n, t, st);
    compression_test(raw.data(), n, t, maxsym, st);
    for (int i = 0; i < 19; i++) printf("stat %d %.17Lg\n", i, t[i]);
    double score = 0; int df = 0;
    if (k == 2) binary_chi_square_independence(sym.data(), score, df, n);
    else chi_square_independence(sym.data(), score, df, n, k);
    printf("chi 0 %.17g %d %.17g\n", score, df, chi_square_pvalue(score, df));
    score = 0; df = 0;
    if (k == 2) binary_goodness_of_fit(sym.data(), score, df, n);
    else goodness_of_fit(sym.data(), score, df, n, k);
    printf("chi 1 %.17g %d %.17g\n", score, df, chi_square_pvalue(score, df));
    return 0;
}
"""


def function(lines, head):
    """The lines of the function starting with `head`, to its closing brace."""
    i = next(j for j, l in enumerate(lines) if l.startswith(head))
    depth, out = 0, []
    for l in lines[i:]:
        out.append(l)
        depth += l.count("{") - l.count("}")
        if depth == 0 and "}" in l:
            return out
    raise ValueError(head)


def extract(clone):
    utils = (clone / "cpp/shared/utils.h").read_text().splitlines()
    perm = (clone / "cpp/iid/permutation_tests.h").read_text().splitlines()
    start = next(i for i, l in enumerate(perm) if l.startswith("// 5.1 Conversion I"))
    stop = next(i for i, l in enumerate(perm) if l.startswith("void run_tests("))
    chi = [l for l in (clone / "cpp/iid/chi_square_tests.h").read_text().splitlines()
           if not l.startswith("#include") and not l.startswith("#pragma once")]
    return "\n".join([PRELUDE, *function(utils, "bool relEpsilonEqual("), *perm[start:stop], *chi, DRIVER])


def close(a, b):
    if isinstance(a, float) and math.isnan(a):
        return math.isnan(b)
    return a == b or abs(a - b) <= TOL * max(abs(a), abs(b))


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    clone = Path(sys.argv[1])
    names = [(n, w) for n, w in DEFAULT if len(sys.argv) < 3 or n in sys.argv[2:]]
    with tempfile.TemporaryDirectory() as tmp:
        src, exe = Path(tmp, "oracle.cpp"), Path(tmp, "oracle")
        src.write_text(extract(clone))
        subprocess.run(["c++", "-std=c++11", "-O2", "-w", "-o", str(exe), str(src), "-lbz2"], check=True)
        bad = compared = 0
        for name, width in names:
            path = clone / "bin" / f"{name}.bin"
            raw = path.read_bytes()
            if len(raw) > 20000:
                raw = raw[:20000]
                cut = Path(tmp, f"{name}.bin")
                cut.write_bytes(raw)
                path = cut
            t0 = time.time()
            out = subprocess.run([str(exe), str(path), str(width)], capture_output=True, text=True,
                                 check=True).stdout.split("\n")
            data = iid.Data(raw, width)
            ours = iid.statistics(data.sym, data.raw, data, [True] * 19)
            chi = iid.chi_square(data)
            fails = []
            for line in out:
                f = line.split()
                if not f:
                    continue
                if f[0] == "stat":
                    j, theirs = int(f[1]), float(f[2])
                    compared += 1
                    if not close(float(ours[j]), theirs):
                        fails.append(f"{iid.TEST_NAMES[j]}: ours {ours[j]!r}, NIST {theirs!r}")
                else:
                    j = int(f[1])
                    _, score, df, pv = chi[j]
                    compared += 3
                    if not (close(score, float(f[2])) and df == int(f[3]) and close(pv, float(f[4]))):
                        fails.append(f"chi square {j}: ours {score!r} {df} {pv!r}, NIST {f[2]} {f[3]} {f[4]}")
            bad += len(fails)
            print(f"{name} ({len(raw)} samples, {width} bits): "
                  f"{'all equal' if not fails else str(len(fails)) + ' DIFFER'} ({time.time() - t0:.1f} s)")
            for x in fails:
                print("   ", x)
    print(f"{compared} values compared, {bad} differ" + ("" if bad else ": IID statistics match NIST's code"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
