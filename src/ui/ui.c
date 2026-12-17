#include <gb/gb.h>
#include <gb/cgb.h>
#include <gbdk/console.h>
#include <stdio.h>
#include <string.h>
#define UI_ART_DATA
#include "ui.h"
#include "../platform/gbc.h"

static const palette_color_t pal_mono[4] = {
    RGB8(255, 255, 255), RGB8(170, 170, 170), RGB8(85, 85, 85), RGB8(0, 0, 0)
};

/* The light theme, eight palettes (UI_P_*), stored inverted (each colour
 * XOR 0x7FFF) so that scaling toward 0 and inverting back fades toward
 * white: a fade dissolves the screen into the paper, never into a dark
 * flash. Palette 0 stays close to the old grey ramp: Jam draws with it. */
#define I(r, g, b) (RGB8(r, g, b) ^ 0x7FFF)
static const uint16_t theme_inv[32] = {
    I(248, 248, 240), I(168, 168, 160), I(88, 88, 80), I(24, 24, 24),       /* text */
    I(248, 248, 240), I(200, 200, 192), I(150, 150, 144), I(102, 102, 94),  /* dim */
    I(32, 32, 32), I(80, 80, 80), I(144, 144, 144), I(248, 248, 248),       /* bar */
    I(47, 93, 138), I(96, 136, 176), I(168, 192, 216), I(248, 248, 248),    /* selected */
    I(248, 248, 240), I(200, 208, 216), I(112, 144, 184), I(47, 93, 138),   /* icon */
    I(224, 160, 48), I(176, 120, 40), I(96, 64, 24), I(24, 24, 24),         /* badge */
    I(248, 248, 240), I(176, 208, 196), I(96, 152, 132), I(46, 122, 102),   /* odd */
    I(32, 32, 32), I(48, 80, 72), I(80, 144, 124), I(127, 200, 176),        /* odd selected */
};
#undef I

#define LVL_GAME 0xFF   /* the palettes belong to a game */
static uint8_t ui_lvl = LVL_GAME;   /* how far the theme is faded in, 0..8 */
static uint8_t ui_waits;            /* a screen is drawn and waits to fade in */
static uint8_t prev_keys;

/* A screen's own colours (ui_pals_bkg, ui_pals_obj), inverted like the
 * theme; ui_begin drops them. */
#define OBJ_MAX 6
static uint16_t over_inv[12], obj_inv[OBJ_MAX * 4];
static uint8_t over_on, obj_n;
uint8_t ui_bob_y;

static void theme_put(uint8_t k) {
    uint16_t buf[32], ob[OBJ_MAX * 4];
    uint8_t i, n = (uint8_t)(obj_n * 4);
    plat_pal_scale(buf, theme_inv, over_on ? 20 : 32, k);
    if (over_on) plat_pal_scale(buf + 20, over_inv, 12, k);
    for (i = 0; i < 32; i++) buf[i] ^= 0x7FFF;
    if (n) {
        plat_pal_scale(ob, obj_inv, n, k);
        for (i = 0; i < n; i++) ob[i] ^= 0x7FFF;
    }
    wait_vbl_done();   /* palette RAM is only writable outside drawing */
    set_bkg_palette(0, 8, buf);
    if (n) set_sprite_palette(0, obj_n, ob);
    ui_lvl = k;
}

static void pals_keep(uint16_t *dst, const uint16_t *src, uint8_t n) {
    while (n--) *dst++ = *src++ ^ 0x7FFF;
}

void ui_pals_bkg(const uint16_t *c12) {
    pals_keep(over_inv, c12, 12);
    over_on = 1;
}

void ui_pals_obj(const uint16_t *c, uint8_t n) {
    if (n > OBJ_MAX) n = OBJ_MAX;
    pals_keep(obj_inv, c, (uint8_t)(n * 4));
    obj_n = n;
}

void ui_pals_put(void) {
    if (ui_lvl != LVL_GAME) theme_put(ui_lvl);
}

static void pals_drop(void) {
    over_on = obj_n = 0;
    ui_bob_y = 0;
}

/* Three steps of two frames each way: about a tenth of a second. */
static const uint8_t fade_in[3] = { 3, 6, 8 };

