/* Jam, see jam.h.
 *
 * A game on Pocket Synth's sound: each button is one note of a scale, over a
 * backing beat of bass and drums. A phrase, what is played between two rests
 * (phrase.h), scores a point a note when it was not played before, and fills
 * a slot of the phrase book. Nothing judges timing: the beat is for feel.
 *
 * Screen: five lanes, one per note button, on the background layer, which
 * scrolls left past a fixed playhead (sprites); the phrase book, score and
 * controls are on the window layer below. Each roll tile is one 8-pixel row
 * of four 2-pixel columns: tile n in VRAM bank 1 holds two bits a column
 * (bits 7-6 the left one): 0 empty, 1 a note, 2 a note an octave up, 3 a beat
 * line. Marking a column is a read, a mask and a write of the map.
 *
 * Input: between frames the loop polls the joypad continuously and stamps
 * each change with plat_ticks(), like the entropy lab, so a press is timed
 * finer than a frame on hardware. Emulators deliver input once per frame.
 *
 * The cartridge (cart.c) is found here: from the third song on, until it is
 * found, it breaks into a song (see haunt_step). */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <gb/cgb.h>
#include <string.h>
#include "platform/gbc.h"
#include "ui/ui.h"
#include "sound/sound.h"
#include "platform/lines.h"
#include "phrase.h"
#include "jam.h"
#include "cart.h"

#define LANES      5                      /* Down, Left, Right, Up, A: low to high */
#define NOTE_KEYS  (J_DOWN | J_LEFT | J_RIGHT | J_UP | J_A)
#define ROLL_ROWS  11                     /* map rows 0..10: lanes on the odd rows, A on top */
#define WIN_Y      (ROLL_ROWS * 8)        /* the window's seven rows */
#define PLAY_X     128                    /* the playhead's screen x */
#define JAM_FRAMES 3600u                  /* 60.3 s */
/* Frame-time guards, in 30.5 us timer ticks at double speed. A style step
 * (building a sound, about 3 ms, or handing it over, about 5.7 ms) runs only
 * if the frame so far took under 6 ms; a window job (at most 3 ms) only under
 * 12 ms. Either way the frame stays under its 16.74 ms. */
#define QUIET_TICKS 197u
#define JOB_TICKS   393u
#define BOOK_SLOTS 24
#define BOOK_TILE  0xC0                   /* VRAM bank 0, above the font: one tile a slot */
#define SPR_LANE   0xF8                   /* sprite tiles, VRAM bank 0: five lane labels, */
#define SPR_LIGHT  0xFD                   /* a beat light, */
#define SPR_LINE   0xFE                   /* the playhead's dots, */
#define SPR_BOX    0xFF                   /* and the box round a held note */
#define S_LINE     0                      /* sprite numbers: ROLL_ROWS playhead pieces, */
#define S_BOX      ROLL_ROWS              /* two boxes, */
#define S_LANE     (S_BOX + 2)            /* five labels, */
#define S_LIGHT    (S_LANE + LANES)       /* four beat lights */
#define S_COUNT    (S_LIGHT + 4)
#define STEPS      32                     /* eighths in the backing's four bars */
#define REST       0x7F                   /* bass steps */
#define HOLD       0x7E

typedef struct {
    char name[6];
    uint8_t sound;       /* SND set */
    uint8_t scale[LANES];
    uint8_t roots[4];    /* the bass root of each bar, semitones above C2 */
    uint8_t drums[8];    /* each eighth of a bar: 0 none, 1 kick, 2 snare, 3 hat */
    uint8_t bass[8];     /* each eighth: semitones above the root, REST or HOLD */
} style_t;

static const style_t styles[4] = {
    { "SUNNY", 0, { 0, 2, 4, 7, 9 },  { 0, 9, 5, 7 },  { 1, 3, 2, 3, 1, 3, 2, 3 }, { 0, HOLD, REST, 0, 7, HOLD, 12, REST } },
    { "NIGHT", 3, { 0, 3, 5, 7, 10 }, { 0, 8, 3, 10 }, { 1, 0, 3, 0, 2, 0, 3, 1 }, { 0, 0, REST, 0, REST, 0, 7, REST } },
    { "DRIFT", 1, { 0, 2, 5, 7, 10 }, { 0, 5, 10, 5 }, { 1, 0, 0, 3, 0, 0, 2, 0 }, { 0, HOLD, HOLD, HOLD, 7, HOLD, 5, HOLD } },
    { "DARK ", 2, { 0, 2, 3, 7, 8 },  { 0, 8, 3, 7 },  { 1, 3, 3, 2, 1, 1, 2, 3 }, { 0, HOLD, REST, 0, 7, REST, 8, 7 } },
};
static const uint8_t lane_key[LANES] = { J_DOWN, J_LEFT, J_RIGHT, J_UP, J_A };
static const uint8_t drum_note[4] = { 0, 46, 62, 78 };   /* kick, snare, hat: deeper to brighter noise */
static const uint8_t drum_vel[4] = { 0, 120, 90, 36 };

