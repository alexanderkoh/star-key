/* The account's look, see look.h. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <gb/cgb.h>
#include <string.h>
#include "platform/gbc.h"
#include "ui/ui.h"
#define LOOK_ART_DATA
#include "look.h"

look_t look;

static const uint8_t counts[LK_N] = LOOK_COUNTS;
static const uint8_t defaults[LK_N] = LOOK_DEFAULT;

uint8_t look_count(uint8_t k) BANKED {
    return counts[k];
}

void look_random(void) BANKED {
    uint8_t i;
    uint16_t r = (uint16_t)plat_ticks() ^ ((uint16_t)DIV_REG << 8);
    for (i = 0; i < LK_N; i++) {
        r = (uint16_t)(r * 25173u + 13849u);   /* a look, not a key: any mixing will do */
        look.c[i] = (uint8_t)((r >> 8) % counts[i]);
    }
}

/* Row r (0 to 31) of the character: lo, hi of the left eight pixels, then
 * of the right eight. The hair's pixels replace the face's under them. */
static void row4(uint8_t r, uint8_t *o) {
    const uint8_t *a, *h;
    uint8_t i, m;
    if (r < 16) {
        a = look_face + (uint16_t)look.c[LK_FACE] * 64 + r * 4;
        h = look_hair + (uint16_t)look.c[LK_HAIR] * 64 + r * 4;
        for (i = 0; i < 4; i += 2) {
            m = (uint8_t)(h[i] | h[i + 1]);
            o[i] = (uint8_t)((a[i] & (uint8_t)~m) | h[i]);
            o[i + 1] = (uint8_t)((a[i + 1] & (uint8_t)~m) | h[i + 1]);
        }
    } else if (r < 24) {
        memcpy(o, look_top + (uint16_t)look.c[LK_TOP] * 32 + (r - 16) * 4, 4);
    } else {
        memcpy(o, look_legs + (uint16_t)(look.c[LK_LEGS] * 2 + look.c[LK_SHOES]) * 32 + (r - 24) * 4, 4);
    }
}

/* The band palettes: head (skin, hair), top (skin, top), legs (shoes,
 * trousers), each with the outline; colour 0 is c0. */
static void band_pals(uint16_t *c, uint16_t c0) {
    uint16_t skin = look_skin[look.c[LK_SKIN]];
    c[0] = c[4] = c[8] = c0;
    c[1] = skin; c[2] = look_hairc[look.c[LK_HAIRC]];
    c[5] = skin; c[6] = look_cloth[look.c[LK_TOPC]];
    c[9] = look_cloth[look.c[LK_SHOESC]]; c[10] = look_cloth[look.c[LK_LEGSC]];
    c[3] = c[7] = c[11] = LOOK_OUTLINE;
}

uint8_t look_bare_legs(void) BANKED {
    return (uint8_t)((LOOK_LEGS_BARE >> (look.c[LK_LEGS] * 2 + look.c[LK_SHOES])) & 1);
}

#define SKIN_TILE 11   /* OBJ tiles: the skin of bare legs, after the swatches' three */

void look_sprites(uint8_t x, uint8_t y) BANKED {
    uint8_t i, j, t, c, m, buf[16], skin[16], o[4];
    const uint8_t *sk = look_legs_skin + (uint16_t)(look.c[LK_LEGS] * 2 + look.c[LK_SHOES]) * 16;
    uint16_t pal[12];
    SPRITES_8x8;
    for (i = 0; i < 8; i++) {
        c = (uint8_t)((i & 1) * 2);
        t = i >> 1;
        for (j = 0; j < 8; j++) {
            row4((uint8_t)(t * 8 + j), o);
            m = t == 3 ? sk[j * 2 + (i & 1)] : 0;   /* bare legs: skin is drawn by sprites 8 and 9 */
            buf[j * 2] = (uint8_t)(o[c] & (uint8_t)~m);
            buf[j * 2 + 1] = (uint8_t)(o[c + 1] & (uint8_t)~m);
            skin[j * 2] = m;
            skin[j * 2 + 1] = 0;
        }
        set_sprite_data(i, 1, buf);
        set_sprite_tile(i, i);
        set_sprite_prop(i, t < 2 ? 0 : t - 1);   /* head, top, legs */
        move_sprite(i, (uint8_t)(x + 8 + (i & 1) * 8), (uint8_t)(y + 16 + t * 8));
        if (t == 3) {   /* colour 1 in the head's palette is the skin */
            set_sprite_data((uint8_t)(SKIN_TILE + (i & 1)), 1, skin);
            set_sprite_tile((uint8_t)(i + 2), (uint8_t)(SKIN_TILE + (i & 1)));
            set_sprite_prop((uint8_t)(i + 2), 0);
            move_sprite((uint8_t)(i + 2), (uint8_t)(x + 8 + (i & 1) * 8), (uint8_t)(y + 16 + 24));
        }
    }
    for (i = 10; i < 40; i++) move_sprite(i, 0, 0);
    band_pals(pal, 0);
    ui_pals_obj(pal, 3);
    SHOW_SPRITES;
}

/* ---- the creator ---------------------------------------------------------- */

#define SW_TILE 8   /* OBJ tiles: the swatches' two and the cursor, after the look's eight */

void look_creator_tiles(void) BANKED {
    VBK_REG = VBK_BANK_1;
    set_bkg_data(0, LOOK_BT_COUNT, look_ui);
    VBK_REG = VBK_BANK_0;
    set_sprite_data(SW_TILE, 3, look_swatch);
    look_big(0);
    look_big(1);
    look_big(2);
}

/* Band rows scaled by three: each output row is source row y / 3, each
 * pixel three wide (look_trip), so a source byte makes three tile columns. */
