"""SHA-512's compression function (FIPS 180-4) in SM83 assembly, generated.

    python3 tools/gen/sha512_sm83.py build/gen/sha512_sm83.s   # the assembly
    python3 tools/gen/sha512_sm83.py --check [N]                 # run it, see below

The output is one routine, `_sha512_block_sm83(uint64_t h[8], const uint8_t
*block)` (SDCC sdcccall(1): h in DE, block in BC, every register clobbered),
and the 80 round constants, all in ROM bank 1 beside the C crypto core.
`src/crypto/sha512_core.c` is its BANKED entry.

--check runs the generated instructions in a small model of the SM83 (the
instructions this file emits, their flags and their M-cycle counts from the
Pan Docs tables) on random states and blocks, compares every result with
Python's hashlib on the same data, and prints the M-cycles one block takes.
The ROM's own SHA-512 tests then run the assembled code on the emulators.

How it works, since the SM83 is an 8-bit CPU with one memory operand (HL)
for arithmetic and no 64-bit anything:

- Everything lives in a 320-byte frame on the stack, aligned to 16 bytes, so
  no 8-byte word crosses a 256-byte page: within a word `inc l` and `inc e`
  step without carrying into the high byte, and do not touch the carry flag.
  Words are little-endian, the order additions carry in.
- The eight state words each sit twice in a 16-byte slot. A rotation by
  8k + b bits then reads bytes k .. k+8 straight through, with no wrap, and
  forms each output byte from a 16-bit pair shifted b places (right for
  b < 4, left 8 - b for b > 4, a nibble swap for b = 4).
- Eight rounds are unrolled with the roles moving instead of the data: in
  round r the slot of variable v (a = 0 .. h = 7) is (v - r) mod 8. The new a
  is written over h's slot and the new e over d's.
- Maj(a, b, c) = b ^ ((a ^ b) & (b ^ c)), where b ^ c is the previous round's
  a ^ b: two buffers take turns.
- The message schedule is TweetNaCl's: every 16 rounds, the 16 words are
  rewritten in place.
"""
import hashlib
import random
import struct
import sys

from sm83model import Asm, SM83

# The frame, in bytes from its 16-aligned base (SP while the routine runs at
# its top level).
DB, ACC, T2, TMP, U, V = 0, 16, 24, 32, 40, 48   # DB: a doubled schedule word
KP, P, IT, WH, J = 56, 58, 60, 61, 62            # K pointer, saved SP, counters
S, W = 64, 192                                   # 8 doubled slots, 16 words
FRAME = 320

K = [int(x, 16) for x in """
428a2f98d728ae22 7137449123ef65cd b5c0fbcfec4d3b2f e9b5dba58189dbbc 3956c25bf348b538 59f111f1b605d019
923f82a4af194f9b ab1c5ed5da6d8118 d807aa98a3030242 12835b0145706fbe 243185be4ee4b28c 550c7dc3d5ffb4e2
72be5d74f27b896f 80deb1fe3b1696b1 9bdc06a725c71235 c19bf174cf692694 e49b69c19ef14ad2 efbe4786384f25e3
0fc19dc68b8cd5b5 240ca1cc77ac9c65 2de92c6f592b0275 4a7484aa6ea6e483 5cb0a9dcbd41fbd4 76f988da831153b5
983e5152ee66dfab a831c66d2db43210 b00327c898fb213f bf597fc7beef0ee4 c6e00bf33da88fc2 d5a79147930aa725
06ca6351e003826f 142929670a0e6e70 27b70a8546d22ffc 2e1b21385c26c926 4d2c6dfc5ac42aed 53380d139d95b3df
650a73548baf63de 766a0abb3c77b2a8 81c2c92e47edaee6 92722c851482353b a2bfe8a14cf10364 a81a664bbc423001
c24b8b70d0f89791 c76c51a30654be30 d192e819d6ef5218 d69906245565a910 f40e35855771202a 106aa07032bbd1b8
19a4c116b8d2d0c8 1e376c085141ab53 2748774cdf8eeb99 34b0bcb5e19b48a8 391c0cb3c5c95a63 4ed8aa4ae3418acb
5b9cca4f7763e373 682e6ff3d6b2b8a3 748f82ee5defb2fc 78a5636f43172f60 84c87814a1f0ab72 8cc702081a6439ec
90befffa23631e28 a4506cebde82bde9 bef9a3f7b2c67915 c67178f2e372532b ca273eceea26619c d186b8c721c0c207
eada7dd6cde0eb1e f57d4f7fee6ed178 06f067aa72176fba 0a637dc5a2c898a6 113f9804bef90dae 1b710b35131c471b
28db77f523047d84 32caab7b40c72493 3c9ebe0a15c9bebc 431d67c49c100d4c 4cc5d4becb3e42b6 597f299cfc657e2a
5fcb6fab3ad6faec 6c44198c4a475817""".split()]
assert len(K) == 80