#define BAND0 RGB8(28, 28, 52)
#define BAND1 RGB8(22, 22, 44)
#define DOTS  RGB8(64, 64, 108)
#define DARK  RGB8(8, 8, 24)
#define C_A   RGB8(248, 216, 96)
#define C_U   RGB8(232, 104, 152)
#define C_R   RGB8(120, 208, 104)
#define C_L   RGB8(96, 168, 232)
#define C_D   RGB8(176, 128, 240)
#define WHITE RGB8(248, 248, 248)
static const palette_color_t bkg_pals[7 * 4] = {
    BAND0, DOTS, C_A, WHITE,                              /* 1..5 the lanes, A on top */
    BAND1, DOTS, C_U, WHITE,
    BAND0, DOTS, C_R, WHITE,
    BAND1, DOTS, C_L, WHITE,
    BAND0, DOTS, C_D, WHITE,
    DARK, DOTS, DARK, C_A,                                /* 6 between lanes; a new phrase's stamp */
    DARK, RGB8(40, 40, 72), C_A, RGB8(200, 200, 232),     /* 7 the window: slot, note, text */
};
static const palette_color_t obj_pals[8 * 4] = {
    0, RGB8(232, 232, 248), DARK, RGB8(216, 208, 240),   /* 0 playhead and boxes (1); a whisper (3 on 2) */
    0, C_A, BAND0, 0,                                     /* 1..5 lane labels on their band */
    0, C_U, BAND1, 0,
    0, C_R, BAND0, 0,
    0, C_L, BAND1, 0,
    0, C_D, BAND0, 0,
    0, RGB8(64, 56, 96), 0, 0,                            /* 6 a beat light off */
    0, RGB8(248, 136, 184), 0, 0,                         /* 7 on */
};
/* Lane labels: colour 1 on colour 2, so notes slide under them. */
#define LBL(a, b, c, d, e, f, g) a, (uint8_t)~(a), b, (uint8_t)~(b), c, (uint8_t)~(c), d, (uint8_t)~(d), \
                                 e, (uint8_t)~(e), f, (uint8_t)~(f), g, (uint8_t)~(g), 0, 0xFF
static const uint8_t spr_tiles[8 * 16] = {
    LBL(0x38, 0x38, 0x38, 0xFE, 0x7C, 0x38, 0x10),        /* Down */
    LBL(0x10, 0x30, 0x7E, 0xFE, 0x7E, 0x30, 0x10),        /* Left */
    LBL(0x10, 0x0C, 0xFC, 0xFE, 0xFC, 0x0C, 0x10),        /* Right */
    LBL(0x10, 0x38, 0x7C, 0xFE, 0x38, 0x38, 0x38),        /* Up */
    LBL(0x38, 0x44, 0x44, 0x7C, 0x44, 0x44, 0x44),        /* A */
    0, 0, 0xF8, 0, 0xF8, 0, 0xF8, 0, 0xF8, 0, 0xF8, 0, 0, 0, 0, 0,          /* SPR_LIGHT */
    0x80, 0, 0, 0, 0x80, 0, 0, 0, 0x80, 0, 0, 0, 0x80, 0, 0, 0,             /* SPR_LINE: dotted */
    0xFF, 0, 0x81, 0, 0x81, 0, 0x81, 0, 0x81, 0, 0x81, 0, 0x81, 0, 0xFF, 0, /* SPR_BOX */
};

/* The console font's tiles for characters 32..95, read back from the map
 * after printing them (the window layer cannot print). */
#define GLYPHS 64

static uint8_t style;
static uint8_t v_lane[2], v_note[2], v_high[2];   /* the two voices: lane (0xFF free), note, octave */
static uint8_t bass_on, bass_note, marks, highs;
static uint8_t keys, keys_seen, prev_keys, scx, cur_col;
static uint32_t t_last;
static uint16_t nev, lo_d, hi_d, notes, distinct;
static uint8_t seen[32];
static uint16_t score, n_new, n_heard, hits;
static uint8_t book_n, stamp, stamp_n, stamp_attr, secs_shown;
/* Work that can wait a frame or two, one job a frame, never in a frame
 * whose sound is heavy (a backing step, a sound handover). */
static uint8_t jobs, job_wait, tile_slot;
#define JOB_BEAT  1                   /* the beat line at the playhead */
#define JOB_TILE  2                   /* the newest phrase book picture (tile_buf, tile_slot) */
#define JOB_ROW0  4                   /* the last phrase, the time */
#define JOB_ROW2  8                   /* book, score */
#define JOB_ROW6  16                  /* style */
static uint8_t tile_buf[16];

/* The cartridge breaking in. */
#define JAM_TAKEN     2                   /* play()'s result when it took over */
#define HAUNT_FROM    1200u               /* not before 20 s into a song */
#define WHISPER_TILE  0xD8                /* sprite tiles, VRAM bank 0, after the phrase book's */
#define S_WHISPER     S_COUNT             /* sprites 22 up: at most 9 letters a line, so with */
                                          /* the playhead's dot a line has its ten */
/* Three whispers on the rows between lanes (2, 4, 6). The cartridge's own
 * house rule holds: no word tells anyone to hurt, to buy, sell or hold, or
 * to obey. */
