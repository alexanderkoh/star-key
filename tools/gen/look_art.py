"""Writes src/app/look_art.h: the account's character, made of parts.

    python3 tools/gen/look_art.py src/app/look_art.h [--preview look.png]

A character is 16 x 32 pixels in three bands, each one palette of three
colours (colour 0 is clear on sprites and the card on the creator's
background):

    head   rows 0-15   1 skin,  2 hair,     3 outline
    top    rows 16-23  1 skin,  2 the top,  3 outline
    legs   rows 24-31  1 shoes, 2 trousers, 3 outline, and skin on bare legs

Bare legs (shorts, a skirt) need a fourth colour in the legs band: see LEGS.

The head is a face (the base head with its features) under a hairstyle;
the top and the legs are whole. The ROM composes a row at a time
(look.c) from these layers: a layer's non-zero pixels replace the ones
under it. Every row is 16 pixels in 2bpp: four bytes, low and high plane
of the left eight pixels, then of the right eight.

The parts are drawn as left halves, mirrored. compose() here is the
reference the ROM test checks the screen against.
"""
import sys

OUTLINE = (24, 20, 32)
CARD = (214, 228, 240)       # the creator's backdrop
SKINS = [(255, 224, 196), (240, 196, 150), (214, 160, 112), (176, 120, 80), (130, 86, 56), (106, 70, 48)]
HAIR_COLOURS = [("Black", (64, 60, 80)), ("Brown", (120, 76, 40)), ("Blonde", (240, 208, 112)),
                ("Ginger", (216, 112, 48)), ("Blue", (72, 120, 216)), ("Pink", (240, 128, 176)),
                ("White", (232, 232, 240)), ("Green", (88, 176, 96))]
CLOTH = [("Black", (72, 72, 88)), ("White", (240, 240, 236)), ("Red", (208, 64, 56)),
         ("Yellow", (240, 200, 64)), ("Green", (72, 160, 88)), ("Blue", (64, 112, 200)),
         ("Purple", (136, 88, 184)), ("Pink", (232, 128, 168))]


def mirror(rows):
    """Left halves (8 wide) are mirrored; whole rows (16 wide) stay as drawn."""
    out = []
    for h in rows:
        assert len(h) in (8, 16), (h, len(h))
        out.append(h if len(h) == 16 else h + h[::-1])
    return out


FACE_BASE = mirror([
    "........", "........", "....oooo", "...ossss", "..osssss", "..osssss", "..osssss", "..osssss",
    ".ossssss", ".ossssss", "..osssss", "..osssss", "..osssss", "...ossss", "....oooo", "......os"])

# Features: outline pixels on the head. Hair always ends by row 6, so the
# forehead is row 7, the eyes rows 8 and 9, a clear row, the mouth rows 11
# and 12: features never touch each other or the hair.
EYES = [(5, 8), (5, 9), (10, 8), (10, 9)]
FACES = [
    ("Smile", EYES + [(6, 11), (9, 11), (7, 12), (8, 12)]),
    ("Grin", [(4, 9), (5, 8), (6, 9), (9, 9), (10, 8), (11, 9)] + [(6, 11), (7, 11), (8, 11), (9, 11), (7, 12), (8, 12)]),
    ("Calm", EYES + [(7, 12), (8, 12)]),
    ("Wink", [(4, 9), (5, 9), (6, 9), (10, 8), (10, 9)] + [(9, 11), (7, 12), (8, 12)]),
    ("Specs", [(x, y) for y in (8, 10) for x in (3, 4, 5, 6, 9, 10, 11, 12)] + [(x, 9) for x in (3, 6, 7, 8, 9, 12)]
     + [(7, 12), (8, 12)]),
    ("Shades", [(x, 8) for x in range(3, 13)] + [(x, 9) for x in (3, 4, 5, 6, 9, 10, 11, 12)] + [(7, 12), (8, 12)]),
]