def chain(a, first, rest, n=8):
    """n bytes of a carry chain: `first` for byte 0, `rest` after."""
    for j in range(n):
        for ins in (first if j == 0 else rest):
            a(ins)


def subroutines(a):
    # dst (DE, 8-aligned) += src (HL, 8-aligned)
    a.label("sha5_add")
    chain(a, ["ld a,(de)", "add a,(hl)", "ld (de),a", "inc e", "inc l"],
          ["ld a,(de)", "adc a,(hl)", "ld (de),a", "inc e", "inc l"])
    a("ret")
    # dst (DE, 8-aligned) += K word at HL (any alignment); HL ends 8 further
    a.label("sha5_addk")
    chain(a, ["ld a,(hl+)", "ld c,a", "ld a,(de)", "add a,c", "ld (de),a", "inc e"],
          ["ld a,(hl+)", "ld c,a", "ld a,(de)", "adc a,c", "ld (de),a", "inc e"])
    a("ret")
    # doubled slot DE (16-aligned) += HL (8-aligned), both copies written
    a.label("sha5_addd")
    a("ld b,d")
    a("ld a,e")
    a("or #8")
    a("ld c,a")
    chain(a, ["ld a,(de)", "add a,(hl)", "ld (de),a", "ld (bc),a", "inc e", "inc l", "inc c"],
          ["ld a,(de)", "adc a,(hl)", "ld (de),a", "ld (bc),a", "inc e", "inc l", "inc c"])
    a("ret")
    # doubled slot BC (16-aligned) = DE + HL (both 8-aligned)
    a.label("sha5_add3d")
    body = ["(de)", "(hl)", "ld (bc),a", "set 3,c", "ld (bc),a", "res 3,c", "inc e", "inc l", "inc c"]
    chain(a, ["ld a,(de)", "add a,(hl)"] + body[2:], ["ld a,(de)", "adc a,(hl)"] + body[2:])
    a("ret")
    # BC = DE op HL, and BC op= HL (all 8-aligned)
    for op in ("xor", "and"):
        a.label(f"sha5_{op}3")
        for _ in range(8):
            for ins in ("ld a,(de)", f"{op} (hl)", "ld (bc),a", "inc e", "inc l", "inc c"):
                a(ins)
        a("ret")
        a.label(f"sha5_{op}2")
        for _ in range(8):
            for ins in ("ld a,(bc)", f"{op} (hl)", "ld (bc),a", "inc c", "inc l"):
                a(ins)
        a("ret")
    # DB (DE, 16-aligned) = the word at HL, twice
    a.label("sha5_dbl")
    a("ld b,d")
    a("ld a,e")
    a("or #8")
    a("ld c,a")
    for _ in range(8):
        for ins in ("ld a,(hl+)", "ld (de),a", "ld (bc),a", "inc e", "inc c"):
            a(ins)
    a("ret")
    # dst (DE, 8-aligned) = or ^= a doubled word at HL (already advanced by
    # k bytes), shifted right b bits: rotr(x, 8k + b), or x >> b when shr.
    for b, first, shr in ROTS:
        a.label(rot_name(b, first, shr))
        for j in range(8):
            if b == 0:
                a("ld a,(hl+)")
                out = "a"
            elif b == 4 and not shr:
                for ins in ("ld a,(hl+)", "and #0xF0", "ld c,a", "ld a,(hl)", "and #0x0F", "or c", "swap a"):
                    a(ins)
                out = "a"
            else:
                a("ld a,(hl+)")
                a("ld c,a")
                a("ld b,#0" if shr and j == 7 else "ld b,(hl)")
                if b < 4:
                    for _ in range(b):
                        a("srl b")
                        a("rr c")
                    out = "c"
                else:
                    for _ in range(8 - b):
                        a("sla c")
                        a("rl b")
                    out = "b"
            if first:
                if out != "a":
                    a(f"ld a,{out}")
                a("ld (de),a")
            else:
                if out == "a":
                    a("ld c,a")
                    out = "c"
                a("ld a,(de)")
                a(f"xor {out}")
                a("ld (de),a")
            if j < 7:
                a("inc e")
        a("ret")