static const char *const whispers[3][3] = {
    { 0, "BLINK", 0 }, { 0, 0, "I SEE YOU" }, { "WHO IS", "HOLDING", "ME?" },
};
static const palette_color_t mono[4] = {
    RGB8(255, 255, 255), RGB8(170, 170, 170), RGB8(85, 85, 85), RGB8(0, 0, 0)
};
static uint8_t haunt, haunt_seen;
static uint16_t haunt_from, haunt_mask, haunt_at, jh, jam_f;

/* ---- screen ------------------------------------------------------------- */

static uint8_t gl(char c) {
    uint8_t i = (uint8_t)(c - ' ');
    return ui_glyph[i < GLYPHS ? i : 0];
}

/* One window row of text, space-padded to 20 columns, in one write. */
static uint8_t row_buf[20];
static uint8_t row_put(uint8_t x, const char *s) {
    while (*s && x < 20) row_buf[x++] = gl(*s++);
    return x;
}
static uint8_t row_dec(uint8_t x, uint16_t v) {   /* left-aligned; returns the next column */
    char d[6];
    uint8_t n = 0;
    do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n && x < 20) row_buf[x++] = gl(d[--n]);
    return x;
}
static void row_clear(void) {
    uint8_t x;
    for (x = 0; x < 20; x++) row_buf[x] = ui_glyph[0];
}
static void win_row(uint8_t y, const char *s) {
    row_clear();
    row_put(0, s);
    set_win_tiles(0, y, 20, 1, row_buf);
}

static void hud_row0(void) {
    uint8_t a = stamp == PH_NEW ? 0x06 : 0x07, s = secs_shown;
    row_clear();
    if (stamp == PH_NEW) row_dec(row_put(0, "+NEW "), stamp_n);
    else if (stamp == PH_HEARD) row_put(0, "HEARD IT");
    row_buf[16] = gl((char)('0' + s / 60));
    row_buf[17] = gl(':');
    row_buf[18] = gl((char)('0' + s % 60 / 10));
    row_buf[19] = gl((char)('0' + s % 10));
    if (a != stamp_attr) {
        stamp_attr = a;
        VBK_REG = VBK_BANK_1;
        fill_win_rect(0, 0, 8, 1, a);
        VBK_REG = VBK_BANK_0;
    }
    set_win_tiles(0, 0, 20, 1, row_buf);
}

static void hud_row2(void) {
    uint8_t x;
    row_clear();
    x = row_dec(row_put(0, "BOOK "), book_n);
    row_dec(row_put(x, "/"), BOOK_SLOTS);
    x = score >= 1000 ? 16 : score >= 100 ? 17 : score >= 10 ? 18 : 19;
    row_put((uint8_t)(x - 6), "SCORE");
    row_dec(x, score);
    set_win_tiles(0, 2, 20, 1, row_buf);
}

static void hud_row6(void) {
    row_clear();
    row_put(row_put(0, "STYLE "), styles[style].name);
    row_put(13, "SEL:END");
    set_win_tiles(0, 6, 20, 1, row_buf);
}

/* Four tiles at a time: for each, the pixels of its columns in each state. */
static void load_roll_tiles(void) {
    uint8_t t[64], *d, c, s, b, m1, m2, m3, n = 0;
    VBK_REG = VBK_BANK_1;
    do {
        d = t + (n & 3) * 16;
        m1 = m2 = m3 = 0;
        for (c = 0; c < 4; c++) {
            s = (uint8_t)((n >> (6 - 2 * c)) & 3);
            b = (uint8_t)(0xC0 >> (2 * c));   /* the column's two pixels */
            if (s == 1) m1 |= b; else if (s == 2) m2 |= b; else if (s == 3) m3 |= b;
        }
        m3 &= 0xAA;                           /* a beat line: the left pixel, colour 1 */
        d[0] = (uint8_t)(m2 | m3); d[1] = m2; /* row 0: the octave line (colour 3), a dot */
        d[2] = 0;  d[3] = m1;                 /* rows 1..6: the note, colour 2 */
        d[4] = m3; d[5] = (uint8_t)(m1 | m2);
        d[6] = 0;  d[7] = d[5];
        d[8] = m3; d[9] = d[5];
        d[10] = 0; d[11] = d[5];
        d[12] = m3; d[13] = d[5];
        d[14] = 0; d[15] = 0;
        if ((n & 3) == 3) set_bkg_data((uint8_t)(n - 3), 4, t);
    } while (++n);
    VBK_REG = VBK_BANK_0;
}

/* A phrase book slot: a colour 1 square with the phrase's first notes, one a
 * column, higher notes higher, colour 3 when an octave up. g 0: empty. */
static void book_tile(const uint8_t *g) {
    uint8_t r, i, b;
    for (r = 0; r < 8; r++) {
        tile_buf[2 * r] = r < 7 ? 0xFE : 0;
        tile_buf[2 * r + 1] = 0;
    }
    for (i = 0; g && i < PH_GLYPH && g[i] != 0xFF; i++) {
        r = (uint8_t)(2 * (5 - (g[i] & 7)));
        b = (uint8_t)(0x40 >> i);
        if (!(g[i] & 8)) tile_buf[r] &= (uint8_t)~b;
        tile_buf[r + 1] |= b;
    }
}