HAIRS = [
    ("Short", mirror(["................", ".....oooooo.....", "...oohhhhhhoo...", "..ohhhhhhhhhho..",
                      "..ohhhhhhhhhho..", "..ohhhhoooohhho.", "..ohhoo....ohho."])),
    ("Spiky", mirror(["...o...o", "..oho.oh", ".ohhhohh", "..ohhhhh", ".ohhhhhh", "..ohhhhh", "..ohohoo"])),
    ("Bob", mirror(["........", "....oooo", "..oohhhh", ".ohhhhhh", "ohhhhhhh", "ohhhhhhh", "ohhhoooo",
                    "ohho....", "ohho....", "ohho....", "ohho....", "ohho....", ".oo....."])),
    ("Long", mirror(["........", "....oooo", "..oohhhh", ".ohhhhhh", "ohhhhhhh", "ohhhhhhh", "ohhhoooo",
                     "ohho....", "ohho....", "ohho....", "ohho....", "ohho....", "ohho....", "ohho....",
                     "ohho....", ".oo....."])),
    ("Curly", mirror(["...ooooo", "..ohhhhh", ".ohhohhh", "ohhhhhoh", "ohohhhhh", "ohhhhohh", "ohhohhoh",
                      "ohho....", "ohho....", ".oo....."])),
    ("Pony", mirror(["................", ".....oooooo.....", "...oohhhhhhoo...", "..ohhhhhhhhhhoo.",
                     "..ohhhhhhhhhhhho", "..ohhhhhhhhhohho", "..ooooooooooohho", ".............oho",
                     ".............oho", "..............o."])),
    ("Mohawk", mirror(["......oo", ".....ohh", ".....ohh", "....oohh", "......hh", "......hh", "......oo"])),
    ("Cap", mirror(["................", ".....oooooo.....", "...oohhhhhhoo...", "..ohhhhhhhhhho..",
                    "..ohhhhhhhhhho..", "..ohhhhhhhhhhhho", "..oooooooooooooo"])),
    ("Beanie", mirror(["......oo", ".....ohh", "....oooo", "...ohhhh", "..oooooo", "..ohhhhh", "..oooooo"])),
    ("Shaved", []),
]

# The top: 1 skin, 2 the top, 3 outline.
TEE = mirror(["...oocss", "..occccs", ".occcccc", ".occcccc", ".osocccc", ".osocccc", ".ooocccc", "...ooooo"])
TANK = mirror(["...ooocs", "..ossocs", ".ossoccc", ".ossoccc", ".osoocc c".replace(" ", ""), ".osocccc", ".ooocccc",
               "...ooooo"])
HOODIE = mirror(["..occcos", ".occccoo", ".occcccc", ".occcccc", ".osocccc", ".osoccoo", ".oooccoc",
                 "...ooooo"])
# (name, rows, outline pixels, skin pixels)
TOPS = [
    ("Tee", TEE, [], []),
    ("Tank", TANK, [], []),
    ("Stripe", TEE, [(x, y) for y in (3, 5) for x in range(4, 12)], []),
    ("Hoodie", HOODIE, [], []),
    ("Collar", TEE, [(5, 0), (6, 1), (10, 0), (9, 1), (7, 3), (7, 5)], []),
]

# The legs: 1 shoes, 2 trousers or skirt, 3 outline, and 4 skin, for bare
# legs. The ROM has no fourth colour there: skin is stored as colour 1 with
# a mask, drawn by two more sprites on the small character, and on the big
# one by giving the band's middle tile row the head's palette (1 skin). So
# bare legs only fill rows 3 and 4, and rows 2 and 5 hold only outline:
# three times as big, those rows straddle that tile row.
LEG_NAMES = ["Jeans", "Shorts", "Skirt"]
SHOE_NAMES = ["Plain", "Boots"]
LEGS = {   # (legs, shoes)
    (0, 0): mirror(["...opppp", "...opppp", "...opppo", "...opppo", "...opppo", "..offffo", "..offffo", "..oooooo"]),
    (0, 1): mirror(["...opppp", "...opppp", "...opppo", "...offfo", "...offfo", "..offffo", "..offffo", "..oooooo"]),
    (1, 0): mirror(["...opppp", "...opppo", "...ooooo", "....osso", "....osso", "...ooooo", "..offffo", "..oooooo"]),
    (1, 1): mirror(["...opppp", "...opppo", "...ooooo", "...offfo", "...offfo", "..offffo", "..offffo", "..oooooo"]),
    (2, 0): mirror(["...opppp", "..oppppp", ".ooooooo", "....oss.", "....oss.", "...oooo.", "...offo.", "...oooo."]),
    (2, 1): mirror(["...opppp", "..oppppp", ".ooooooo", "...offo.", "...offo.", "...offo.", "..offfo.", "..ooooo."]),
}

# a look: ten choices, in the record's order (look.h)
CHOICES = ["hair", "hair colour", "face", "skin", "top", "top colour", "legs", "legs colour", "shoes", "shoes colour"]
COUNTS = [len(HAIRS), len(HAIR_COLOURS), len(FACES), len(SKINS), len(TOPS), len(CLOTH), len(LEG_NAMES), len(CLOTH),
          len(SHOE_NAMES), len(CLOTH)]
