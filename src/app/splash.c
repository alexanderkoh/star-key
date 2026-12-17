/* The power-on splash, see splash.h. Banked: its art (about 5 KB) and code
 * stay out of bank 0; bank-0 helpers (plat_pal_scale, set_*_data) read the
 * art while this bank is mapped. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <gb/cgb.h>
#include "platform/gbc.h"
#include "ui/ui.h"
#include "splash.h"
#define SPLASH_ART_DATA
#include "splash_art.h"

#define NPAL ((SPLASH_BG_PALS + SPLASH_OBJ_PALS) * 4)
#define FADE_IN 16      /* frames: white to the night sky, 2 a level */
#define FADE_OUT 164    /* the frame the fade back to white starts */
#define STEP 4          /* frames each angle of the key is held */
#define GLINT_SPR SPLASH_MAX_SPR

/* The jingle: a rising C major arpeggio, then the octave held. Pulse 1 at
 * half duty plays the tune, pulse 2 at a quarter the low notes, both quiet.
 * Rows: frame, channel, envelope (volume, then decay pace), period. Period
 * x = 2048 - 131072 / Hz: C4 1547, G4 1714, C5 1798, E5 1849, G5 1881,
 * C6 1923. */
#define J0 4
static const uint8_t jingle[][5] = {
    { J0 + 0, 1, 0x42, 0x06, 0x07 }, { J0 + 0, 2, 0x33, 0x0B, 0x06 },
    { J0 + 7, 1, 0x42, 0x39, 0x07 },
    { J0 + 14, 1, 0x42, 0x59, 0x07 }, { J0 + 14, 2, 0x33, 0xB2, 0x06 },
    { J0 + 21, 1, 0x57, 0x83, 0x07 }, { J0 + 21, 2, 0x37, 0x39, 0x07 },
};

/* the key floats 2 px up and down, once every 128 frames */
static const int8_t float_y[32] = {
    0, 0, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 0,
    0, 0, -1, -1, -1, -2, -2, -2, -2, -2, -2, -2, -1, -1, -1, 0,
};

static void note(const uint8_t *j) {
    if (j[1] == 1) {
        NR10_REG = 0x00;            /* the menu chime leaves a sweep set */
        NR11_REG = 0x80;
        NR12_REG = j[2];
        NR13_REG = j[3];
        NR14_REG = 0x80 | j[4];
    } else {
        NR21_REG = 0x40;
        NR22_REG = j[2];
        NR23_REG = j[3];
        NR24_REG = 0x80 | j[4];
    }
}

/* All palettes at k/8 of the way from white. Computed first, written right
 * after VBlank starts: palette RAM ignores writes while a line is drawn. */
static void pals_at(uint16_t *buf, uint8_t k) {
    uint8_t i;
    plat_pal_scale(buf, splash_pal_inv, NPAL, k);
    for (i = 0; i < NPAL; i++) buf[i] ^= 0x7FFF;
}

static void pals_put(const uint16_t *buf) {
    set_bkg_palette(0, SPLASH_BG_PALS, buf);
    set_sprite_palette(0, SPLASH_OBJ_PALS, buf + SPLASH_BG_PALS * 4);
}

static void key_at(uint8_t k, uint8_t y) {
    uint8_t i = 0, n = splash_frame_start[k + 1] - splash_frame_start[k];
    const uint8_t *s = splash_spr + splash_frame_start[k] * 3;
    for (; i < n; i++, s += 3) {
        set_sprite_tile(i, s[2]);
        move_sprite(i, (uint8_t)(SPLASH_KEY_X + 8 + (int8_t)s[0]), (uint8_t)(y + 16 + (int8_t)s[1]));
    }
    for (; i < SPLASH_MAX_SPR; i++) move_sprite(i, 0, 0);
}