static uint8_t lane_row(uint8_t lane) { return (uint8_t)(9 - 2 * lane); }

/* The whispers' letters: the blank band, A to Z and '?' from the font as
 * sprite tiles WHISPER_TILE up (28 of the 32 free), the letter in colour 3
 * on colour 2, so each line is a dark band. */
static uint8_t whisper_tile(char c) {   /* arithmetic, no table: it runs inside Jam's frame */
    if (c >= 'A' && c <= 'Z') return (uint8_t)(WHISPER_TILE + 1 + (c - 'A'));
    return (uint8_t)(c == '?' ? WHISPER_TILE + 27 : WHISPER_TILE);
}

static void whisper_tiles(void) {
    uint8_t i, r, b[16];
    for (i = 0; i < 28; i++) {
        get_bkg_data(gl(i == 0 ? ' ' : i == 27 ? '?' : (char)('A' + i - 1)), 1, b);
        for (r = 0; r < 16; r += 2) {
            b[r] |= b[r + 1];
            b[r + 1] = 0xFF;
        }
        set_sprite_data((uint8_t)(WHISPER_TILE + i), 1, b);
    }
}

static void screen_on(void) {
    uint8_t i;
    ui_read_glyphs();
    DISPLAY_OFF;
    load_roll_tiles();
    book_tile(0);
    for (i = 0; i < BOOK_SLOTS; i++) set_bkg_data((uint8_t)(BOOK_TILE + i), 1, tile_buf);
    set_bkg_palette(1, 7, bkg_pals);
    set_sprite_palette(0, 8, obj_pals);
    fill_bkg_rect(0, 0, 32, ROLL_ROWS, 0);
    VBK_REG = VBK_BANK_1;
    for (i = 0; i < ROLL_ROWS; i++)   /* tile bank 1; a lane's palette, or 6 between lanes */
        fill_bkg_rect(0, i, 32, 1, (i & 1) ? (uint8_t)(0x08 | (1 + i / 2)) : 0x0E);
    fill_win_rect(0, 0, 20, 7, 0x07);
    VBK_REG = VBK_BANK_0;
    stamp_attr = 0x07;
    fill_win_rect(0, 0, 20, 7, ui_glyph[0]);
    for (i = 0; i < BOOK_SLOTS; i++) {   /* two rows of twelve slots */
        row_buf[i % 12] = (uint8_t)(BOOK_TILE + i);
        if (i % 12 == 11) set_win_tiles(4, (uint8_t)(3 + i / 12), 12, 1, row_buf);
    }
    win_row(5, "B:HIGH  START:STYLE");
    hud_row0();
    hud_row2();
    hud_row6();
    move_win(7, WIN_Y);
    SPRITES_8x8;
    set_sprite_data(SPR_LANE, 8, spr_tiles);
    if (haunt) whisper_tiles();
    for (i = 0; i < ROLL_ROWS; i++) {
        set_sprite_tile(S_LINE + i, SPR_LINE);
        set_sprite_prop(S_LINE + i, 0);
        move_sprite(S_LINE + i, (uint8_t)(PLAY_X + 8), (uint8_t)(i * 8 + 16));
    }
    for (i = 0; i < 2; i++) {
        set_sprite_tile(S_BOX + i, SPR_BOX);
        set_sprite_prop(S_BOX + i, 0);
        move_sprite(S_BOX + i, 0, 0);
    }
    for (i = 0; i < LANES; i++) {
        set_sprite_tile(S_LANE + i, (uint8_t)(SPR_LANE + i));
        set_sprite_prop(S_LANE + i, (uint8_t)(5 - i));
        move_sprite(S_LANE + i, 8, (uint8_t)(lane_row(i) * 8 + 16));
    }
    for (i = 0; i < 4; i++) {
        set_sprite_tile(S_LIGHT + i, SPR_LIGHT);
        set_sprite_prop(S_LIGHT + i, 6);
        move_sprite(S_LIGHT + i, (uint8_t)(132 + 7 * i + 8), 16);
    }
    scx = 0; cur_col = 0xFF;
    SCX_REG = 0;
    SHOW_WIN;
    SHOW_SPRITES;
    DISPLAY_ON;
}

static void screen_off(void) {
    uint8_t i;
    HIDE_SPRITES;
    HIDE_WIN;
    for (i = 0; i < 40; i++) move_sprite(i, 0, 0);   /* the whispers' too */
    SCX_REG = 0;
    ui_clear();
}

/* Sets one 2-pixel column of a map tile to state s, or only if it is empty. */
static void mark(uint8_t col, uint8_t row, uint8_t sh, uint8_t s, uint8_t if_empty) {
    uint8_t t = get_bkg_tile_xy(col, row), m = (uint8_t)(3 << sh), n;
    if (if_empty && (t & m)) return;
    n = (uint8_t)((t & (uint8_t)~m) | (uint8_t)(s << sh));
    if (n != t) set_bkg_tile_xy(col, row, n);
}

