"""Writes src/app/splash_art.h: the power-on splash ("STAR KEY", a spinning
star key, "by Bastian's Creative Studio(TM)").

    python3 tools/gen/splash_art.py src/app/splash_art.h [--preview splash.png]

Background, 20x18 cells:
  rows 2-3   STAR KEY, a 16x16 logotype: the console font at twice its size,
             pale over gold with a 2 px shadow
  row 15     the credit, in a 3x5 pixel font of our own
  the rest   night sky and stars; half the stars are in a palette the screen
             cycles, so they twinkle
Its own tiles go to VRAM bank 1 from tile 0 (0x9000), scratch for every
screen that uses it. The font comes from GBDK's gb.lib (GBDK_HOME).

Sprites (8x16, VRAM bank 0 from 0x8000): the key turns about its upright axis. Seen from the front a
turn is only a horizontal squash, so the frames for 0 to 180 degrees serve a
whole turn played forwards and back. Every frame is cut into 8x16 cells;
empty cells are dropped, equal ones shared. One palette: pale, gold, brown.
A glint (its own palette) shows at a tip when the key faces front. Sprite
positions are bytes: x and y from the key's origin, two's complement.
"""
import math, os, random, sys

GBDK = os.environ.get("GBDK_HOME", "/opt/gbdk")

# ---- colours (RGB8; the console keeps 5 bits a channel) ----
SKY = (11, 16, 48)
STAR = [(52, 62, 120), (130, 145, 220), (255, 255, 255)]   # dim, mid, bright
PALE, GOLD, DARK = (255, 244, 192), (242, 182, 48), (150, 78, 30)
SHADOW = (64, 44, 150)
CRED_DIM, CRED_HI = (120, 126, 186), (232, 232, 248)
WHITE, CYAN = (248, 248, 248), (110, 214, 255)

# background palettes, in order (colour 0 is always the sky)
BG_PALS = [
    ("STARS", [SKY, STAR[0], STAR[1], STAR[2]]),
    ("TWINKLE", [SKY, STAR[0], STAR[1], STAR[2]]),
    ("LOGO", [SKY, PALE, GOLD, SHADOW]),
    ("CREDIT", [SKY, CRED_DIM, CRED_HI, CRED_DIM]),
]
OBJ_PALS = [
    ("KEY", [SKY, PALE, GOLD, DARK]),       # colour 0 is transparent
    ("GLINT", [SKY, WHITE, CYAN, PALE]),
]

FRAMES = 13            # 0, 15, ..., 180 degrees
KEY_X, KEY_Y = 80, 78  # the key's origin on screen: the top of the shaft


