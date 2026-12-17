"""Does the console do the same thing whatever the secret? Signs one message
with two different public test seeds and compares, event by event, what the
CPU did: every instruction address, every memory read and write address,
and the value of every write to the cartridge's bank registers (below
0x8000) and to the work RAM bank register (0xFF70).

The ROM's CMD_CROSS derives the key from the seed the harness writes into
the mailbox (one fixed address: the RFC 8032 test seeds, public) and signs
test vector M's message (src/selftest.c). Each run boots a fresh SameBoy (its
libretro core exports the debugger hooks used here) and does exactly the same
things before the command, so the two runs can differ only through the seed.
Identical traces mean no instruction fetch, memory address, bank number or
timing in the keygen-and-sign path depends on the secret, as far as these
two seeds exercise it. A difference is reported with the first event that
differs and the nearest ROM symbol.

Usage: ct_trace.py ROM [--seeds 1,2] [--msg 4]   (RFC 8032 test indexes)
"""
import argparse
import ctypes as C
import hashlib
import json
import sys
import time
from array import array
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from emu import Emu  # noqa: E402
from rom_test import Mailbox  # noqa: E402

CMD_CROSS = 15
CORE = Path(__file__).resolve().parent / "cores" / "sameboy_libretro.dylib"
VECTORS = Path(__file__).resolve().parents[2] / "tests" / "vectors" / "rfc8032_ed25519.json"
CHUNK = 1 << 20
EXEC = C.CFUNCTYPE(None, C.c_void_p, C.c_uint16, C.c_uint8)
READ = C.CFUNCTYPE(C.c_uint8, C.c_void_p, C.c_uint16, C.c_uint8)
WRITE = C.CFUNCTYPE(C.c_bool, C.c_void_p, C.c_uint16, C.c_uint8)
EV_EXEC, EV_READ, EV_WRITE = 0, 1, 2


def event_text(e):
    kind, data, addr = e >> 30, (e >> 16) & 0xFF, e & 0xFFFF
    if kind == EV_EXEC:
        return f"execute {addr:#06x}"
    if kind == EV_READ:
        return f"read {addr:#06x}"
    return f"write {addr:#06x}" + (f" = {data:#04x}" if addr < 0x8000 or addr == 0xFF70 else "")


class Recorder:
    """Chunk digests of the event stream; `keep` keeps the raw events of one
    chunk (to show the first difference)."""

    def __init__(self, keep=None):
        self.buf = array("I")
        self.digests = []
        self.count = 0
        self.keep, self.kept = keep, None
        self.on = False

    def add(self, e):
        if not self.on:
            return
        self.buf.append(e)
        if len(self.buf) == CHUNK:
            self.flush()

    def flush(self):
        if self.keep == len(self.digests):
            self.kept = array("I", self.buf)
        self.digests.append(hashlib.blake2b(self.buf.tobytes(), digest_size=16).digest())
        self.count += len(self.buf)
        self.buf = array("I")


def run(rom, seed, msg_vi, keep=None):
    emu = Emu(rom, core=CORE)
    mb = Mailbox(emu)
    mb.write_scratch(seed)
    rec = Recorder(keep)
    lib = emu._lib
    gb = C.addressof(C.c_char.in_dll(lib, "gameboy"))

    def on_exec(_, addr, op):
        rec.add((EV_EXEC << 30) | addr)

    def on_read(_, addr, data):
        rec.add((EV_READ << 30) | addr)
        return data

    def on_write(_, addr, data):
        rec.add((EV_WRITE << 30) | ((data if addr < 0x8000 or addr == 0xFF70 else 0) << 16) | addr)
        return True

    cbs = (EXEC(on_exec), READ(on_read), WRITE(on_write))
    lib.GB_set_execution_callback.argtypes = [C.c_void_p, EXEC]
    lib.GB_set_read_memory_callback.argtypes = [C.c_void_p, READ]
    lib.GB_set_write_memory_callback.argtypes = [C.c_void_p, WRITE]
    lib.GB_set_execution_callback(gb, cbs[0])
    lib.GB_set_read_memory_callback(gb, cbs[1])
    lib.GB_set_write_memory_callback(gb, cbs[2])
    rec.on = True
    m = mb.command(CMD_CROSS, vector=msg_vi, quiet=True)
    rec.on = False
    rec.flush()
    lib.GB_set_execution_callback(gb, EXEC(0))
    lib.GB_set_read_memory_callback(gb, READ(0))
    lib.GB_set_write_memory_callback(gb, WRITE(0))
    return rec, m


