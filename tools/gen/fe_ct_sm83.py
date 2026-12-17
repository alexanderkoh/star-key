"""Leak-free multiplication for the SM83: no secret-indexed table read, no
secret bank switch, no branch on secret data.

The default multiplier (src/crypto/fe_sm83.s) reads products from a 128 KiB
table in ROM, so each multiplication puts operand bytes on the cartridge
bus: as ROM addresses, and as the bank numbers it writes to the MBC. Its
carry handling also branches on data (`jr nc`), so the instruction fetches
show carries. This file is the same arithmetic computed instead:

  - an 8x8-bit product by shift and masked add: H holds the multiplier, and
    each `add hl,hl` shifts its next bit into the carry, which `sbc a,a`
    turns into a mask for the multiplicand: 7 M-cycles a bit, no branch;
  - rows of those products accumulated like the table version's (operand
    scanning), with the running carry kept on the stack (push/pop af);
  - the same reduction modulo 2^256 - 38, its multiply by 38 done the same
    way;
  - base-point lookup (fixed-base scalar multiplication) by reading all 129
    entries of a position's table and merging each under a mask that is
    0xFF only for the wanted one.

Every address it touches and every instruction it executes depends only on
public values (pointers, lengths, loop counters). `--check` shows that in
the model: the results equal Python's, and the trace of instructions and
memory accesses is the same for every input tried.

Usage: fe_ct_sm83.py OUT.s     write the assembly
       fe_ct_sm83.py --check   check it in the SM83 model (tools/gen/sm83model.py)
"""
import random
import sys

from sm83model import Asm, SM83

P = 2**255 - 19
SYMBOLS = {"_mul_a": 0xC368, "_mul_b": 0xFF93, "_mul_r": 0xFFB3, "_fe25519_mul_count": 0xC400,
           "__current_bank": 0xFF90, "ct_out": 0xC410, "scan_k": 0xC412, "scan_e": 0xC413,
           "scan_bank": 0xC414, "scan_dst": 0xC415, "MBC_ROMB0": 0x2000}
DATA = [("ct_out", 2), ("scan_k", 1), ("scan_e", 1), ("scan_bank", 1), ("scan_dst", 2)]
ENTRIES = 129          # base-point table entries per position: k * 256^pos * B, k = 0..128
ENTRY = 96             # bytes per entry (y+x, y-x, 2dxy)


def mul8(a, comment=True):
    """HL = B * H (L = 0 and D = 0 on entry); clobbers A, E."""
    for k in range(8):
        a("add hl,hl", "next multiplier bit to CY" if comment and k == 0 else "")
        a("sbc a,a", "0xFF or 0" if comment and k == 0 else "")
        a("and b")
        a("ld e,a")
        a("add hl,de")


def copy_loop(a, n, load, store, step, count="b"):
    a(f"ld {count},#{n}")
    lab = a.fresh()
    a.label(lab)
    a(load)
    for s in step[0]:
        a(s)
    a(store)
    for s in step[1]:
        a(s)
    a(f"dec {count}")
    a(f"jr nz,{lab}")


