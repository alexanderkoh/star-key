"""Writes src/app/cart_art.h: the cartridge game's tiles.

    python3 tools/gen/cart_art.py src/app/cart_art.h [--preview tunnel.png]

The tunnel: concentric octagons round the play centre, on 22 x 16 background
tiles (map pixels 0..175 x 0..127). The centre sits at map (92, 63.5): with
the rest scroll of 12 it shows at screen (80, 63.5), and the ripple moves
the scroll within 8..15 (see platform/lines.h). Ring i is drawn in colour
1 + i % 3, so palette cycling makes the colours drift outward. The bottom
half mirrors the top, and tiles are shared under horizontal and vertical
flips (CGB map attributes).

Tile 0 is blank. The map's attributes are complete (VRAM bank 1, palette 1,
flips), so a map row can be restored straight from ROM.

Also the sprites (ship, ring, pulse, spark, the three shapes), two
background tiles for the status line (a life, a solid square), and the
star field the ship flies through sideways: four star tiles and map rows
18 to 31, below the status line, each row with its own speed (parallax).
The camera pans down to them (per-band vertical scroll, platform/lines.h).
Every star tile's bottom line is blank: a band's scroll changes in mid-line
there, and a blank line hides it.

The tables are compiled only where CART_ART_TABLES is defined (cart_art.c),
so the art has its own bank; cart.c sees the numbers.
"""
import random
import math
import sys

W, H = 176, 128
CX, CY = 92.0, 63.5
RING0, RING_STEP = 9, 9
ATTR = 0x09   # map attribute: VRAM bank 1, palette 1 (the flip bits are added per cell)

img = [[0] * W for _ in range(H)]


def put(x, y, c):
    if 0 <= x < W and 0 <= y < H // 2:   # the top half; the bottom mirrors it
        img[y][x] = c


def seg(x0, y0, x1, y1, c):
    n = int(max(abs(x1 - x0), abs(y1 - y0))) * 2 + 1
    for j in range(n + 1):
        put(int(round(x0 + (x1 - x0) * j / n)), int(math.floor(y0 + (y1 - y0) * j / n + 0.5)), c)


i, r = 0, RING0
while r < 140:
    pts = [(CX + r * math.cos(math.pi / 8 + k * math.pi / 4), CY + r * math.sin(math.pi / 8 + k * math.pi / 4))
           for k in range(8)]
    for k in range(8):
        seg(*pts[k], *pts[(k + 1) % 8], 1 + i % 3)
    i += 1
    r += RING_STEP