DEFAULT = [1, 1, 0, 1, 0, 5, 0, 0, 0, 1]   # spiky brown hair, smile, tone 2, a blue tee, black jeans, white shoes

IDX = {'.': 0, 's': 1, 'h': 2, 'c': 2, 'f': 1, 'p': 2, 'o': 3}
LEG_IDX = {'.': 0, 'f': 1, 'p': 2, 'o': 3, 's': 4}


def face_rows(f):
    head = [list(r) for r in FACE_BASE]
    for x, y in FACES[f][1]:
        if head[y][x] != '.':
            head[y][x] = 'o'
    return [[IDX[ch] for ch in r] for r in head]


def hair_rows(h):
    rows = [[IDX[ch] for ch in r] for r in HAIRS[h][1]]
    return rows + [[0] * 16 for _ in range(16 - len(rows))]


def top_rows(t):
    _, rows, outl, skin = TOPS[t]
    g = [[IDX[ch] for ch in r] for r in rows]
    for x, y in outl:
        g[y][x] = 3
    for x, y in skin:
        g[y][x] = 1
    return g


def legs_rows(lg, sh):
    """Colour indexes with 4 for skin, as compose() reports them."""
    return [[LEG_IDX[ch] for ch in r] for r in LEGS[(lg, sh)]]


def has_skin(lg, sh):
    return any(4 in r for r in legs_rows(lg, sh))


def compose(look):
    """32 rows of colour indexes (0 clear; 4 skin on the legs), as the ROM draws them."""
    face, hair = face_rows(look[2]), hair_rows(look[0])
    head = [[hv if hv else fv for fv, hv in zip(fr, hr)] for fr, hr in zip(face, hair)]
    return head + top_rows(look[4]) + legs_rows(look[6], look[8])


def colours(look):
    """The three band palettes, colour 0 left as None; the legs' colour 4 is the skin."""
    skin = SKINS[look[3]]
    return [[None, skin, HAIR_COLOURS[look[1]][1], OUTLINE],
            [None, skin, CLOTH[look[5]][1], OUTLINE],
            [None, CLOTH[look[9]][1], CLOTH[look[7]][1], OUTLINE, skin]]


def row_bytes(row):
    """16 colour indexes -> lo, hi of the left 8, lo, hi of the right 8."""
    out = []
    for half in (row[:8], row[8:]):
        lo = hi = 0
        for x, c in enumerate(half):
            lo |= (c & 1) << (7 - x)
            hi |= (c >> 1) << (7 - x)
        out += [lo, hi]
    return out


def tile_of(rows):
    """8 rows of 8 colour indexes -> 16 bytes of 2bpp."""
    out = []
    for r in rows:
        lo = hi = 0
        for x, c in enumerate(r):
            lo |= (c & 1) << (7 - x)
            hi |= (c >> 1) << (7 - x)
        out += [lo, hi]
    return out


def chars(rows):
    return [[{'.': 0, '+': 1, 'o': 2, '#': 3}[ch] for ch in r] for r in rows]


# The creator's own background tiles (VRAM bank 1, from 0): the card,
# the shadow under the feet, the five parts and four arrows. The parts and
# arrows are ink (colour 3), so the palette a cell gets colours them.
UI_ICONS = [
    ("HAIR", ["..####..", ".######.", "########", "##....##", "#......#", "#......#", ".#....#.", "..####.."]),
    ("FACE", ["..####..", ".#....#.", "#.#..#.#", "#......#", "#.#..#.#", "#..##..#", ".#....#.", "..####.."]),
    ("TOP", [".##..##.", "########", "########", "..####..", "..####..", "..####..", "..####..", "........"]),
    ("LEGS", [".######.", ".######.", ".##..##.", ".##..##.", ".##..##.", ".##..##.", ".##..##.", "........"]),
    ("SHOES", ["........", "........", ".##.....", ".##.....", ".####...", ".######.", ".######.", "........"]),
    ("UP", ["........", "...#....", "..###...", ".#####..", "........", "........", "........", "........"]),
    ("DOWN", ["........", "........", "........", "........", ".#####..", "..###...", "...#....", "........"]),
    ("LEFT", ["........", "....#...", "...##...", "..###...", "...##...", "....#...", "........", "........"]),
    ("RIGHT", ["........", "..#.....", "..##....", "..###...", "..##....", "..#.....", "........", "........"]),
]