/* Marks this frame's column for every lane that sounded in it; clears the
 * column about to scroll in. */
static void draw(void) {
    uint8_t p = (uint8_t)(scx + PLAY_X), col = p >> 3, sh = (uint8_t)(6 - (p & 6)), i;
    if (col != cur_col) {
        cur_col = col;
        fill_bkg_rect((col + 5) & 31, 0, 1, ROLL_ROWS, 0);
    }
    for (i = 0; i < LANES; i++)
        if (marks & (uint8_t)(1 << i)) mark(col, lane_row(i), sh, (highs & (uint8_t)(1 << i)) ? 2 : 1, 0);
    for (i = 0; i < 2; i++)
        move_sprite(S_BOX + i, (uint8_t)(PLAY_X + 4), v_lane[i] == 0xFF ? 0 : (uint8_t)(lane_row(v_lane[i]) * 8 + 16));
}

/* A beat line down every row at the playhead, where nothing is drawn yet:
 * the whole map column is read and written back in one call each. */
static void beat_line(void) {
    uint8_t p = (uint8_t)(scx + PLAY_X), col = p >> 3, sh = (uint8_t)(6 - (p & 6)), i;
    uint8_t m = (uint8_t)(3 << sh), b = (uint8_t)(3 << sh), t[ROLL_ROWS];
    get_bkg_tiles(col, 0, 1, ROLL_ROWS, t);
    for (i = 0; i < ROLL_ROWS; i++)
        if (!(t[i] & m)) t[i] |= b;
    set_bkg_tiles(col, 0, 1, ROLL_ROWS, t);
}

/* One waiting job, the most urgent first. */
static void do_job(void) {
    if (jobs & JOB_BEAT) { jobs &= (uint8_t)~JOB_BEAT; beat_line(); }
    else if (jobs & JOB_TILE) { jobs &= (uint8_t)~JOB_TILE; set_bkg_data(tile_slot, 1, tile_buf); }
    else if (jobs & JOB_ROW0) { jobs &= (uint8_t)~JOB_ROW0; hud_row0(); }
    else if (jobs & JOB_ROW2) { jobs &= (uint8_t)~JOB_ROW2; hud_row2(); }
    else { jobs &= (uint8_t)~JOB_ROW6; hud_row6(); }
}

/* ---- input, notes and the beat ------------------------------------------ */

static void on_change(uint8_t k) {
    uint32_t t = plat_ticks(), d = t - t_last;
    uint16_t dd = d > 0xFFFFUL ? 0xFFFF : (uint16_t)d;
    uint8_t b = (uint8_t)dd;
    t_last = t;
    if (nev != 0xFFFF) nev++;
    if (dd < lo_d) lo_d = dd;
    if (dd > hi_d) hi_d = dd;
    if (!(seen[b >> 3] & (uint8_t)(1 << (b & 7)))) { seen[b >> 3] |= (uint8_t)(1 << (b & 7)); distinct++; }
    jh = (uint16_t)(((uint16_t)(jh << 3) | (jh >> 13)) ^ (uint16_t)t);
    keys_seen |= k;
    keys = k;
}

/* Polls the joypad until the next VBlank starts. */
static void poll_to_vblank(void) {
    uint8_t f = (uint8_t)sys_time, k;
    while ((uint8_t)sys_time == f) {
        k = joypad();
        if (k != keys) on_change(k);
    }
}

/* Starts a note for every note button pressed since the last frame, on the
 * first voice if it is free, else on the second (taking it over); stops a
 * voice whose button is up. A tap shorter than a frame still plays a frame.
 * Sets marks and highs: the lanes that sounded this frame. Returns 1 if a
 * note started or ended, which makes this frame's sound dearer. With keep
 * set (the wave reload frame) no voice ends: a released note ends a frame
 * later. */
static uint8_t play_notes(uint8_t press, uint16_t f, uint8_t keep) {
    uint8_t l, v, note, high = (uint8_t)(((keys | press) & J_B) ? 1 : 0), busy = 0;
    marks = highs = 0;
    for (l = 0; l < LANES; l++) {
        if (!(press & lane_key[l])) continue;
        v = v_lane[0] == 0xFF ? 0 : 1;
        note = (uint8_t)(60 + styles[style].scale[l] + (high ? 12 : 0));
        snd_note(v, note, 1);
        v_lane[v] = l; v_note[v] = note; v_high[v] = high;
        ph_note(f, l, high);
        notes++;
        busy = 1;
    }
    for (v = 0; v < 2; v++) {
        if (v_lane[v] == 0xFF) continue;
        marks |= (uint8_t)(1 << v_lane[v]);
        if (v_high[v]) highs |= (uint8_t)(1 << v_lane[v]);
        if (!keep && !(keys & lane_key[v_lane[v]])) {
            snd_note(v, v_note[v], 0);
            v_lane[v] = 0xFF;
            busy = 1;
        }
    }
    return busy;
}

/* The backing of eighth `step`: its drum and light, then its bass a frame
 * later, so no frame starts both: a note start is the sound engine's
 * dearest work. Either waits a frame when the player starts or ends a note
 * in it (see play), so the drum is at most a frame late, the bass two. */
