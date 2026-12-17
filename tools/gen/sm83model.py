"""An assembler-level model of the SM83 for the generators in tools/gen.

The generators build their routines as lists of sdas instructions (Asm),
write them out as .s files, and run the same list here: registers, the Z and
C flags, memory and M-cycles, against a reference in Python. A run can also
record every instruction it executes and every memory access it makes (the
trace), so a check can show that a routine does the same thing, at the same
addresses, whatever its inputs.

Code addresses are instruction indexes: `ld hl,#label` loads the index and
`jp (hl)` jumps to it, and word tables (Asm.words) hold indexes too. The
real assembler puts byte addresses in the same places. Memory is a flat
64 KiB: no ROM or work RAM banks; writes below 0x8000 (the cartridge's bank
registers) are kept and traced with their value.
"""
import re


class Asm:
    def __init__(self):
        self.code = []      # (label or None, instruction or None, comment)
        self.tables = []    # (label, [label, ...]): .dw tables of code labels

    def __call__(self, ins, comment=""):
        self.code.append((None, ins, comment))

    def label(self, name):
        self.code.append((name, None, ""))

    def note(self, comment):
        self.code.append((None, None, comment))

    def words(self, name, labels):
        self.tables.append((name, list(labels)))

    # Pointers into a stack frame. ldhl reaches 0..127 in three M-cycles and
    # clobbers the flags; further out it is ld hl + add hl,sp.
    def hl(self, off):
        if off <= 127:
            self(f"ldhl sp,#{off}")
        else:
            self(f"ld hl,#{off}")
            self("add hl,sp")

    def de(self, off):
        self.hl(off)
        self("ld d,h")
        self("ld e,l")

    def bc(self, off):
        self.hl(off)
        self("ld b,h")
        self("ld c,l")

    def hl_plus8(self):   # HL += 8 when it may cross a page; keeps B, C, D, E
        self("ld a,l")
        self("add a,#8")
        self("ld l,a")
        self("adc a,h")
        self("sub l")
        self("ld h,a")

    def lines(self):
        """The routine as sdas source lines."""
        out = []
        for label, ins, comment in self.code:
            if label:
                out.append(f"{label}:" + (":" if label.startswith("_") else ""))
            elif ins:
                out.append(f"\t{ins}" + (f"\t\t; {comment}" if comment else ""))
            else:
                out.append(f"; {comment}")
        for name, labels in self.tables:
            out.append(f"{name}:")
            for i in range(0, len(labels), 4):
                out.append("\t.dw " + ", ".join(labels[i:i + 4]))
        return out