void splash_screen(void) BANKED {
    uint16_t buf[NPAL];
    uint8_t t = 0, i, st = 0, k, y, prev, keys, lvl = 0, out = 0, jn = 0, tw = 0;

    ui_clear();                         /* the palettes are ours until ui_begin */
    DISPLAY_OFF;
    VBK_REG = VBK_BANK_1;
    set_bkg_data(0, SPLASH_BG_TILES, splash_bg);
    set_bkg_tiles(0, 0, 20, 18, splash_attr);
    VBK_REG = VBK_BANK_0;
    set_bkg_tiles(0, 0, 20, 18, splash_map);
    set_sprite_data(0, SPLASH_OBJ_TILES, splash_obj);
    for (i = 0; i < 40; i++) { move_sprite(i, 0, 0); set_sprite_prop(i, 0); }
    set_sprite_tile(GLINT_SPR, SPLASH_GLINT_TILE);
    set_sprite_prop(GLINT_SPR, 1);      /* the glint's palette */
    pals_at(buf, 0);
    pals_put(buf);                      /* white: the screen is off */
    SCX_REG = SCY_REG = 0;
    HIDE_WIN;
    SPRITES_8x16;
    SHOW_BKG;
    SHOW_SPRITES;
    key_at(0, SPLASH_KEY_Y);
    DISPLAY_ON;
    if (!(NR52_REG & 0x80)) NR52_REG = 0x80;
    NR50_REG = 0x77;
    NR51_REG |= 0x33;                   /* pulse 1 and 2 to both sides */
    prev = joypad();

    for (;;) {
        /* the palettes this frame needs, computed before VBlank */
        k = 0xFF;
        if (out) {
            if (!lvl) break;            /* white again: the title fades in */
            if (t & 1) { lvl--; k = lvl; }
        } else if (lvl < 8) {
            if (t & 1) { lvl++; k = lvl; }
        } else if ((t & 15) == 0) {
            tw = tw == 2 ? 0 : tw + 1;
        }
        if (k != 0xFF) pals_at(buf, k);
        wait_vbl_done();
        if (k != 0xFF) {
            pals_put(buf);
        } else if (lvl == 8 && (t & 15) == 0) {
            buf[0] = splash_sky;        /* the twinkling stars trade brightness */
            buf[1] = splash_star_lv[tw];
            buf[2] = splash_star_lv[tw == 2 ? 0 : tw + 1];
            buf[3] = splash_star_lv[tw == 0 ? 2 : tw - 1];
            set_bkg_palette(SPLASH_PAL_TWINKLE, 1, buf);
        }
        while (jn < sizeof jingle / sizeof jingle[0] && jingle[jn][0] == t) note(jingle[jn++]);

        /* the key: a turn is 24 steps, the frames for 0-180 degrees played
         * forwards then back; the glint at a tip as it faces front */
        if ((t & (STEP - 1)) == 0) st = st == 23 ? 0 : st + 1;
        k = st <= 12 ? st : (uint8_t)(24 - st);
        y = (uint8_t)(SPLASH_KEY_Y + float_y[(t >> 2) & 31]);
        key_at(k, y);
        i = (uint8_t)((t - 4) & 95);    /* st is 0 from t = 92 + 96n */
        if (t >= FADE_IN && i >= 88) {
            set_sprite_tile(GLINT_SPR, SPLASH_GLINT_TILE + (i >= 92 ? 2 : 0));
            move_sprite(GLINT_SPR, SPLASH_KEY_X + 8 + 14 - 3, y + 16 - 19 - 3);
        } else {
            move_sprite(GLINT_SPR, 0, 0);
        }

        if (mb.cmd) break;              /* the harness: no time for a show */
        keys = joypad();
        if (keys & ~prev) out = 1;
        prev = keys;
        if (++t == FADE_OUT) out = 1;    /* t stays under 200 */
    }

    HIDE_SPRITES;
    for (i = 0; i < 40; i++) move_sprite(i, 0, 0);
    SPRITES_8x8;
}
