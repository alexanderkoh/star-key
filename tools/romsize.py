"""Print ROM header facts, size and checksum; --manifest writes a sidecar."""
import hashlib
import subprocess
import sys
from pathlib import Path

CART = {0x19: "MBC5", 0x1A: "MBC5+RAM", 0x1B: "MBC5+RAM+BATTERY", 0x00: "ROM ONLY"}
RAM = {0: "none", 2: "8 KiB", 3: "32 KiB", 4: "128 KiB", 5: "64 KiB"}


def facts(path: Path) -> dict:
    rom = path.read_bytes()
    h = rom[0x100:0x150]
    return {
        "file": path.name,
        "bytes": len(rom),
        "sha256": hashlib.sha256(rom).hexdigest(),
        "title": rom[0x134:0x143].rstrip(b"\0").decode("ascii", "replace"),
        "cgb_flag": f"0x{rom[0x143]:02X}" + (" (CGB only)" if rom[0x143] == 0xC0 else ""),
        "cartridge": CART.get(rom[0x147], f"0x{rom[0x147]:02X}"),
        "rom_size": f"{32 << rom[0x148]} KiB ({2 << rom[0x148]} banks)",
        "ram_size": RAM.get(rom[0x149], f"0x{rom[0x149]:02X}"),
        "header_checksum_ok": (sum(-b - 1 for b in h[0x34:0x4D]) & 0xFF) == rom[0x14D],
    }


def map_checks(path: Path) -> list:
    """Layout rules the assembly depends on, read from the linker map."""
    noi = path.with_suffix(".noi")   # NoICE symbols: full names, unlike the .map
    if not noi.exists():
        return []
    sym = {}
    for line in noi.read_text().splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[0] == "DEF":
            sym[parts[1]] = int(parts[2], 16)
    errors = []
    end = sym.get("_fe_sm83_end")
    if end is None or end > 0x4000:
        errors.append(f"fe_sm83 must end below 0x4000 (ends at {end and hex(end)})")
    # Bank 0 must hold the runtime, the ISRs and everything banked code calls
    # directly (see src/platform/bank.h); bank 1 holds the C crypto core.
    for area in ("_HEADER", "_HOME", "_BASE", "_CODE", "_GSINIT", "_GSFINAL", "_LIT", "_INITIALIZER"):
        s, l = sym.get(f"s_{area}"), sym.get(f"l_{area}", 0)
        if s is not None and l and s + l > 0x4000:
            errors.append(f"{area} must stay in bank 0: {s:#x}+{l:#x} ends past 0x4000")
    # Tables the assembly addresses directly: each starts its bank at 0x4000.
    want = {"_sqtab": 42}
    want.update({f"_multab_bank{b}": 2 + b for b in range(8)})
    want.update({f"_basetab_pos{i}": 10 + i for i in range(32)})
    for name, bank in want.items():
        if sym.get(name) != (bank << 16) | 0x4000:
            errors.append(f"{name} must sit at bank {bank}:0x4000, found {sym.get(name, 0):#x}")
    # Raw entropy export belongs to the experimental ROM only.
    if "experimental" not in path.name:
        leaked = sorted(k for k in sym if "export_entropy" in k)
        if leaked:
            errors.append(f"raw entropy export compiled into a non-experimental ROM: {', '.join(leaked)}")
    # Every static must sit in 0xC000-0xCFFF, which code sees whichever work
    # RAM bank is in the window; bank 1's window is the stack's alone
    # (src/platform/wram.h). The main stack's deepest write is 1,190 B below
    # 0xE000 (fill pattern, FEASIBILITY), well inside its 4 KiB.
    floor = 0xD000
    heap = sym.get("s__HEAP")
    if heap is not None and heap > floor:
        errors.append(f"static WRAM ends at {heap:#x}, into the banked window (must end by {floor:#x})")
    # The STAT interrupt is platform/lines.c's own: its vector must jump to
    # line_stat, and GBDK's LCD dispatcher (gb.lib lcd.o, which would claim
    # the same vector) must not be linked.
    stat = sym.get("_line_stat")
    if stat is not None:
        rom = path.read_bytes()
        if rom[0x48:0x4B] != bytes([0xC3, stat & 0xFF, (stat >> 8) & 0xFF]):
            errors.append(f"the STAT vector (0x48) must jump to line_stat at {stat:#x}, found {rom[0x48:0x4B].hex()}")
        if sym.get("l__HEADER_LCD0", 0) or "_add_LCD" in sym:
            errors.append("GBDK's LCD dispatcher (lcd.o) is linked: it claims the STAT vector")
    l1 = sym.get("l__CODE_1", 0)
    if l1 > 0x4000:
        errors.append(f"bank 1 overflows: {l1:#x} bytes")
    hram = sym.get("s__HRAM", 0xFF80) + sym.get("l__HRAM", 0)
    if hram > 0xFFFE:
        errors.append(f"HRAM overflows: ends at {hram:#x}")
    return errors


def main():
    path = Path(sys.argv[1])
    errs = map_checks(path)
    for e in errs:
        print("LAYOUT ERROR:", e)
    if errs:
        sys.exit(1)
    f = facts(path)
    print(f"{f['file']}: {f['bytes']} bytes, {f['cartridge']}, ROM {f['rom_size']}, RAM {f['ram_size']}, sha256 {f['sha256'][:16]}")
    if "--manifest" in sys.argv:
        try:
            commit = subprocess.check_output(["git", "rev-parse", "--short", "HEAD"], text=True).strip()
            dirty = subprocess.call(["git", "diff", "--quiet", "HEAD"]) != 0
        except Exception:
            commit, dirty = "unknown", True
        f["commit"] = commit + ("-dirty" if dirty else "")
        out = path.with_suffix(".txt")
        out.write_text("".join(f"{k}: {v}\n" for k, v in f.items()))
        print(f"wrote {out}")


if __name__ == "__main__":
    main()