def routines():
    a = Asm()
    n = [0]

    def fresh():
        n[0] += 1
        return f"ct_l{n[0]}"
    a.fresh = fresh

    # --- row: R[C ..] += B * _mul_b[j0..31]; then R[C + 32 - j0] = carry ----
    a.note("Row: R[C..] += B * _mul_b[j0..31], then the final carry at the next")
    a.note("byte. In: B = multiplier, C = low byte of &R[first], D = 0, HL = ct_blk_j0.")
    a.note("Clobbers A, E, H, L; C ends at the carry byte.")
    a.label("ct_row")
    a("xor a")
    a("push af", "carry in: 0")
    a("jp (hl)")
    for j in range(32):
        a.label(f"ct_blk_{j}")
        a(f"ldh a,(#_mul_b + {j})", f"b_{j}")
        a("ld h,a")
        a("ld l,d")
        mul8(a, comment=(j == 0))
        a("ldh a,(c)", "+ R" if j == 0 else "")
        a("add a,l")
        a("ld l,a")
        a("ld a,h")
        a("adc a,d")
        a("ld h,a", "never overflows: 255*255 + 255" if j == 0 else "")
        a("pop af", "+ carry in" if j == 0 else "")
        a("add a,l")
        a("ldh (c),a")
        a("inc c")
        a("ld a,h")
        a("adc a,d", "<= 255: 255*255 + 255 + 255 < 65536" if j == 0 else "")
        a("push af", "carry out" if j == 0 else "")
    a("pop af")
    a("ldh (c),a")
    a("ret")
    a.words("ct_blocks", [f"ct_blk_{j}" for j in range(32)])

    # --- R = _mul_a * _mul_b --------------------------------------------------
    a.label("ct_mul_core")
    zero_r(a)
    a("ld d,#0")
    a("ld c,#<_mul_r")
    a.label("ct_mul_next")
    a("ld a,c")
    a("sub a,#<_mul_r", "i")
    a("ld e,a")
    a("ld hl,#_mul_a")
    a("add hl,de")
    a("ld b,(hl)", "a_i")
    a("push bc")
    a("ld hl,#ct_blk_0")
    a("call ct_row", "R[i..i+31] += a_i * B, R[i+32] = carry")
    a("pop bc")
    a("inc c")
    a("ld a,c")
    a("cp a,#<(_mul_r + 32)")
    a("jr nz,ct_mul_next")
    a("ret")

    # --- R = _mul_a^2 (needs _mul_b = _mul_a) ---------------------------------
    a.note("Off-diagonal products a_i * a_j (i < j) by entering the row at block")
    a.note("i + 1, then doubling, then adding the squares a_i^2.")
    a.label("ct_sqr_core")
    zero_r(a)
    a("ld d,#0")
    a("ld c,#<(_mul_r + 1)", "C = &R[2i + 1]")
    a.label("ct_sqr_next")
    a("ld a,c")
    a("sub a,#<(_mul_r + 1)")
    a("srl a", "i")
    a("ld e,a")
    a("ld hl,#_mul_a")
    a("add hl,de")
    a("ld b,(hl)", "a_i")
    a("inc e")
    a("ld hl,#ct_blocks")
    a("add hl,de")
    a("add hl,de", "&ct_blocks[i + 1]")
    a("ld a,(hl+)")
    a("ld h,(hl)")
    a("ld l,a")
    a("push bc")
    a("call ct_row", "R[2i+1..i+31] += a_i * a_(i+1..31), R[i+32] = carry")
    a("pop bc")
    a("inc c")
    a("inc c")
    a("ld a,c")
    a("cp a,#<(_mul_r + 63)", "rows i = 0..30")
    a("jr nz,ct_sqr_next")
    a("ld hl,#_mul_r", "double: no carry out (2 * sum < 2^512)")
    a("and a,a")
    for _ in range(64):
        a("rl (hl)")
        a("inc l")
    a("ld c,#<_mul_r", "add a_i^2 at R[2i], R[2i+1], one carry chain")
    a("and a,a")
    a("push af")
    a.label("ct_sq_next")
    a("ld a,c")
    a("sub a,#<_mul_r")
    a("srl a", "i")
    a("ld e,a")
    a("ld hl,#_mul_a")
    a("add hl,de")
    a("ld a,(hl)")
    a("ld b,a")
    a("ld h,a")
    a("ld l,d")
    mul8(a)
    a("pop af", "CY of the chain")
    a("ldh a,(c)")
    a("adc a,l")
    a("ldh (c),a")
    a("inc c")
    a("ldh a,(c)")
    a("adc a,h")
    a("ldh (c),a")
    a("inc c")
    a("push af")
    a("ld a,c")
    a("cp a,#<(_mul_r + 64)")
    a("jr nz,ct_sq_next")
    a("pop af")
    a("ret")

    # --- R[0..31] = R[0..31] + 38 * R[32..63] mod 2^256 - 38 -----------------
    a.note("As fe_sm83.s reduce_core, with the multiply by 38 done by ct_row.")
    a.label("ct_reduce")
    a("ld hl,#(_mul_r + 32)")
    a("ld de,#_mul_b")
    copy_loop(a, 32, "ld a,(hl+)", "ld (de),a", ([], ["inc e"]))
    a("ld d,#0")
    a("ld b,#38")
    a("ld c,#<_mul_r")
    a("ld hl,#ct_blk_0")
    a("call ct_row", "R[0..31] += 38 * hi, carry c <= 38 in R[32]")
    a("ldh a,(#_mul_r + 32)")
    a("ld l,a")
    a("ld h,#0")
    a("add hl,hl", "2c")
    a("ld b,h")
    a("ld c,l")
    for _ in range(4):
        a("add hl,hl")
    a("add hl,bc")
    a("add hl,bc")
    a("add hl,bc", "38c <= 1444")
    a("ld de,#_mul_r")
    a("ld a,(de)")
    a("add a,l")
    a("ld (de),a")
    a("inc e")
    a("ld a,(de)")
    a("adc a,h")
    a("ld (de),a")
    a("inc e")
    copy_loop(a, 30, "ld a,(de)", "ld (de),a", (["adc a,#0"], ["inc e"]))
    a("ld a,#0")
    a("adc a,#0", "final carry 0/1: then R < 1444")
    a("cpl")
    a("inc a", "0x00 or 0xFF")
    a("and a,#38")
    a("ld b,a")
    a("ld de,#_mul_r")
    a("ld a,(de)")
    a("add a,b")
    a("ld (de),a")
    a("inc e")
    a("ld a,(de)")
    a("adc a,#0")
    a("ld (de),a")
    a("ret")

    # --- copies -------------------------------------------------------------
    a.label("ct_save_out_copy_a", )
    a.note("ct_out = DE; _mul_a = 32 bytes at BC")
    a("ld hl,#ct_out")
    a("ld (hl),e")
    a("inc hl")
    a("ld (hl),d")
    a("ld hl,#_mul_a")
    copy_loop(a, 32, "ld a,(bc)", "ld (hl+),a", (["inc bc"], []), count="e")
    a("ret")

    a.label("ct_copy_hl_to_b")
    a.note("_mul_b = 32 bytes at HL")
    a("ld c,#<_mul_b")
    copy_loop(a, 32, "ld a,(hl+)", "ldh (c),a", ([], ["inc c"]))
    a("ret")

    a.label("ct_out_hl")
    a("ld hl,#ct_out")
    a("ld a,(hl+)")
    a("ld h,(hl)")
    a("ld l,a")
    a("ld c,#<_mul_r")
    a("ret")

    a.label("ct_store32")
    a.note("*ct_out = R[0..31]; count one field multiplication")
    a("call ct_out_hl")
    copy_loop(a, 32, "ldh a,(c)", "ld (hl+),a", (["inc c"], []))
    a("ld hl,#_fe25519_mul_count")
    a("inc (hl)")
    a("jr nz,ct_store32_end", "the count is public")
    a("inc hl")
    a("inc (hl)")
    a.label("ct_store32_end")
    a("ret")

    # --- entry points (SDCC 4.6 sdcccall(1)) ----------------------------------
    a.note("r = x * y mod 2^256 - 38   (DE = r, BC = x, stack = y)")
    a.label("_fe25519_mul_ct")
    a("call ct_save_out_copy_a")
    a("ldhl sp,#2")
    a("ld a,(hl+)")
    a("ld h,(hl)")
    a("ld l,a")
    a("call ct_copy_hl_to_b")
    a("call ct_mul_core")
    a("call ct_reduce")
    a("call ct_store32")
    a("pop hl")
    a("pop af")
    a("jp (hl)")

    a.note("r = x^2 mod 2^256 - 38   (DE = r, BC = x)")
    a.label("_fe25519_square_ct")
    a("call ct_save_out_copy_a")
    a("ld hl,#_mul_a")
    a("call ct_copy_hl_to_b")
    a("call ct_sqr_core")
    a("call ct_reduce")
    a("call ct_store32")
    a("ret")

    a.note("r[64] = a[32] * b[32]   (DE = r, BC = a, stack = b)")
    a.label("_bigint_mul256_ct")
    a("call ct_save_out_copy_a")
    a("ldhl sp,#2")
    a("ld a,(hl+)")
    a("ld h,(hl)")
    a("ld l,a")
    a("call ct_copy_hl_to_b")
    a("call ct_mul_core")
    a("call ct_out_hl")
    copy_loop(a, 64, "ldh a,(c)", "ld (hl+),a", (["inc c"], []))
    a("pop hl")
    a("pop af")
    a("jp (hl)")

    a.note("uint16_t mul8_ct(uint8_t x, uint8_t y)   (A = x, E = y; BC = x * y)")
    a.label("_mul8_ct")
    a("ld b,a")
    a("ld h,e")
    a("ld l,#0")
    a("ld d,l")
    mul8(a)
    a("ld b,h")
    a("ld c,l")
    a("ret")
    return a


