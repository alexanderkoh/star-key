"""Run the ROM's native self-tests headless through the WRAM mailbox.

    python3 tools/emulator/rom_test.py build/star-key.gbc            # SHA KATs + RFC 8032 TEST 1
    python3 tools/emulator/rom_test.py ROM --vectors all               # every RFC 8032 vector
    python3 tools/emulator/rom_test.py ROM --export build/out.json     # dump computed outputs
    tools/.venv/bin/python tools/emulator/rom_test.py ROM --qr         # also show each result as a QR,
                                                                       # decode it from the screen (zxing-cpp)
    tools/.venv/bin/python tools/emulator/rom_test.py ROM --wallet     # account QR and a signed payment intent
    tools/.venv/bin/python tools/emulator/rom_test.py ROM --entropy    # entropy lab with scripted presses
    tools/.venv/bin/python tools/emulator/rom_test.py ROM --sound      # sound engine scenarios against the host build
    tools/.venv/bin/python tools/emulator/rom_test.py ROM --jam        # Jam with scripted presses, sound recorded

Everything reported comes from the ROM's memory after the SM83 computed it.
Times: "console" is the ROM's own timer (TIMA, 256 T-cycles per tick);
"emulated" is frames / 59.7275. Neither is wall-clock time of this script.
"""
import argparse
import hashlib
import hmac
import json
import os
import signal
import struct
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from emu import Emu, FPS  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
MAGIC = b"STARKEY1"
CMD_CALIBRATE, CMD_VECTOR, CMD_SHA = 1, 2, 3
CMD_INTENT, CMD_QR_SIG, CMD_BENCH, CMD_ACCOUNT, CMD_ENTROPY, CMD_SPEED = 4, 5, 6, 7, 8, 9
CMD_SOUND, CMD_JAM, CMD_RIPPLE, CMD_CART, CMD_PROFILE, CMD_CROSS, CMD_KDF = 10, 11, 12, 13, 14, 15, 16
MB_DONE = 2


class Mailbox:
    FMT = "<8sBBBBBBBB8I8H32s64s64sH256s64s"
    SIZE = struct.calcsize(FMT)

    def __init__(self, emu: Emu, boot_frames: int = 600):
        """Waits for the ROM to publish the mailbox: boot animations differ
        between emulators (SameBoy's takes about 3 s)."""
        self.emu = emu
        off = emu.find(MAGIC)
        while off is None and boot_frames > 0:
            emu.run(10)
            boot_frames -= 10
            off = emu.find(MAGIC)
        if off is None:
            raise RuntimeError("mailbox not found in WRAM: ROM did not boot")
        emu.run(30)   # let main() reach the menu
        self.off = off

    def read(self) -> dict:
        raw = self.emu.wram()[self.off:self.off + self.SIZE]
        f = struct.unpack(self.FMT, raw)
        return {
            "cmd": f[1], "state": f[2], "is_cgb": f[3], "double_speed": f[4],
            "pass_mask": f[5], "fail_mask": f[6], "progress": f[7], "vector": f[8],
            "ticks": list(f[9:17]), "frames": list(f[17:25]),
            "pk": f[25].hex(), "sig": f[26].hex(), "hash": f[27].hex(),
            "msg_len": f[28], "msg": f[29][:min(f[28], 256)].hex(), "scratch": f[30].hex(),
        }

    def write(self, field: str, value: int):
        offsets = {"cmd": 8, "state": 9, "progress": 14, "vector": 15}
        self.emu.wram_write(self.off + offsets[field], bytes([value]))

    def write_scratch(self, data: bytes):
        self.emu.wram_write(self.off + self.SIZE - 64, data[:64])

    def write_msg(self, data: bytes):
        """msg_len and msg (offsets 224 and 226): an input for CMD_KDF."""
        self.emu.wram_write(self.off + 224, struct.pack("<H", len(data)) + data[:256])

    def command(self, cmd: int, vector: int = 0, max_frames: int = 2_000_000, quiet=False) -> dict:
        self.write("state", 0)
        self.write("vector", vector)
        self.write("cmd", cmd)
        start = self.emu.frames
        last_report = time.time()
        while True:
            self.emu.run(60)
            m = self.read()
            if m["state"] == MB_DONE and m["cmd"] == 0:
                m["frames_elapsed"] = self.emu.frames - start
                return m
            if self.emu.frames - start > max_frames:
                raise TimeoutError(f"command {cmd} did not finish in {max_frames} frames")
            if not quiet and time.time() - last_report > 15:
                last_report = time.time()
                print(f"  ... {(self.emu.frames - start) / FPS:.0f} s emulated, progress {m['progress']}", flush=True)


MCYCLES_PER_TICK = 64  # TIMA at CPU/256


def secs(ticks: int, double: int) -> float:
    return ticks / (32768 if double else 16384)


B45 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:"


def base45_decode(t: str) -> bytes:
    out = bytearray()
    for i in range(0, len(t), 3):
        v = [B45.index(c) for c in t[i:i + 3]]
        n = sum(x * 45 ** k for k, x in enumerate(v))
        out += n.to_bytes(2 if len(v) == 3 else 1, "big")
    return bytes(out)


def decode_qr(img):
    """Independent decode of a screen capture with zxing-cpp."""
    try:
        import zxingcpp
    except ImportError:
        raise SystemExit("zxing-cpp missing: make venv, then run with tools/.venv/bin/python")
    for scale in (1, 3):
        im = img if scale == 1 else img.resize((img.width * scale, img.height * scale), 0)
        res = zxingcpp.read_barcodes(im, formats=zxingcpp.BarcodeFormat.QRCode)
        if res:
            return res[0].text, f"zxing-cpp, {'native 160x144' if scale == 1 else 'x3 nearest'}"
    return None, "zxing-cpp found no QR"


def qr_roundtrip(emu, mb, vector, shot, cmd=CMD_QR_SIG):
    m = mb.command(cmd, vector=vector, quiet=True)
    emu.run(10)  # let the redrawn screen reach the frame buffer
    img = emu.frame()
    img.save(shot)
    f = bytes.fromhex(m["scratch"])
    text = bytes.fromhex(m["msg"]).decode("ascii")
    decoded, how = decode_qr(img)
    sec = lambda t: secs(t, m["double_speed"]) * 1000  # noqa: E731
    return {"m": m, "version": f[0], "size": f[1], "scale": f[2], "ecc": f[3], "mask": f[4], "margin": f[5],
            "encode_ms": sec(m["ticks"][2]), "draw_ms": sec(m["ticks"][3]), "text": text,
            "decoded": decoded, "decoder": how, "shot": str(shot)}


KB_KEYS = ["abcdefghij", "klmnopqrst", "uvwxyz.-_", "1234567890"]
KB_SPEC = {".id": 0, ".my": 3, "Del": 6, "OK": 8}   # the wide keys of row 4, by start column


def kb_spec_start(c):
    return 0 if c < 3 else 3 if c < 6 else 6 if c < 8 else 8