# (bits, first, shift) for every rotation and shift the functions need.
SIGMA1 = [(1, 6), (2, 2), (5, 1)]   # (k, b): rotr 14, 18, 41
SIGMA0 = [(3, 4), (4, 2), (4, 7)]   # rotr 28, 34, 39
LSIG0 = [(0, 1, False), (1, 0, False), (0, 7, True)]    # rotr 1, rotr 8, shr 7
LSIG1 = [(2, 3, False), (7, 5, False), (0, 6, True)]    # rotr 19, rotr 61, shr 6
ROTS = sorted({(b, i == 0, False) for f in (SIGMA1, SIGMA0) for i, (k, b) in enumerate(f)} |
              {(b, i == 0, shr) for f in (LSIG0, LSIG1) for i, (k, b, shr) in enumerate(f)})


def rot_name(b, first, shr):
    return f"sha5_{'s' if shr else 'r'}{b}{'f' if first else 'x'}"


def wptr(a, c):
    """HL = &w[(J + c) & 15]; keeps DE."""
    a.hl(J)
    a("ld a,(hl)")
    if c:
        a(f"add a,#{c}")
    a("and #15")
    a("add a,a")
    a("add a,a")
    a("add a,a")
    a("ld l,a")
    a("ld h,#0")
    a(f"ld bc,#{W}")
    a("add hl,bc")
    a("add hl,sp")


def ptr_from_p(a, which):
    """DE = the saved argument at P + which (0: block, 2: h)."""
    a.hl(P)
    a("ld a,(hl+)")
    a("ld h,(hl)")
    a("ld l,a")
    if which:
        a("inc hl")
        a("inc hl")
    a("ld a,(hl+)")
    a("ld e,a")
    a("ld d,(hl)")


