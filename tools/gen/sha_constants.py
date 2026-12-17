"""SHA-2 constants from their FIPS 180-4 definition (fractional parts of
square and cube roots of the first primes), printed as C initializers."""
def primes(n):
    out, k = [], 2
    while len(out) < n:
        if all(k % p for p in out): out.append(k)
        k += 1
    return out

def iroot(x, k):
    lo, hi = 0, 1 << (x.bit_length() // k + 2)
    while lo < hi:
        mid = (lo + hi + 1) // 2
        if mid ** k <= x: lo = mid
        else: hi = mid - 1
    return lo

def frac_bits(p, k, bits):
    return iroot(p << (k * bits), k) & ((1 << bits) - 1)

if __name__ == "__main__":
    import sys
    bits = int(sys.argv[1]) if len(sys.argv) > 1 else 64
    n = 80 if bits == 64 else 64
    suf = "ULL" if bits == 64 else "UL"
    w = bits // 4
    K = [frac_bits(p, 3, bits) for p in primes(n)]
    H = [frac_bits(p, 2, bits) for p in primes(8)]
    print("/* K */"); print(",\n".join(", ".join(f"0x{v:0{w}x}{suf}" for v in K[i:i+4]) for i in range(0, n, 4)))
    print("/* H0 */"); print(",\n".join(", ".join(f"0x{v:0{w}x}{suf}" for v in H[i:i+4]) for i in range(0, 8, 4)))