class SM83:
    R8 = "abcdehl"
    ALU = ("add", "adc", "sub", "sbc", "cp", "and", "or", "xor")

    def __init__(self, code, symbols, tables=(), table_base=0x7E00):
        self.m = bytearray(0x10000)
        self.r = dict.fromkeys(self.R8, 0)
        self.sp = 0
        self.zf = self.cf = 0
        self.cycles = 0
        self.prog, self.labels = [], {}
        for label, ins, _ in code:
            if label:
                self.labels[label] = len(self.prog)
            elif ins:
                op, _, rest = ins.partition(" ")
                self.prog.append((op, [x.strip() for x in rest.split(",")] if rest else []))
        self.sym = dict(symbols)
        at = table_base
        for name, labels in tables:
            self.sym[name] = at
            for lab in labels:
                i = self.labels[lab]
                self.m[at], self.m[at + 1] = i & 0xFF, i >> 8
                at += 2
        self.trace = None          # a list to record into, or None

    # -- operands -------------------------------------------------------------

    def rr(self, n):
        if n == "sp":
            return self.sp
        if n == "af":
            return (self.r["a"] << 8) | (self.zf << 7) | (self.cf << 4)
        return (self.r[n[0]] << 8) | self.r[n[1]]

    def setrr(self, n, v):
        v &= 0xFFFF
        if n == "sp":
            self.sp = v
        elif n == "af":
            self.r["a"], self.zf, self.cf = v >> 8, (v >> 7) & 1, (v >> 4) & 1
        else:
            self.r[n[0]], self.r[n[1]] = v >> 8, v & 0xFF

    TOKEN = re.compile(r"\s*(0x[0-9A-Fa-f]+|\d+|[A-Za-z_.$][\w.$]*|[-+*()<>])")

    def imm(self, s):
        """#expr: numbers, symbols, labels, + - *, parentheses, unary <
        (low byte) and > (high byte), as sdas reads them."""
        toks = self.TOKEN.findall(s.strip().lstrip("#"))
        pos = 0

        def factor():
            nonlocal pos
            t = toks[pos]; pos += 1
            if t == "(":
                v = expr(); pos += 1
                return v
            if t == "<":
                return factor() & 0xFF
            if t == ">":
                return (factor() >> 8) & 0xFF
            if t == "-":
                return -factor()
            if t[0].isdigit():
                return int(t, 0)
            return self.sym[t] if t in self.sym else self.labels[t]

        def term():
            nonlocal pos
            v = factor()
            while pos < len(toks) and toks[pos] == "*":
                pos += 1; v *= factor()
            return v

        def expr():
            nonlocal pos
            v = term()
            while pos < len(toks) and toks[pos] in "+-":
                op = toks[pos]; pos += 1
                v = v + term() if op == "+" else v - term()
            return v

        return expr()

    def read(self, a):
        a &= 0xFFFF
        if self.trace is not None:
            self.trace.append(("r", a))
        return self.m[a]

    def write(self, a, v):
        a &= 0xFFFF
        if self.trace is not None:
            self.trace.append(("w", a, v) if a < 0x8000 else ("w", a))
        self.m[a] = v & 0xFF

    def mem_operand(self, s):
        """(c), (#n) for ldh; (#nn), (hl), (bc), (de): the address, or None."""
        if s == "(hl)":
            return self.rr("hl")
        if s in ("(bc)", "(de)"):
            return self.rr(s[1:3])
        if s.startswith("(") and s.endswith(")"):
            return self.imm(s[1:-1])
        return None

    def src8(self, s):
        """An 8-bit operand and its extra cost: register, (hl) or #n."""
        if s in self.R8:
            return self.r[s], 0
        if s == "(hl)":
            return self.read(self.rr("hl")), 1
        return self.imm(s) & 0xFF, 1

    # -- execution ------------------------------------------------------------

    def run(self, entry, stop, limit=50_000_000):
        pc = self.labels[entry]
        steps = 0
        while True:
            steps += 1
            if steps > limit:
                raise RuntimeError("no return within the step limit")
            if self.trace is not None:
                self.trace.append(pc)
            op, a = self.prog[pc]
            pc += 1
            c = 1
            if op == "ld":
                d, s = a
                if d in ("bc", "de", "hl"):
                    self.setrr(d, self.imm(s)); c = 3
                elif d == "sp":
                    if s == "hl":
                        self.sp = self.rr("hl"); c = 2
                    else:
                        self.sp = self.imm(s); c = 3
                elif s in ("(hl+)", "(hl-)"):
                    self.r["a"] = self.read(self.rr("hl"))
                    self.setrr("hl", self.rr("hl") + (1 if s == "(hl+)" else -1)); c = 2
                elif d in ("(hl+)", "(hl-)"):
                    self.write(self.rr("hl"), self.r["a"])
                    self.setrr("hl", self.rr("hl") + (1 if d == "(hl+)" else -1)); c = 2
                elif s in ("(de)", "(bc)"):
                    self.r["a"] = self.read(self.rr(s[1:3])); c = 2
                elif d in ("(de)", "(bc)"):
                    self.write(self.rr(d[1:3]), self.r["a"]); c = 2
                elif d == "(hl)":
                    v, x = self.src8(s)
                    self.write(self.rr("hl"), v); c = 2 + x
                elif d.startswith("("):              # ld (#nn),a
                    self.write(self.imm(d[1:-1]), self.r["a"]); c = 4
                elif s.startswith("(") and s != "(hl)":   # ld a,(#nn)
                    self.r["a"] = self.read(self.imm(s[1:-1])); c = 4
                else:
                    v, x = self.src8(s)
                    self.r[d] = v; c = 1 + x
            elif op == "ldh":
                d, s = a
                if d == "a":
                    adr = 0xFF00 | (self.r["c"] if s == "(c)" else self.imm(s[1:-1]) & 0xFF)
                    self.r["a"] = self.read(adr); c = 2 if s == "(c)" else 3
                else:
                    adr = 0xFF00 | (self.r["c"] if d == "(c)" else self.imm(d[1:-1]) & 0xFF)
                    self.write(adr, self.r["a"]); c = 2 if d == "(c)" else 3
            elif op == "ldhl":
                n = self.imm(a[1])
                self.cf = int((self.sp & 0xFF) + (n & 0xFF) > 0xFF)
                self.zf = 0
                self.setrr("hl", self.sp + (n - 256 if n > 127 else n)); c = 3
            elif op == "add" and a[0] == "hl":
                v = self.rr("hl") + self.rr(a[1])
                self.cf = int(v > 0xFFFF)
                self.setrr("hl", v); c = 2
            elif op == "add" and a[0] == "sp":
                self.sp = (self.sp + self.imm(a[1])) & 0xFFFF; c = 4
            elif op in self.ALU:
                v, x = self.src8(a[-1])
                acc = self.r["a"]
                if op in ("add", "adc"):
                    t = acc + v + (self.cf if op == "adc" else 0)
                    self.cf = int(t > 0xFF); t &= 0xFF
                elif op in ("sub", "sbc", "cp"):
                    t = acc - v - (self.cf if op == "sbc" else 0)
                    self.cf = int(t < 0); t &= 0xFF
                else:
                    t = acc & v if op == "and" else acc | v if op == "or" else acc ^ v
                    self.cf = 0
                self.zf = int(t == 0)
                if op != "cp":
                    self.r["a"] = t
                c = 1 + x
            elif op in ("inc", "dec"):
                d = a[0]
                step = 1 if op == "inc" else -1
                if d in ("bc", "de", "hl", "sp"):
                    self.setrr(d, self.rr(d) + step); c = 2
                elif d == "(hl)":
                    t = (self.read(self.rr("hl")) + step) & 0xFF
                    self.write(self.rr("hl"), t); self.zf = int(t == 0); c = 3
                else:
                    t = (self.r[d] + step) & 0xFF
                    self.r[d] = t; self.zf = int(t == 0)
            elif op in ("rlca", "rrca", "rla", "rra"):
                v = self.r["a"]
                if op == "rlca":
                    self.cf, t = v >> 7, ((v << 1) | (v >> 7)) & 0xFF
                elif op == "rrca":
                    self.cf, t = v & 1, (v >> 1) | ((v & 1) << 7)
                elif op == "rla":
                    self.cf, t = v >> 7, ((v << 1) & 0xFF) | self.cf
                else:
                    self.cf, t = v & 1, (v >> 1) | (self.cf << 7)
                self.r["a"] = t; self.zf = 0
            elif op in ("srl", "sla", "sra", "rr", "rl", "rrc", "rlc", "swap"):
                d = a[0]
                v = self.read(self.rr("hl")) if d == "(hl)" else self.r[d]
                if op == "srl":
                    self.cf, t = v & 1, v >> 1
                elif op == "sra":
                    self.cf, t = v & 1, (v >> 1) | (v & 0x80)
                elif op == "sla":
                    self.cf, t = v >> 7, (v << 1) & 0xFF
                elif op == "rr":
                    self.cf, t = v & 1, (v >> 1) | (self.cf << 7)
                elif op == "rl":
                    self.cf, t = v >> 7, ((v << 1) & 0xFF) | self.cf
                elif op == "rrc":
                    self.cf, t = v & 1, (v >> 1) | ((v & 1) << 7)
                elif op == "rlc":
                    self.cf, t = v >> 7, ((v << 1) | (v >> 7)) & 0xFF
                else:
                    self.cf, t = 0, ((v << 4) | (v >> 4)) & 0xFF
                self.zf = int(t == 0)
                if d == "(hl)":
                    self.write(self.rr("hl"), t); c = 4
                else:
                    self.r[d] = t; c = 2
            elif op in ("set", "res"):
                bit, d = int(a[0]), a[1]
                self.r[d] = self.r[d] | (1 << bit) if op == "set" else self.r[d] & ~(1 << bit)
                c = 2
            elif op == "cpl":
                self.r["a"] ^= 0xFF
            elif op == "scf":
                self.cf = 1
            elif op == "ccf":
                self.cf ^= 1
            elif op in ("di", "ei", "nop"):
                pass
            elif op == "push":
                v = self.rr(a[0])
                self.sp = (self.sp - 2) & 0xFFFF
                self.write(self.sp + 1, v >> 8)
                self.write(self.sp, v & 0xFF); c = 4
            elif op == "pop":
                lo = self.read(self.sp)
                hi = self.read(self.sp + 1)
                self.setrr(a[0], lo | (hi << 8))
                self.sp = (self.sp + 2) & 0xFFFF; c = 3
            elif op == "call":
                self.sp = (self.sp - 2) & 0xFFFF
                self.write(self.sp + 1, pc >> 8)
                self.write(self.sp, pc & 0xFF)
                pc = self.labels[a[0]]; c = 6
            elif op == "ret":
                ret = self.read(self.sp) | (self.read(self.sp + 1) << 8)
                self.sp = (self.sp + 2) & 0xFFFF
                self.cycles += 4
                if ret == stop:
                    return
                pc = ret
                continue
            elif op in ("jp", "jr"):
                if a == ["(hl)"]:
                    pc = self.rr("hl"); c = 1
                    if pc == stop:
                        self.cycles += c
                        return
                elif len(a) == 2:
                    take = {"z": self.zf, "nz": not self.zf, "c": self.cf, "nc": not self.cf}[a[0]]
                    c = (4 if op == "jp" else 3) if take else (3 if op == "jp" else 2)
                    if take:
                        pc = self.labels[a[1]]
                else:
                    pc = self.labels[a[0]]; c = 4 if op == "jp" else 3
            else:
                raise ValueError(f"no model for {op} {a}")
            self.cycles += c
