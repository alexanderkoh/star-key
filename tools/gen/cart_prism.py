"""Writes src/app/cart_prism.h: the cartridge's prism, the tunnel's colours
band by band.

    python3 tools/gen/cart_prism.py src/app/cart_prism.h

The tunnel is background palette 1: colour 0 the dark behind the rings,
colours 1 to 3 the rings (ring i in colour 1 + i % 3, see cart_art.py). The
line interrupt rewrites that palette for every band of eight lines
(platform/lines.h; every other scroll band, as waiting for a line's end
costs too much to do it every four): band k takes colour 0 from
VOID[v + 4k] and colours 1 to 3 from RING[r + 4k], RING[r + 4k + SLOT]
and RING[r + 4k + 2 SLOT], where r and v are the frame's phases (cart.c
moves them). So the rings run once through the wheel from top to bottom,
a third of the wheel apart, and the whole rainbow flows as the phases
move.

RING: 64 hues round the wheel, every one at one relative luminance. Near
red the saturation drops, so a red is a coral, never a saturated red.
VOID: deep blues to violets and back (a sine, so it never wraps through
another hue), all at one low luminance.

The light rules, checked here on the colours as the console shows them
(each channel 5 bits, expanded as the emulators do): no two colours the
tunnel can show next to each other or one after another differ by 0.1 in
relative luminance or more (the flash threshold), so no motion of them,
however fast, is a flash; and none is a saturated red (R / (R + G + B) of
0.8 or more). Turning the prism on or off (calm mode, fades, flight) moves
between these colours and the tunnel's old palette, so the old palette is
checked against them too. And the shapes you shoot (cyan and magenta)
keep a contrast of at least 3:1 on every ring colour, as game pieces need
(WCAG 1.4.11, non-text contrast); the rings' brightness is set for that.
A real screen shows colours differently: these numbers are the
emulators', not a measurement of a Game Boy's screen.

Each table is longer than the wheel, so a frame's pointers walk forward
without wrapping (the interrupt has no time for it): RING to the largest
phase plus 17 bands of four entries plus two slots, VOID to the largest
phase plus 17 bands.
"""
import colorsys
import math
import sys

N = 64          # entries round the wheel (a band moves four)
SLOT = 21       # entries from ring colour 1 to 2, and 2 to 3: a third of the wheel
STEP = 4        # entries a band (platform/lines.h LINE_COL_STRIDE is STEP * 2 bytes)
LINES = 8       # lines a band
BANDS = 17      # the tunnel's 16 and the status line's (written, never seen)
RING_Y = 0.075  # the rings' relative luminance: magenta shapes keep 3:1 on them
VOID_Y = 0.012  # the dark's
FLASH = 0.1     # relative luminance: a difference this big counts toward a flash
RED = 0.8       # R / (R + G + B) this high is a saturated red
PIECE = 3.0     # the shapes' least contrast on a ring (WCAG 1.4.11)

# The tunnel's old palette (cart.c: BGC and HUE0..5), as the console shows it.
OLD = [(4, 4, 16), (24, 72, 96), (40, 48, 112), (72, 32, 112), (96, 32, 88), (88, 48, 56), (48, 72, 72)]
# The shapes (cart.c CYAN, MAGENTA): their contrast on the prism is checked.
SHAPES = {"cyan": (96, 232, 248), "magenta": (248, 104, 216)}


def lin(c):
    c /= 255
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def srgb(v):
    v = max(0.0, min(1.0, v))
    return 255 * (12.92 * v if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055)


def q5(rgb):
    """8-bit colour to the console's 5 bits a channel."""
    return tuple(max(0, min(31, round(v * 31 / 255))) for v in rgb)


def shown(q):
    """5-bit channels as the emulators show them."""
    return tuple((v << 3) | (v >> 2) for v in q)


def lum(rgb):
    r, g, b = (lin(x) for x in rgb)
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def hue_at(deg, target, sat=1.0):
    """A hue at relative luminance `target`, 5-bit. Too bright: darkened;
    too dark (blues): mixed with white. Near red the saturation drops."""
    h = (deg % 360) / 360
    d = min(deg % 360, 360 - deg % 360)
    s = sat * (0.55 + 0.45 * min(1.0, d / 45))
    r, g, b = (lin(x * 255) for x in colorsys.hsv_to_rgb(h, s, 1))
    y = 0.2126 * r + 0.7152 * g + 0.0722 * b
    if y > target:
        r, g, b = (c * target / y for c in (r, g, b))
    else:
        k = (target - y) / (1 - y)
        r, g, b = (c + k * (1 - c) for c in (r, g, b))
    return q5((srgb(r), srgb(g), srgb(b)))