def routine(a):
    a.label("_sha512_block_sm83")
    a.note("the frame: z and the block pushed at P, base 16-aligned below")
    a("push de")
    a("push bc")
    a("ldhl sp,#0")
    a("ld d,h")
    a("ld e,l")
    a(f"ld hl,#0x{(-FRAME) & 0xFFFF:04X}")
    a("add hl,de")
    a("ld a,l")
    a("and #0xF0")
    a("ld l,a")
    a("ld sp,hl")
    a.hl(P)
    a("ld (hl),e")
    a("inc hl")
    a("ld (hl),d")

    a.note("the message: 16 big-endian words, stored little-endian")
    ptr_from_p(a, 0)
    a("ld hl,#7")
    a("add hl,de")         # HL = block + 7, its first word's low byte
    a("push hl")
    a.de(W + 2)            # one push down: frame offsets are 2 further
    a("pop hl")
    a("ld b,#16")
    a.label("sha5_ldw")
    for j in range(8):
        a("ld a,(hl-)")
        a("ld (de),a")
        a("inc e" if j < 7 else "inc de")
    a("ld a,l")
    a("add a,#16")
    a("ld l,a")
    a("adc a,h")
    a("sub l")
    a("ld h,a")
    a("dec b")
    a("jr nz,sha5_ldw")

    a.note("the state: each word twice in its slot")
    ptr_from_p(a, 2)
    a.hl(S)
    a("ld b,#8")
    a.label("sha5_lds")
    for _ in range(8):
        for ins in ("ld a,(de)", "inc de", "ld (hl),a", "set 3,l", "ld (hl),a", "res 3,l", "inc l"):
            a(ins)
    a.hl_plus8()
    a("dec b")
    a("jr nz,sha5_lds")

    a("ld hl,#_sha512_K")
    a("ld b,h")
    a("ld c,l")
    a.hl(KP)
    a("ld (hl),c")
    a("inc hl")
    a("ld (hl),b")
    a.hl(IT)
    a("ld (hl),#10")
    a("inc hl")
    a("ld (hl),#0")       # WH
    a.note("Maj's first b ^ c")
    a.bc(U)
    a.de(S + 16)
    a.hl(S + 32)
    a("call sha5_xor3")

    a.label("sha5_loop")
    for r in range(8):
        sl = [S + 16 * ((v - r) & 7) for v in range(8)]
        va, vb, vc, vd, ve, vf, vg, vh = sl
        prev, cur = (U, V) if r % 2 == 0 else (V, U)
        a.note(f"round {r} of 8")
        for i, (k, b) in enumerate(SIGMA1):
            a.de(ACC)
            a.hl(ve + k)
            a(f"call {rot_name(b, i == 0, False)}")
        a.bc(TMP)                  # Ch = ((f ^ g) & e) ^ g
        a.de(vf)
        a.hl(vg)
        a("call sha5_xor3")
        a.bc(TMP)
        a.hl(ve)
        a("call sha5_and2")
        a.bc(TMP)
        a.hl(vg)
        a("call sha5_xor2")
        a.de(ACC)
        a.hl(TMP)
        a("call sha5_add")
        a.de(ACC)
        a.hl(vh)
        a("call sha5_add")
        a.de(ACC)
        a.hl(KP)
        a("ld a,(hl+)")
        a("ld h,(hl)")
        a("ld l,a")
        a("call sha5_addk")
        a("ld b,h")
        a("ld c,l")
        a.hl(KP)
        a("ld (hl),c")
        a("inc hl")
        a("ld (hl),b")
        a.de(ACC)
        a.hl(WH)
        a("ld a,(hl)")
        if r:
            a(f"add a,#{8 * r}")
        a("ld l,a")
        a("ld h,#0")
        a(f"ld bc,#{W}")
        a("add hl,bc")
        a("add hl,sp")
        a("call sha5_add")         # ACC = T1
        for i, (k, b) in enumerate(SIGMA0):
            a.de(T2)
            a.hl(va + k)
            a(f"call {rot_name(b, i == 0, False)}")
        a.bc(cur)                  # Maj = b ^ ((a ^ b) & (b ^ c))
        a.de(va)
        a.hl(vb)
        a("call sha5_xor3")
        a.bc(TMP)
        a.de(cur)
        a.hl(prev)
        a("call sha5_and3")
        a.bc(TMP)
        a.hl(vb)
        a("call sha5_xor2")
        a.de(T2)
        a.hl(TMP)
        a("call sha5_add")         # T2
        a.de(vd)
        a.hl(ACC)
        a("call sha5_addd")        # e' = d + T1
        a.bc(vh)
        a.de(ACC)
        a.hl(T2)
        a("call sha5_add3d")       # a' = T1 + T2
    a.hl(IT)
    a("dec (hl)")
    a("jp z,sha5_done")
    a("inc hl")
    a("ld a,(hl)")
    a("xor #64")
    a("ld (hl),a")
    a("jp nz,sha5_loop")

    a.note("the schedule: w[j] += sigma1(w[j+14]) + w[j+9] + sigma0(w[j+1])")
    a.hl(J)
    a("ld (hl),#0")
    a.label("sha5_sched")
    for c, fn in ((1, LSIG0), (14, LSIG1)):
        a.de(DB)
        wptr(a, c)
        a("call sha5_dbl")
        for i, (k, b, shr) in enumerate(fn):
            a.de(ACC)
            a.hl(DB + k)
            a(f"call {rot_name(b, i == 0, shr)}")
        wptr(a, 0)
        a("ld d,h")
        a("ld e,l")
        a.hl(ACC)
        a("call sha5_add")
    wptr(a, 0)
    a("ld d,h")
    a("ld e,l")
    wptr(a, 9)
    a("call sha5_add")
    a.hl(J)
    a("inc (hl)")
    a("ld a,(hl)")
    a("cp #16")
    a("jp nz,sha5_sched")
    a("jp sha5_loop")

    a.label("sha5_done")
    ptr_from_p(a, 2)
    a.hl(S)
    a("ld b,#8")
    a.label("sha5_out")
    chain(a, ["ld a,(de)", "add a,(hl)", "ld (de),a", "inc de", "inc l"],
          ["ld a,(de)", "adc a,(hl)", "ld (de),a", "inc de", "inc l"])
    a.hl_plus8()
    a("dec b")
    a("jr nz,sha5_out")
    a.hl(P)
    a("ld a,(hl+)")
    a("ld h,(hl)")
    a("ld l,a")
    a("ld sp,hl")
    a("add sp,#4")
    a("ret")

    subroutines(a)


def build():
    a = Asm()
    routine(a)
    return a


def emit(a, path):
    out = ["; " + __doc__.strip().splitlines()[0],
           "; Generated by tools/gen/sha512_sm83.py: edit that, not this.",
           "",
           "\t.module sha512_sm83",
           "\t.globl _sha512_block_sm83",
           "\t.globl _sha512_K",
           "",
           "\t.area _CODE_1",
           ""]
    for label, ins, comment in a.code:
        if label:
            out.append(f"{label}:" + (":" if label.startswith("_") else ""))
        elif ins:
            out.append(f"\t{ins}" + (f"\t\t; {comment}" if comment else ""))
        else:
            out.append(f"; {comment}")
    out.append("")
    out.append("_sha512_K::")
    for k in K:
        out.append("\t.db " + ", ".join(f"0x{b:02X}" for b in k.to_bytes(8, "little")))
    with open(path, "w") as f:
        f.write("\n".join(out) + "\n")