def rgb555(c):
    r, g, b = (v * 31 // 255 for v in c)
    return r | g << 5 | b << 10


# ---- the font, from GBDK's library ----
def load_font():
    data = open(os.path.join(GBDK, "lib/gb/gb.lib"), "rb").read().decode("latin1")
    i = data.find("S _font_ibm Def")
    assert i > 0, "font_ibm not found in gb.lib"
    start, end = data.rfind("\nXL", 0, i), data.find("\nXL", i + 10)
    mem = {}
    for line in data[start:end].split("\n"):
        if line.startswith("T "):
            b = [int(x, 16) for x in line[2:].split()]
            a = b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24   # XL4: 4-byte addresses
            for k, v in enumerate(b[4:]):
                mem[a + k] = v
    raw = bytes(mem.get(k, 0) for k in range(max(mem) + 1))
    assert raw[0] == 5 and raw[1] == 102 and len(raw) == 946, "unexpected font_ibm layout"
    enc, tiles = raw[2:130], raw[130:]
    return {chr(c): [[tiles[enc[c] * 8 + y] >> (7 - x) & 1 for x in range(8)] for y in range(8)]
            for c in range(32, 128)}


# ---- the credit's 3x5 font: rows 0-6 (capitals 0-5, x-height 2-5, descender 6) ----
SMALL = {
    'b': ["#..", "#..", "##.", "#.#", "#.#", "##.", "..."],
    'y': ["...", "...", "#.#", "#.#", ".##", "..#", "##."],
    'B': ["##.", "#.#", "##.", "#.#", "#.#", "##.", "..."],
    'a': ["...", "...", ".##", "#.#", "#.#", ".##", "..."],
    's': ["...", "...", ".##", "#..", "..#", "##.", "..."],
    't': ["...", ".#.", "###", ".#.", ".#.", "..#", "..."],
    'i': [".", "#", ".", "#", "#", "#", "."],
    'n': ["...", "...", "##.", "#.#", "#.#", "#.#", "..."],
    "'": ["#", "#", ".", ".", ".", ".", "."],
    'C': [".##", "#..", "#..", "#..", "#..", ".##", "..."],
    'r': ["...", "...", "#.#", "##.", "#..", "#..", "..."],
    'e': ["...", "...", ".#.", "###", "#..", ".##", "..."],
    'v': ["...", "...", "#.#", "#.#", "#.#", ".#.", "..."],
    'S': [".##", "#..", ".#.", "..#", "..#", "##.", "..."],
    'u': ["...", "...", "#.#", "#.#", "#.#", ".##", "..."],
    'd': ["..#", "..#", ".##", "#.#", "#.#", ".##", "..."],
    'o': ["...", "...", ".#.", "#.#", "#.#", ".#.", "..."],
    ' ': ["..", "..", "..", "..", "..", "..", ".."],
}
TM = ["###.#...#", ".#..##.##", ".#..#.#.#"]
CREDIT = [("by ", 1), ("Bastian's Creative Studio", 2)]   # (text, colour)


# ---- the background as a 160x144 picture of palette-local colours ----
def build_background(font):
    """Returns cells: 20x18 of (kind, pixels or char, palette name)."""
    cells = [[None] * 20 for _ in range(18)]
    # logo: 8 characters at 16x16, columns 2-17, rows 2-3
    logo = "STAR KEY"
    px = [[0] * 160 for _ in range(16)]
    x0 = (160 - 16 * len(logo)) // 2
    ink = {(x0 + i * 16 + x, y) for i, ch in enumerate(logo) for y in range(16) for x in range(16)
           if font[ch][y // 2][x // 2]}
    for x, y in ink:                              # the shadow, down and right
        if y + 2 < 16:
            px[y + 2][x + 2] = 3
    for x, y in ink:
        px[y][x] = 1 if y < 8 else 2
    for r in range(2):
        for c in range(20):
            cells[2 + r][c] = ("tile", [row[c * 8:c * 8 + 8] for row in px[r * 8:r * 8 + 8]], "LOGO")
    # the credit, centred, one cell row (7 px tall, from the cell's top + 1)
    w = sum(sum(len(SMALL[c][0]) + 1 for c in t) for t, _ in CREDIT) + len(TM[0])
    line = [[0] * 160 for _ in range(8)]
    x = (160 - w) // 2
    for text, col in CREDIT:
        for c in text:
            g = SMALL[c]
            for yy, row in enumerate(g):
                for xx, ch in enumerate(row):
                    if ch == '#':
                        line[1 + yy][x + xx] = col
            x += len(g[0]) + 1
    for yy, row in enumerate(TM):
        for xx, ch in enumerate(row):
            if ch == '#':
                line[1 + yy][x + xx] = 3
    for c in range(20):
        cells[15][c] = ("tile", [row[c * 8:c * 8 + 8] for row in line], "CREDIT")
    # stars: at most one a cell, clear of the words and of the key
    rnd = random.Random(7)
    empty = [(r, c) for r in range(18) for c in range(20)
             if cells[r][c] is None and not (5 <= r <= 13 and 6 <= c <= 13)]
    rnd.shuffle(empty)
    for k, (r, c) in enumerate(empty):
        if k < 44:
            t = [[0] * 8 for _ in range(8)]
            t[rnd.randrange(1, 7)][rnd.randrange(1, 7)] = rnd.choice((1, 1, 2, 3))
            cells[r][c] = ("tile", t, "TWINKLE" if k % 2 else "STARS")
    for r in range(18):
        for c in range(20):
            if cells[r][c] is None:
                cells[r][c] = ("tile", [[0] * 8 for _ in range(8)], "STARS")
    return cells


# ---- the key ----
def star_pts(R, r, rot=-math.pi / 2):
    return [((R if k % 2 == 0 else r) * math.cos(rot + k * math.pi / 5),
             (R if k % 2 == 0 else r) * math.sin(rot + k * math.pi / 5)) for k in range(10)]


def inside(poly, x, y):
    c = False
    for i in range(len(poly)):
        x1, y1 = poly[i]
        x2, y2 = poly[(i + 1) % len(poly)]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c


def bevel_star(art, cx, cy, R, r, sx, back):
    """Each point of the star split along its ridge: the half facing the
    light (top left) pale, the other gold; seen from behind, gold and brown."""
    pts = star_pts(R, r)
    rot = -math.pi / 2
    for y in range(int(cy - R) - 1, int(cy + R) + 2):
        for x in range(int(cx - R * abs(sx)) - 1, int(cx + R * abs(sx)) + 2):
            ux, uy = (x + 0.5 - cx) / sx, y + 0.5 - cy
            if not inside(pts, ux, uy):
                continue
            a = math.atan2(uy, ux) - rot
            k = int((a % (2 * math.pi)) / (math.pi / 5))
            o = pts[k] if k % 2 == 0 else pts[(k + 1) % 10]
            ii = pts[(k + 1) % 10] if k % 2 == 0 else pts[k]
            nx, ny = ii[1] - o[1], -(ii[0] - o[0])
            if nx * o[0] + ny * o[1] < 0:
                nx, ny = -nx, -ny
            if sx < 0:
                nx = -nx
            lit = -0.6 * nx - 0.8 * ny > 0
            art[(x, y)] = (2 if lit else 3) if back else (1 if lit else 2)


def key_frame(theta):
    """Colour indices (1 pale, 2 gold, 3 brown) by (x, y) from the origin."""
    c = math.cos(theta)
    sx = c if abs(c) > 0.12 else math.copysign(0.12, c)
    back = c < 0
    art = {}
    bevel_star(art, 0, -14, 15, 6.6, sx, back)
    for y in range(-1, 26):                       # the shaft
        for x in range(-2, 2):
            art[(int(round(x * abs(sx))), y)] = (1 if x == -2 else 2) if not back else (2 if x == -2 else 3)
    for y0, y1, tx in ((14, 16, 6), (20, 24, 5)):  # the teeth
        for y in range(y0, y1 + 1):
            for x in range(2, tx + 1):
                art[(int(round(x * sx)), y)] = 2 if not back else 3
    for y in range(-18, -10):                     # the ring hole
        for x in range(-3, 4):
            if x * x + (y + 14) ** 2 <= 5.5:
                art.pop((int(round(x * abs(sx))), y), None)
    add = {}
    for (x, y) in art:                            # the outline
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            if (x + dx, y + dy) not in art:
                add[(x + dx, y + dy)] = 3
    art.update(add)
    return art


GLINT = [  # a small and a large twinkle, 8x16 cells (top half used)
    ["........", "........", "...1....", "..121...", "...1....", "........", "........", "........"],
    ["...2....", "...1....", "...1....", "2111112.", "...1....", "...1....", "...2....", "........"],
]


def tile_bytes(px):
    out = []
    for row in px:
        lo = hi = 0
        for x, v in enumerate(row):
            lo |= (v & 1) << (7 - x)
            hi |= (v >> 1 & 1) << (7 - x)
        out += [lo, hi]
    return out


def main():
    font = load_font()
    out = sys.argv[1]
    preview = sys.argv[sys.argv.index("--preview") + 1] if "--preview" in sys.argv else None
    pal_index = {n: i for i, (n, _) in enumerate(BG_PALS)}

    # background tiles (VRAM bank 1), map and attributes
    cells = build_background(font)
    bg_tiles, bg_ids, tmap, tattr = [], {}, [], []
    for r in range(18):
        for c in range(20):
            kind, val, pal = cells[r][c]
            if kind == "font":
                tmap.append(ord(val) - 32)              # bank 0, the font
                tattr.append(pal_index[pal])
                continue
            key = tuple(tuple(row) for row in val)
            if key not in bg_ids:
                bg_ids[key] = len(bg_tiles)
                bg_tiles.append(tile_bytes(val))
            tmap.append(bg_ids[key])
            tattr.append(pal_index[pal] | 0x08)         # bank 1
    assert len(bg_tiles) <= 128, len(bg_tiles)

    # key frames, cut into 8x16 cells on a common grid
    frames = [key_frame(k * math.pi / (FRAMES - 1)) for k in range(FRAMES)]
    xs = [x for f in frames for x, _ in f]
    ys = [y for f in frames for _, y in f]
    gx0 = min(xs) - (8 - (max(xs) - min(xs) + 1) % 8) % 8 // 2
    gy0 = min(ys)
    cols = (max(xs) - gx0) // 8 + 1
    rows = (max(ys) - gy0) // 16 + 1
    pairs, pair_ids, frame_spr = [], {}, []
    for f in frames:
        sprs = []
        for gr in range(rows):
            for gc in range(cols):
                px = [[f.get((gx0 + gc * 8 + x, gy0 + gr * 16 + y), 0) for x in range(8)] for y in range(16)]
                if not any(any(row) for row in px):
                    continue
                key = tuple(tuple(row) for row in px)
                if key not in pair_ids:
                    pair_ids[key] = len(pairs)
                    pairs.append(tile_bytes(px[:8]) + tile_bytes(px[8:]))
                sprs.append((gx0 + gc * 8, gy0 + gr * 16, pair_ids[key]))
        per_line = max(sum(1 for s in sprs if s[1] == gy0 + gr * 16) for gr in range(rows))
        assert per_line + 1 <= 10, f"{per_line} sprites on a line"
        frame_spr.append(sprs)
    glint_first = len(pairs)
    for g in GLINT:
        px = [[int(ch) if ch != '.' else 0 for ch in row] for row in g] + [[0] * 8] * 8
        pairs.append(tile_bytes(px[:8]) + tile_bytes(px[8:]))
    # 8x16 pairs, all in VRAM bank 0 from 0x8000: up to 127 pairs, so the
    # count of tiles still fits set_sprite_data's byte
    assert len(pairs) <= 127, len(pairs)
    slot = lambda p: p * 2

    o = ["/* Generated by tools/gen/splash_art.py: do not edit. */",
         "#ifndef SPLASH_ART_H", "#define SPLASH_ART_H", "#include <stdint.h>", ""]
    o.append(f"#define SPLASH_BG_TILES {len(bg_tiles)}")
    o.append(f"#define SPLASH_OBJ_TILES {len(pairs) * 2}")
    o.append(f"#define SPLASH_FRAMES {FRAMES}")
    o.append(f"#define SPLASH_KEY_X {KEY_X}")
    o.append(f"#define SPLASH_KEY_Y {KEY_Y}")
    o.append(f"#define SPLASH_MAX_SPR {max(len(s) for s in frame_spr)}")
    o.append(f"#define SPLASH_GLINT_TILE {slot(glint_first)}  /* +2: the large one */")
    o.append(f"#define SPLASH_PAL_TWINKLE {pal_index['TWINKLE']}")
    o.append(f"#define SPLASH_BG_PALS {len(BG_PALS)}")
    o.append(f"#define SPLASH_OBJ_PALS {len(OBJ_PALS)}")
    o.append("")
    o.append("#ifdef SPLASH_ART_DATA")
    def arr(name, typ, vals, per=16):
        o.append(f"static const {typ} {name}[{len(vals)}] = {{")
        for i in range(0, len(vals), per):
            o.append("    " + ", ".join(str(v) if typ != "uint8_t" or name.endswith(("map", "attr")) else f"0x{v:02X}" for v in vals[i:i + per]) + ",")
        o.append("};")
    arr("splash_bg", "uint8_t", [b for t in bg_tiles for b in t])
    arr("splash_obj", "uint8_t", [b for p in pairs for b in p])
    arr("splash_map", "uint8_t", tmap, 20)
    arr("splash_attr", "uint8_t", tattr, 20)
    # palettes for the fades: stored inverted (XOR 0x7FFF), so scaling them
    # towards 0 and inverting back fades towards white, as the menus do
    inv = [rgb555(c) ^ 0x7FFF for _, p in BG_PALS + OBJ_PALS for c in p]
    o.append(f"static const uint16_t splash_pal_inv[{len(inv)}] = {{")
    o.append("    " + ", ".join(f"0x{v:04X}" for v in inv) + ",")
    o.append("};")
    o.append("/* the twinkle palette's colours 1-3 are rotated through these */")
    o.append("static const uint16_t splash_star_lv[3] = { " + ", ".join(f"0x{rgb555(c):04X}" for c in STAR) + " };")
    o.append(f"static const uint16_t splash_sky = 0x{rgb555(SKY):04X};")
    o.append("/* each frame's sprites: x, y from the key's origin, tile */")
    starts, flat = [], []
    for s in frame_spr:
        starts.append(len(flat) // 3)
        for x, y, p in s:
            flat += [x & 0xFF, y & 0xFF, slot(p)]
    starts.append(len(flat) // 3)
    o.append(f"static const uint8_t splash_frame_start[{len(starts)}] = {{ " + ", ".join(map(str, starts)) + " };")
    o.append(f"static const uint8_t splash_spr[{len(flat)}] = {{")
    for i in range(0, len(flat), 15):
        o.append("    " + ", ".join(str(v) for v in flat[i:i + 15]) + ",")
    o.append("};")
    o.append("#endif")
    o.append("")
    o.append("#endif")
    open(out, "w").write("\n".join(o) + "\n")
    print(f"{out}: {len(bg_tiles)} background tiles, {len(pairs)} sprite tile pairs, "
          f"{FRAMES} frames, at most {max(len(s) for s in frame_spr)} sprites a frame, "
          f"{rows} rows x {cols} columns, grid from ({gx0}, {gy0})")

    if preview:
        from PIL import Image
        cols_rgb = [p for _, p in BG_PALS]
        img = Image.new("RGB", (160, 144), SKY)
        for r in range(18):
            for c in range(20):
                kind, val, pal = cells[r][c]
                pc = dict(BG_PALS)[pal]
                if kind == "font":
                    px = [[3 if b else 0 for b in row] for row in font[val]]
                else:
                    px = val
                for y in range(8):
                    for x in range(8):
                        img.putpixel((c * 8 + x, r * 8 + y), pc[px[y][x]])
        sheet = Image.new("RGB", (160 * 4, 144), (0, 0, 0))
        for i, k in enumerate((0, 4, 8, 12)):
            im = img.copy()
            for x, y, p in frame_spr[k]:
                data = pairs[p]
                for t in range(2):
                    for yy in range(8):
                        lo, hi = data[t * 16 + yy * 2], data[t * 16 + yy * 2 + 1]
                        for xx in range(8):
                            v = (lo >> (7 - xx) & 1) | (hi >> (7 - xx) & 1) << 1
                            if v:
                                im.putpixel((KEY_X + x + xx, KEY_Y + y + t * 8 + yy), OBJ_PALS[0][1][v])
            sheet.paste(im, (i * 160, 0))
        sheet.resize((sheet.width * 3, sheet.height * 3), Image.NEAREST).save(preview)


if __name__ == "__main__":
    main()