void ui_fade_out(void) {
    if (ui_lvl == LVL_GAME || !ui_lvl) return;
    theme_put(5); wait_vbl_done();
    theme_put(2); wait_vbl_done();
    theme_put(0);
}

void ui_show(void) {
    uint8_t i;
    if (!ui_waits) return;
    ui_waits = 0;
    for (i = 0; i < 3; i++) { theme_put(fade_in[i]); if (i < 2) wait_vbl_done(); }
}

void ui_init(void) {
    if (plat_is_cgb) {
        set_bkg_palette(0, 1, pal_mono);
        set_bkg_data(UI_T_BASE, UI_T_COUNT, ui_art);   /* nothing else writes these tiles */
    }
    BGP_REG = 0xE4;
    printf(" ");   /* loads the font */
    ui_clear();
    SHOW_BKG;
    DISPLAY_ON;
    prev_keys = joypad();
}

static void clear_all(void) {
    if (plat_is_cgb) {  /* drop tile-bank attributes a QR screen left */
        VBK_REG = VBK_BANK_1;
        fill_bkg_rect(0, 0, 20, 18, 0);
        VBK_REG = VBK_BANK_0;
    }
    cls();
    gotoxy(0, 0);
}

/* A game takes the palettes: palette 0 goes back to the grey ramp the
 * games were drawn for (a menu that just faded out left it white). */
void ui_clear(void) {
    clear_all();
    if (plat_is_cgb && ui_lvl != LVL_GAME) {
        wait_vbl_done();
        set_bkg_palette(0, 1, pal_mono);
    }
    ui_lvl = LVL_GAME;
    ui_waits = 0;
    pals_drop();
}

void ui_begin(void) {
    ui_fade_out();
    clear_all();
    HIDE_SPRITES;
    HIDE_WIN;
    SCX_REG = SCY_REG = 0;
    pals_drop();
    if (ui_lvl) theme_put(0);   /* after a game: the theme, faded out */
    ui_waits = 1;
}

void ui_at(uint8_t x, uint8_t y) { gotoxy(x, y); }
void ui_putc(char c) { putchar(c); }
void ui_puts(const char *s) { while (*s) putchar(*s++); }

static const char hexd[] = "0123456789ABCDEF";
void ui_hex8(uint8_t v) { putchar(hexd[v >> 4]); putchar(hexd[v & 15]); }
void ui_hex(const uint8_t *p, uint8_t n) { while (n--) ui_hex8(*p++); }

void ui_dec(uint32_t v) {
    char buf[11];
    uint8_t i = 0;
    do { buf[i++] = '0' + (uint8_t)(v % 10); v /= 10; } while (v);
    while (i) putchar(buf[--i]);
}

void ui_dec_r(uint8_t xr, uint8_t y, uint32_t v) {
    uint32_t t = v;
    uint8_t n = 1;
    while (t >= 10) { t /= 10; n++; }
    gotoxy((uint8_t)(xr + 1 - n), y);
    ui_dec(v);
}

void ui_tenths(uint16_t t) {
    ui_dec(t / 10);
    putchar('.');
    putchar('0' + (uint8_t)(t % 10));
}

/* Writes exactly one row, in palette 0. The last column goes through
 * setchar, which does not advance the cursor: putchar there would wrap and,
 * on row 17, scroll the whole screen up. */
void ui_line(uint8_t y, const char *s) {
    uint8_t n = 0;
    if (plat_is_cgb) ui_attr(0, y, 20, 0);   /* a progress bar's colours must not stay */
    gotoxy(0, y);
    while (*s && n < 19) { putchar(*s++); n++; }
    while (n < 19) { putchar(' '); n++; }
    setchar(*s ? *s : ' ');
}

void ui_attr(uint8_t x, uint8_t y, uint8_t w, uint8_t pal) {
    VBK_REG = VBK_BANK_1;
    fill_bkg_rect(x, y, w, 1, pal);
    VBK_REG = VBK_BANK_0;
}

void ui_tile(uint8_t x, uint8_t y, uint8_t tile, uint8_t pal) {
    set_bkg_tile_xy(x, y, tile);
    VBK_REG = VBK_BANK_1;
    set_bkg_tile_xy(x, y, pal);
    VBK_REG = VBK_BANK_0;
}

