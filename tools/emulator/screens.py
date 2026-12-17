"""Renders the screens a hardware tester should expect, driven through the
menu like a person would, into one sheet (docs/hardware/expected_screens.png).

    tools/.venv/bin/python tools/emulator/screens.py build/star-key.gbc docs/hardware/expected_screens.png
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from emu import Emu, FPS  # noqa: E402
from rom_test import Mailbox, kb_type  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

S, COLS, PAD, CAP = 3, 4, 12, 26


def main():
    rom, out = sys.argv[1], sys.argv[2]
    e = Emu(rom)
    Mailbox(e)   # waits for the boot to finish
    shots = []
    e.run(30)

    def snap(label):
        shots.append((label, e.frame().resize((160 * S, 144 * S), Image.NEAREST)))

    cur = {"home": 0}

    def home(n):   # from Home, open item n (the cursor stays where it was left)
        while cur["home"] < n:
            e.press("DOWN"); cur["home"] += 1
        while cur["home"] > n:
            e.press("UP"); cur["home"] -= 1
        e.press("A")

    def back():   # B, and the fades both ways (about 6 frames each)
        e.press("B")
        e.run(30)

    e.run(40)
    snap("0  splash (3 s)")
    e.run(150)   # the splash fades back to white, then the title fades in
    snap("0  title")
    e.press("START")
    e.run(30)
    snap("1  first power-on: new account, hair")
    for k in ("DOWN", "DOWN", "RIGHT", "RIGHT"):
        e.press(k)
    e.run(10)
    snap("2  Down: style, Right: colour")
    e.press("A"); e.press("RIGHT"); e.press("RIGHT"); e.run(10)
    snap("3  A: face and skin")
    e.press("A"); e.press("DOWN"); e.press("DOWN"); e.press("LEFT"); e.run(10)
    snap("4  top")
    e.press("A"); e.press("DOWN"); e.press("A"); e.press("DOWN"); e.run(10)
    snap("5  legs, then shoes")
    e.press("A"); e.run(30)
    snap("6  the key, said plainly")
    e.press("A"); e.run(int(3 * FPS))
    snap("7  making it (key, 7 s)")
    e.run(int(6 * FPS))
    snap("8  my account")
    back()
    snap("9  Home")
    home(1); e.run(int(2 * FPS))
    name, at = kb_type((0, 0), list("alice")); ending, _ = kb_type(at, [".my"])
    for k in name + ending:
        e.press(k)
    e.run(10); snap("10  Send: type alice, then .my")
    e.press("START"); e.run(20)
    for k in kb_type((3, 0), list("20.5"))[0]:
        e.press(k)
    e.press("START"); e.run(40); snap("11  Start, 20.5, Start: review")
    e.press("A"); e.run(int(11 * FPS)); snap("12  A: signed payment QR (10 s)")
    back()
    home(2); e.run(int(2 * FPS)); snap("13  Receive: address QR")
    back()
    home(3); e.run(30); snap("14  Play")
    back()
    home(4); e.run(30); snap("15  Tools")
    e.press("A"); e.run(int(17 * FPS)); snap("16  Crypto tests (about 16 s)")
    e.press("A"); e.run(int(6 * FPS)); snap("17  A: signature QR")
    back()
    e.press("DOWN"); e.press("A"); e.run(int(14 * FPS)); snap("18  SHA-2 tests (about 13 s)")
    back()
    e.press("DOWN"); e.press("A"); e.run(int(3 * FPS)); snap("19  Hardware info (2 s)")
    back(); back()
    home(0); e.run(30); e.press("SELECT"); e.run(30); snap("20  My account, Select: your look")

    rows = (len(shots) + COLS - 1) // COLS
    sheet = Image.new("RGB", (COLS * 160 * S + (COLS + 1) * PAD, rows * (144 * S + CAP) + (rows + 1) * PAD), (60, 60, 60))
    d = ImageDraw.Draw(sheet)
    for i, (label, im) in enumerate(shots):
        x = PAD + (i % COLS) * (160 * S + PAD)
        y = PAD + (i // COLS) * (144 * S + CAP + PAD)
        d.text((x, y + 6), label, fill=(255, 255, 255))
        sheet.paste(im, (x, y + CAP))
    sheet.save(out, optimize=True)
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