def symbols(rom):
    noi = Path(rom).with_suffix(".noi")
    out = []
    if noi.exists():
        for line in noi.read_text().splitlines():
            p = line.split()
            if len(p) == 3 and p[0] == "DEF" and not p[1].startswith(("l_", "s_", ".")):
                out.append((int(p[2], 16), p[1]))
    return sorted(out)


def nearest(syms, addr, bank=None):
    """The ROM symbol at or below a CPU address. The .noi lists a symbol of
    ROM bank n >= 2 as n << 16 | address; one of bank 1 or of fixed memory
    as the bare address. `bank` is the ROM bank mapped at 0x4000-0x7FFF
    (None when unknown, then any bank's symbol may be named)."""
    best = None
    for v, name in syms:
        a, b = v & 0xFFFF, v >> 16
        if 0x4000 <= addr < 0x8000 and bank is not None and (b or 1) != bank:
            continue
        if a <= addr and (best is None or a > best[0]):
            best = (a, name)
    return f"{best[1]}+{addr - best[0]:#x}" if best else "?"


def path_before(events, i, syms, depth=6):
    """The functions run just before event i, newest first, each named in
    the ROM bank mapped at the time (the last bank-register write seen)."""
    banks, bank = [], None
    for e in events[:i + 1]:            # forward: the bank in force at each event
        if e >> 30 == EV_WRITE and 0x2000 <= (e & 0xFFFF) < 0x3000:
            bank = (e >> 16) & 0xFF
        banks.append(bank)
    out = []
    for j in range(i, -1, -1):
        if events[j] >> 30 != EV_EXEC:
            continue
        pc = events[j] & 0xFFFF
        name = nearest(syms, pc, banks[j]).split("+")[0]
        if not out or out[-1] != name:
            out.append(name)
        if len(out) == depth:
            break
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("rom")
    ap.add_argument("--seeds", default="1,2", help="two test-vector indexes whose seeds sign")
    ap.add_argument("--msg", type=int, default=4, help="test-vector index whose message is signed")
    a = ap.parse_args()
    s1, s2 = (int(x) for x in a.seeds.split(","))
    seeds = [bytes.fromhex(v["sk"]) for v in json.loads(VECTORS.read_text())["vectors"]]
    t = time.time()
    r1, m1 = run(a.rom, seeds[s1], a.msg)
    r2, m2 = run(a.rom, seeds[s2], a.msg)
    secs = lambda m, k: m["ticks"][k] / (32768 if m["double_speed"] else 16384)
    print(f"{Path(a.rom).name}: test vector {a.msg}'s message signed with seed {s1}, then seed {s2} "
          f"(SameBoy, {time.time() - t:.0f} s wall)")
    print(f"  keygen {secs(m1, 0):.2f} s / {secs(m2, 0):.2f} s, sign {secs(m1, 1):.2f} s / {secs(m2, 1):.2f} s "
          f"console time; signatures differ: {'yes' if m1['sig'] != m2['sig'] else 'NO'}")
    first = next((i for i, (x, y) in enumerate(zip(r1.digests, r2.digests)) if x != y), None)
    if first is None and r1.count == r2.count:
        print(f"  IDENTICAL: {r1.count:,} events each (instructions, reads, writes, bank numbers)")
        return 0
    if first is None:
        print(f"  DIFFERENT: {r1.count:,} events against {r2.count:,}")
        return 1
    print(f"  DIFFERENT: {r1.count:,} events against {r2.count:,} ({r2.count - r1.count:+,})")
    k1, _ = run(a.rom, seeds[s1], a.msg, keep=first)
    k2, _ = run(a.rom, seeds[s2], a.msg, keep=first)
    i = next(j for j, (x, y) in enumerate(zip(k1.kept, k2.kept)) if x != y)
    syms = symbols(a.rom)
    print(f"  first difference at event {first * CHUNK + i:,}: "
          f"seed {s1} {event_text(k1.kept[i])}, seed {s2} {event_text(k2.kept[i])}")
    print(f"  in: {' < '.join(path_before(k1.kept, i, syms))} (newest first; the bank is"
          f" taken from the trace, so a call made before this chunk may show as ?)")
    return 1


if __name__ == "__main__":
    sys.exit(main())