def shadow_tiles():
    """Six tiles under the 48-pixel character: a dithered ellipse in the
    outline colour, centred, five rows deep from row 1."""
    g = [[0] * 48 for _ in range(8)]
    for yy in range(-2, 3):
        half = int(18 * (1 - (yy / 3) ** 2) ** 0.5)
        for xx in range(-half, half + 1):
            if (xx + yy) % 2 == 0:
                g[3 + yy][24 + xx] = 3
    return [tile_of([r[8 * c:8 * c + 8] for r in g]) for c in range(6)]


# Sprite tiles for the colour swatches: a 6 x 6 square with a ring (colour 1)
# filled with colour 2 or 3, and the cursor, drawn over the chosen one: a
# dark ring (colour 3) round a light one (colour 1) where the swatch's ring
# was, so it shows on every colour.
SWATCH_A = ["........", ".++++++.", ".+oooo+.", ".+oooo+.", ".+oooo+.", ".+oooo+.", ".++++++.", "........"]
SWATCH_B = [r.replace("o", "#") for r in SWATCH_A]
CURSOR = ["########", "#++++++#", "#+....+#", "#+....+#", "#+....+#", "#+....+#", "#++++++#", "########"]


def rgb555(c):
    r, g, b = c
    return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)


def c_bytes(name, data, per=16):
    rows = ",\n".join("    " + ", ".join(f"0x{b:02X}" for b in data[i:i + per]) for i in range(0, len(data), per))
    return f"static const uint8_t {name}[{len(data)}] = {{\n{rows}\n}};\n"


def c_words(name, data):
    return f"static const uint16_t {name}[{len(data)}] = {{ " + ", ".join(f"0x{w:04X}" for w in data) + " };\n"


def c_names(name, items):
    return f"static const char *const {name}[{len(items)}] = {{ " + ", ".join(f'"{n}"' for n in items) + " };\n"


def legs_skin_mask(lg, sh):
    """8 rows of (left, right) bit masks of the skin pixels."""
    out = []
    for r in legs_rows(lg, sh):
        out += [sum(1 << (7 - x) for x in range(8) if r[x] == 4), sum(1 << (7 - x) for x in range(8) if r[8 + x] == 4)]
    return out


def check_bare_legs():
    """The rules that let the big drawing show skin with the head's palette."""
    for (lg, sh) in LEGS:
        rows = legs_rows(lg, sh)
        if not has_skin(lg, sh):
            continue
        for y, r in enumerate(rows):
            allowed = {0, 3, 4} if y in (3, 4) else {0, 3} if y in (2, 5) else {0, 1, 2, 3}
            assert set(r) <= allowed, (LEG_NAMES[lg], SHOE_NAMES[sh], y, r)