void look_big(uint8_t band) BANKED {
    uint8_t buf[96], o[4], tr, yy, j, n, r0, src, last = 0xFF, first;
    const uint8_t *t;
    r0 = band == 0 ? 0 : band == 1 ? 16 : 24;
    n = band == 0 ? 6 : 3;
    first = (uint8_t)(LOOK_BT_CHAR + (band == 0 ? 0 : band == 1 ? 36 : 54));
    for (tr = 0; tr < n; tr++) {
        for (yy = 0; yy < 8; yy++) {
            src = (uint8_t)(r0 + (uint8_t)(tr * 8 + yy) / 3);
            if (src != last) { row4(src, o); last = src; }
            for (j = 0; j < 4; j++) {   /* lo left, hi left, lo right, hi right */
                uint8_t *d = buf + (j >> 1) * 48 + yy * 2 + (j & 1);
                t = look_trip + (uint16_t)o[j] * 3;
                d[0] = t[0]; d[16] = t[1]; d[32] = t[2];
            }
        }
        VBK_REG = VBK_BANK_1;
        set_bkg_data((uint8_t)(first + tr * 6), 6, buf);
        VBK_REG = VBK_BANK_0;
    }
}

void look_creator_pals(uint8_t k, uint8_t x, uint8_t y) BANKED {
    uint16_t bg[12], obj[20];
    const uint16_t *cols = k == LK_SKIN ? look_skin : k == LK_HAIRC ? look_hairc : look_cloth;
    uint8_t i, n = counts[k];
    band_pals(bg, LOOK_CARD);
    ui_pals_bkg(bg);
    memset(obj, 0, sizeof obj);
    for (i = 0; i < 8; i++) {   /* palette i / 2: clear, the ring, two swatches */
        obj[(i >> 1) * 4 + 1] = LOOK_OUTLINE;
        if (i < n) obj[(i >> 1) * 4 + 2 + (i & 1)] = cols[i];
    }
    obj[17] = RGB8(248, 248, 240);   /* the cursor: light inside, ink outside */
    obj[19] = RGB8(24, 24, 24);
    ui_pals_obj(obj, 5);
    x = (uint8_t)(x + (8 - n) * 4);   /* fewer swatches sit centred */
    for (i = 0; i < 8; i++) {   /* sprites 1 to 8: the lower number is drawn on top */
        set_sprite_tile(i + 1, SW_TILE + (i & 1));
        set_sprite_prop(i + 1, i >> 1);
        move_sprite(i + 1, i < n ? (uint8_t)(x + 8 + i * 8) : 0, i < n ? (uint8_t)(y + 16) : 0);
    }
    set_sprite_tile(0, SW_TILE + 2);
    set_sprite_prop(0, 4);
    move_sprite(0, (uint8_t)(x + 8 + look.c[k] * 8), (uint8_t)(y + 16));
    for (i = 9; i < 40; i++) move_sprite(i, 0, 0);
    SPRITES_8x8;
    SHOW_SPRITES;
    ui_pals_put();
}

void look_put_name(uint8_t k, uint8_t x, uint8_t y, uint8_t pal) BANKED {
    static char s[7];
    const char *n;
    uint8_t v = look.c[k], i;
    switch (k) {
    case LK_HAIR: n = look_hair_names[v]; break;
    case LK_FACE: n = look_face_names[v]; break;
    case LK_TOP: n = look_top_names[v]; break;
    case LK_LEGS: n = look_legs_names[v]; break;
    case LK_SHOES: n = look_shoes_names[v]; break;
    case LK_HAIRC: n = look_hairc_names[v]; break;
    case LK_SKIN: n = "tone 1"; break;
    default: n = look_cloth_names[v]; break;
    }
    for (i = 0; i < 6 && n[i]; i++) s[i] = n[i];
    if (k == LK_SKIN) s[5] = (char)('1' + v);
    while (i < 6) s[i++] = ' ';
    s[6] = 0;
    ui_text(x, y, s, pal);
}

/* ---- the account record ---------------------------------------------------- */

static const uint8_t prof_tag[5] = { 'G', 'B', 'C', 'P', 1 };

uint8_t prof_load(uint8_t *pk) BANKED {
    volatile uint8_t *p = (volatile uint8_t *)PROF_ADDR;
    uint8_t i, ok = 1, f = 0;
    ENABLE_RAM;
    SWITCH_RAM(0);
    for (i = 0; i < 5; i++)
        if (p[i] != prof_tag[i]) ok = 0;
    if (ok && plat_fletcher16(p, 48) != (uint16_t)(p[48] | (p[49] << 8))) ok = 0;
    if (ok) {
        for (i = 0; i < LK_N; i++) look.c[i] = p[5 + i] < counts[i] ? p[5 + i] : defaults[i];
        f = p[15];
        if (pk) for (i = 0; i < 32; i++) pk[i] = p[16 + i];
    }
    DISABLE_RAM;
    if (!ok) memcpy(look.c, defaults, LK_N);
    return f;
}

/* Payload first, checksum last: a power cut in between leaves a record that
 * fails its checksum, read as blank (the default look, no account). */
void prof_save(uint8_t flags, const uint8_t *pk) BANKED {
    volatile uint8_t *p = (volatile uint8_t *)PROF_ADDR;
    uint8_t i;
    uint16_t s;
    ENABLE_RAM;
    SWITCH_RAM(0);
    for (i = 0; i < 5; i++) p[i] = prof_tag[i];
    for (i = 0; i < LK_N; i++) p[5 + i] = look.c[i];
    p[15] = flags;
    for (i = 0; i < 32; i++) p[16 + i] = pk ? pk[i] : 0;
    s = plat_fletcher16(p, 48);
    p[48] = (uint8_t)s;
    p[49] = (uint8_t)(s >> 8);
    DISABLE_RAM;
}