def reference(h, block):
    """The compression function in Python, from the standard."""
    rotr = lambda x, n: ((x >> n) | (x << (64 - n))) & (2**64 - 1)  # noqa: E731
    w = list(struct.unpack(">16Q", block))
    for t in range(16, 80):
        s0 = rotr(w[t - 15], 1) ^ rotr(w[t - 15], 8) ^ (w[t - 15] >> 7)
        s1 = rotr(w[t - 2], 19) ^ rotr(w[t - 2], 61) ^ (w[t - 2] >> 6)
        w.append((w[t - 16] + s0 + w[t - 7] + s1) & (2**64 - 1))
    a, b, c, d, e, f, g, hh = h
    for t in range(80):
        t1 = hh + (rotr(e, 14) ^ rotr(e, 18) ^ rotr(e, 41)) + ((e & f) ^ (~e & g)) + K[t] + w[t]
        t2 = (rotr(a, 28) ^ rotr(a, 34) ^ rotr(a, 39)) + ((a & b) ^ (a & c) ^ (b & c))
        hh, g, f, e, d, c, b, a = g, f, e, (d + t1) & (2**64 - 1), c, b, a, (t1 + t2) & (2**64 - 1)
    return [(x + y) & (2**64 - 1) for x, y in zip(h, (a, b, c, d, e, f, g, hh))]


def check(n):
    a = build()
    k_at, z_at, m_at, sp, stop = 0x5000, 0xC123, 0xC300, 0xDFF7, 0xFFF0
    cpu = SM83(a.code, {"_sha512_K": k_at})
    cpu.m[k_at:k_at + 640] = b"".join(x.to_bytes(8, "little") for x in K)
    rng = random.Random(1)
    # hashlib's SHA-512 over one padded block checks the reference first.
    msg = b"abc"
    blk = msg + b"\x80" + bytes(111 - len(msg)) + (8 * len(msg)).to_bytes(16, "big")
    h0 = list(struct.unpack(">8Q", hashlib.sha512(b"").digest()))   # not H0: any state works
    iv = [0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b, 0xa54ff53a5f1d36f1,
          0x510e527fade682d1, 0x9b05688c2b3e6c1f, 0x1f83d9abfb41bd6b, 0x5be0cd19137e2179]
    assert struct.pack(">8Q", *reference(iv, blk)) == hashlib.sha512(msg).digest()
    cases = [(iv, blk), (h0, bytes(128)), ([2**64 - 1] * 8, b"\xff" * 128)]
    cases += [([rng.getrandbits(64) for _ in range(8)], rng.randbytes(128)) for _ in range(n)]
    for i, (h, block) in enumerate(cases):
        for s in (sp, sp - 3, sp - 9):     # the frame's alignment varies with SP
            cpu.m[z_at:z_at + 64] = b"".join(x.to_bytes(8, "little") for x in h)
            cpu.m[m_at:m_at + 128] = block
            cpu.sp = s
            cpu.r.update(d=z_at >> 8, e=z_at & 0xFF, b=m_at >> 8, c=m_at & 0xFF)
            cpu.sp -= 2
            cpu.m[cpu.sp], cpu.m[cpu.sp + 1] = stop & 0xFF, stop >> 8
            cpu.cycles = 0
            cpu.run("_sha512_block_sm83", stop)
            got = [int.from_bytes(cpu.m[z_at + 8 * k:z_at + 8 * k + 8], "little") for k in range(8)]
            if got != reference(h, block) or cpu.sp != s or cpu.m[m_at:m_at + 128] != block:
                raise SystemExit(f"case {i}, SP {s:#06x}: WRONG (sp after {cpu.sp:#06x})")
    print(f"{len(cases)} blocks, each at 3 stack alignments: equal to the standard "
          f"(hashlib checks the reference); {cpu.cycles} M-cycles a block, "
          f"{cpu.cycles / 2097152 * 1000:.1f} ms at double speed")


if __name__ == "__main__":
    if sys.argv[1:2] == ["--check"]:
        check(int(sys.argv[2]) if len(sys.argv) > 2 else 20)
    else:
        emit(build(), sys.argv[1])