static void backing_drum(uint8_t step) {
    uint8_t d = styles[style].drums[step & 7], beat = (uint8_t)((step >> 1) & 3);
    if (d) { snd_drum(drum_note[d], drum_vel[d]); hits++; }
    if (!(step & 1)) {
        set_sprite_prop(S_LIGHT + ((beat + 3) & 3), 6);
        set_sprite_prop(S_LIGHT + beat, 7);
    }
}

static void backing_bass(uint8_t step) {
    const style_t *st = &styles[style];
    uint8_t b = st->bass[step & 7];
    if (b == REST) {
        if (bass_on) { snd_note(2, bass_note, 0); bass_on = 0; }
    } else if (b != HOLD) {
        bass_note = (uint8_t)(36 + st->roots[step >> 3] + b);
        snd_note(2, bass_note, 1);
        bass_on = 1;
    }
}

static void all_off(void) {
    uint8_t v;
    for (v = 0; v < 2; v++)
        if (v_lane[v] != 0xFF) { snd_note(v, v_note[v], 0); v_lane[v] = 0xFF; }
    if (bass_on) { snd_note(2, bass_note, 0); bass_on = 0; }
}

static void count(uint8_t r) {
    if (r == PH_NEW) { score += ph_res.notes; n_new++; }
    else if (r == PH_HEARD) n_heard++;
}

static void on_phrase(uint8_t r) {
    if (r != PH_NEW && r != PH_HEARD) return;
    count(r);
    stamp = r;
    stamp_n = ph_res.notes;
    jobs |= JOB_ROW0;
    if (r == PH_NEW) {
        jobs |= JOB_ROW2;
        if (book_n < BOOK_SLOTS) {
            if (jobs & JOB_TILE) set_bkg_data(tile_slot, 1, tile_buf);   /* the last one, not drawn yet */
            book_tile(ph_res.glyph);
            tile_slot = (uint8_t)(BOOK_TILE + book_n++);
            jobs |= JOB_TILE;
        }
    }
}

/* ---- the cartridge breaking in ------------------------------------------- */

static void whisper_show(uint8_t w) {
    uint8_t j, i, n, x, o = S_WHISPER;
    const char *t;
    for (j = 0; j < 3; j++) {
        t = whispers[w][j];
        if (!t) continue;
        for (n = 0; t[n]; n++) ;
        x = (uint8_t)(64 - 4 * n + 8);   /* centred on x 64, clear of the playhead */
        for (i = 0; i < n; i++, o++) {
            shadow_OAM[o].y = (uint8_t)((2 + 2 * j) * 8 + 16);
            shadow_OAM[o].x = (uint8_t)(x + 8 * i);
            shadow_OAM[o].tile = whisper_tile(t[i]);
            shadow_OAM[o].prop = 0;
        }
    }
    mb.scratch[3] = (uint8_t)(w + 1);   /* for the harness's screenshots */
}

static void whisper_hide(void) {
    uint8_t o;
    for (o = S_WHISPER; o < 40; o++) shadow_OAM[o].y = 0;
    mb.scratch[3] = 0;
}

/* Called every frame of a haunted song. At haunt_from the moment is set by a
 * hash of the presses so far; from then three whispers, two frames each, two
 * seconds apart; 1.5 s after the last, 1 (take over). */
static uint8_t haunt_step(uint16_t f) {
    uint16_t d;
    if (f == haunt_from) haunt_at = (uint16_t)(haunt_from + (jh & haunt_mask));
    if (f < haunt_from || f < haunt_at) return 0;
    d = f - haunt_at;
    if (d == 0 || d == 120 || d == 240) {
        whisper_show(d == 0 ? 0 : d == 120 ? 1 : 2);
        haunt_seen++;
    } else if (d == 2 || d == 122 || d == 242) {
        whisper_hide();
    }
    return d >= 330;
}

/* The beat has dropped (the sound is off): the roll tears apart sideways, a
 * scroll per band of four lines, over half a second, then fades to black,
 * the text palette too, so nothing white shows before the cartridge's
 * screen. Palettes are prepared, then written once VBlank starts. */
static void takeover(void) {
    palette_color_t fade_bg[8 * 4], fade_obj[8 * 4];
    int8_t off[WIN_Y / 4];
    uint8_t cur[WIN_Y / 4], j, k;
    uint16_t r = jh | 1;
    whisper_hide();
    for (k = 0; k < WIN_Y / 4; k++) {
        r ^= (uint16_t)(r << 7);
        r ^= (uint16_t)(r >> 9);
        r ^= (uint16_t)(r << 8);
        off[k] = (int8_t)((r & 15) - 8);
        cur[k] = 0;
        line_scx[k] = scx;
    }
    line_scx[WIN_Y / 4] = 0;
    line_start(4, WIN_Y);
    for (j = 1; j <= 48; j++) {
        if (j <= 32 && !(j & 3))
            for (k = 0; k < WIN_Y / 4; k++) cur[k] = (uint8_t)(cur[k] + (uint8_t)off[k]);
        for (k = 0; k < WIN_Y / 4; k++) line_scx[k] = (uint8_t)(scx + cur[k]);
        mb.scratch[3] = (uint8_t)(0x80 | j);
        if (j > 32) {
            k = (uint8_t)((48 - j) >> 1);
            plat_pal_scale(fade_bg + 4, bkg_pals, 7 * 4, k);
            plat_pal_scale(fade_obj, obj_pals, 8 * 4, k);
            fade_bg[0] = fade_bg[1] = fade_bg[2] = fade_bg[3] = 0;
            wait_vbl_done();
            set_bkg_palette(0, 8, fade_bg);
            set_sprite_palette(0, 8, fade_obj);
        } else {
            wait_vbl_done();
        }
    }
    line_stop();
}