void ui_text(uint8_t x, uint8_t y, const char *s, uint8_t pal) {
    uint8_t c;
    while (*s) {
        gotoxy(x, y);
        for (c = x; *s && *s != '\n'; s++, c++) {
            if (c == 19) { setchar(*s); c++; while (*s && *s != '\n') s++; break; }
            if (c < 19) putchar(*s);
        }
        if (c > x) ui_attr(x, y, (uint8_t)((c > 20 ? 20 : c) - x), pal);
        if (*s == '\n') s++;
        y++;
    }
}

void ui_result(uint8_t x, uint8_t y, uint8_t ok) {
    ui_text(x, y, ok ? "Pass" : "Fail", ok ? UI_P_ODD : UI_P_BADGE);
}

void ui_frame(const char *title, const char *badge) {
    uint8_t n;
    ui_begin();
    ui_attr(0, 0, 20, UI_P_BAR);
    ui_text(1, 0, title, UI_P_BAR);
    if (badge) {   /* amber to the screen's edge, one cell of it before the word */
        n = (uint8_t)strlen(badge);
        ui_attr((uint8_t)(19 - n), 0, (uint8_t)(n + 1), UI_P_BADGE);
        ui_text((uint8_t)(20 - n), 0, badge, UI_P_BADGE);
    }
}

void ui_footer(const char *a, const char *b, const char *right) {
    uint8_t x = 1;
    ui_line(17, "");
    ui_attr(0, 17, 20, UI_P_BAR);
    if (a) { ui_tile(x, 17, UI_T_A, UI_P_BAR); ui_text(x + 2, 17, a, UI_P_BAR); x += (uint8_t)strlen(a) + 4; }
    if (b) { ui_tile(x, 17, UI_T_B, UI_P_BAR); ui_text(x + 2, 17, b, UI_P_BAR); }
    if (right) ui_text((uint8_t)(20 - strlen(right)), 17, right, UI_P_ODDSEL);
}

/* ---- sound ----------------------------------------------------------------
 * Pulse 2 for the tick, pulse 1 (it has the sweep) for the two-note chimes:
 * the sweep moves the note once, 55 ms in, by a sixteenth of its period
 * value, which here lands about a minor sixth up (or down), and the length
 * counter cuts it 98 ms in, before a third step. Quiet: volume 4 of 15. */
void ui_sfx(uint8_t s) {
    if (!(NR52_REG & 0x80)) NR52_REG = 0x80;   /* a game may have powered the chip down */
    NR50_REG = 0x77;    /* or left its own master volume */
    NR51_REG |= 0x33;   /* pulse 1 and 2 to both sides */
    if (s == UI_SFX_MOVE) {
        NR21_REG = 0x80 | (64 - 4);        /* 50 % duty, 16 ms */
        NR22_REG = 0x41;
        NR23_REG = 0xA2;                   /* period 1954: 1.39 kHz */
        NR24_REG = 0xC0 | 0x07;
    } else {
        NR10_REG = s == UI_SFX_OK ? 0x74 : 0x7C;   /* step every 55 ms, up or down, shift 4 */
        NR11_REG = 0x80 | (64 - 25);       /* 98 ms */
        NR12_REG = 0x42;
        if (s == UI_SFX_OK) { NR13_REG = 0xD6; NR14_REG = 0xC0 | 0x06; }   /* 1750: 440 Hz, then 693 Hz */
        else { NR13_REG = 0x43; NR14_REG = 0xC0 | 0x07; }                  /* 1859: 693 Hz, then 430 Hz */
    }
}

/* ---- keys ------------------------------------------------------------------ */

uint8_t ui_poll_key(void) {
    uint8_t k, pressed;
    ui_show();
    k = joypad();
    pressed = k & (uint8_t)~prev_keys;
    prev_keys = k;
    return pressed;
}

uint8_t ui_wait_key(void) {
    uint8_t p;
    for (;;) {
        wait_vbl_done();
        p = ui_poll_key();
        if (p) return p;
        if (mb.cmd) return 0;   /* harness wants control */
    }
}

/* ---- menus ----------------------------------------------------------------- */