for y in range(H // 2):
    img[H - 1 - y] = list(img[y])


def tile_of(px):
    """8 rows of 8 colour indices -> 16 bytes of 2bpp tile data."""
    out = []
    for row in px:
        lo = hi = 0
        for x, c in enumerate(row):
            lo |= (c & 1) << (7 - x)
            hi |= ((c >> 1) & 1) << (7 - x)
        out += [lo, hi]
    return bytes(out)


def flips(px):
    h = [list(reversed(r)) for r in px]
    return {0x00: px, 0x20: h, 0x40: px[::-1], 0x60: h[::-1]}   # attribute bits 5 (H) and 6 (V)


BLANK = bytes(16)
tiles, index = [BLANK], {BLANK: 0}   # tile 0 is blank: the map's spare columns and the tear's edge
tmap, tattr = [], []
for ty in range(H // 8):
    for tx in range(W // 8):
        px = [img[ty * 8 + y][tx * 8:tx * 8 + 8] for y in range(8)]
        found = None
        for bits, f in flips(px).items():
            key = tile_of(f)
            if key in index:
                found = (index[key], bits)
                break
        if found is None:
            index[tile_of(px)] = len(tiles)
            tiles.append(tile_of(px))
            found = (len(tiles) - 1, 0)
        tmap.append(found[0])
        tattr.append(ATTR | found[1])


def bitmap(rows, c=1):
    return tile_of([[c if ch == "#" else 0 for ch in r] for r in rows])


HIT = bitmap(["........", "........", ".##..##.", "..####..", "...##...", "..####..", ".##..##.", "........"], 3)   # x n: hit n times
SQUARE = bitmap(["........", ".######.", ".######.", ".######.", ".######.", ".######.", ".######.", "........"], 3)
T_HIT, T_SQUARE = len(tiles), len(tiles) + 1
tiles += [HIT, SQUARE]


def stars(rows):
    """Colour digits: 1 dim, 3 bright (palette 3); 1 to 3 the tunnel hues (palette 1)."""
    assert rows[7] == "........", "a star tile's bottom line stays blank"
    return tile_of([[int(ch) if ch.isdigit() else 0 for ch in r] for r in rows])


STAR_TILES = {
    "DOT":     ["........", "........", "........", "...1....", "........", "........", "........", "........"],
    "STAR":    ["........", "...1....", "..131...", "...1....", "........", "........", "........", "........"],
    "TWINKLE": ["...1....", "........", ".1.3.1..", "........", "...1....", "........", "........", "........"],
    "STREAK":  ["........", "........", "........", "3321111.", "........", "........", "........", "........"],
}
T_STAR0 = len(tiles)
tiles += [stars(r) for r in STAR_TILES.values()]
T_DOT, T_STAR, T_TWINKLE, T_STREAK = range(T_STAR0, T_STAR0 + 4)

# The star field: rows 18..31, 32 columns. Each row a speed (8.8 pixels a
# frame), its kind of star and how sparse it is; streak rows take palette 7,
# which cart.c keeps at the tunnel's old drifting hues (palette 1 itself is
# the prism's, rewritten band by band, see cart_prism.py).
STAR_ROW0, STAR_ROWS = 18, 14
SPEEDS = {"far": 0x0050, "mid": 0x00B0, "near": 0x01C0, "rush": 0x0300}
ROW_KINDS = ["far", "near", "mid", "far", "rush", "mid", "far", "near", "mid", "far", "rush", "far", "mid", "near"]
rnd = random.Random(18)
star_map, star_attr, star_v = [], [], []
for kind in ROW_KINDS:
    star_v.append(SPEEDS[kind])
    for x in range(32):
        t = 0
        if kind == "far" and rnd.random() < 0.28:
            t = T_DOT
        elif kind == "mid" and rnd.random() < 0.20:
            t = T_TWINKLE if rnd.random() < 0.3 else T_STAR
        elif kind in ("near", "rush") and rnd.random() < 0.16:
            t = T_STREAK
        star_map.append(t)
    star_attr.append(0x0F if kind in ("near", "rush") else 0x0B)   # bank 1; palette 7 (drifting hues) or 3 (ink)
assert len(tiles) <= 256, len(tiles)

SPRITES = {
    "SHIP_UP": ["...#....", "...#....", "..#.#...", "..#.#...", ".#...#..", ".#.#.#..", "#.#.#.#.", "........"],
    "SHIP_UR": ["........", ".#####..", "..#..#..", "...#.#..", "..#..#..", ".#.#.#..", "#...#...", "........"],
    "SHIP_R":  ["........", "##......", ".###....", ".#..###.", ".###....", "##......", "........", "........"],
    "RING":    ["......##", "....##..", "...#....", "..#.....", ".#......", ".#......", "#.......", "#......."],
    "PULSE":   ["........", "........", "...##...", "..####..", "..####..", "...##...", "........", "........"],
    "SPARK":   ["#..#..#.", ".#.#.#..", "........", "###.###.", "........", ".#.#.#..", "#..#..#.", "........"],
    "TRI_A":   ["...#....", "...#....", "..#.#...", "..#.#...", ".#...#..", ".#...#..", "#######.", "........"],
    "TRI_B":   ["#.......", "###.....", "#..##...", "#....##.", "#..##...", "###.....", "#.......", "........"],
    "SQ_A":    ["........", "#######.", "#.....#.", "#.....#.", "#.....#.", "#.....#.", "#######.", "........"],
    "SQ_B":    ["...#....", "..#.#...", ".#...#..", "#.....#.", ".#...#..", "..#.#...", "...#....", "........"],
    "HEX_A":   ["..###...", ".#...#..", "#.....#.", "#.....#.", "#.....#.", ".#...#..", "..###...", "........"],
    "HEX_B":   ["...#....", ".##.##..", "#.....#.", "#.....#.", "#.....#.", ".##.##..", "...#....", "........"],
}
spr = [bitmap(rows) for rows in SPRITES.values()]


def table(name, data, per=16):
    rows = [", ".join(f"0x{v:02X}" for v in data[i:i + per]) for i in range(0, len(data), per)]
    return f"static const uint8_t {name}[{len(data)}] = {{\n    " + ",\n    ".join(rows) + "\n};\n"


def main():
    out = sys.argv[1]
    defs = [f"#define CART_TUN_W {W // 8}", f"#define CART_TUN_H {H // 8}",
            f"#define CART_TUN_TILES {len(tiles)}", f"#define CART_TUN_ATTR 0x{ATTR:02X}", "#define CART_T_BLANK 0",
            f"#define CART_T_HIT {T_HIT}", f"#define CART_T_SQUARE {T_SQUARE}",
            f"#define CART_SPR_TILES {len(spr)}"]
    defs += [f"#define CART_S_{name} {i}" for i, name in enumerate(SPRITES)]
    defs += [f"#define CART_STAR_ROW0 {STAR_ROW0}", f"#define CART_STAR_ROWS {STAR_ROWS}",
             "/* each star row's speed, 8.8 pixels a frame */",
             "#define CART_STAR_V { " + ", ".join(f"0x{v:04X}" for v in star_v) + " }"]
    text = ("/* Generated by tools/gen/cart_art.py: do not edit. The tunnel (tiles,\n"
            " * map, attributes), two status tiles, the star field and the sprites.\n"
            " * The tables are compiled only with CART_ART_TABLES (cart_art.c), so\n"
            " * the art has its own bank. */\n"
            "#ifndef APP_CART_ART_H\n#define APP_CART_ART_H\n#include <stdint.h>\n\n"
            + "\n".join(defs) + "\n\n#ifdef CART_ART_TABLES\n"
            + table("cart_tun_tiles", b"".join(tiles))
            + table("cart_tun_map", bytes(tmap), W // 8)
            + table("cart_tun_attr", bytes(tattr), W // 8)
            + table("cart_star_map", bytes(star_map), 32)
            + table("cart_star_attr", bytes(star_attr))
            + table("cart_spr_tiles", b"".join(spr))
            + "#endif\n\n#endif\n")
    with open(out, "w") as f:
        f.write(text)
    print(f"{out}: {len(tiles)} background tiles ({len(tiles) - 6} tunnel, 2 status, 4 stars), "
          f"{len(spr)} sprite tiles, {sum(1 for t in star_map if t)} stars")
    if "--preview" in sys.argv:
        from PIL import Image
        pal = [(4, 4, 16), (24, 72, 96), (72, 32, 112), (96, 32, 88)]
        im = Image.new("RGB", (W, H))
        for y in range(H):
            for x in range(W):
                im.putpixel((x, y), pal[img[y][x]])
        im.resize((W * 3, H * 3), Image.NEAREST).save(sys.argv[sys.argv.index("--preview") + 1])


if __name__ == "__main__":
    main()