/* ---- the game ----------------------------------------------------------- */

static uint8_t play(uint16_t limit) {
    uint16_t f = 0, s;
    uint32_t t0, t1, dt, snd_max = 0, snd_sum = 0, work_max = 0;
    uint16_t in_max = 0, draw_max = 0, hud_max = 0;   /* ticks, per part of a frame */
    uint8_t press, ended = 0, apply = 0, was_double = plat_double, bclk = 0, step = 0, heavy, busy;
    uint8_t pend = 0, pend_step = 0, pend_wait = 0;   /* backing events due: 1 the drum, 2 the bass */
    uint8_t reload, late = 0;   /* reload: this frame's sound reloads the wave; late: note presses held back from it */
    uint8_t fired;              /* a backing event sounded this frame */
    uint8_t cap, nst, ln;

    while (joypad()) wait_vbl_done();   /* the press that opened the screen is not a sample */
    keys = keys_seen = prev_keys = 0;
    nev = notes = distinct = 0; lo_d = 0xFFFF; hi_d = 0;
    memset(seen, 0, sizeof seen);
    v_lane[0] = v_lane[1] = 0xFF;
    bass_on = 0;
    score = n_new = n_heard = hits = 0;
    book_n = stamp = stamp_n = jobs = job_wait = 0;
    secs_shown = (uint8_t)((limit + 59) / 60);
    ph_reset();
    haunt_seen = 0;
    haunt_at = 0xFFFF;
    mb.scratch[3] = 0;   /* the whisper on screen, for the harness: none yet */
    plat_set_double(1);   /* the frame budget needs it; the speed in use comes back at the end */
    screen_on();
    snd_start(styles[style].sound);
    t_last = plat_ticks();
    poll_to_vblank();
    mb.progress = 1;   /* the harness starts playing from here */
    while (f < limit) {
        t0 = plat_ticks();
        SCX_REG = scx;
        press = (uint8_t)((keys_seen & (uint8_t)~prev_keys) | late);
        late = 0;
        keys_seen = keys;
        prev_keys = keys;
        if (press & J_SELECT) { ended = 1; break; }
        /* A style change goes in steps, each on a quiet frame after the
         * sound: the new sound is built (3), then handed over at a point with
         * no backing event due (2), and its wave reloads in the next frame's
         * sound (1). */
        reload = apply == 1;
        if (reload) {   /* the reload frame starts and ends no note: each waits a frame */
            late = press & NOTE_KEYS;
            press &= (uint8_t)~NOTE_KEYS;
            apply = 0;
        }
        if (!apply && (press & J_START)) {
            style = (uint8_t)((style + 1) & 3);
            apply = 3;
            jobs |= JOB_ROW6;
        }
        /* Two voices, so at most two notes start a frame; a third press at
         * once is not played. When a backing event that already waited a
         * frame sounds now, only one starts and the other waits a frame. */
        cap = pend_wait ? 1 : 2;
        nst = 0;
        for (ln = 0; ln < LANES; ln++) {
            if (!(press & lane_key[ln])) continue;
            if (nst == 2) press &= (uint8_t)~lane_key[ln];
            else if (nst++ == cap) { late |= lane_key[ln]; press &= (uint8_t)~lane_key[ln]; }
        }
        busy = play_notes(press, f, reload);
        if (bclk == 0) {
            pend |= 1;
            pend_step = step;
            if (!(step & 1)) jobs |= JOB_BEAT;
        } else if (bclk == 1) {
            pend |= 2;
        }
        heavy = reload;
        fired = 0;
        if (pend && ((!busy && !reload) || pend_wait)) {   /* one backing event a frame */
            if (pend & 1) { pend &= (uint8_t)~1; backing_drum(pend_step); }
            else { pend &= (uint8_t)~2; backing_bass(pend_step); }
            pend_wait = 0;
            heavy = fired = 1;
        } else if (pend) {
            pend_wait = 1;
        }
        t1 = plat_ticks();
        if (t1 - t0 > in_max) in_max = (uint16_t)(t1 - t0);
        snd_frame();
        dt = plat_ticks() - t1;
        snd_sum += dt;
        if (dt > snd_max) snd_max = dt;
        if (apply >= 2 && !busy && !fired && (uint16_t)(plat_ticks() - t0) < QUIET_TICKS) {
            if (apply == 3) { snd_sound(styles[style].sound); apply = 2; heavy = 1; }
            else if (!pend && bclk >= 2 && bclk < PH_EIGHTH - 1) { snd_sound_apply(); apply = 1; heavy = 1; }
        }
        t1 = plat_ticks();
        draw();
        on_phrase(ph_tick(f, (keys & NOTE_KEYS) != 0));
        if (haunt && haunt_step(f)) { ended = JAM_TAKEN; break; }
        dt = plat_ticks() - t1;
        if (dt > draw_max) draw_max = (uint16_t)dt;
        s = (uint16_t)((limit - f + 59) / 60);
        if (s != secs_shown) { secs_shown = (uint8_t)s; jobs |= JOB_ROW0; }
        /* Jobs wait out a backing event or style step always, a frame that
         * started or ended a note for up to 8 frames, and a long frame. */
        if (jobs && !heavy && (!busy || job_wait >= 8) && (uint16_t)(plat_ticks() - t0) < JOB_TICKS) {
            t1 = plat_ticks();
            do_job();
            job_wait = 0;
            dt = plat_ticks() - t1;
            if (dt > hud_max) hud_max = (uint16_t)dt;
        } else if (jobs) {
            job_wait++;
        }
        dt = plat_ticks() - t0;
        if (dt > work_max) work_max = dt;
        f++;
        if (f & 1) scx++;
        if (++bclk == PH_EIGHTH) { bclk = 0; step = (uint8_t)((step + 1) & (STEPS - 1)); }
        poll_to_vblank();
    }
    mb.progress = 0;
    count(ph_flush());
    all_off();
    snd_frame();
    snd_stop();
    if (ended == JAM_TAKEN) takeover();
    screen_off();
    plat_set_double(was_double);
    jam_f = f;
    mb.ticks[0] = nev;
    mb.ticks[1] = notes;
    mb.ticks[2] = snd_max;
    mb.ticks[3] = snd_sum;
    mb.ticks[4] = work_max;
    mb.ticks[5] = nev ? lo_d : 0;
    mb.ticks[6] = hi_d;
    mb.ticks[7] = distinct;
    mb.frames[0] = f;
    mb.frames[1] = in_max;
    mb.frames[2] = draw_max;
    mb.frames[3] = hud_max;
    mb.frames[4] = score;
    mb.frames[5] = n_new;
    mb.frames[6] = n_heard;
    mb.frames[7] = hits;
    mb.scratch[0] = ui_glyph_max;
    mb.scratch[1] = ended;
    mb.scratch[2] = haunt_seen;
    return ended;
}