RING = [hue_at(i * 360 / N, RING_Y) for i in range(N)]
VOID = [hue_at(245 + 55 * math.sin(2 * math.pi * i / N), VOID_Y) for i in range(N)]


def word(q):
    return q[0] | q[1] << 5 | q[2] << 10


def checks():
    """The light rules; returns the numbers for the docs, raises if broken."""
    ring = [shown(q) for q in RING]
    void = [shown(q) for q in VOID]
    old = [shown(q5(c)) for c in OLD]
    allc = ring + void
    step = max(abs(lum(a) - lum(b)) for a in allc + old for b in allc)
    if step >= FLASH:
        raise SystemExit(f"prism: colours {step:.3f} apart in relative luminance, at or over {FLASH}")
    reds = [c for c in allc if sum(c) and c[0] / sum(c) >= RED]
    if reds:
        raise SystemExit(f"prism: saturated red {reds[0]}")
    contrast = {}
    for name, c in SHAPES.items():
        ys = lum(shown(q5(c)))
        contrast[name] = (min((ys + 0.05) / (lum(r) + 0.05) for r in ring),
                          min((ys + 0.05) / (lum(v) + 0.05) for v in void))
        if contrast[name][0] < PIECE:
            raise SystemExit(f"prism: {name} shapes only {contrast[name][0]:.2f}:1 on a ring, under {PIECE}:1")
    return {
        "ring_y": (min(map(lum, ring)), max(map(lum, ring))),
        "void_y": (min(map(lum, void)), max(map(lum, void))),
        "largest_step": step,
        "reddest": max(c[0] / sum(c) for c in allc if sum(c)),
        "contrast": contrast,
    }


def tables():
    ring = [RING[i % N] for i in range(N - 1 + STEP * (BANDS - 1) + 2 * SLOT + 1)]
    void = [VOID[i % N] for i in range(N - 1 + STEP * (BANDS - 1) + 1)]
    return ring, void


def c_bytes(name, qs):
    b = []
    for q in qs:
        w = word(q)
        b += [w & 0xFF, w >> 8]
    rows = [", ".join(f"0x{x:02X}" for x in b[i:i + 16]) for i in range(0, len(b), 16)]
    return f"static const uint8_t {name}[{len(b)}] = {{\n    " + ",\n    ".join(rows) + ",\n};\n"


def main():
    out = sys.argv[1]
    c = checks()
    ring, void = tables()
    text = (
        "/* Generated by tools/gen/cart_prism.py: do not edit. The cartridge's\n"
        " * prism, the tunnel's colours band by band (see that script). Compiled\n"
        " * in bank 0 (cart_prism.c): the line interrupt reads it. */\n"
        "#ifndef APP_CART_PRISM_H\n#define APP_CART_PRISM_H\n\n#include <stdint.h>\n\n"
        f"#define CART_PRISM_N    {N}    /* entries round the wheel: a phase is 0..{N - 1} */\n"
        f"#define CART_PRISM_SLOT {SLOT}    /* entries between ring colours */\n"
        f"#define CART_PRISM_STEP {STEP}     /* entries a band */\n\n"
        "#ifdef CART_PRISM_TABLES\n"
        + c_bytes("cart_prism_ring", ring) + c_bytes("cart_prism_void", void)
        + "#endif\n\n#endif\n"
    )
    with open(out, "w") as f:
        f.write(text)
    print(f"wrote {out}: ring {len(ring)} entries, void {len(void)} ({2 * (len(ring) + len(void))} bytes)")
    print(f"rings at relative luminance {c['ring_y'][0]:.3f}..{c['ring_y'][1]:.3f}, the dark "
          f"{c['void_y'][0]:.4f}..{c['void_y'][1]:.4f}; largest step {c['largest_step']:.3f} (under {FLASH}); "
          f"reddest R/(R+G+B) {c['reddest']:.2f} (under {RED})")
    for name, (on_ring, on_void) in c["contrast"].items():
        print(f"{name} shapes: contrast at least {on_ring:.1f}:1 on a ring, {on_void:.1f}:1 on the dark")


if __name__ == "__main__":
    main()