def kb_move(r, c, key):
    """The cursor's move in src/app/pay.c, for one D-pad press."""
    starts = [0, 3, 6, 8]
    if key == "UP":
        r = r - 1 if r else 4
    elif key == "DOWN":
        r = 0 if r == 4 else r + 1
    elif r == 4:
        s = starts.index(kb_spec_start(c))
        s = (s - 1) % 4 if key == "LEFT" else (s + 1) % 4
        c = starts[s]
    elif key == "LEFT":
        c = c - 1 if c else 9
        c = 8 if r == 2 and c == 9 else c
    else:
        c = 0 if c == 9 else c + 1
        c = 0 if r == 2 and c == 9 else c
    if r == 4:
        c = kb_spec_start(c)
    elif r == 2 and c == 9:
        c = 8
    return r, c


def kb_path(start, key):
    """The shortest D-pad series from `start` to the key `key` (a character or a wide key's label)."""
    from collections import deque
    if key in KB_SPEC:
        goal = (4, KB_SPEC[key])
    else:
        goal = next((r, row.index(key)) for r, row in enumerate(KB_KEYS) if key in row)
    prev = {start: None}
    q = deque([start])
    while q:
        cur = q.popleft()
        if cur == goal:
            break
        for k in ("UP", "DOWN", "LEFT", "RIGHT"):
            nxt = kb_move(*cur, k)
            if nxt not in prev:
                prev[nxt] = (cur, k)
                q.append(nxt)
    path, cur = [], goal
    while prev[cur]:
        cur, k = prev[cur]
        path.append(k)
    return path[::-1], goal


def kb_type(start, keys):
    """Moves and A presses for a list of keys; returns them and where the cursor ends."""
    out, cur = [], start
    for key in keys:
        path, cur = kb_path(cur, key)
        out += path + ["A"]
    return out, cur


def pressed_payment(emu, mb, shot):
    """Types alice.my, 20.5 XLM on Send's keyboard (CMD_INTENT vector 2),
    with a slip deleted and refused keys on the way, as a person might.
    Returns the decoded QR, the intent parsed from it and the mailbox."""
    keys, cur = kb_type((0, 0), list("alicz"))
    keys += ["B"]                                   # the wrong letter, deleted
    more, cur = kb_type(cur, list("e"))
    keys += more + ["START"]                        # no ending yet: refused
    more, cur = kb_type(cur, [".my"])               # the ending in one key
    keys += more + ["START"]                        # on to the amount; the cursor goes to the digits
    more, cur = kb_type((3, 0), ["q"])              # a letter in the amount: refused
    keys += more
    more, cur = kb_type(cur, list("20.5") + ["OK"])
    keys += more
    mb.write("state", 0)
    mb.write("vector", 2)
    mb.write("cmd", CMD_INTENT)
    emu.run(120)   # the key was checked by the account screen: the entry is up after its fade
    for k in keys:
        emu.press(k, hold=3, after=5)
    start = emu.frames
    while True:
        emu.run(60)
        m = mb.read()
        if m["state"] == MB_DONE and m["cmd"] == 0:
            break
        if emu.frames - start > 60 * 120:
            emu.frame().save(shot)
            raise TimeoutError("the pressed payment did not finish; screen saved")
    emu.run(10)
    img = emu.frame()
    img.save(shot)
    text, how = decode_qr(img)
    it = None
    if text and text.startswith("SKEY:"):
        f = base45_decode(text[5:])
        enc = f[1:-64]
        n = enc[35]
        it = {"recipient": enc[36:36 + n].decode("latin1"), "amount": int.from_bytes(enc[37 + n:45 + n], "big"),
              "nonce": int.from_bytes(enc[45 + n:49 + n], "big")}
    return text, how, it, m, len(keys)


def entropy_run(emu, mb, seed=1):
    """Drives the entropy lab with pseudo-random presses from a fixed seed.
    The core reads input once per frame, so these timings are frame-locked:
    a negative control for the analysis, not a hardware measurement."""
    import random
    rng = random.Random(seed)
    mb.write("state", 0)
    mb.write("cmd", CMD_ENTROPY)
    emu.run(5)
    for _ in range(1000):
        m = mb.read()
        if m["state"] == MB_DONE and m["cmd"] == 0:
            break
        emu.press(rng.choice(["A", "B", "UP", "DOWN", "LEFT", "RIGHT"]), hold=rng.randint(2, 9), after=rng.randint(2, 15))
    else:
        raise TimeoutError("entropy lab did not finish")
    emu.run(10)
    raw = bytes.fromhex(m["msg"])
    deltas = list(struct.unpack(f"<{len(raw) // 2}H", raw)) if raw else None
    stats = {"events": m["ticks"][0], "min": m["ticks"][1], "max": m["ticks"][2],
             "distinct_low_bytes": m["ticks"][3], "low_nibble_counts": list(bytes.fromhex(m["scratch"])[:16])}
    return m, stats, deltas


def sound_expected():
    """Hashes of the sound scenarios from the host build of the same code."""
    exe = ROOT / "build/host/test_sound"
    if not exe.exists():
        raise SystemExit("build/host/test_sound missing: run make test-host first")
    out = subprocess.run([str(exe), "--list"], capture_output=True, text=True, check=True).stdout
    return {int(i): (int(n), h) for i, n, h in (line.split() for line in out.splitlines())}


def jam_run(emu, mb, seed=2, shot=None, haunted=False, watch=None):
    """Plays Jam with scripted presses for JAM_HARNESS_FRAMES (600) and
    records the sound: one phrase twice (new, then heard), then seeded random
    playing. Frame-locked emulator input: this checks that it works and what
    it costs, not how people play. haunted: the cartridge breaks in (sooner
    than in a real song); watch(mailbox) is called after every frame."""
    import random
    rng = random.Random(seed)
    emu.audio = bytearray()
    emu.record_audio = True
    mb.write("state", 0)
    mb.write("progress", 0)
    mb.write("vector", 1 if haunted else 0)
    mb.write("cmd", CMD_JAM)
    asked = emu.frames
    while mb.read()["progress"] != 1:   # the screen is set up and the beat has started
        if emu.frames - asked > 600:
            raise TimeoutError("Jam did not start")
        emu.run(1)
    setup = emu.frames - asked
    start = emu.frames
    state = {"shot": shot is None, "m": None}

    def hold(frames, keys=()):
        """Frame by frame, so no press reaches the menu after Jam returns."""
        for _ in range(frames):
            if state["m"] is not None:
                return
            emu.run(1, keys)
            if not state["shot"] and emu.frames - start > 430:
                emu.frame().save(shot)
                state["shot"] = True
            m = mb.read()
            if watch:
                watch(m)
            if m["state"] == MB_DONE and m["cmd"] == 0:
                state["m"] = m

    for _ in range(2):   # the same phrase twice: it scores, then it is heard
        for key in ("UP", "A", "RIGHT"):
            hold(5, [key])
            hold(10)
        hold(60)
    notes = ["DOWN", "LEFT", "RIGHT", "UP", "A"]
    while state["m"] is None:
        if emu.frames - start > 5000:
            raise TimeoutError("Jam did not finish")
        r = rng.random()
        if r < 0.55:
            hold(rng.randint(3, 20), [rng.choice(notes)])
        elif r < 0.70:   # an octave up
            hold(rng.randint(3, 20), ["B", rng.choice(notes)])
        elif r < 0.80:   # a chord
            hold(rng.randint(5, 25), rng.sample(notes, 2))
        elif r < 0.88:   # a third note while a chord is held takes the second voice
            two = rng.sample(notes, 3)
            hold(6, two[:2])
            hold(6, two)
        elif r < 0.97:   # a rest long enough to end the phrase
            hold(rng.randint(46, 70))
        else:
            hold(2, ["START"])
        hold(rng.randint(1, 10))
    m = state["m"]
    m["setup_frames"] = setup
    emu.run(30)
    emu.record_audio = False
    return m