def zero_r(a):
    a("xor a")
    a("ld c,#<_mul_r")
    a("ld b,#64")
    lab = a.fresh()
    a.label(lab)
    a("ldh (c),a")
    a("inc c")
    a("dec b")
    a(f"jr nz,{lab}")


def scan_routine():
    """Bank 0: it maps a base-point table bank over 0x4000-0x7FFF."""
    a = Asm()
    n = [0]

    def fresh():
        n[0] += 1
        return f"scan_l{n[0]}"
    a.fresh = fresh
    a.note(f"banked_scan96(dst, k, bank): dst = entry k of the {ENTRIES} {ENTRY}-byte entries")
    a.note("at 0x4000 in ROM bank `bank`, reading every entry (DE = dst, A = k,")
    a.note("stack = bank). Each entry is merged into _mul_b.._mul_r (96 bytes of")
    a.note("HRAM) under a mask that keeps the buffer except at entry k.")
    a.label("_banked_scan96")
    a("ld (#scan_k),a")
    a("ld hl,#scan_dst")
    a("ld (hl),e")
    a("inc hl")
    a("ld (hl),d")
    a("ldhl sp,#2")
    a("ld a,(hl)")
    a("ld (#scan_bank),a")
    a("ld hl,#0x4000")
    a("xor a")
    a("ld (#scan_e),a")
    a.label("scan_entry")
    a("ld a,(#scan_k)")
    a("ld b,a")
    a("ld a,(#scan_e)")
    a("xor a,b")
    a("sub a,#1", "CY only when e == k")
    a("sbc a,a")
    a("cpl")
    a("ld b,a", "keep-mask: 0x00 at entry k, else 0xFF")
    a("ld c,#<_mul_b")
    a("call scan_half")
    a("call scan_half")
    a("ld a,(#scan_e)")
    a("inc a")
    a("ld (#scan_e),a")
    a(f"cp a,#{ENTRIES}")
    a("jr nz,scan_entry")
    a("ld hl,#scan_dst")
    a("ld a,(hl+)")
    a("ld d,(hl)")
    a("ld e,a")
    a("ld c,#<_mul_b")
    copy_loop(a, ENTRY, "ldh a,(c)", "ld (de),a", (["inc c"], ["inc de"]))
    a("pop hl")
    a("inc sp")
    a("jp (hl)")
    a.note(f"{ENTRY // 2} bytes of the entry at HL, the table bank mapped with interrupts off")
    a.note("(about 560 M-cycles); the caller's bank is back before they come on.")
    a.label("scan_half")
    a("ld a,(#scan_bank)")
    a("di")
    a("ld (#MBC_ROMB0),a")
    for k in range(ENTRY // 2):
        a("ld a,(hl+)", "table byte" if k == 0 else "")
        a("ld e,a")
        a("ldh a,(c)", "buffer byte" if k == 0 else "")
        a("xor a,e")
        a("and a,b")
        a("xor a,e", "the buffer's byte, or the table's at entry k" if k == 0 else "")
        a("ldh (c),a")
        a("inc c")
    a("ldh a,(#__current_bank)")
    a("ld (#MBC_ROMB0),a")
    a("ei")
    a("ret")
    return a


def emit(path):
    a, s = routines(), scan_routine()
    out = ["; " + __doc__.strip().splitlines()[0],
           "; Generated by tools/gen/fe_ct_sm83.py: edit that, not this. Linked only",
           "; into the leak-free ROM (make leakfree).",
           "",
           "\t.module fe_ct_sm83",
           "\t.globl _fe25519_mul_ct",
           "\t.globl _fe25519_square_ct",
           "\t.globl _bigint_mul256_ct",
           "\t.globl _mul8_ct",
           "\t.globl _banked_scan96",
           "\t.globl _mul_a",
           "\t.globl _mul_b",
           "\t.globl _mul_r",
           "\t.globl _fe25519_mul_count",
           "\t.globl __current_bank",
           "",
           "MBC_ROMB0 = 0x2000",
           "",
           "\t.area _DATA"]
    out += [f"{name}:\t.ds {size}" for name, size in DATA]
    out += ["", "\t.area _CODE_1", ""] + a.lines()
    out += ["", "\t.area _CODE", ""] + s.lines()
    with open(path, "w") as f:
        f.write("\n".join(out) + "\n")


# --- the check ---------------------------------------------------------------

STOP = 0xFFFF


def machine(a):
    m = SM83(a.code, SYMBOLS, a.tables)
    m.sp = 0xDF00
    return m


def call(m, entry, de=0, bc=0, a=0, e=None, stack=None):
    m.sp = 0xDF00
    if stack is not None:
        m.sp -= len(stack)
        m.m[m.sp:m.sp + len(stack)] = bytes(stack)
    m.sp -= 2
    m.m[m.sp], m.m[m.sp + 1] = STOP & 0xFF, STOP >> 8
    m.setrr("de", de)
    m.setrr("bc", bc)
    m.r["a"] = a
    if e is not None:
        m.r["e"] = e
    m.cycles = 0
    m.run(entry, STOP)
    return m.cycles


def reduce_ref(t):
    """fe_sm83.s reduce_core on a 512-bit product."""
    lo, hi = t & (2**256 - 1), t >> 256
    u = lo + 38 * hi
    c = u >> 256
    v = (u & (2**256 - 1)) + 38 * c
    c2 = v >> 256
    return (v & (2**256 - 1)) + 38 * c2


def le(x, n=32):
    return x.to_bytes(n, "little")


def inputs(rng, n):
    edge = [0, 1, 2**256 - 1, 2**255 - 19, 2**255, (2**256 - 1) // 3, 38, 2**248]
    return edge + [rng.getrandbits(256) for _ in range(n)]


def check(n):
    rng = random.Random(25519)
    a = routines()
    m = machine(a)
    X, Y, R = 0xC500, 0xC540, 0xC580
    report = []

    def traced(entry, setup, **kw):
        setup()
        m.trace = []
        cyc = call(m, entry, **kw)
        tr, m.trace = m.trace, None
        return cyc, tr

    for name, entry, two, ref, out in (
            ("fe25519_mul_ct", "_fe25519_mul_ct", True, lambda x, y: reduce_ref(x * y), 32),
            ("fe25519_square_ct", "_fe25519_square_ct", False, lambda x, y: reduce_ref(x * x), 32),
            ("bigint_mul256_ct", "_bigint_mul256_ct", True, lambda x, y: x * y, 64)):
        first, cycles = None, None
        xs, ys = inputs(rng, n), inputs(rng, n)
        rng.shuffle(ys)
        for x, y in zip(xs, ys):
            def setup():
                m.m[X:X + 32] = le(x)
                m.m[Y:Y + 32] = le(y)
            cyc, tr = traced(entry, setup, de=R, bc=X, stack=le(Y, 2) if two else None)
            got = int.from_bytes(m.m[R:R + out], "little")
            want = ref(x, y)
            if got != want:
                return f"{name}: WRONG for x={x:#x} y={y:#x}: {got:#x}, want {want:#x}"
            if out == 32 and (got >= 2**256 or got % P != (x * (y if two else x)) % P):
                return f"{name}: not congruent for x={x:#x}"
            if first is None:
                first, cycles = tr, cyc
            elif tr != first or cyc != cycles:
                return f"{name}: the trace or the time depends on the inputs (x={x:#x})"
        report.append(f"{name} {cycles} M-cycles")

    first = None
    pairs = [(x, y) for x in (0, 1, 2, 127, 128, 255) for y in (0, 1, 255, 254, 128)]
    pairs += [(rng.randrange(256), rng.randrange(256)) for _ in range(40 * n)]
    for x, y in pairs:
        m.trace = []
        cyc = call(m, "_mul8_ct", a=x, e=y)
        tr, m.trace = m.trace, None
        if m.rr("bc") != x * y:
            return f"mul8_ct: WRONG for {x} * {y}: {m.rr('bc')}"
        if first is None:
            first, c8 = tr, cyc
        elif tr != first or cyc != c8:
            return f"mul8_ct: the trace or the time depends on the inputs ({x}, {y})"
    report.append(f"mul8_ct {c8} M-cycles")

    s = scan_routine()
    ms = SM83(s.code, SYMBOLS)
    table = bytes(rng.getrandbits(8) for _ in range(ENTRIES * ENTRY))
    ms.m[0x4000:0x4000 + len(table)] = table
    first = None
    for k in [0, 1, 2, 64, 127, 128] + [rng.randrange(ENTRIES) for _ in range(n // 2)]:
        ms.trace = []
        ms.m[0xC600:0xC600 + ENTRY] = bytes(ENTRY)
        cyc = call(ms, "_banked_scan96", de=0xC600, a=k, stack=[17])
        tr, ms.trace = ms.trace, None
        if bytes(ms.m[0xC600:0xC600 + ENTRY]) != table[k * ENTRY:(k + 1) * ENTRY]:
            return f"banked_scan96: WRONG entry for k={k}"
        if first is None:
            first, cs = tr, cyc
        elif tr != first or cyc != cs:
            return f"banked_scan96: the trace or the time depends on k ({k})"
    mbc = sorted({e[2] for e in first if isinstance(e, tuple) and len(e) == 3})
    report.append(f"banked_scan96 {cs} M-cycles, bank register written with {mbc} only")
    return None, report


if __name__ == "__main__":
    if sys.argv[1:2] == ["--check"]:
        n = int(sys.argv[2]) if len(sys.argv) > 2 else 6
        res = check(n)
        if isinstance(res, str):
            print("LEAK-FREE MULTIPLY CHECK FAILED:", res)
            sys.exit(1)
        print(f"Leak-free multiply ({n} random inputs each, plus edges): results equal Python's; "
              "the same instructions and memory addresses for every input: " + "; ".join(res[1]))
    else:
        emit(sys.argv[1])
