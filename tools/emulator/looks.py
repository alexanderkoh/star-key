"""Every option of every character part, drawn by the ROM, in labelled
sheets for a person to judge, and each drawing (the creator's three-times
character and the small one in sprites) checked against
tools/gen/look_art.py's composer. Run it after any change to the parts.

    tools/.venv/bin/python tools/emulator/looks.py build/star-key.gbc build/looks

Sheets: hair by face, hair colour by skin tone, tops by colour, legs and
shoes by trouser colour, and by shoe colour (244 looks, 488 drawings).
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from emu import Emu  # noqa: E402
from rom_test import Mailbox, CMD_PROFILE, look_art, look_on_screen  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

rom, out = sys.argv[1], sys.argv[2]
Path(out).mkdir(parents=True, exist_ok=True)
la = look_art()
e = Emu(rom)
mb = Mailbox(e)
S = 4            # sheet scale
CW, CH = 16 * S + 12, 32 * S + 12
mismatches = []
checked = [0]


def render(look):
    mb.write_scratch(bytes(look))
    mb.command(CMD_PROFILE, vector=5, quiet=True)
    e.run(12)
    im = e.frame().convert("RGB")
    bad, _, ok = look_on_screen(im, la, look, 72, 40, 1, im.getpixel((40, 60)))
    if not ok:
        mismatches.append(("sprites", tuple(look), bad))
    mb.command(CMD_PROFILE, vector=0, quiet=True)
    e.run(12)
    img = e.frame().convert("RGB")
    bad, _, ok = look_on_screen(img, la, look, 56, 16, 3, img.getpixel((50, 20)))
    if not ok:
        mismatches.append(("creator", tuple(look), bad))
    checked[0] += 2
    small = Image.new("RGB", (16, 32))
    for y in range(32):
        for x in range(16):
            small.putpixel((x, y), img.getpixel((56 + 3 * x + 1, 16 + 3 * y + 1)))
    return small


def sheet(name, rows, cols, look_of, row_label, col_label):
    W = 90 + cols * CW
    H = 24 + rows * CH
    im = Image.new("RGB", (W, H), (60, 60, 60))
    d = ImageDraw.Draw(im)
    for c in range(cols):
        d.text((90 + c * CW + 4, 6), col_label(c), fill=(255, 255, 255))
    for r in range(rows):
        d.text((6, 24 + r * CH + CH // 2 - 6), row_label(r), fill=(255, 255, 255))
        for c in range(cols):
            small = render(look_of(r, c))
            im.paste(small.resize((16 * S, 32 * S), Image.NEAREST), (90 + c * CW + 6, 24 + r * CH + 6))
    im.save(f"{out}/{name}.png")
    print(f"{name}: {rows * cols} looks")


D = la.DEFAULT
HN = [n for n, _ in la.HAIRS]
FN = [n for n, _ in la.FACES]
HC = [n for n, _ in la.HAIR_COLOURS]
CL = [n for n, _ in la.CLOTH]
TN = [t[0] for t in la.TOPS]


def lk(**kw):
    v = list(D)
    for k, x in kw.items():
        v[["hair", "hairc", "face", "skin", "top", "topc", "legs", "legsc", "shoes", "shoesc"].index(k)] = x
    return v


sheet("a_hair_x_face", 10, 6, lambda r, c: lk(hair=r, face=c), lambda r: HN[r], lambda c: FN[c])
sheet("b_haircolour_x_skin", 6, 8, lambda r, c: lk(hair=r % 3 * 2 + 1, hairc=c, skin=r), lambda r: f"tone {r + 1}", lambda c: HC[c])
sheet("c_top_x_colour", 5, 8, lambda r, c: lk(top=r, topc=c), lambda r: TN[r], lambda c: CL[c])
sheet("d_legs_x_colour", 6, 8, lambda r, c: lk(legs=r // 2, shoes=r % 2, legsc=c),
      lambda r: f"{la.LEG_NAMES[r // 2]} {la.SHOE_NAMES[r % 2]}", lambda c: CL[c])
sheet("e_shoes_x_colour", 6, 8, lambda r, c: lk(legs=r // 2, shoes=r % 2, legsc=5, shoesc=c),
      lambda r: f"{la.LEG_NAMES[r // 2]} {la.SHOE_NAMES[r % 2]}", lambda c: CL[c])
print(f"{checked[0]} drawings checked against look_art.compose, {len(mismatches)} unlike it"
      + (f": {mismatches[:5]}" if mismatches else ""))
sys.exit(1 if mismatches else 0)
