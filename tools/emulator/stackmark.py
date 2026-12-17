"""How deep does each stack go? Fills the free part of each work RAM bank's
stack area with a pattern, runs every command that uses those stacks, and
reports the deepest byte written in each.

    python3 tools/emulator/stackmark.py ROM

Bank 1 holds the main stack (from 0xE000 down); banks 2 and 3 give the QR
and the self-test their own stacks through plat_wram_call (wram.h). The
commands: SHA KATs, RFC vectors 0 and 3, a signature QR, the account, an
intent, the primitive bench and one job of each KDF candidate. A byte the
pattern happens to match would hide one level of depth, which the 0xA5
pattern makes unlikely; the figures are lower bounds of what ran, not of
what could run. Record them in FEASIBILITY (Memory).
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from emu import Emu  # noqa: E402
import rom_test as rt  # noqa: E402

FILL = 0xA5
# (name, bank, lowest address filled, end): the stack areas above each bank's data
REGIONS = [("bank 1 (main stack)", 1, 0xD000, 0xDE00), ("bank 2 (QR stack)", 2, 0xD840, 0xE000),
           ("bank 3 (self-test stack)", 3, 0xD500, 0xE000)]


def off(bank, addr):
    """Offset of a window address of `bank` in the emulator's 32 KiB work RAM."""
    return bank * 0x1000 + (addr - 0xD000)


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    e = Emu(sys.argv[1])
    e.run(90)
    mb = rt.Mailbox(e)
    for _, b, lo, hi in REGIONS:
        e.wram_write(off(b, lo), bytes([FILL]) * (hi - lo))
    for cmd, v in [(rt.CMD_SHA, 0), (rt.CMD_VECTOR, 0), (rt.CMD_VECTOR, 3), (rt.CMD_QR_SIG, 3),
                   (rt.CMD_ACCOUNT, 0), (rt.CMD_INTENT, 0), (rt.CMD_BENCH, 0)]:
        mb.command(cmd, vector=v, quiet=True)
    for kind, param in ((0, 0), (1, 3), (2, 1024), (3, 16)):
        mb.write_msg(bytes(range(32)))
        mb.write_scratch(param.to_bytes(2, "little") + bytes(16))
        mb.command(rt.CMD_KDF, vector=kind, quiet=True)
    w = e.wram()
    for name, b, lo, hi in REGIONS:
        deep = next((a for a in range(lo, hi) if w[off(b, a)] != FILL), None)
        if deep is None:
            print(f"{name}: untouched")
        else:
            print(f"{name}: deepest write {deep:#06x}, {0xE000 - deep} B below 0xE000; "
                  f"{deep - lo} B above the filled floor {lo:#06x}")


if __name__ == "__main__":
    main()
