"""Writes src/ui/ui_art.h: the menu's icons, button marks and progress cells.

    python3 tools/gen/ui_art.py src/ui/ui_art.h [--preview ui_art.png]

Background tiles, VRAM bank 0, from UI_T_BASE up: after the font (tiles 0 to
0x65, characters 32 to 127) and below 0x80, where no sprite tile reaches, so
nothing else ever writes them and they are loaded once at power-on.

In each drawing '.' is colour 0 (the paper), '+' colour 1, 'o' colour 2 and
'#' colour 3 (the ink): the palette a cell gets decides the real colours,
so one icon serves on the paper, on the selection bar and on the dark bars.
"""
import sys

BASE = 0x68   # up to 0x7F: 24 tiles

TILES = {
    "SEND": [   # a payment: an arrow, up and away
        "........",
        "..#####.",
        "....###.",
        "...####.",
        "..###.#.",
        ".###....",
        ".##.....",
        "........"],
    "KEY": [    # the account's key
        "........",
        ".##.....",
        "#..#....",
        "#..#####",
        "#..#.#.#",
        ".##.....",
        "........",
        "........"],
    "CHECK": [  # the crypto tests
        "........",
        "......##",
        ".....##.",
        "##..##..",
        ".####...",
        "..##....",
        "........",
        "........"],
    "HASH": [   # SHA-2
        "........",
        "..#..#..",
        ".######.",
        "..#..#..",
        "..#..#..",
        ".######.",
        "..#..#..",
        "........"],
    "CHIP": [   # hardware
        "..#..#..",
        ".######.",
        "##....##",
        ".#.##.#.",
        "##.##.##",
        ".#....#.",
        ".######.",
        "..#..#.."],
    "DICE": [   # the entropy lab
        ".######.",
        "#......#",
        "#.#..#.#",
        "#......#",
        "#.#..#.#",
        "#......#",
        ".######.",
        "........"],
    "PAD": [    # the games
        "........",
        ".######.",
        "#.#....#",
        "###..#.#",
        "#.#.#..#",
        "#......#",
        ".##..##.",
        "........"],
    "NOTE": [   # Jam
        "...####.",
        "...#..#.",
        "...#..#.",
        "...#..#.",
        ".###.##.",
        "####.###",
        ".##...#.",
        "........"],
    "CART": [   # the cartridge
        ".#####..",
        ".#...##.",
        ".#.#..#.",
        ".#....#.",
        ".#.##.#.",
        ".#....#.",
        ".######.",
        "........"],
    "A": [      # the A button, round like the console's
        "..####..",
        ".##..##.",
        "##.##.##",
        "##....##",
        "##.##.##",
        "##.##.##",
        ".######.",
        "..####.."],
    "B": [
        "..####..",
        ".#...##.",
        "##.##.##",
        "##...###",
        "##.##.##",
        "##...###",
        ".######.",
        "..####.."],
    "WARN": [   # a warning sign
        "...##...",
        "..####..",
        "..#..#..",
        ".##..##.",
        ".##..##.",
        "########",
        "###..###",
        "########"],
    "EMPTY": [  # a progress cell still to fill
        "........",
        "........",
        "........",
        "++++++++",
        "++++++++",
        "........",
        "........",
        "........"],
    "FULL": [   # a filled one
        "........",
        "........",
        "########",
        "########",
        "########",
        "########",
        "........",
        "........"],
    "PLUS": [   # make an account
        "........",
        "...##...",
        "...##...",
        ".######.",
        ".######.",
        "...##...",
        "...##...",
        "........"],
    "CHEV": [   # a folder: more inside
        "........",
        "..##....",
        "...##...",
        "....##..",
        "...##...",
        "..##....",
        "........",
        "........"],
}

# The title screen's star, 16 x 16 from four tiles (top left, top right,
# bottom left, bottom right): the left half in the ink, the right a shade
# lighter, so it reads as faceted.
STAR = [
    ".......##.......",
    ".......#o.......",
    "......##oo......",
    "......##oo......",
    ".....###ooo.....",
    "########oooooooo",
    ".#######ooooooo.",
    "..######oooooo..",
    "...#####ooooo...",
    "....####oooo....",
    "....####oooo....",
    "...####..oooo...",
    "...###....ooo...",
    "..###......ooo..",
    "..##........oo..",
    "................",
]