CART_WORDS = ["SWAP", "REVERSE", "TURN", "FAST", "FLY", "DIVE", "SLOW DOWN", "STILL HERE?", "CLOSE", "I SEE YOU",
              "NOT YET", "OVERDRIVE", "I SAW THAT", "I AM NOT A GAME", "WHO IS HOLDING ME?", "BLINK",
              "NOT YOUR KEYS, NOT YOUR COINS", "NEVER SHARE YOUR SEED", "NOBODY NEEDS YOUR SEED",
              "CHECK THE ADDRESS", "THIS KEY IS PUBLIC"]   # src/app/cart.c, in order
CART_ENDS = {1: "time up", 5: "left"}   # 2 to 4 were losses, before a run could not be lost
CART_MOODS = ["music box", "waltz", "heartbeat"]
PRISM_SHARE_MAX = 0.22   # the line interrupt with the prism's colours, every 4 lines (18.4% measured)
REC_OFF, REC_LEN = 0x100, 17   # the record in cartridge RAM (platform/gbc.h); the nonce is at 0
PROF_OFF, PROF_LEN = 0x200, 50  # the account record (app/look.h)


def look_art():
    """tools/gen/look_art.py: the reference composer for the creator's screen."""
    import importlib.util
    spec = importlib.util.spec_from_file_location("look_art", ROOT / "tools/gen/look_art.py")
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def fletcher16(p: bytes) -> tuple[int, int]:
    a = b = 0
    for x in p:
        a = (a + x) % 255
        b = (b + a) % 255
    return a, b