def main():
    out = sys.argv[1]
    check_bare_legs()
    faces = sum((row_bytes(r) for f in range(len(FACES)) for r in face_rows(f)), [])
    hairs = sum((row_bytes(r) for h in range(len(HAIRS)) for r in hair_rows(h)), [])
    tops = sum((row_bytes(r) for t in range(len(TOPS)) for r in top_rows(t)), [])
    legs = sum((row_bytes([1 if c == 4 else c for c in r]) for lg in range(len(LEG_NAMES))
                for sh in range(len(SHOE_NAMES)) for r in legs_rows(lg, sh)), [])
    legs_skin = sum((legs_skin_mask(lg, sh) for lg in range(len(LEG_NAMES)) for sh in range(len(SHOE_NAMES))), [])
    bare = sum(1 << (lg * len(SHOE_NAMES) + sh) for lg in range(len(LEG_NAMES)) for sh in range(len(SHOE_NAMES))
               if has_skin(lg, sh))
    trip = []   # each byte's 8 pixels, each made three wide: 24 bits, high byte first
    for b in range(256):
        v = 0
        for x in range(8):
            if b & (0x80 >> x):
                v |= 7 << (21 - 3 * x)
        trip += [v >> 16, (v >> 8) & 255, v & 255]
    ui = [0] * 16 + sum(shadow_tiles(), []) + sum((tile_of(chars(t)) for _, t in UI_ICONS), [])
    sw = tile_of(chars(SWATCH_A)) + tile_of(chars(SWATCH_B)) + tile_of(chars(CURSOR))
    for name, rows in HAIRS:
        assert len(rows) <= 16 and len(name) <= 6, name
    for n in [f for f, _ in FACES] + [t[0] for t in TOPS] + LEG_NAMES + SHOE_NAMES:
        assert len(n) <= 6, n
    defs = [
        "/* the ten choices of a look, in the record's order */",
        "enum { LK_HAIR, LK_HAIRC, LK_FACE, LK_SKIN, LK_TOP, LK_TOPC, LK_LEGS, LK_LEGSC, LK_SHOES, LK_SHOESC, LK_N };",
        "#define LOOK_COUNTS { " + ", ".join(map(str, COUNTS)) + " }",
        "#define LOOK_DEFAULT { " + ", ".join(map(str, DEFAULT)) + " }",
        "/* the creator's background tiles in VRAM bank 1 (look_ui), then the character */",
        "#define LOOK_BT_CARD 0",
        "#define LOOK_BT_SHADOW 1      /* six */",
        f"#define LOOK_BT_PART {1 + 6}       /* five: hair, face, top, legs, shoes */",
        f"#define LOOK_BT_UP {1 + 6 + 5}",
        f"#define LOOK_BT_DOWN {1 + 6 + 6}",
        f"#define LOOK_BT_LEFT {1 + 6 + 7}",
        f"#define LOOK_BT_RIGHT {1 + 6 + 8}",
        f"#define LOOK_BT_COUNT {len(ui) // 16}",
        "#define LOOK_BT_CHAR 16       /* 72: head 36, top 18, legs 18, x3 */",
        "/* legs x shoes with bare legs: skin in rows 3 and 4 only, stored as colour 1 */",
        "#define LOOK_LEGS_BARE 0x%02X" % bare,
        "#define LOOK_OUTLINE 0x%04X" % rgb555(OUTLINE),
        "#define LOOK_CARD 0x%04X" % rgb555(CARD),
    ]
    text = ("/* Generated by tools/gen/look_art.py: do not edit. The account's\n"
            " * character: its parts, colours and names, and the creator's tiles.\n"
            " * Only look.c defines LOOK_ART_DATA, so the art is stored once. */\n"
            "#ifndef APP_LOOK_ART_H\n#define APP_LOOK_ART_H\n#include <stdint.h>\n\n"
            + "\n".join(defs) + "\n\n#ifdef LOOK_ART_DATA\n"
            + "/* 16 rows of 4 bytes each (lo, hi left; lo, hi right) */\n"
            + c_bytes("look_face", faces) + c_bytes("look_hair", hairs)
            + "/* 8 rows of 4 bytes each */\n"
            + c_bytes("look_top", tops)
            + "/* legs x shoes: jeans plain, jeans boots, shorts plain, ... */\n"
            + c_bytes("look_legs", legs)
            + "/* the skin on bare legs: 8 rows of left, right bit masks */\n"
            + c_bytes("look_legs_skin", legs_skin)
            + "/* a byte's pixels three wide: three bytes each */\n"
            + c_bytes("look_trip", trip, 24)
            + c_bytes("look_ui", ui) + c_bytes("look_swatch", sw)
            + c_words("look_skin", [rgb555(c) for c in SKINS])
            + c_words("look_hairc", [rgb555(c) for _, c in HAIR_COLOURS])
            + c_words("look_cloth", [rgb555(c) for _, c in CLOTH])
            + c_names("look_hair_names", [n for n, _ in HAIRS])
            + c_names("look_face_names", [n for n, _ in FACES])
            + c_names("look_top_names", [t[0] for t in TOPS])
            + c_names("look_legs_names", LEG_NAMES)
            + c_names("look_shoes_names", SHOE_NAMES)
            + c_names("look_hairc_names", [n for n, _ in HAIR_COLOURS])
            + c_names("look_cloth_names", [n for n, _ in CLOTH])
            + "#endif\n\n#endif\n")
    with open(out, "w") as f:
        f.write(text)
    print(f"{out}: {len(faces) + len(hairs) + len(tops) + len(legs) + len(legs_skin)} bytes of parts, "
          f"{len(ui) // 16} creator tiles, {len(sw) // 16} swatch tiles")
    if "--preview" in sys.argv:
        from PIL import Image
        import random
        rnd = random.Random(5)
        looks = [DEFAULT] + [[rnd.randrange(n) for n in COUNTS] for _ in range(11)]
        im = Image.new("RGB", (len(looks) * 20, 36), CARD)
        for i, lk in enumerate(looks):
            pal = colours(lk)
            for y, row in enumerate(compose(lk)):
                band = 0 if y < 16 else 1 if y < 24 else 2
                for x, c in enumerate(row):
                    if c:
                        im.putpixel((i * 20 + 2 + x, 2 + y), pal[band][c])
        im.resize((im.width * 4, im.height * 4), Image.NEAREST).save(sys.argv[sys.argv.index("--preview") + 1])


if __name__ == "__main__":
    main()