# The D-pad's four directions, for button series (a payment's name and
# amount): solid, so they never read as the round A and B. Up is drawn;
# the others are turned from it.
UP = [
    "...##...",
    "..####..",
    ".######.",
    "########",
    "..####..",
    "..####..",
    "..####..",
    "........",
]
ARROWS = {
    "UP": UP,
    "DOWN": UP[-2::-1] + ["........"],
    "LEFT": ["".join(UP[x][y] for x in range(8)) for y in range(8)],
}
ARROWS["RIGHT"] = [r[::-1] for r in ARROWS["LEFT"]]

COL = {".": 0, "+": 1, "o": 2, "#": 3}


def tile_of(rows):
    """8 rows of 8 characters -> 16 bytes of 2bpp tile data."""
    out = bytearray()
    for row in rows:
        assert len(row) == 8, row
        lo = hi = 0
        for x, ch in enumerate(row):
            c = COL[ch]
            lo |= (c & 1) << (7 - x)
            hi |= (c >> 1) << (7 - x)
        out += bytes([lo, hi])
    return bytes(out)


def main():
    out = sys.argv[1]
    names = list(TILES)
    data = [tile_of(TILES[n]) for n in names]
    for ty in (0, 8):
        for tx in (0, 8):
            data.append(tile_of([r[tx:tx + 8] for r in STAR[ty:ty + 8]]))
    first_arrow = len(data)
    data += [tile_of(ARROWS[n]) for n in ARROWS]
    assert BASE + len(data) <= 0x80, "past 0x7F: sprite tiles share VRAM from 0x80"
    defs = [f"#define UI_T_BASE 0x{BASE:02X}", f"#define UI_T_COUNT {len(data)}"]
    defs += [f"#define UI_T_{n} (UI_T_BASE + {i})" for i, n in enumerate(names)]
    defs += [f"#define UI_T_STAR (UI_T_BASE + {len(names)})   /* four: TL, TR, BL, BR */"]
    defs += [f"#define UI_T_{n} (UI_T_BASE + {first_arrow + i})" for i, n in enumerate(ARROWS)]
    blob = b"".join(data)
    rows = ",\n".join("    " + ", ".join(f"0x{b:02X}" for b in blob[i:i + 16]) for i in range(0, len(blob), 16))
    text = ("/* Generated by tools/gen/ui_art.py: do not edit. The menu's icons,\n"
            " * button marks and progress cells. ui.h includes it for the tile\n"
            " * numbers; only ui.c defines UI_ART_DATA, so the art is stored once. */\n"
            "#ifndef UI_UI_ART_H\n#define UI_UI_ART_H\n#include <stdint.h>\n\n"
            + "\n".join(defs) + "\n\n"
            + f"#ifdef UI_ART_DATA\nstatic const uint8_t ui_art[{len(blob)}] = {{\n{rows}\n}};\n#endif\n"
            + "\n#endif\n")
    with open(out, "w") as f:
        f.write(text)
    print(f"{out}: {len(data)} tiles from 0x{BASE:02X} to 0x{BASE + len(data) - 1:02X}")
    if "--preview" in sys.argv:
        from PIL import Image
        pal = [(248, 248, 240), (200, 208, 216), (112, 144, 184), (40, 88, 136)]
        im = Image.new("RGB", (len(data) * 9, 9), (255, 0, 255))
        for i, t in enumerate(data):
            for y in range(8):
                lo, hi = t[2 * y], t[2 * y + 1]
                for x in range(8):
                    c = ((lo >> (7 - x)) & 1) | (((hi >> (7 - x)) & 1) << 1)
                    im.putpixel((i * 9 + x, y), pal[c])
        im.resize((im.width * 6, im.height * 6), Image.NEAREST).save(sys.argv[sys.argv.index("--preview") + 1])


if __name__ == "__main__":
    main()
