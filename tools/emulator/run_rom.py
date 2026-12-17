"""Boot a ROM headless for N frames, optionally press keys, save a screenshot.

    python3 tools/emulator/run_rom.py build/star-key.gbc --frames 120 --keys A,DOWN --shot build/screen.png
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from emu import Emu  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--frames", type=int, default=120)
    ap.add_argument("--keys", default="", help="comma-separated taps after boot, e.g. DOWN,A")
    ap.add_argument("--after", type=int, default=60, help="frames to run after the taps")
    ap.add_argument("--shot", default="build/screen.png")
    ap.add_argument("--scale", type=int, default=3)
    a = ap.parse_args()
    emu = Emu(a.rom)
    emu.run(a.frames)
    for k in filter(None, a.keys.split(",")):
        emu.press(k.strip().upper())
    if a.keys:
        emu.run(a.after)
    img = emu.frame()
    if a.scale > 1:
        from PIL import Image
        img = img.resize((img.width * a.scale, img.height * a.scale), Image.NEAREST)
    Path(a.shot).parent.mkdir(parents=True, exist_ok=True)
    img.save(a.shot)
    print(f"{emu.frames} frames ({emu.frames / 59.7275:.1f} s emulated), screenshot {a.shot}")


if __name__ == "__main__":
    main()