def look_on_screen(img, la, look, x0, y0, scale, clear):
    """Compares a character drawn at (x0, y0), `scale` times its size, with
    look_art's composer: every clear pixel shows `clear`, and each band's
    colour indexes (the legs' 4 is the skin of bare legs) show one colour
    each, close to its RGB555 value. Returns (pixels wrong, groups, ok)."""
    rows = la.compose(look)
    pals = la.colours(look)
    groups, bad = {}, 0
    for y in range(32 * scale):
        for x in range(16 * scale):
            c = rows[y // scale][x // scale]
            band = 0 if y < 16 * scale else 1 if y < 24 * scale else 2
            px = img.getpixel((x0 + x, y0 + y))
            if c == 0:
                bad += px != clear
            else:
                groups.setdefault((band, c), set()).add(px)

    def near(px, rgb):
        return all(abs(px[i] - ((v >> 3 << 3) | (v >> 5))) <= 12 for i, v in enumerate(rgb))
    ok = all(len(v) == 1 and near(next(iter(v)), pals[band][c]) for (band, c), v in groups.items())
    return bad, len(groups), ok and not bad


def account_check(emu, mb, rfc_pk: str, shot) -> tuple[bool, dict]:
    """CMD_PROFILE: an account with a chosen look, made without key waits.
    Checks the record in cartridge RAM (and that nothing else there moved),
    then the character against tools/gen/look_art.py, three times its size
    on the creator and as sprites: one look in a skirt and boots, one in
    shorts with bare legs, whose skin takes other palettes (look.h)."""
    la = look_art()
    want = [3, 4, 2, 4, 2, 6, 2, 6, 1, 3]
    look = [w % n for w, n in zip(want, la.COUNTS)]
    before = emu.sram()
    mb.write_scratch(bytes(want))
    m = mb.command(CMD_PROFILE, vector=0, quiet=True)
    emu.run(12)   # the creator fades in
    img = emu.frame().convert("RGB")
    img.save(shot)
    after = emu.sram()
    p = after[PROF_OFF:PROF_OFF + PROF_LEN]
    a, b = fletcher16(p[:48])
    rec_ok = (p[:5] == b"GBCP\x01" and list(p[5:15]) == look and p[15] & 1 and p[16:48].hex() == rfc_pk
              and p[48] == a and p[49] == b and m["pk"] == rfc_pk)
    changed = [i for i in range(min(len(before), len(after))) if before[i] != after[i]]
    only = all(PROF_OFF <= i < PROF_OFF + PROF_LEN for i in changed)
    bare = [5, 6, 3, 5, 1, 3, 1, 0, 0, 2]   # pony, shades, tank top, black shorts, bare legs, red shoes
    assert la.has_skin(bare[6], bare[8])
    draws = []
    for lk in (want, bare):
        mb.write_scratch(bytes(lk))
        for vec, (x0, y0, scale), at in ((0, (56, 16, 3), (50, 20)), (5, (72, 40, 1), (40, 60))):
            mb.command(CMD_PROFILE, vector=vec, quiet=True)
            emu.run(12)
            im = emu.frame().convert("RGB")
            draws.append(("creator x3" if vec == 0 else "sprites", lk is bare,
                          *look_on_screen(im, la, lk, x0, y0, scale, im.getpixel(at))))
    drawn_ok = all(d[4] for d in draws)
    # A saved key that is not the seed's (a valid checksum, a wrong key):
    # read at "power-on", then mended from the seed before My account shows it.
    good = emu.sram()[PROF_OFF:PROF_OFF + PROF_LEN]
    bad = bytearray(good)
    bad[16:48] = bytes(range(1, 33))
    bad[48:50] = bytes(fletcher16(bytes(bad[:48])))
    emu.sram_write(PROF_OFF, bytes(bad))
    mb.command(CMD_PROFILE, vector=6, quiet=True)
    mk = mb.command(CMD_ACCOUNT, quiet=True)
    mended = emu.sram()[PROF_OFF:PROF_OFF + PROF_LEN]
    key_ok = mk["pk"] == rfc_pk and mended == good and mk["ticks"][0] > 0
    mb.command(CMD_PROFILE, vector=6, quiet=True)   # a right key: checked, the record left alone
    mk2 = mb.command(CMD_ACCOUNT, quiet=True)
    kept = emu.sram()[PROF_OFF:PROF_OFF + PROF_LEN] == good
    key_ok = key_ok and kept and mk2["pk"] == rfc_pk and mk2["ticks"][0] > 0
    print(f"  saved key not the seed's: My account shows "
          f"{'the test key' if mk['pk'] == rfc_pk else 'THE SAVED KEY'}, record "
          f"{'mended' if mended == good else 'NOT MENDED'}; a right saved key is checked and left alone: "
          f"{'yes' if kept and mk2['ticks'][0] > 0 else 'NO'}: {'OK' if key_ok else 'FAIL'}")
    ok = rec_ok and only and drawn_ok and key_ok
    info = {"look": look, "flags": p[15], "pk": p[16:48].hex(),
            "drawn": [{"where": w, "bare_legs": bl, "clear_pixels_wrong": bad, "colour_groups": g, "ok": k}
                      for w, bl, bad, g, k in draws],
            "derive_s": round(secs(m["ticks"][0], m["double_speed"]), 2)}
    print(f"Account: record {'OK' if rec_ok else 'WRONG'} (look {look}, flags {p[15]}, key "
          f"{'the RFC 8032 test 1 public key' if p[16:48].hex() == rfc_pk else p[16:48].hex()}); bytes changed "
          f"{', '.join(hex(0xA000 + i) for i in changed) and f'{hex(0xA000 + changed[0])}-{hex(0xA000 + changed[-1])}' or 'none'}"
          f" ({'all in the account record' if only else 'OUTSIDE IT'}); drawn as the reference: "
          + ", ".join(f"{w}{' bare legs' if bl else ''} {'OK' if k else f'WRONG ({bad} clear pixels off)'} ({g} colours)"
                      for w, bl, bad, g, k in draws)
          + f"; key derived in {info['derive_s']} s: {'OK' if ok else 'FAIL'}")
    return ok, info


def record(sram: bytes) -> dict | None:
    """The minigames' record, or None if blank or its checksum fails."""
    p = sram[REC_OFF:REC_OFF + REC_LEN]
    if len(p) < REC_LEN or p[:4] != b"GBCR" or p[4] not in (1, 2):
        return None
    n = 15 if p[4] == 2 else 13   # version 1 had no hits
    a = b = 0
    for x in p[:n]:
        a = (a + x) % 255
        b = (b + a) % 255
    if p[n] != a or p[n + 1] != b:
        return None
    return {"runs": p[5] | p[6] << 8, "best_score": p[7] | p[8] << 8, "best_chain": p[9],
            "last_end": p[10], "flags": p[11], "jam_songs": p[12], "hits": p[13] | p[14] << 8 if n == 15 else 0}


CART_LANE_Y = [16, 30, 44, 58, 72, 86, 100, 114]   # a lane's row in flight (lane_y in cart.c)


def prism_tables():
    """tools/gen/cart_prism.py: the prism's colours, as the ROM has them."""
    import importlib.util
    spec = importlib.util.spec_from_file_location("cart_prism", ROOT / "tools/gen/cart_prism.py")
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def prism_check(img, cp):
    """The tunnel's colours line by line against the prism's tables: band k
    (cp.LINES lines from k * cp.LINES) must show only its own dark,
    VOID[v + k * STEP], and ring colours RING[r + k * STEP + {0, 1, 2} *
    SLOT], for one ring phase r and one dark phase v over the whole frame.
    A band's first line may still show the band before's (the interrupt was
    held up by another one: the colours land a line late). Colours are
    compared in the console's 5 bits. Returns None when the frame shows too
    little of the prism (a fade, a word), else (wrong lines, late lines)."""
    N, S, ST, L = cp.N, cp.SLOT, cp.STEP, cp.LINES
    px = img.load()
    vs, rs = set(cp.VOID), set(cp.RING)
    lv, lr = [], []
    for y in range(128):
        row = {tuple(round(c * 31 / 255) for c in px[x, y]) for x in range(160)}
        lv.append(row & vs)
        lr.append(row & rs)
    if sum(1 for line in lv if line) < 64:
        return None

    def fit(lines, want):
        best = None
        for ph in range(N):
            bad, late = set(), set()
            for y, got in enumerate(lines):
                k = y // L
                if not got or got <= want(ph, k):
                    continue
                if y % L == 0 and k and got <= want(ph, k - 1):
                    late.add(y)
                else:
                    bad.add(y)
            if best is None or len(bad) < len(best[0]):
                best = (bad, late)
            if not bad:
                break
        return best
    bv, lv_ = fit(lv, lambda ph, k: {cp.VOID[(ph + ST * k) % N]})
    br, lr_ = fit(lr, lambda ph, k: {cp.RING[(ph + ST * k + j * S) % N] for j in range(3)})
    return bv | br, lv_ | lr_


def prism_seen(img, cp):
    """Lines of the play area showing any of the prism's colours."""
    px = img.load()
    allc = set(cp.VOID) | set(cp.RING)
    return sum(1 for y in range(128) if {tuple(round(c * 31 / 255) for c in px[x, y]) for x in range(160)} & allc)


def cart_run(emu, mb, vector=0, seed=3, shot=None, idle=False, fly_shot=None, screens=None):
    """Plays the cartridge game for CART_HARNESS_FRAMES (1200) with a test
    player that reads the nearest shape from the mailbox (report() in
    cart.c), aims at it, flips colour to match and fires, now and then
    charging the ring; in flight it steers to the shape's row instead. With
    `idle` it presses nothing and takes every hit. Frame-locked emulator
    input: this checks that the game runs and what a frame costs, not how
    people play. `shot` gets the first word the cartridge flashes,
    `fly_shot` the screen 200 frames into a flight; `screens`, if a list,
    gets every seventh screen with its flight state (0 in the tunnel), or
    None on the frame the state changes: its screen still shows the old one."""
    import random
    rng = random.Random(seed)
    mb.write("state", 0)
    mb.write("progress", 0)
    mb.write("vector", vector)
    mb.write("cmd", CMD_CART)
    asked = emu.frames
    while mb.read()["progress"] != 1:
        if emu.frames - asked > 600:
            raise TimeoutError("the cartridge did not start")
        emu.run(1)
    start = emu.frames
    st = {"m": None, "shot": shot is None, "prev": 0, "flown": 0, "fly": None}

    def hold(frames, keys=()):
        for _ in range(frames):
            if st["m"] is not None:
                return
            emu.run(1, keys)
            r = mb.read()
            if r["state"] == MB_DONE and r["cmd"] == 0:
                st["m"] = r
                return
            showing = bytes.fromhex(r["scratch"])[6] == 3   # a word set to show reaches the screen a frame later
            if not st["shot"] and showing and st["prev"]:
                emu.frame().save(shot)
                st["shot"] = True
            st["prev"] = showing
            if screens is not None and (emu.frames - start) % 7 == 0:
                state = bytes.fromhex(r["scratch"])[7]
                screens.append((state if state == st["fly"] else None, emu.frame()))
            st["fly"] = bytes.fromhex(r["scratch"])[7]
            if bytes.fromhex(r["scratch"])[7] == 2:
                st["flown"] += 1
                if fly_shot and st["flown"] == 200:
                    emu.frame().save(fly_shot)
            if emu.frames - start > 3000:
                raise TimeoutError("the cartridge did not finish")

    dirs = [["UP"], ["UP", "RIGHT"], ["RIGHT"], ["DOWN", "RIGHT"], ["DOWN"], ["DOWN", "LEFT"], ["LEFT"], ["UP", "LEFT"]]
    while st["m"] is None and idle:
        hold(10)
    while st["m"] is None:
        lane, col, player, turn, _, r, _, fly, shy = bytes.fromhex(mb.read()["scratch"])[:9]
        if fly in (1, 3):                             # the camera is panning
            hold(4)
            continue
        if fly == 2:                                  # flying: steer to the row, match, fire
            if lane == 0xFF:
                hold(rng.randint(2, 6))
                continue
            dy = CART_LANE_Y[lane] - shy
            v = ["DOWN"] if dy > 3 else ["UP"] if dy < -3 else []
            if turn and v:
                v = ["UP"] if v == ["DOWN"] else ["DOWN"]
            if col != player:
                hold(2, v + ["B"])
                hold(1, v)
            if v:
                hold(rng.randint(2, 4), v)
            else:
                hold(rng.randint(2, 4), ["A"])
                hold(rng.randint(1, 3))
            continue
        if lane == 0xFF or rng.random() < 0.08:
            hold(rng.randint(2, 8))
            continue
        hold(rng.randint(3, 9))                       # reaction time
        d = dirs[(lane - turn) & 7]
        if col != player:
            hold(2, d + ["B"])
            hold(1, d)
        if rng.random() < 0.12 and r > 30:            # charge the ring
            hold(50, d + ["A"])
            hold(2, d)
        else:
            hold(rng.randint(2, 5), d + ["A"])
            hold(rng.randint(1, 4), d)
    return st["m"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--vectors", default="0", help="comma list of RFC vector indexes, or 'all'")
    ap.add_argument("--no-sha", action="store_true")
    ap.add_argument("--export", help="write computed outputs as JSON")
    ap.add_argument("--shot", help="screenshot after the last test")
    ap.add_argument("--timeout", type=int, default=1800, help="wall-clock seconds before giving up")
    ap.add_argument("--bench", action="store_true", help="per-primitive M-cycle costs, then exit")
    ap.add_argument("--kdf", action="store_true",
                    help="key-stretching and MAC candidates against hashlib, with their costs, then exit")
    ap.add_argument("--qr", action="store_true", help="show each vector result as a QR and decode the screen")
    ap.add_argument("--wallet", action="store_true", help="account QR and a signed payment intent, decoded")
    ap.add_argument("--entropy", action="store_true", help="entropy lab driven by scripted presses (seeded)")
    ap.add_argument("--normal", action="store_true", help="run everything at normal speed (the ROM boots in double)")
    ap.add_argument("--sound", action="store_true", help="sound engine scenarios, hashes against the host build")
    ap.add_argument("--jam", action="store_true", help="Jam with scripted presses; screen and sound saved beside the ROM")
    ap.add_argument("--account", action="store_true",
                    help="an account made through the harness: its record and the creator's character")
    ap.add_argument("--cart", action="store_true",
                    help="the cartridge game: line interrupt cost, a test player, calm mode, the record beside the nonce")
    a = ap.parse_args()

    signal.signal(signal.SIGALRM, lambda *_: (_ for _ in ()).throw(TimeoutError("wall-clock timeout")))
    signal.alarm(a.timeout)

    rfc = json.loads((ROOT / "tests/vectors/rfc8032_ed25519.json").read_text())["vectors"]
    emu = Emu(a.rom)
    emu.run(90)
    mb = Mailbox(emu)
    boot = mb.read()
    core = Path(os.environ.get("GBC_LIBRETRO_CORE") or "mgba_libretro").stem.replace("_libretro", "")
    print(f"booted on {core}: cgb={boot['is_cgb']} double_speed={boot['double_speed']} after {emu.frames} frames")
    out_core = core
    if a.normal:
        m = mb.command(CMD_SPEED, vector=0)
        print(f"switched to normal speed: double_speed={m['double_speed']}")
        if m["double_speed"]:
            raise SystemExit("the ROM did not leave double speed")
    fails = 0
    out = {"rom": Path(a.rom).name, "emulator": out_core, "results": []}
    if a.kdf:
        pat = lambda n, k: bytes((i * 7 + k * 31 + 3) & 0xFF for i in range(n))
        pw, salt = pat(32, 1), pat(16, 2)
        jobs = [("HMAC-SHA-512, 32 B key, 16 B message", 0, 0),
                ("PBKDF2-HMAC-SHA-512, 1 iteration", 1, 1), ("PBKDF2-HMAC-SHA-512, 10 iterations", 1, 10),
                ("PBKDF2-HMAC-SHA-512, 50 iterations", 1, 50),
                ("BLAKE2s-256 keyed, 64 B", 2, 64), ("BLAKE2s-256 keyed, 1024 B", 2, 1024),
                ("scrypt r=1 p=1, N=16 (2 KiB)", 3, 16), ("scrypt r=1 p=1, N=64 (8 KiB)", 3, 64),
                ("scrypt r=1 p=1, N=128 (16 KiB)", 3, 128)]
        rows = []
        for name, kind, param in jobs:
            mb.write_msg(pw)
            mb.write_scratch(param.to_bytes(2, "little") + salt)
            m = mb.command(CMD_KDF, vector=kind, quiet=True)
            if kind == 0:
                want = hmac.new(pw, salt, hashlib.sha512).hexdigest()
            elif kind == 1:
                want = hashlib.pbkdf2_hmac("sha512", pw, salt, param, 64).hex()
            elif kind == 2:
                want = hashlib.blake2s(bytes((i * 7 + 3) & 0xFF for i in range(param)), key=pw, digest_size=32).hexdigest()
            else:
                want = hashlib.scrypt(pw, salt=salt, n=param, r=1, p=1, dklen=32).hex()
            ok = not m["fail_mask"] and m["hash"][:len(want)] == want
            fails += not ok
            sec_ = secs(m["ticks"][0], m["double_speed"])
            rows.append({"name": name, "kind": kind, "param": param, "ok": ok,
                         "mcycles": m["ticks"][0] * MCYCLES_PER_TICK, "console_s": round(sec_, 3)})
            print(f"  {name}: {sec_ * 1000:,.0f} ms ({m['ticks'][0] * MCYCLES_PER_TICK:,} M-cycles), "
                  f"{'equals hashlib' if ok else 'WRONG'}")
        mc = {(r["kind"], r["param"]): r["mcycles"] for r in rows}
        per_iter = (mc[1, 50] - mc[1, 10]) / 40
        per_b2 = (mc[2, 1024] - mc[2, 64]) / 15
        per_blk = (mc[3, 128] - mc[3, 16]) / 112
        hz = 2 ** 21 if boot["double_speed"] else 2 ** 20
        print(f"  per PBKDF2 iteration {per_iter:,.0f} M-cycles ({per_iter / hz * 1000:.0f} ms); "
              f"per BLAKE2s block {per_b2:,.0f} ({per_b2 / hz * 1000:.0f} ms); "
              f"per scrypt block {per_blk:,.0f} ({per_blk / hz * 1000:.0f} ms, four Salsa20/8 cores and the table moves)")
        out["results"] = rows
        if a.export:
            Path(a.export).write_text(json.dumps(out, indent=2) + "\n")
        print("KDF CANDIDATES PASSED" if not fails else f"KDF CANDIDATES FAILED ({fails})")
        sys.exit(1 if fails else 0)
    if a.bench:
        m = mb.command(CMD_BENCH)
        names = [("fe25519_mul", 100), ("fe25519_square", 100), ("fe25519_add", 100), ("fe25519_sub", 100),
                 ("sha512 (32 B, 1 block)", 1), ("sc25519_from64bytes", 1), ("fe25519_invert", 1), ("fe25519_cmov", 100)]
        for (n, reps), t in zip(names, m["ticks"]):
            mc = t * MCYCLES_PER_TICK / reps
            print(f"{n:24s} {mc:10.0f} M-cycles  {mc / 2097152 * 1000:9.2f} ms double speed")
        return

    if not a.no_sha:
        m = mb.command(CMD_SHA)
        ok = (m["pass_mask"] & 0x0C) == 0x0C and not m["fail_mask"]
        print(f"SHA-512 and SHA-256 KATs: {'PASS' if ok else 'FAIL'}; 1 KiB: SHA-512 "
              f"{secs(m['ticks'][2], m['double_speed']) * 1000:.0f} ms, SHA-256 "
              f"{secs(m['ticks'][3], m['double_speed']) * 1000:.0f} ms console time")
        fails += 0 if ok else 1

    idx = range(len(rfc)) if a.vectors == "all" else [int(x) for x in a.vectors.split(",") if x]
    for i in idx:
        v = rfc[i]
        t0 = time.time()
        m = mb.command(CMD_VECTOR, vector=i)
        pk_ok = m["pk"] == v["pk"]
        sig_ok = m["sig"] == v["sig"]
        rom_pk = bool(m["pass_mask"] & 1)
        rom_sig = bool(m["pass_mask"] & 2)
        kg = secs(m["ticks"][0], m["double_speed"])
        sg = secs(m["ticks"][1], m["double_speed"])
        print(f"RFC8032 TEST {v['name']}: pubkey {'PASS' if pk_ok else 'FAIL'} (rom says {'PASS' if rom_pk else 'FAIL'}), "
              f"signature {'PASS' if sig_ok else 'FAIL'} (rom says {'PASS' if rom_sig else 'FAIL'}); "
              f"keygen {kg:.1f} s, sign {sg:.1f} s console time "
              f"({'double' if m['double_speed'] else 'normal'} speed; {m['frames_elapsed'] / FPS:.1f} s emulated in total, "
              f"{time.time() - t0:.0f} s wall)")
        fails += 0 if (pk_ok and sig_ok and rom_pk and rom_sig) else 1
        out["results"].append({"vector": v["name"], "seed_is_public_test_vector": True, "pk": m["pk"],
                               "msg": v["msg"], "sig": m["sig"], "keygen_s": round(kg, 3), "sign_s": round(sg, 3),
                               "double_speed": bool(m["double_speed"])})
        if a.qr:
            q = qr_roundtrip(emu, mb, i, Path(a.rom).parent / f"qr_rfc_{v['name'].replace('(', '_').replace(')', '')}.png")
            print(f"  QR: v{q['version']}-{'LMQH'[q['ecc']]} {q['size']}x{q['size']} modules at {q['scale']} px, "
                  f"margin {q['margin']} px; encode {q['encode_ms']:.0f} ms, draw {q['draw_ms']:.0f} ms console time; "
                  f"screen decode {'OK' if q['decoded'] == q['text'] else 'MISMATCH'} ({q['decoder']})")
            fails += 0 if q["decoded"] == q["text"] else 1
            out["results"][-1]["qr_text"] = q["decoded"]
    if a.account:
        ok, info = account_check(emu, mb, rfc[0]["pk"], Path(a.rom).parent / "account_creator.png")
        fails += 0 if ok else 1
        out["account_record"] = info
    if a.wallet:
        q = qr_roundtrip(emu, mb, 0, Path(a.rom).parent / "qr_account.png", CMD_ACCOUNT)
        ok = q["decoded"] == q["text"]
        print(f"Account: {q['text']}; QR v{q['version']}-{'LMQH'[q['ecc']]} at {q['scale']} px; "
              f"screen decode {'OK' if ok else 'MISMATCH'} ({q['decoder']})")
        fails += 0 if ok else 1
        out["account"] = {"pk": q["m"]["pk"], "qr_text": q["decoded"]}
        q = qr_roundtrip(emu, mb, 0, Path(a.rom).parent / "qr_intent.png", CMD_INTENT)
        m = q["m"]
        ok = q["decoded"] == q["text"]
        sec = lambda t: secs(t, m["double_speed"])  # noqa: E731
        print(f"Payment intent nonce {m['ticks'][5]}: message and SEP-53 hash {sec(m['ticks'][4]) * 1000:.0f} ms, "
              f"sign {sec(m['ticks'][1]):.1f} s, QR encode {sec(m['ticks'][2]):.1f} s, draw {sec(m['ticks'][3]):.1f} s "
              f"console time; QR v{q['version']}-{'LMQH'[q['ecc']]} {q['size']}x{q['size']} at {q['scale']} px, "
              f"margin {q['margin']} px; screen decode {'OK' if ok else 'MISMATCH'} ({q['decoder']})")
        fails += 0 if ok else 1
        out["intent"] = {"pk": m["pk"], "sig": m["sig"], "sep53_hash": m["hash"][:64], "qr_text": q["decoded"],
                         "sign_s": round(sec(m["ticks"][1]), 3)}
        # A cancelled intent takes no nonce: cancel at the review, then sign one.
        n0 = m["ticks"][5]
        before = emu.sram()[:9]
        mb.command(CMD_INTENT, vector=1, quiet=True)
        kept = emu.sram()[:9] == before
        m2 = mb.command(CMD_INTENT, vector=0, quiet=True)
        ok = kept and m2["ticks"][5] == n0 + 1
        print(f"  cancelled at the review: nonce counter {'untouched' if kept else 'CHANGED'}; "
              f"the next signed intent has nonce {m2['ticks'][5]}, want {n0 + 1}: {'OK' if ok else 'WRONG'}")
        fails += 0 if ok else 1
        text, how, it, m3, presses = pressed_payment(emu, mb, Path(a.rom).parent / "qr_intent_pressed.png")
        want = {"recipient": "alice.my", "amount": 205_000_000, "nonce": n0 + 2}
        ok = it == want and text == bytes.fromhex(m3["msg"]).decode("ascii")
        qv = bytes.fromhex(m3["scratch"])
        print(f"  typed on the keyboard ({presses} presses, a wrong letter deleted, a name without its ending and a "
              f"letter in the amount refused): {it}, want {want}; QR v{qv[0]}-{'LMQH'[qv[3]]} at {qv[2]} px; "
              f"screen decode {'OK' if ok else 'WRONG'} ({how})")
        fails += 0 if ok else 1
        out["intent_pressed"] = {"qr_text": text, "intent": it, "presses": presses}
    if a.entropy:
        m, st, deltas = entropy_run(emu, mb)
        experimental = deltas is not None
        print(f"Entropy lab ({'experimental build, raw samples exported' if experimental else 'default build, statistics only'}): "
              f"{st['events']} transitions, delta {st['min']}..{st['max']} ticks, {st['distinct_low_bytes']} distinct low bytes")
        ok = st["events"] > 0 and sum(st["low_nibble_counts"]) == st["events"]
        speed_ok = m["ticks"][4] == 1 and m["double_speed"] == (0 if a.normal else 1)
        print(f"  samples taken at {'double' if m['ticks'][4] == 1 else 'NORMAL'} speed, "
              f"{'double' if m['double_speed'] else 'normal'} speed after leaving the lab: "
              f"{'OK' if speed_ok else 'WRONG'}")
        ok = ok and speed_ok
        if experimental:
            ok = ok and len(deltas) == st["events"] and min(deltas) == st["min"] and max(deltas) == st["max"]
            img = emu.frame()
            img.save(Path(a.rom).parent / "qr_entropy.png")
            text, how = decode_qr(img)
            page_ok = False
            if text and text.startswith("SKEY:"):
                f = base45_decode(text[5:])
                n = f[4] if len(f) > 4 else 0
                page = list(struct.unpack(f">{n}H", f[5:5 + 2 * n])) if f[0] == 3 and len(f) == 5 + 2 * n else None
                page_ok = page == deltas[:n] and f[2] == 0 and f[3] == (len(deltas) + 59) // 60
            print(f"  raw page 0 QR: {'decoded, matches the mailbox samples' if page_ok else 'MISMATCH'} ({how})")
            ok = ok and page_ok
            out["entropy_qr"] = text
        fails += 0 if ok else 1
        out["entropy"] = {"source": "emulator, scripted presses (seed 1): frame-locked input, not hardware",
                          "build": "experimental" if experimental else "default", "stats": st, "deltas": deltas}
    if a.sound:
        exp = sound_expected()
        for i in sorted(exp):
            m = mb.command(CMD_SOUND, vector=i, quiet=True)
            h, n = f"{m['ticks'][0]:08x}", m["ticks"][1]
            ok = (n, h) == exp[i]
            frames = 120 if i == 0 else 200
            ms = secs(m["ticks"][2], m["double_speed"]) * 1000
            what = "Pocket Synth's golden scenario" if i == 0 else f"Jam sound {i - 1}" if i < 5 else "the beat, drums and bass"
            print(f"Sound scenario {i} ({what}): {n} writes, hash {h}: {'matches the host build' if ok else 'MISMATCH, host ' + str(exp[i])}; "
                  f"{ms:.0f} ms console time for {frames} frames with hashing ({ms / frames:.2f} ms a frame)")
            fails += 0 if ok else 1
        out["sound"] = {str(i): {"writes": exp[i][0], "hash": exp[i][1]} for i in exp}
    if a.jam:
        here = Path(a.rom).parent
        m = jam_run(emu, mb, shot=here / "jam.png")
        emu.save_wav(here / "jam.wav")
        emu.run(20)
        emu.frame().save(here / "jam_after.png")
        t = m["ticks"]
        ms = lambda x: secs(x, m["double_speed"]) * 1000  # noqa: E731
        frames = m["frames"][0]
        pcm = struct.unpack(f"<{len(emu.audio) // 2}h", bytes(emu.audio))
        peak = max((abs(x) for x in pcm), default=0)
        glyph_max = bytes.fromhex(m["scratch"])[0]
        score, new, heard, hits = m["frames"][4:8]
        ok = (frames == 600 and t[1] > 0 and t[0] > 0 and peak > 1000 and glyph_max < 0xC0
              and new >= 1 and heard >= 1 and score >= 3 and hits > 0)
        print(f"Jam ({'double' if m['double_speed'] else 'normal'} speed): {frames} frames, {t[1]} notes, {t[0]} button changes, "
              f"{t[7]} distinct low bytes; score {score}, {new} new phrases, {heard} played again, {hits} drum hits; "
              f"sound engine {ms(t[3]) / max(frames, 1):.2f} ms a frame on average, "
              f"{ms(t[2]):.2f} ms at most; at most {ms(m['frames'][1]):.2f} ms input, {ms(m['frames'][2]):.2f} ms drawing "
              f"and phrases, {ms(m['frames'][3]):.2f} ms a window row; whole frame's work at most {ms(t[4]):.2f} ms of 16.74; "
              f"sound recorded {len(pcm) // 2 / emu.sample_rate():.1f} s, peak {peak}; font tiles end at {glyph_max:#04x}: "
              f"{'OK' if ok else 'FAIL'}")
        fails += 0 if ok else 1
        out["jam"] = {"source": "emulator, scripted presses (seed 2): frame-locked input", "frames": frames,
                      "notes": t[1], "events": t[0], "snd_max_ms": round(ms(t[2]), 3),
                      "snd_avg_ms": round(ms(t[3]) / max(frames, 1), 3), "work_max_ms": round(ms(t[4]), 3),
                      "score": score, "new_phrases": new, "played_again": heard, "drum_hits": hits}
        # The cartridge breaking in: three whispers, the tear, the record marked found.
        before = emu.sram()
        seen = {"prev": 0, "whispers": [], "tear": False}

        def watch(mm):
            w = bytes.fromhex(mm["scratch"])[3]
            if 1 <= w <= 3 and w == seen["prev"] and w not in seen["whispers"]:   # its second frame: on screen
                emu.frame().save(here / f"jam_whisper{w}.png")
                seen["whispers"].append(w)
            if w == 0x80 + 24 and not seen["tear"]:
                emu.frame().save(here / "jam_tear.png")
                seen["tear"] = True
            seen["prev"] = w

        m = jam_run(emu, mb, haunted=True, watch=watch)
        after = emu.sram()
        sc = bytes.fromhex(m["scratch"])
        r1 = record(after)
        changed = [i for i in range(min(len(before), len(after))) if before[i] != after[i]]
        ok = (sc[1] == 2 and sc[2] == 3 and m["frames"][0] < 600 and seen["whispers"] == [1, 2, 3] and seen["tear"]
              and r1 is not None and r1["flags"] & 1 and all(REC_OFF <= i < REC_OFF + REC_LEN for i in changed))
        print(f"Jam, haunted: {'taken over' if sc[1] == 2 else 'NOT taken over'} at frame {m['frames'][0]} after "
              f"{sc[2]} whispers (screenshots of {len(seen['whispers'])}, tear {'saved' if seen['tear'] else 'missing'}); "
              f"record {r1}; nonce (0xA000-0xA008) {'untouched' if not any(i < 9 for i in changed) else 'CHANGED'}: "
              f"{'OK' if ok else 'FAIL'}")
        fails += 0 if ok else 1
        out["jam"]["haunted"] = {"frames": m["frames"][0], "whispers": sc[2], "found": bool(r1 and r1["flags"] & 1)}
    if a.cart:
        here = Path(a.rom).parent
        before = emu.sram()
        m = mb.command(CMD_RIPPLE, quiet=True)
        t = m["ticks"]
        share = [1 - t[i] / t[0] for i in range(1, 6)] if t[0] else [1.0] * 5
        ok = 0 < share[1] < 0.16 and 0 < share[4] < PRISM_SHARE_MAX
        print(f"Line interrupt (the cartridge's ripple and camera, both scrolls), CPU share at double speed: every 8 lines {share[0]:.1%}, "
              f"4 lines {share[1]:.1%}, 2 lines {share[2]:.1%}, every line {share[3]:.1%}; "
              f"the game uses 4 (must stay under 16%); with the prism's colours, 4 lines {share[4]:.1%} "
              f"(no sprites, so the shortest lines; must stay under {PRISM_SHARE_MAX:.0%}): {'OK' if ok else 'FAIL'}")
        fails += 0 if ok else 1
        out["cart"] = {"source": "emulator, test player (seed 3): frame-locked input",
                       "line_irq_share": {"8": round(share[0], 4), "4": round(share[1], 4), "2": round(share[2], 4),
                                          "1": round(share[3], 4), "4_prism": round(share[4], 4)}}
        cp = prism_tables()
        prism = {"frames": 0, "late_lines": 0, "wrong": [], "flight_lines": 0, "calm_lines": 0}
        # A version 1 record, as saves made before hits were kept hold it: it must carry over.
        v1 = bytes([ord(c) for c in "GBCR"] + [1, 5, 0, 100, 0, 2, 3, 1, 4])
        a_ = b_ = 0
        for x in v1:
            a_ = (a_ + x) % 255
            b_ = (b_ + a_) % 255
        emu.sram_write(REC_OFF, v1 + bytes([a_, b_, 0, 0]))
        before = emu.sram()
        hits = 0
        # vector bit 0 calm, bits 2-3 the music; calm last, so the record ends with calm chosen
        # bit 4 (fly): the first shift is FLY, two seconds in
        for vector, name in ((0 << 2, "normal"), (0x10 | 2 << 2, "fly"), (2 << 2, "idle"), (1 << 2 | 1, "calm")):
            seen = []
            m = cart_run(emu, mb, vector, shot=here / "cart_word.png" if vector == 0 else None, idle=name == "idle",
                         fly_shot=here / "cart_fly.png" if name == "fly" else None, screens=seen)
            for state, img in seen:
                if name == "calm":
                    prism["calm_lines"] += prism_seen(img, cp)
                elif state == 2:
                    prism["flight_lines"] += prism_seen(img, cp)
                elif state == 0:
                    res = prism_check(img, cp)
                    if res is not None:
                        prism["frames"] += 1
                        prism["late_lines"] += len(res[1])
                        if res[0]:
                            prism["wrong"].append((name, sorted(res[0])[:4]))
            emu.run(10)
            if vector == 0:
                emu.frame().save(here / "cart_after.png")
            t, fr = m["ticks"], m["frames"]
            ms = lambda x: secs(x, m["double_speed"]) * 1000  # noqa: E731
            said = list(bytes.fromhex(m["scratch"])[:fr[6]])
            prof = struct.unpack("<8H", bytes.fromhex(m["msg"])[:16]) if m["msg_len"] >= 16 else (0,) * 8
            worst = "?"
            if m["msg_len"] >= 40:
                w = struct.unpack("<5H4B", bytes.fromhex(m["msg"])[26:40])
                worst = (f"#{w[4]}, start {ms(w[0]):.2f}, to logic end {ms(w[1]):.2f}, sound {ms(w[2]):.2f}, "
                         f"sprites {ms(w[3]):.2f} ms, flight state {w[5]}, heavy {w[6]}, VRAM job 0x{w[7]:02X}, {w[8]} shapes")
            flown, odf, flights, ods, splits, jumps, turns, dashes = (
                struct.unpack("<HH6B", bytes.fromhex(m["msg"])[16:26]) if m["msg_len"] >= 26 else (0,) * 8)
            end = CART_ENDS.get(fr[7], f"end {fr[7]}")
            words_ok = all(w < len(CART_WORDS) for w in said) and len(set(said)) == len(said)
            hits += fr[5]
            # nothing but the clock ends a run: the idle player takes hits and lasts the 20 s too
            ok = (fr[0] == 1200 and fr[7] == 1 and ms(t[4]) < 14.0 and words_ok
                  and (fr[5] >= 3 and t[0] == 0 if name == "idle" else t[0] > 0)
                  and (len(said) == 0 if name == "calm" else name == "idle" or len(said) >= 1)
                  and (flights == 0 if name == "calm" else True)
                  and (flights >= 1 and flown >= 400 and "FLY" in [CART_WORDS[w] for w in said if w < len(CART_WORDS)]
                       if name == "fly" else True))
            print(f"Cartridge ({name}, {CART_MOODS[(vector >> 2) & 3]}): {fr[0]} frames, {end}, {t[0]} button changes, "
                  f"score {t[1]}, best chain {fr[4]}, {fr[5]} hits; said {', '.join(CART_WORDS[w] for w in said if w < len(CART_WORDS)) or 'nothing'}; "
                  f"frame's work at most {ms(t[4]):.2f} ms of 16.74 (must stay under 14): VBlank work {ms(fr[1]):.2f}, "
                  f"to the end of the game logic {ms(t[5]):.2f}, sound {ms(t[2]):.2f}, sprites {ms(fr[2]):.2f}; "
                  f"slowest parts: VRAM job {ms(prof[0]):.2f}, word choice {ms(prof[4]):.2f}, glitch {ms(prof[3]):.2f}, "
                  f"scroll {ms(prof[1]):.2f}, waves {ms(prof[6]):.2f}; "
                  f"{flights} flights ({flown} frames flown), {ods} overdrives ({odf} frames), tricks: "
                  f"{splits} splits, {jumps} hops, {turns} colour changes, {dashes} dashes; "
                  f"worst frame {worst}: "
                  f"{'OK' if ok else 'FAIL'}")
            fails += 0 if ok else 1
            out["cart"][name] = {"frames": fr[0], "end": end, "events": t[0], "score": t[1], "best_chain": fr[4],
                                 "hits": fr[5], "music": CART_MOODS[(vector >> 2) & 3],
                                 "said": [CART_WORDS[w] for w in said if w < len(CART_WORDS)],
                                 "work_max_ms": round(ms(t[4]), 3), "snd_max_ms": round(ms(t[2]), 3),
                                 "flights": flights, "frames_flown": flown, "overdrives": ods, "overdrive_frames": odf,
                                 "splits": splits, "hops": jumps, "colour_changes": turns, "dashes": dashes}
        ok = (prism["frames"] >= 60 and not prism["wrong"] and prism["flight_lines"] == 0 and prism["calm_lines"] == 0
              and prism["late_lines"] <= prism["frames"])
        print(f"Prism: {prism['frames']} tunnel screens checked line by line against tools/gen/cart_prism.py, "
              f"wrong on {len(prism['wrong'])} {prism['wrong'][:3]}; a band's colours a line late {prism['late_lines']} times "
              f"(must stay under one a screen); prism colours in flight on {prism['flight_lines']} lines, "
              f"in calm mode on {prism['calm_lines']} (must be none): {'OK' if ok else 'FAIL'}")
        fails += 0 if ok else 1
        out["cart"]["prism"] = {k: v for k, v in prism.items() if k != "wrong"} | {"wrong_screens": len(prism["wrong"])}
        after = emu.sram()
        r0, r1 = record(before), record(after)
        changed = [i for i in range(min(len(before), len(after))) if before[i] != after[i]]
        ok = (len(after) >= REC_OFF + REC_LEN and r0 == {"runs": 5, "best_score": 100, "best_chain": 2, "last_end": 3,
                                                         "flags": 1, "jam_songs": 4, "hits": 0}
              and r1 is not None and r1["runs"] == 9 and r1["jam_songs"] == 4
              and r1["hits"] == (r0["hits"] if r0 else 0) + hits
              and r1["flags"] & 3 == 3 and all(REC_OFF <= i < REC_OFF + REC_LEN for i in changed))
        print(f"Record in cartridge RAM, from a version 1 record ({r0['runs'] if r0 else '?'} runs, found): {r1}; "
              f"bytes changed by the runs: "
              f"{', '.join(hex(0xA000 + i) for i in changed) or 'none'}; nonce (0xA000-0xA008) "
              f"{'untouched' if not any(i < 9 for i in changed) else 'CHANGED'}: {'OK' if ok else 'FAIL'}")
        fails += 0 if ok else 1
        out["cart"]["record"] = r1
    if a.shot:
        emu.frame().resize((480, 432)).save(a.shot)
    if a.export:
        Path(a.export).write_text(json.dumps(out, indent=1) + "\n")
        print(f"exported {a.export}")
    print("ROM TESTS PASSED" if not fails else f"ROM TESTS FAILED ({fails})")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