/* Row index of item i (headings and gaps skipped). */
static uint8_t item_row(const ui_menu_t *m, uint8_t i) {
    uint8_t r;
    for (r = 0; r < m->n; r++) {
        if (m->rows[r].icon <= UI_GAP) continue;
        if (!i--) return r;
    }
    return 0;
}

static uint8_t item_count(const ui_menu_t *m) {
    uint8_t r, n = 0;
    for (r = 0; r < m->n; r++) if (m->rows[r].icon > UI_GAP) n++;
    return n;
}

static void menu_row(const ui_menu_t *m, uint8_t i, uint8_t on) {
    uint8_t r = item_row(m, i), y = (uint8_t)(2 + r), p;
    const ui_item_t *it = &m->rows[r];
    if (i == m->odd) p = on ? UI_P_ODDSEL : UI_P_ODD;
    else p = on ? UI_P_SEL : UI_P_TEXT;
    ui_attr(0, y, 20, p);
    ui_tile(1, y, it->icon, p == UI_P_TEXT ? UI_P_ICON : p);
    ui_text(3, y, it->label, p);
    if (on) {
        ui_line(15, ""); ui_line(16, "");
        if (it->hint) ui_text(1, 15, it->hint, UI_P_DIM);
    }
}

uint8_t ui_menu(const ui_menu_t *m, uint8_t sel) {
    uint8_t r, k, n = item_count(m), i;
    ui_frame(m->title, m->badge);
    for (r = 0, i = 0; r < m->n; r++) {
        if (m->rows[r].icon == UI_HEAD) ui_text(1, (uint8_t)(2 + r), m->rows[r].label, UI_P_DIM);
        else if (m->rows[r].icon != UI_GAP) { menu_row(m, i, i == sel); i++; }
    }
    if (m->body) ui_text(1, (uint8_t)(2 + m->n + 2), m->body, UI_P_DIM);
    ui_footer(m->a, m->b, m->right);
    for (;;) {
        k = ui_wait_key();
        if (!k) return 0xFE;
        if (k & (J_UP | J_DOWN)) {
            menu_row(m, sel, 0);
            if (k & J_UP) sel = sel ? sel - 1 : n - 1;
            else sel = (sel + 1 == n) ? 0 : sel + 1;
            menu_row(m, sel, 1);
            ui_sfx(UI_SFX_MOVE);
        } else if (k & J_A) {
            ui_sfx(UI_SFX_OK);
            ui_fade_out();
            return sel;
        } else if ((k & J_B) && m->b) {
            ui_sfx(UI_SFX_BACK);
            ui_fade_out();
            return 0xFF;
        }
    }
}

/* ---- progress -------------------------------------------------------------- */

static uint8_t progress_row;

void ui_progress_start(uint8_t row) {
    uint8_t x;
    ui_show();
    progress_row = row;
    if (!row) return;
    ui_line(row, "");
    ui_attr(2, row, 16, UI_P_ICON);
    for (x = 2; x < 18; x++) set_bkg_tile_xy(x, row, UI_T_EMPTY);
}

void ui_progress(uint8_t p) {
    uint8_t i, y;
    mb.progress = p;
    if (progress_row) set_bkg_tile_xy(2 + p / 16, progress_row, UI_T_FULL);  /* 16 cells */
    if (ui_bob_y) {   /* the character, a pixel up on every other call */
        y = (uint8_t)(ui_bob_y - ((p >> 3) & 1));
        for (i = 0; i < 10; i++)   /* 8 and 9: the skin of bare legs, on the legs' row */
            shadow_OAM[i].y = (uint8_t)(y + ((i < 8 ? i : 6) >> 1) * 8);
    }
}

uint8_t ui_glyph[64];
uint8_t ui_glyph_max;

void ui_read_glyphs(void) {
    uint8_t buf[80], i;
    ui_clear();
    ui_at(0, 0);
    for (i = 0; i < 64; i++) ui_putc((char)(' ' + i));
    get_bkg_tiles(0, 0, 20, 4, buf);
    ui_glyph_max = 0;
    for (i = 0; i < 64; i++) {
        ui_glyph[i] = buf[i];
        if (buf[i] > ui_glyph_max) ui_glyph_max = buf[i];
    }
}