static uint8_t wait_released_then_key(void) {
    uint8_t k;
    ui_show();   /* the end screen, before a held note is let go */
    while (joypad()) { wait_vbl_done(); if (mb.cmd) return J_B; }
    ui_poll_key();
    for (;;) {
        wait_vbl_done();
        if (mb.cmd) return J_B;
        k = ui_poll_key();
        if (k & (J_A | J_B)) return k;   /* only A and B: a note still pressed as the song ends must not skip this */
    }
}

void jam_screen(uint8_t harness) BANKED {
    plat_record_t r;
    uint8_t ended, save;
    if (harness) style = 0;
    for (;;) {
        /* Haunted: the third song on, until the cartridge is found or calm
         * mode is chosen; under the harness when mb.vector is 1, sooner. */
        plat_record_load(&r);
        haunt = harness ? (uint8_t)(mb.vector & 1)
                        : (uint8_t)(!(r.flags & (REC_FOUND | REC_CALM)) && r.jam_songs >= 2);
        haunt_from = harness ? 120 : HAUNT_FROM;
        haunt_mask = harness ? 63 : 511;
        ended = play(harness ? JAM_HARNESS_FRAMES : JAM_FRAMES);
        save = 0;
        if (!harness && jam_f >= HAUNT_FROM && r.jam_songs != 255) { r.jam_songs++; save = 1; }   /* a song: 20 s or more */
        if (ended == JAM_TAKEN) { r.flags |= REC_FOUND; save = 1; }
        if (save) plat_record_save(&r);
        if (harness) {
            if (ended == JAM_TAKEN) { wait_vbl_done(); set_bkg_palette(0, 1, mono); }
            return;
        }
        if (ended == JAM_TAKEN) {   /* its warning screen first, always */
            cart_screen(CART_FOUND);
            return;
        }
        ui_frame("Jam", 0);
        ui_text(1, 2, ended ? "Ended." : "Time up.", UI_P_TEXT);
        ui_text(1, 4, "Score\nNew phrases\nPlayed again", UI_P_DIM);
        ui_dec_r(18, 4, score);
        ui_dec_r(18, 5, n_new);
        ui_dec_r(18, 6, n_heard);
        ui_text(1, 8, "Notes played\nButton changes\nLow bytes seen", UI_P_DIM);
        ui_dec_r(18, 8, notes);
        ui_dec_r(18, 9, nev);
        ui_dec_r(18, 10, distinct);
        ui_text(1, 12, "Raw stats, not an\nentropy estimate.\nNo key is made.", UI_P_DIM);
        ui_footer("Again", "Back", 0);
        if (!(wait_released_then_key() & J_A)) return;
    }
}
