"""Records the pictures and the ROM file of the project page (site/) from a ROM.

    tools/.venv/bin/python tools/emulator/site_shots.py build/star-key.gbc site

Every picture is the ROM's own screen on mGBA, driven by scripted buttons.
Waits are shortened in run.webp, and the page says so.
"""
import hashlib
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from emu import Emu, FPS  # noqa: E402
from rom_test import Mailbox, cart_run, jam_run, kb_type  # noqa: E402

TICK = 1000 / FPS


class Film:
    """Frames and how long each stays; a repeated picture only stays longer."""

    def __init__(self):
        self.f, self.ms = [], []

    def add(self, img, ms):
        if self.f and img.tobytes() == self.f[-1].tobytes():
            self.ms[-1] += ms
        else:
            self.f.append(img); self.ms.append(ms)

    def save(self, path):
        self.f[0].save(path, save_all=True, append_images=self.f[1:], duration=[max(20, round(m)) for m in self.ms],
                       loop=0, lossless=True, quality=100, method=6)
        print(f"{path}: {len(self.f)} pictures, {sum(self.ms) / 1000:.1f} s, {path.stat().st_size} B")


def wallet(rom, img):
    e = Emu(rom); Mailbox(e)
    film = Film()

    def roll(frames, step=3, speed=1):   # record every step-th frame, shown `speed` times faster
        for _ in range(frames // step):
            e.run(step); film.add(e.frame(), step * TICK / speed)

    def tap(key, after=9):
        for _ in range(2):
            e.run(3, [key]); film.add(e.frame(), 3 * TICK)
        roll(after)

    def still(name):
        e.frame().save(img / f"{name}.png", optimize=True)

    e.run(220); e.press("START"); e.run(40)
    roll(45)
    for k in ("DOWN", "DOWN", "RIGHT", "RIGHT"):
        tap(k, 18)
    tap("A", 15); tap("RIGHT", 15); tap("RIGHT", 15)
    tap("A", 15); tap("DOWN", 12); tap("DOWN", 12); tap("LEFT", 15)
    tap("A", 12); tap("DOWN", 12); tap("A", 12); tap("DOWN", 40)
    still("creator")
    e.press("A"); e.run(30); e.press("A"); e.run(int(9 * FPS))   # the key screen and the key's 6 s
    e.press("B"); e.run(40); e.press("DOWN"); e.press("A"); e.run(60)   # Home, then Send
    roll(30)
    keys, cur = kb_type((0, 0), list("alice")); more, _ = kb_type(cur, [".my"])
    for k in keys + more:
        tap(k, 3)
    roll(30); still("keyboard")
    tap("START", 20)
    for k in kb_type((3, 0), list("20.5"))[0]:
        tap(k, 3)
    roll(30); e.press("START"); e.run(50)
    still("review"); roll(110)
    e.press("A"); e.run(int(4 * FPS)); still("signing"); roll(int(5.5 * FPS), 12, 5); e.run(int(2 * FPS))
    still("qr"); film.add(e.frame(), 4500)
    film.save(img / "run.webp")


def games(rom, img):
    e = Emu(rom); mb = Mailbox(e)
    frames, run = [], e.run

    def watched(n=1, keys=()):
        for _ in range(n):
            run(1, keys); frames.append(e.frame())

    e.run = watched
    cart_run(e, mb, vector=0)
    film = Film()
    for im in frames[60:960:2]:
        film.add(im, 2 * TICK)
    film.save(img / "cartridge.webp")
    frames[200].save(img / "cartridge.png", optimize=True)
    frames.clear()
    e = Emu(rom); mb = Mailbox(e); run = e.run
    e.run = watched
    jam_run(e, mb)
    frames[500].save(img / "jam.png", optimize=True)


def main():
    rom, site = Path(sys.argv[1]), Path(sys.argv[2])
    (site / "img").mkdir(parents=True, exist_ok=True)
    data = rom.read_bytes()
    (site / "star-key.gbc").write_bytes(data)
    print(f"star-key.gbc: {len(data)} B, sha256 {hashlib.sha256(data).hexdigest()} (goes in index.html, #sha)")
    wallet(rom, site / "img")
    games(rom, site / "img")


if __name__ == "__main__":
    main()
