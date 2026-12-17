/* The cartridge, see cart.h.
 *
 * Play: shapes come down eight lanes towards the centre, in waves drawn from
 * the mix (scattered, a burst at once, a spiral round the lanes, pincers, a
 * rush down one lane) with lulls between, faster as the minute goes on. The
 * D-pad aims (eight ways), A fires a pulse down the aimed lane, B flips your
 * colour (cyan or magenta): a pulse breaks only shapes of your colour.
 * Holding A charges a ring; let go when it is full and every shape of your
 * colour near you breaks. Some shapes have a trick: a triangle may dash at
 * you, a square hop a lane, a hexagon split in two (one of each colour) when
 * broken, and any may blink and change colour. A shape that reaches the
 * centre hits you: the chain breaks, the screen shakes (no flash), and the
 * hit is counted, kept in the record and folded into the run's timing mix.
 * Nothing ends a run early but SELECT: it is a minute. Breaks in a row build
 * a chain, which multiplies the score; a chain of 15 starts OVERDRIVE
 * (double score, faster shapes, a wilder cartridge) until the next hit.
 *
 * FLY: the camera pans up out of the tunnel into a star field (map rows 18
 * to 31, each row scrolled at its own speed) and the ship flies sideways
 * for eight seconds: the D-pad moves it, A fires ahead, the lanes become
 * rows coming in from the right, and touching a shape is a hit. Then the
 * camera pans back down (DIVE).
 *
 * The cartridge: the tunnel ripples (a scroll per band of four lines, see
 * platform/lines.h) and its colours flow, the prism: every band of four
 * lines takes its own colours from a wheel of hues, all of one brightness,
 * and the wheel turns (faster with a chain, fastest in OVERDRIVE, the other
 * way while REVERSE holds); every five to nine seconds it
 * shifts a rule (SWAP the colours, REVERSE the spin, TURN your aim, FAST,
 * FLY), flashing a hint word a second before, two at once from a chain of
 * ten; it answers how you play, whispers, fakes faults and remembers you
 * (the record in cartridge RAM, platform/gbc.h). The end screen lists the
 * words it flashed, as many as fit and then how many more. Calm mode turns
 * off the words, the ripple, the rule shifts (so FLY too), the prism and the drift, the
 * shake and the glitches; the waves, tricks and overdrive stay. The light
 * rules hold throughout: no flash, no saturated red, a blink under two a
 * second, fades only.
 *
 * Screen: background map rows 0-15 the tunnel (VRAM bank 1 tiles from
 * cart_art.h, copied by cart_vram.c), rows 16-17 the status line, rows 18-31
 * the star field; the tunnel shows at scroll 12 (8..15 with the ripple), the
 * status line at 8, and the camera is a vertical scroll per band. A word is the window,
 * written ahead and shown for two frames as a band (the line interrupt
 * switches it off below the word). Sprites: the ship, its ring, the pulse,
 * shapes and their trails, sparks, HODL.
 *
 * Frame budget: VRAM written while a line is drawn waits for the display,
 * so every VRAM and palette write happens at the start of the frame, in
 * VBlank, at most one small job a frame. Sound goes straight to the chip
 * (cart_sound.c).
 *
 * Input: like Jam, the joypad is polled between frames and each change is
 * stamped with the console timer. Nothing here feeds a key. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <gb/cgb.h>
#include <string.h>
#include "platform/gbc.h"
#include "platform/lines.h"
#include "ui/ui.h"
#include "jam.h"
#include "cart.h"
#include "cart_art.h"
#include "cart_vram.h"
#include "cart_sound.h"
#include "cart_prism.h"

#define CX         80        /* the play centre, screen pixels */
#define CY         64
#define REST_SCX   12        /* the tunnel's scroll with no ripple */
#define HUD_SCX    8
#define BAND_LINES 4
#define BANDS      32        /* 128 tunnel lines / 4 */
#define RUN_FRAMES 3600u     /* 60.3 s */
#define WORD_FRAMES 2        /* a word shows two frames: an original GBC's slow screen would swallow one */
#define WORD_GAP   120       /* at most one word every 2 s */
#define NSH        8
#define R0         76        /* a shape's starting radius */
#define R_HIT      8         /* reaching it costs a life */
#define R_CLOSE    18        /* a break this near is close */
#define PULSE_SPEED 5
#define PULSE_MAX  84
#define CHARGE_SHOW 10       /* frames of A held before the ring grows */
#define CHARGE_FULL 46
#define BLAST_R    40
#define COOLDOWN   180
#define OD_CHAIN   15        /* overdrive from this chain */
#define FLY_FRAMES 480       /* 8 s of flight */
#define STAR_TOP   112       /* the camera: 0 shows the star field, STAR_TOP the tunnel */
#define PAN_STEP   4         /* lines a frame: a pan takes 28 frames */
#define FLY_X      32        /* where the ship flies from */
#define TR_DASH    1         /* a shape's trick, once: speeds up close in */
#define TR_JUMP    2         /* hops a lane halfway */
#define TR_TURN    3         /* blinks, then changes colour */
#define TR_SPLIT   4         /* breaks into two, one of each colour */
enum { FL_TUNNEL, FL_UP, FL_FLY, FL_DOWN };   /* in the tunnel, panning up, flying, panning down */
#define SPR0       0xC0      /* sprite tiles, VRAM bank 0, above the font */
#define SPR_HODL   (SPR0 + CART_SPR_TILES)
#define O_SHIP     0         /* sprite numbers: earlier ones win when ten share a line */
#define O_RING     1
#define O_PULSE    5
#define O_SHAPE    6
#define O_HODL     14
#define O_SPARK    18
#define O_TRAIL    20
#define O_COUNT    28
#define Y_LOW      136       /* a sprite lower than this would cover the status line */

#define BGC     RGB8(4, 4, 16)
#define INK     RGB8(208, 200, 232)
#define DIM     RGB8(120, 112, 168)
#define GOLD    RGB8(248, 232, 120)
#define CYAN    RGB8(96, 232, 248)
#define MAGENTA RGB8(248, 104, 216)
#define CYAN_D  RGB8(24, 72, 80)
#define MAG_D   RGB8(80, 32, 72)
#define HUE0    RGB8(24, 72, 96)
#define HUE1    RGB8(40, 48, 112)
#define HUE2    RGB8(72, 32, 112)
#define HUE3    RGB8(96, 32, 88)
#define HUE4    RGB8(88, 48, 56)
#define HUE5    RGB8(48, 72, 72)

/* The tunnel's palette at each step of its drift: ring i is colour
 * 1 + i % 3, and the hues move two places a ring, so they flow outward.
 * Dim hues of similar lightness, none a saturated red: the drift never
 * flashes. The prism takes palette 1 over (cart_prism.h); these stay for
 * calm mode, the fades, and palette 7, the star streaks. */
static const palette_color_t tun_pals[6 * 4] = {
    BGC, HUE0, HUE2, HUE4,  BGC, HUE1, HUE3, HUE5,  BGC, HUE2, HUE4, HUE0,
    BGC, HUE3, HUE5, HUE1,  BGC, HUE4, HUE0, HUE2,  BGC, HUE5, HUE1, HUE3,
};
static const palette_color_t you_pals[2 * 4] = { BGC, CYAN, CYAN, CYAN, BGC, MAGENTA, MAGENTA, MAGENTA };
static const palette_color_t bg_pals[7 * 4] = {
    BGC, DIM, DIM, INK,                       /* 0 the cartridge's text screens */
    BGC, HUE0, HUE2, HUE4,                    /* 1 the tunnel (drifts) */
    RGB8(8, 4, 16), DIM, DIM, RGB8(208, 200, 224),   /* 2 a word's band */
    BGC, DIM, DIM, INK,                       /* 3 status ink */
    BGC, GOLD, GOLD, GOLD,                    /* 4 status gold */
    BGC, CYAN, CYAN, CYAN,                    /* 5 your colour */
    BGC, DIM, DIM, DIM,                       /* 6 dim text */
};
static const palette_color_t mono_pal[4] = {
    RGB8(255, 255, 255), RGB8(170, 170, 170), RGB8(85, 85, 85), RGB8(0, 0, 0)
};
static const palette_color_t obj_pals[7 * 4] = {
    0, RGB8(232, 248, 248), RGB8(232, 248, 248), RGB8(232, 248, 248),   /* 0 ship */
    0, CYAN, CYAN, CYAN,                      /* 1 colour 0 */
    0, MAGENTA, MAGENTA, MAGENTA,             /* 2 colour 1 */
    0, CYAN_D, CYAN_D, CYAN_D,                /* 3 trails */
    0, MAG_D, MAG_D, MAG_D,                   /* 4 */
    0, GOLD, GOLD, GOLD,                      /* 5 HODL, sparks */
    0, RGB8(248, 248, 232), RGB8(248, 248, 232), RGB8(248, 248, 232),   /* 6 the pulse */
};

/* The ripple: the scroll of band k is rip_tab[k + phase], a sine of period
 * 16 bands (64 lines) within 8..15. */
#define R_(d) (REST_SCX + (d))
static const uint8_t rip_tab[48] = {
    R_(0), R_(1), R_(2), R_(3), R_(3), R_(3), R_(2), R_(1), R_(0), R_(-2), R_(-3), R_(-4), R_(-4), R_(-4), R_(-3), R_(-2),
    R_(0), R_(1), R_(2), R_(3), R_(3), R_(3), R_(2), R_(1), R_(0), R_(-2), R_(-3), R_(-4), R_(-4), R_(-4), R_(-3), R_(-2),
    R_(0), R_(1), R_(2), R_(3), R_(3), R_(3), R_(2), R_(1), R_(0), R_(-2), R_(-3), R_(-4), R_(-4), R_(-4), R_(-3), R_(-2),
};
/* The D-pad (bits right 1, left 2, up 4, down 8) to a lane; 0xFF: none. */
static const uint8_t dpad_lane[16] = {
    0xFF, 2, 6, 0xFF, 0, 1, 7, 0xFF, 4, 3, 5, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
};
#define T_(t) ((uint8_t)(SPR0 + (t)))   /* a sprite tile number */
static const uint8_t ship_tile[8] = { T_(CART_S_SHIP_UP), T_(CART_S_SHIP_UR), T_(CART_S_SHIP_R),
                                      T_(CART_S_SHIP_UR), T_(CART_S_SHIP_UP), T_(CART_S_SHIP_UR),
                                      T_(CART_S_SHIP_R), T_(CART_S_SHIP_UR) };
static const uint8_t ship_flip[8] = { 0, 0, 0, S_FLIPY, S_FLIPY, S_FLIPX | S_FLIPY, S_FLIPX, S_FLIPX };
/* Each kind's four turns, indexed kind * 4 + turn: tile and flips. */
static const uint8_t kind_tile[12] = {
    T_(CART_S_TRI_A), T_(CART_S_TRI_B), T_(CART_S_TRI_A), T_(CART_S_TRI_B),
    T_(CART_S_SQ_A), T_(CART_S_SQ_B), T_(CART_S_SQ_A), T_(CART_S_SQ_B),
    T_(CART_S_HEX_A), T_(CART_S_HEX_B), T_(CART_S_HEX_A), T_(CART_S_HEX_B),
};
static const uint8_t kind_flip[12] = { 0, 0, S_FLIPY, S_FLIPX, 0, 0, 0, 0, 0, 0, 0, 0 };
static const uint16_t pow10[4] = { 10000, 1000, 100, 10 };
/* In flight a lane is a row: its centre line on screen. */
static const uint8_t lane_y[8] = { 16, 30, 44, 58, 72, 86, 100, 114 };
static const uint16_t star_v[CART_STAR_ROWS] = CART_STAR_V;   /* 8.8 pixels a frame */
/* A new wave's pattern, and a shift's kind (FLY twice in eight). */
enum { WV_SCATTER, WV_BURST, WV_SPIRAL, WV_PINCER, WV_RUSH };
static const uint8_t wv_pick[8] = { WV_SCATTER, WV_SCATTER, WV_BURST, WV_SPIRAL, WV_PINCER, WV_RUSH, WV_BURST, WV_SPIRAL };
static const uint8_t shift_pick[8] = { 0, 1, 2, 3, 4, 0, 2, 4 };
/* r / sqrt 2 (r * 181 / 256), for the diagonal lanes. */
static const uint8_t diag[96] = {
    0, 0, 1, 2, 2, 3, 4, 4, 5, 6, 7, 7, 8, 9, 9, 10, 11, 12, 12, 13, 14, 14, 15, 16,
    16, 17, 18, 19, 19, 20, 21, 21, 22, 23, 24, 24, 25, 26, 26, 27, 28, 28, 29, 30, 31, 31, 32, 33,
    33, 34, 35, 36, 36, 37, 38, 38, 39, 40, 41, 41, 42, 43, 43, 44, 45, 45, 46, 47, 48, 48, 49, 50,
    50, 51, 52, 53, 53, 54, 55, 55, 56, 57, 57, 58, 59, 60, 60, 61, 62, 62, 63, 64, 65, 65, 66, 67,
};

/* ---- words ---------------------------------------------------------------- */

enum {
    W_SWAP, W_REVERSE, W_TURN, W_FAST, W_FLY, W_DIVE,        /* hints, a second before a shift */
    W_SLOW, W_STILL, W_CLOSE, W_SEE, W_NOTYET, W_OVERDRIVE,  /* answers to how you play */
    W_SAW, W_NOTGAME, W_HOLDING, W_BLINK,                    /* whispers */
    W_KEYS, W_SHARE, W_NOBODY, W_CHECK, W_PUBLIC,            /* key care */
    W_COUNT
};
#define W_WHISPER0 W_SAW
/* House rule: no word tells anyone to hurt themselves or anyone else, to
 * buy, sell or hold anything, or to obey. '|' splits two lines. */
static const char *const words[W_COUNT] = {
    "SWAP", "REVERSE", "TURN", "FAST", "FLY", "DIVE",
    "SLOW DOWN", "STILL HERE?", "CLOSE", "I SEE YOU", "NOT YET", "OVERDRIVE",
    "I SAW THAT", "I AM NOT A GAME", "WHO IS HOLDING ME?", "BLINK",
    "NOT YOUR KEYS,|NOT YOUR COINS", "NEVER SHARE|YOUR SEED", "NOBODY NEEDS|YOUR SEED",
    "CHECK THE|ADDRESS", "THIS KEY IS PUBLIC",
};
/* A band's top line, a multiple of 4: window row 0 is blank, the word on
 * rows 1 (and 2), and the interrupt cuts it four lines into the row after. */
enum { BAND_HIGH = 8, BAND_MID = 52, BAND_LOW = 92 };

/* ---- state ----------------------------------------------------------------- */

#define GLYPHS 64
static uint8_t harness;

static plat_record_t rec;
static uint8_t rec_ok, calm;

static uint8_t sh_on[NSH], sh_lane[NSH], sh_kind[NSH], sh_col[NSH], sh_ri[NSH], sh_x[NSH], sh_y[NSH];
static uint8_t sh_tr[NSH];            /* its trick, TR_ (0: none, or done) */
static uint8_t tr_x[NSH], tr_y[NSH];  /* the trail, 10 pixels further out (tr_y 0: none) */
static uint16_t sh_r[NSH], sh_v[NSH]; /* radius and speed, 8.8 */
static uint8_t px, py;                /* place()'s result */
static uint8_t p_on, p_lane, p_r;
static uint8_t aim, player, hits, chain, best_chain, hold, cool, hodl_shown;
static uint16_t score;
static uint8_t swap, turn, spin;
static uint16_t fast_until;
static uint8_t od, shake, hot;           /* overdrive; frames left of the shake and of the racing ripple */
static uint8_t wv_kind, wv_left, wv_lane, wv_col, wv_dir;   /* the wave being spawned */
static uint16_t wv_next;                 /* the frame of its next spawn */
static uint8_t fly, pan;                 /* FL_; the camera, 0..STAR_TOP */
static uint8_t shx, shy, p_y;            /* the ship (the centre in the tunnel); a flying pulse's line */
static uint16_t fly_end;
static uint8_t star_hi[CART_STAR_ROWS], star_lo[CART_STAR_ROWS];   /* the star rows' scroll: pixels, fraction */
static uint8_t fly_first;                /* harness: the first shift is FLY */
static uint8_t dive_due;                 /* DIVE not yet said in this flight */
static uint16_t wf[5];                   /* the worst frame: start, to the logic's end, sound, sprites (ticks), its number */
static uint8_t wf_b[4];                  /* and its flight state, heavy job, VRAM job, shapes */
static uint16_t st_fly, st_od;           /* frames flown and in overdrive, for the harness */
static uint8_t st_flights, st_ods, st_split, st_jump, st_turn, st_dash;
static uint8_t spark_x[2], spark_y[2], spark_t[2], spark_i;
static uint16_t mix;                 /* hashed from the presses: when and where shapes come */
static uint8_t drift, drift_t, rip_ph, pal_dirty;
static uint8_t prism_r, prism_v, prism_t, prism_vt;   /* the prism's phases, CART_PRISM_N round */
static uint8_t end_cause;

/* words and the cartridge's moods */
static uint8_t said[W_COUNT], said_n;   /* each word once, in order */
static uint8_t w_state, w_word, w_word2, w_top, w_rows, w_left;
enum { WS_IDLE, WS_WRITING, WS_READY, WS_SHOWING };
static uint8_t w_line1[20], w_line2[20];
static uint16_t last_word, next_hint, shift_at, next_whisper, react_ok[6], idle_f;
static uint8_t react, react_seen, mash, idle_said, shift_kind, shift2;
static uint8_t tear_left, tear_a, tear_b, tear_d;
static uint8_t scr_left, scr_x[14], scr_y[14], scr_t[14];
static uint16_t next_glitch, reset_at;

static uint8_t sq, break_note;   /* sound requests (CS_ in cart_sound.h), one started a frame */
static uint8_t mood;             /* the song */

/* timing capture, as in Jam */
static uint8_t keys, keys_seen, prev_keys;
static uint32_t t_last;
static uint16_t nev, lo_d, hi_d, distinct;
static uint8_t seen[32];

/* VRAM jobs, one a frame in VBlank, the first set bit first */
#define J_W1     0x01   /* the word's first line into the window */
#define J_W2     0x02   /* its second line (or a blank one) */
#define J_SCR    0x04   /* scrambled tiles in */
#define J_UNSCR  0x08   /* and out */
#define J_HITS   0x10
#define J_CHAIN  0x20
#define J_SCORE  0x40
#define J_TIME   0x80
static uint8_t jobs, secs_shown;
static uint8_t row_buf[22];

/* The harness's breakdown of a frame: the longest of each part, in ticks
 * (mb.msg, as uint16). */
enum { PR_JOB, PR_RIPPLE, PR_PAL, PR_GLITCH, PR_MOODS, PR_PLAY, PR_SPAWN, PR_REPORT, PR_COUNT };
static uint16_t prof[PR_COUNT];
static uint16_t prof_t;
#define PROF(i, stmt) do { prof_t = plat_ticks16(); stmt; prof_t = plat_ticks16() - prof_t; \
                           if (prof_t > prof[i]) prof[i] = prof_t; } while (0)

/* ---- helpers --------------------------------------------------------------- */

static uint8_t gl(char c) {
    uint8_t i = (uint8_t)(c - ' ');
    return ui_glyph[i < GLYPHS ? i : 0];
}

static uint16_t rnd(void) {          /* xorshift16, stirred by every button change */
    uint16_t x = mix;
    x ^= x << 7;
    x ^= x >> 9;
    x ^= x << 8;
    mix = x;
    return x;
}

static uint8_t put_str(uint8_t x, const char *s) {
    while (*s && *s != '|' && x < 22) row_buf[x++] = gl(*s++);
    return x;
}
/* Left-aligned, by subtraction: the console has no fast division. */
static uint8_t put_dec(uint8_t x, uint16_t v) {
    uint8_t i, d, lead = 1;
    for (i = 0; i < 4; i++) {
        for (d = 0; v >= pow10[i]; d++) v -= pow10[i];
        if (d || !lead) { if (x < 22) row_buf[x++] = ui_glyph['0' - ' ' + d]; lead = 0; }
    }
    if (x < 22) row_buf[x++] = ui_glyph['0' - ' ' + (uint8_t)v];
    return x;
}
static void row_clear(void) { memset(row_buf, ui_glyph[0], sizeof row_buf); }

static uint8_t str_len(const char *s) {
    uint8_t n = 0;
    while (s[n] && s[n] != '|') n++;
    return n;
}

/* Every palette at k/8 of its brightness (8: as it stands). Palette RAM
 * cannot be written while a line is drawn, and scaling takes milliseconds,
 * so this scales first, then waits as asked (PF_NOW: the display is off;
 * PF_POLL: to the next VBlank, capturing presses; PF_VBL: to the next
 * VBlank) and writes. The buffers are on the stack: static work RAM is
 * short (FEASIBILITY, Work RAM). */
enum { PF_NOW, PF_POLL, PF_VBL };
static void poll_to_vblank(void);
static void pal_fade(uint8_t k, uint8_t wait) {
    palette_color_t live[8 * 4], bg[8 * 4], obj[7 * 4];
    line_col_on = 0;   /* the prism would undo the fade band by band; run() turns it back on */
    memcpy(live, bg_pals, sizeof bg_pals);
    memcpy(live + 4, tun_pals + drift * 4, 4 * sizeof(palette_color_t));
    memcpy(live + 20, you_pals + (player ^ swap) * 4, 4 * sizeof(palette_color_t));
    memcpy(live + 28, tun_pals + drift * 4, 4 * sizeof(palette_color_t));   /* 7, the star streaks */
    plat_pal_scale(bg, live, 8 * 4, k);
    plat_pal_scale(obj, obj_pals, 7 * 4, k);
    if (wait == PF_POLL) poll_to_vblank();
    else if (wait == PF_VBL) wait_vbl_done();
    set_bkg_palette(0, 8, bg);
    set_sprite_palette(0, 7, obj);
}

/* ---- the screen ------------------------------------------------------------ */

/* Status line pieces: row 16 "SCORE n" and the time, row 17 the hits (a
 * cross and a count), "CHAIN n", your colour. */
static void hud_score(void) {
    row_clear();
    put_dec(0, score);
    set_bkg_tiles(7, 16, 5, 1, row_buf);
}
static void hud_time(void) {
    uint8_t s = secs_shown, m = 0;
    while (s >= 60) { s -= 60; m++; }
    row_buf[0] = ui_glyph['0' - ' ' + m];
    row_buf[1] = gl(':');
    for (m = 0; s >= 10; m++) s -= 10;
    row_buf[2] = ui_glyph['0' - ' ' + m];
    row_buf[3] = ui_glyph['0' - ' ' + s];
    set_bkg_tiles(17, 16, 4, 1, row_buf);
}
static void hud_hits(void) {
    row_clear();
    row_buf[0] = CART_T_HIT;
    put_dec(1, hits);
    set_bkg_tiles(1, 17, 3, 1, row_buf);
}
static void hud_chain(void) {
    row_clear();
    put_dec(0, chain);
    set_bkg_tiles(11, 17, 2, 1, row_buf);
}

static void hud_setup(void) {
    uint8_t a[20];
    memset(a, 0x03, 20);
    a[0] = 0x0B;                                   /* the cross: bank 1, ink; its count is text */
    memset(a + 4, 0x04, 9);                        /* the chain in gold */
    a[14] = 0x0D;                                  /* the square: bank 1, your colour */
    memset(a + 15, 0x05, 5);                       /* PHASE in your colour */
    VBK_REG = VBK_BANK_1;
    fill_bkg_rect(0, 16, 32, 2, 0x03);
    set_bkg_tiles(1, 17, 20, 1, a);
    VBK_REG = VBK_BANK_0;
    fill_bkg_rect(0, 16, 32, 2, ui_glyph[0]);
    row_clear();
    put_str(0, "SCORE");
    set_bkg_tiles(1, 16, 5, 1, row_buf);
    row_clear();
    put_str(0, "CHAIN");
    set_bkg_tiles(5, 17, 5, 1, row_buf);
    row_clear();
    row_buf[0] = CART_T_SQUARE;
    put_str(1, "PHASE");
    set_bkg_tiles(15, 17, 6, 1, row_buf);
    hud_score();
    hud_time();
    hud_hits();
    hud_chain();
}

/* The window holds the words: rows 0 and 3 blank, 1 and 2 written per word. */
static void window_setup(void) {
    VBK_REG = VBK_BANK_1;
    fill_win_rect(0, 0, 20, 4, 0x82);   /* palette 2, drawn over sprites */
    VBK_REG = VBK_BANK_0;
    fill_win_rect(0, 0, 20, 4, ui_glyph[0]);
    move_win(7, 0);
}

static void sprites_setup(void) {
    uint8_t i, buf[16];
    static const char hodl[4] = { 'H', 'O', 'D', 'L' };
    SPRITES_8x8;
    for (i = 0; i < O_COUNT; i++) move_sprite(i, 0, 0);
    for (i = 0; i < 4; i++) {
        get_bkg_data(gl(hodl[i]), 1, buf);
        set_sprite_data((uint8_t)(SPR_HODL + i), 1, buf);
        set_sprite_tile(O_HODL + i, (uint8_t)(SPR_HODL + i));
        set_sprite_prop(O_HODL + i, 5);
        set_sprite_tile(O_RING + i, (uint8_t)(SPR0 + CART_S_RING));
    }
    set_sprite_tile(O_PULSE, (uint8_t)(SPR0 + CART_S_PULSE));
    set_sprite_prop(O_PULSE, 6);
    for (i = 0; i < 2; i++) {
        set_sprite_tile(O_SPARK + i, (uint8_t)(SPR0 + CART_S_SPARK));
        set_sprite_prop(O_SPARK + i, 5);
    }
}

static void screen_on(void) {
    ui_read_glyphs();
    DISPLAY_OFF;
    cart_vram_load(SPR0);
    pal_fade(8, PF_NOW);
    cart_vram_tunnel();
    hud_setup();
    window_setup();
    sprites_setup();
    memset(line_scx, REST_SCX, BANDS);
    line_scx[BANDS] = HUD_SCX;
    memset(line_scy, 0, BANDS + 1);
    if (calm) {
        line_scx[1] = HUD_SCX;
        line_start(128, 128);   /* one change a frame: the status line's scroll */
    } else {
        line_start_y(BAND_LINES, 128);
    }
    line_win_next = 0;          /* the window only shows a word */
    SCX_REG = REST_SCX;
    SHOW_SPRITES;
    DISPLAY_ON;
}

/* Fades to black first: clearing the map takes longer than a VBlank, and
 * the half-cleared screen should not show. */
static void screen_off(void) {
    uint8_t i;
    pal_fade(0, PF_VBL);
    line_stop();
    HIDE_WIN;
    HIDE_SPRITES;
    for (i = 0; i < O_COUNT; i++) move_sprite(i, 0, 0);
    SCX_REG = 0;
    SCY_REG = 0;
    cart_vram_unload(ui_glyph[0]);
    ui_clear();
}

/* One VRAM job, in VBlank. */
static void vram_job(void) {
    uint8_t i;
    if (jobs & J_W1) { jobs &= (uint8_t)~J_W1; set_win_tiles(0, 1, 20, 1, w_line1); }
    else if (jobs & J_W2) { jobs &= (uint8_t)~J_W2; set_win_tiles(0, 2, 20, 1, w_line2); w_state = WS_READY; }
    else if (jobs & J_SCR) {
        jobs &= (uint8_t)~J_SCR;
        for (i = 0; i < 14; i++) set_bkg_tile_xy(scr_x[i], scr_y[i], scr_t[i]);
    } else if (jobs & J_UNSCR) {
        jobs &= (uint8_t)~J_UNSCR;
        cart_vram_restore(scr_x, scr_y, 14);
    } else if (jobs & J_HITS) { jobs &= (uint8_t)~J_HITS; hud_hits(); }
    else if (jobs & J_CHAIN) { jobs &= (uint8_t)~J_CHAIN; hud_chain(); }
    else if (jobs & J_SCORE) { jobs &= (uint8_t)~J_SCORE; hud_score(); }
    else { jobs &= (uint8_t)~J_TIME; hud_time(); }
}

/* ---- words: written into the window, then shown two frames ---------------- */

static void line_of(uint8_t *d, const char *s, uint8_t n) {
    uint8_t i, x = (uint8_t)(10 - ((n + 1) >> 1));
    memset(d, ui_glyph[0], 20);
    d += x;
    for (i = 0; i < n; i++) *d++ = ui_glyph[(uint8_t)(s[i] - ' ')];   /* the words keep to ' '..'_' */
}

/* Word w, and on its second line word w2 (0xFF: none; then a '|' in w
 * splits it). */
static void prepare(uint8_t w, uint8_t w2, uint8_t top) {
    const char *s = words[w], *s2 = 0;
    uint8_t i;
    for (i = 0; s[i]; i++) if (s[i] == '|') s2 = s + i + 1;
    if (w2 != 0xFF) s2 = words[w2];
    w_word2 = w2;
    line_of(w_line1, s, str_len(s));
    if (s2) line_of(w_line2, s2, str_len(s2)); else memset(w_line2, ui_glyph[0], 20);
    w_word = w;
    w_top = top;
    w_rows = s2 ? 2 : 1;
    w_state = WS_WRITING;
    jobs |= J_W1 | J_W2;
}

/* At the frame start: shows a ready word, hides it two frames later. */
static void word_frame(void) {
    uint8_t i;
    if (w_state == WS_READY) {
        WY_REG = w_top;
        line_win_next = (uint8_t)((w_top >> 2) + 3 + 2 * w_rows);   /* row 0, the word, 4 lines of the next */
        w_state = WS_SHOWING;
        w_left = WORD_FRAMES;
        last_word = 1;
        for (i = 0; i < said_n && said[i] != w_word; i++) ;
        if (i == said_n && said_n < sizeof said) said[said_n++] = w_word;
        if (w_word2 != 0xFF) {
            for (i = 0; i < said_n && said[i] != w_word2; i++) ;
            if (i == said_n && said_n < sizeof said) said[said_n++] = w_word2;
        }
        sq |= CS_HISS;
    } else if (w_state == WS_SHOWING && !--w_left) {
        line_win_next = 0;
        w_state = WS_IDLE;
    }
}

/* ---- play ------------------------------------------------------------------ */

/* A point on a lane: px, py. Lanes run clockwise from up. In flight a lane
 * is a row and ri half the way across from the left. */
static void place(uint8_t lane, uint8_t ri) {
    uint8_t d = (lane & 1) ? diag[ri] : ri;
    if (fly) { px = (uint8_t)(ri + ri + 8); py = lane_y[lane]; return; }
    switch (lane) {
    case 0: px = CX; py = (uint8_t)(CY - d); break;
    case 1: px = (uint8_t)(CX + d); py = (uint8_t)(CY - d); break;
    case 2: px = (uint8_t)(CX + d); py = CY; break;
    case 3: px = (uint8_t)(CX + d); py = (uint8_t)(CY + d); break;
    case 4: px = CX; py = (uint8_t)(CY + d); break;
    case 5: px = (uint8_t)(CX - d); py = (uint8_t)(CY + d); break;
    case 6: px = (uint8_t)(CX - d); py = CY; break;
    default: px = (uint8_t)(CX - d); py = (uint8_t)(CY - d); break;
    }
}

static void spark(uint8_t x, uint8_t y) {   /* sprite coordinates */
    spark_x[spark_i] = x;
    spark_y[spark_i] = y;
    spark_t[spark_i] = 8;
    spark_i ^= 1;
}

static uint8_t dist(uint8_t a, uint8_t b) { return a > b ? (uint8_t)(a - b) : (uint8_t)(b - a); }

/* A shape into a free slot; NSH if none is free. */
static uint8_t put_shape(uint8_t lane, uint8_t ri, uint8_t col, uint8_t kind, uint16_t v, uint8_t tr) {
    uint8_t i;
    for (i = 0; i < NSH && sh_on[i]; i++) ;
    if (i == NSH) return NSH;
    sh_on[i] = 1;
    sh_lane[i] = lane;
    sh_kind[i] = kind;
    sh_col[i] = col;
    sh_tr[i] = tr;
    sh_r[i] = (uint16_t)ri << 8;
    sh_ri[i] = ri;
    sh_v[i] = v;
    tr_y[i] = 0;
    place(lane, ri);
    sh_x[i] = (uint8_t)(px - 4 + 8);
    sh_y[i] = (uint8_t)(py - 4 + 16);
    return i;
}

/* The lane beside l, d +1 or -1: round the tunnel, or a row up or down in
 * flight (bouncing off the edges). */
static uint8_t beside(uint8_t l, uint8_t d) {
    l = (uint8_t)(l + d);
    if (!fly) return (uint8_t)(l & 7);
    return l == 8 ? 6 : l == 0xFF ? 1 : l;
}

static void broke(uint8_t i) {
    uint8_t ri;
    sh_on[i] = 0;
    if (chain < 99) chain++;
    if (chain > best_chain) best_chain = chain;
    score = (uint16_t)(score + (10u << od) * chain) < score ? 0xFFFF : (uint16_t)(score + (10u << od) * chain);
    spark(sh_x[i], sh_y[i]);
    break_note = chain;
    sq |= CS_BREAK;
    if (sh_ri[i] < R_CLOSE && react == 0xFF) react = W_CLOSE;
    if (chain == 10 && !(react_seen & 1)) { react_seen |= 1; react = W_SEE; }
    if (chain == OD_CHAIN && !od) { od = 1; react = W_OVERDRIVE; if (st_ods < 255) st_ods++; }
    if (sh_tr[i] == TR_SPLIT) {   /* two halves, one of each colour, a little further out */
        ri = sh_ri[i] > R0 - 6 ? R0 : (uint8_t)(sh_ri[i] + 6);
        put_shape(beside(sh_lane[i], 0xFF), ri, sh_col[i], 0, sh_v[i], 0);
        put_shape(beside(sh_lane[i], 1), ri, (uint8_t)(sh_col[i] ^ 1), 0, sh_v[i], 0);
        if (st_split < 255) st_split++;
    }
    jobs |= J_SCORE | J_CHAIN;
}

/* A hit ends nothing. Its moment is folded into the mix with the presses'.
 * It follows from those presses (when and where you were), so it adds no
 * unpredictability of its own: no estimate may count it as a sample. */
static void take_hit(uint8_t i) {
    mix ^= (uint16_t)plat_ticks();
    sh_on[i] = 0;
    if (hits < 99) hits++;
    chain = 0;
    od = 0;
    spark((uint8_t)(shx - 4 + 8), (uint8_t)(shy - 4 + 16));
    sq |= CS_HIT;
    if (!calm) { shake = 12; hot = 120; }   /* motion, never a flash (the light rules) */
    if (hits == 3 && !(react_seen & 2)) { react_seen |= 2; react = W_NOTYET; }
    jobs |= J_HITS | J_CHAIN;
}

/* In flight, a shape that got past: the chain breaks, nothing hits. */
static void passed(uint8_t i) {
    sh_on[i] = 0;
    if (chain) { chain = 0; jobs |= J_CHAIN; }
}

/* A new shape on lane l at the edge: col 0 or 1, or 2 for either. Its
 * speed grows over the minute (and in overdrive); after the first four
 * seconds it may have a trick. */
static void spawn(uint16_t f, uint8_t l, uint8_t col) {
    uint16_t r = rnd(), v;
    uint8_t kind, tr = 0;
    kind = (uint8_t)((r >> 1) & 3);
    if (kind == 3) kind = (uint8_t)((r >> 3) & 1);
    if (col > 1) col = (uint8_t)((r >> 4) & 1);
    v = (uint16_t)(0x88u + (f >> 5) + ((r >> 8) & 0x2F));
    if (od) v += v >> 2;
    if (f > 240) {
        r = rnd();
        if (!(r & 7)) tr = TR_TURN;
        else if (!(r & 0x18)) tr = kind == 0 ? TR_DASH : kind == 1 ? TR_JUMP : TR_SPLIT;
        else if (kind == 2 && (r & 0x20)) tr = TR_SPLIT;
    }
    put_shape((uint8_t)(l & 7), R0, col, kind, v, tr);
}

/* The next spawn, when it is due: a wave of a few shapes in a pattern from
 * the mix, then a lull, shorter as the minute goes on and in overdrive.
 * Returns 1 if it spawned (a heavy frame). */
static uint8_t waves(uint16_t f) {
    uint16_t r;
    uint8_t gap, l;
    if (f < wv_next || fly == FL_UP || fly == FL_DOWN) return 0;
    r = rnd();
    if (!wv_left) {
        wv_kind = wv_pick[r & 7];
        wv_lane = (uint8_t)((r >> 3) & 7);
        wv_col = (uint8_t)((r >> 6) & 1);
        wv_dir = (r & 0x80) ? 1 : 7;
        wv_left = wv_kind == WV_BURST ? 1 : (uint8_t)(3 + ((r >> 8) & 3));
    }
    l = wv_lane;
    switch (wv_kind) {
    case WV_SCATTER:
        spawn(f, (uint8_t)(r >> 13), 2);
        gap = (uint8_t)(8 + ((r >> 9) & 15));
        break;
    case WV_BURST:   /* two or three at once */
        spawn(f, l, 2);
        spawn(f, (uint8_t)(l + 3), 2);
        if (r & 0x400) spawn(f, (uint8_t)(l + 5), 2);
        gap = 1;
        break;
    case WV_SPIRAL:  /* round the lanes, the way REVERSE says */
        spawn(f, l, wv_col);
        wv_lane = (uint8_t)((l + (spin ? 8 - wv_dir : wv_dir)) & 7);
        gap = (uint8_t)(6 + ((r >> 9) & 3));
        break;
    case WV_PINCER:  /* opposite lanes, opposite colours */
        spawn(f, l, wv_col);
        spawn(f, (uint8_t)(l + 4), (uint8_t)(wv_col ^ 1));
        wv_lane = (uint8_t)(r >> 13);
        gap = (uint8_t)(26 + ((r >> 9) & 15));
        break;
    default:         /* a rush down one lane, colours alternating */
        spawn(f, l, wv_col);
        wv_col ^= 1;
        gap = (uint8_t)(10 + ((r >> 9) & 3));
        break;
    }
    if (!--wv_left) {
        l = (uint8_t)(f >> 6);
        if (l > 40) l = 40;
        gap = (uint8_t)(70 - l + ((r >> 9) & 31));
        if (od) gap >>= 1;
    }
    if (f < fast_until) gap -= gap / 3;
    wv_next = f + (gap ? gap : 1);
    return 1;
}

static void clear_shapes(void) {
    memset(sh_on, 0, sizeof sh_on);
    p_on = 0;
}

/* Moves the shapes, plays their tricks and places them and their trails.
 * In the tunnel one that reaches the centre costs a life; in flight one
 * that touches the ship does, and one that gets past breaks the chain. */
static void shapes(uint16_t f) {
    uint8_t i, ri, extra = f < fast_until;
    uint16_t v;
    for (i = 0; i < NSH; i++) {
        if (!sh_on[i]) continue;
        v = sh_v[i];
        if (extra) v += v >> 1;
        sh_r[i] -= v;
        ri = (uint8_t)(sh_r[i] >> 8);
        sh_ri[i] = ri;
        if (fly) {
            if (ri < 2 || ri > R0) { passed(i); continue; }
        } else if (ri < R_HIT || ri > R0) { take_hit(i); continue; }
        switch (sh_tr[i]) {
        case TR_DASH:
            if (ri < 36) { sh_v[i] += sh_v[i] >> 1; sh_tr[i] = 0; if (st_dash < 255) st_dash++; }
            break;
        case TR_JUMP:
            if (ri < 44) {
                spark(sh_x[i], sh_y[i]);
                sh_lane[i] = beside(sh_lane[i], (f & 1) ? 1 : 0xFF);
                sh_tr[i] = 0;
                if (st_jump < 255) st_jump++;
            }
            break;
        case TR_TURN:
            if (ri < 40) { sh_col[i] ^= 1; sh_tr[i] = 0; if (st_turn < 255) st_turn++; }
            break;
        }
        place(sh_lane[i], ri);
        if (fly && dist(px, shx) < 7 && dist(py, shy) < 7) { take_hit(i); continue; }
        sh_x[i] = (uint8_t)(px - 4 + 8);
        sh_y[i] = (uint8_t)(py - 4 + 16);
        tr_y[i] = 0;
        if (ri <= R0 - 10) {
            place(sh_lane[i], (uint8_t)(ri + 10));
            tr_x[i] = (uint8_t)(px - 4 + 8);
            tr_y[i] = (uint8_t)(py - 4 + 16);
            if (tr_y[i] > Y_LOW) tr_y[i] = 0;
        }
    }
}

static void pulse(void) {
    uint8_t i, lo, hi, x;
    if (!p_on) return;
    p_r += PULSE_SPEED;
    if (fly) {   /* straight ahead from where it was fired (p_lane: that x) */
        x = (uint8_t)(p_lane + p_r);
        for (i = 0; i < NSH; i++) {
            if (!sh_on[i] || sh_col[i] != player) continue;
            if (dist((uint8_t)(sh_y[i] - 12), p_y) < 8 && dist((uint8_t)(sh_x[i] - 4), x) < 9) {
                broke(i);
                p_on = 0;
                return;
            }
        }
        if (x > 160 || p_r > 160) {
            p_on = 0;
            if (chain) { chain = 0; jobs |= J_CHAIN; }
        }
        return;
    }
    lo = (uint8_t)(p_r > 6 ? p_r - 6 : 0);
    hi = (uint8_t)(p_r + 4);
    for (i = 0; i < NSH; i++) {
        if (!sh_on[i] || sh_lane[i] != p_lane || sh_ri[i] < lo || sh_ri[i] > hi) continue;
        if (sh_col[i] != player) continue;   /* the other colour lets it through */
        broke(i);
        p_on = 0;
        return;
    }
    if (p_r > PULSE_MAX) {
        p_on = 0;
        if (chain) { chain = 0; jobs |= J_CHAIN; }   /* a miss breaks the chain */
    }
}

static void blast(void) {
    uint8_t i;
    for (i = 0; i < NSH; i++) {
        if (!sh_on[i] || sh_col[i] != player) continue;
        if (fly ? (uint8_t)(dist((uint8_t)(sh_x[i] - 4), shx) + dist((uint8_t)(sh_y[i] - 12), shy)) < 48
                : sh_ri[i] < BLAST_R) broke(i);
    }
    cool = COOLDOWN;
}

static void draw(uint16_t f) {
    uint8_t i, o, k, t, pal;
    uint8_t spin_t = (uint8_t)(spin ? 0 - (uint8_t)(f >> 3) : (uint8_t)(f >> 3));
    OAM_item_t *a;
    a = &shadow_OAM[O_SHIP];
    a->y = (uint8_t)(shy - 4 + 16); a->x = (uint8_t)(shx - 4 + 8); a->tile = ship_tile[aim]; a->prop = ship_flip[aim];
    o = (hold > CHARGE_SHOW && !cool) ? (uint8_t)((hold - CHARGE_SHOW) >> 2) : 0;
    if (o > 7) o = 7;
    pal = cool ? (uint8_t)(3 + (player ^ swap)) : (uint8_t)(1 + (player ^ swap));
    a = &shadow_OAM[O_RING];
    a->y = (uint8_t)(shy - 8 - o + 16); a->x = (uint8_t)(shx - 8 - o + 8); a->prop = pal; a++;
    a->y = (uint8_t)(shy - 8 - o + 16); a->x = (uint8_t)(shx + o + 8); a->prop = (uint8_t)(pal | S_FLIPX); a++;
    a->y = (uint8_t)(shy + o + 16); a->x = (uint8_t)(shx - 8 - o + 8); a->prop = (uint8_t)(pal | S_FLIPY); a++;
    a->y = (uint8_t)(shy + o + 16); a->x = (uint8_t)(shx + o + 8); a->prop = (uint8_t)(pal | S_FLIPX | S_FLIPY);
    k = o >= 7 ? 4 : o >= 5 ? 3 : o >= 3 ? 2 : o >= 1 ? 1 : 0;   /* HODL spells out as it charges */
    if (k != hodl_shown) {
        a = &shadow_OAM[O_HODL];
        for (i = 0; i < 4; i++, a++) {
            a->y = i < k && shy > 16 ? (uint8_t)(shy - 28 + 16) : 0;
            a->x = (uint8_t)(shx - 16 + 8 * i + 8);
        }
        hodl_shown = k;
    }
    a = &shadow_OAM[O_PULSE];
    if (p_on) {
        if (fly) { px = (uint8_t)(p_lane + p_r); py = p_y; }
        else place(p_lane, p_r);
        a->y = (uint8_t)(py - 4 + 16); a->x = (uint8_t)(px - 4 + 8);
        if (a->y > Y_LOW) a->y = 0;
    } else {
        a->y = 0;
    }
    for (i = 0; i < NSH; i++) {
        a = &shadow_OAM[O_SHAPE + i];
        if (!sh_on[i]) {
            a->y = 0;
            shadow_OAM[O_TRAIL + i].y = 0;
            continue;
        }
        k = (uint8_t)(sh_kind[i] << 2);
        o = (uint8_t)(k | ((spin_t + i) & 3));
        pal = (uint8_t)(sh_col[i] ^ swap);
        if (sh_tr[i] == TR_TURN && sh_ri[i] < 64 && (f & 16)) pal ^= 1;   /* about to change: under 2 blinks a second */
        a->y = sh_y[i] > Y_LOW ? 0 : sh_y[i]; a->x = sh_x[i]; a->tile = kind_tile[o]; a->prop = (uint8_t)(kind_flip[o] | (1 + pal));
        a = &shadow_OAM[O_TRAIL + i];
        a->y = tr_y[i];
        if (tr_y[i]) {
            t = (uint8_t)(k | ((spin_t + i + 3) & 3));
            a->x = tr_x[i]; a->tile = kind_tile[t]; a->prop = (uint8_t)(kind_flip[t] | (3 + pal));
        }
    }
    a = &shadow_OAM[O_SPARK];
    for (i = 0; i < 2; i++, a++) {
        if (spark_t[i]) {
            spark_t[i]--;
            a->y = spark_y[i]; a->x = spark_x[i];
        } else {
            a->y = 0;
        }
    }
    if (w_state == WS_SHOWING) {   /* the word's band is opaque: nothing shows through its gaps */
        o = (uint8_t)(w_top + 9);
        t = (uint8_t)(w_top + 8 * (1 + w_rows) + 4 + 16);
        a = shadow_OAM;
        for (i = 0; i < O_COUNT; i++, a++)
            if (a->y >= o && a->y < t) a->y = 0;
        hodl_shown = 0xFF;   /* redrawn next frame */
    }
}

/* The harness's player reads this: the nearest shape's lane and colour,
 * your colour and aim turn, whether a pulse is in flight, the distance, and
 * whether a word is showing (for screenshots). */
static void report(void) {
    uint8_t i, best = 0xFF, r = 0xFF, ahead = fly ? (uint8_t)((shx - 12) >> 1) : 0;
    for (i = 0; i < NSH; i++)   /* in flight, the nearest still ahead of the ship */
        if (sh_on[i] && sh_ri[i] < r && sh_ri[i] >= ahead) { r = sh_ri[i]; best = i; }
    mb.scratch[0] = best == 0xFF ? 0xFF : sh_lane[best];
    mb.scratch[1] = best == 0xFF ? 0 : sh_col[best];
    mb.scratch[2] = player;
    mb.scratch[3] = turn;
    mb.scratch[4] = p_on;
    mb.scratch[5] = r;
    mb.scratch[6] = w_state;
    mb.scratch[7] = fly;
    mb.scratch[8] = shy;
    mb.scratch[9] = od;
}

/* ---- input --------------------------------------------------------------- */

static void on_change(uint8_t k) {
    uint32_t t = plat_ticks(), d = t - t_last;
    uint16_t dd = d > 0xFFFFUL ? 0xFFFF : (uint16_t)d;
    uint8_t b = (uint8_t)dd;
    t_last = t;
    if (nev != 0xFFFF) nev++;
    if (dd < lo_d) lo_d = dd;
    if (dd > hi_d) hi_d = dd;
    if (!(seen[b >> 3] & (uint8_t)(1 << (b & 7)))) { seen[b >> 3] |= (uint8_t)(1 << (b & 7)); distinct++; }
    mix ^= (uint16_t)t;
    keys_seen |= k;
    keys = k;
}

static void poll_to_vblank(void) {
    uint8_t f = (uint8_t)sys_time, k;
    while ((uint8_t)sys_time == f) {
        k = joypad();
        if (k != keys) on_change(k);
    }
}

/* ---- the cartridge's moods ------------------------------------------------- */

static uint16_t later(uint16_t f, uint16_t base, uint8_t spread) {
    return (uint16_t)(f + base + (rnd() & spread));
}

/* Picks this frame's word, if any: a hint is due, an answer is pending, or a
 * whisper's time has come. Never within WORD_GAP of the last word. Not
 * called on a heavy frame (run()): whatever is due waits a frame. */
static void moods(uint16_t f) {
    uint8_t w = 0xFF, w2 = 0xFF, top = BAND_MID, i;
    uint16_t r;
    if (w_state != WS_IDLE || (last_word && last_word < WORD_GAP)) return;   /* a hint waits for the gap */
    if (f >= next_hint) {
        r = rnd();
        i = shift_pick[r & 7];
        if (fly_first && !st_flights) i = 4;
        if (i == 4 && fly) i = (uint8_t)((r >> 3) & 3);   /* no flight within a flight */
        shift_kind = i;
        shift2 = 0xFF;
        if (i != 4 && (chain >= 10 || od)) shift2 = (uint8_t)((i + 1 + ((r >> 5) & 1)) & 3);
        w = (uint8_t)(W_SWAP + i);
        if (shift2 != 0xFF) w2 = (uint8_t)(W_SWAP + shift2);
        shift_at = (uint16_t)(f + 60);
        next_hint = later(f, 300, 255);
    } else if (fly == FL_FLY && dive_due && f + 60 >= fly_end) {
        w = W_DIVE;
        dive_due = 0;
    } else if (react != 0xFF) {
        i = (uint8_t)(react - W_SLOW);
        if (f >= react_ok[i]) {
            w = react;
            react_ok[i] = (uint16_t)(f + 600);
            top = (w == W_SLOW || w == W_CLOSE) ? BAND_LOW : BAND_MID;
        }
        react = 0xFF;
    } else if (f >= next_whisper) {
        r = rnd();
        w = (uint8_t)(W_WHISPER0 + (uint8_t)(r & 7) + (uint8_t)((r >> 3) & 1));   /* 0..8 */
        for (i = 0; i < said_n && said[i] != w; i++) ;
        if (i < said_n) w = (uint8_t)(W_WHISPER0 + (uint8_t)((r >> 4) & 7) + (uint8_t)((r >> 7) & 1));
        top = (r & 0x100) ? BAND_HIGH : (r & 0x200) ? BAND_LOW : BAND_MID;
        next_whisper = later(f, 360, 255);
    }
    if (w != 0xFF) prepare(w, w2, top);
}

static void apply_shift(uint8_t k) {
    switch (k) {
    case 0: swap ^= 1; pal_dirty = 1; break;
    case 1: spin ^= 1; break;
    case 2: turn ^= 1; break;
    case 3: fast_until = (uint16_t)(shift_at + 600); break;
    default:   /* FLY: clear the tunnel, pan up */
        clear_shapes();
        fly = FL_UP;
        if (st_flights < 255) st_flights++;
        break;
    }
}

static void glitch(uint16_t f) {
    uint8_t i;
    uint16_t r = rnd();
    if (r & 1) {   /* a tear: a few bands jump sideways, out of 8..15, so their edges tear */
        tear_left = 6;
        tear_a = (uint8_t)(2 + ((r >> 1) & 15));
        tear_b = (uint8_t)(tear_a + 3 + ((r >> 5) & 3));
        tear_d = (uint8_t)((r & 0x200) ? 20 + ((r >> 10) & 15) : 0 - 20 - ((r >> 10) & 15));
    } else if (!scr_left && !(jobs & (J_SCR | J_UNSCR))) {   /* a handful of tunnel tiles turn to garbage */
        for (i = 0; i < 14; i++) {
            r = rnd();
            scr_x[i] = (uint8_t)(1 + (r & 15) + ((r >> 4) & 3));
            scr_y[i] = (uint8_t)(1 + ((r >> 6) & 7) + ((r >> 9) & 3) + ((r >> 11) & 1));
            scr_t[i] = (uint8_t)(1 + (r >> 12) + ((r >> 8) & 63));
        }
        scr_left = 60;
        jobs |= J_SCR;
    }
    next_glitch = later(f, od ? 150 : 600, 255);
}

/* Every band's scroll for this frame: the tunnel's ripple, or with the
 * camera panned up (pan below STAR_TOP) the star rows each at its own
 * speed above the tunnel; in flight the bottom four bands repeat the top
 * star rows, half a screen along. Then a tear and the shake. Band 0's
 * values go straight to the registers too (still in VBlank), so it does
 * not lag a frame behind the rest. */
static void ripple(void) {
    uint8_t k, v, kb, ph = (uint8_t)((rip_ph >> 1) & 15);
    uint8_t *d;
    const uint8_t *h;
    if (pan == STAR_TOP) {
        memcpy(line_scx, rip_tab + ph, BANDS);
    } else {
        /* bands 0..kb-1 show star rows from (pan / 8) on, two bands a row;
         * the rest the tunnel from its top (pan is a multiple of 4) */
        kb = (uint8_t)((STAR_TOP - pan) >> 2);
        d = line_scx;
        h = star_hi + (pan >> 3);
        k = 0;
        if (pan & 4) { *d++ = *h++; k = 1; }
        for (; (uint8_t)(k + 1) < kb; k += 2) { v = *h++; *d++ = v; *d++ = v; }
        if (k < kb) *d = *h;
        memset(line_scy, (uint8_t)(144 + pan), kb);
        if (pan) {
            memcpy(line_scx + kb, rip_tab + ph, BANDS - kb);
            memset(line_scy + kb, (uint8_t)(pan - STAR_TOP), BANDS - kb);
        } else {   /* in flight the last four bands repeat rows 18-19, half a screen along */
            line_scx[28] = line_scx[29] = (uint8_t)(star_hi[0] + 128);
            line_scx[30] = line_scx[31] = (uint8_t)(star_hi[1] + 128);
            memset(line_scy + 28, 32, 4);
        }
    }
    if (tear_left) {
        for (k = tear_a; k < tear_b; k++) line_scx[k] += tear_d;
        tear_left--;
    }
    if (shake) {
        v = (shake & 2) ? 3 : (uint8_t)-3;
        for (k = 0; k < BANDS; k++) line_scx[k] += v;
        shake--;
    }
    SCX_REG = line_scx[0];
    SCY_REG = line_scy[0];
}

/* The fake reset: fade to black, silence, the title with NOT YET., then the
 * run carries on where it was, its clock stopped meanwhile. Fades only,
 * never a cut to white. Presses are still captured. Each frame's palettes
 * (k 0..8; 0xFF: unchanged) are prepared, then written once VBlank starts. */
static void frames(uint8_t n, uint8_t k, uint8_t sound) {
    while (n--) {
        if (k != 0xFF) pal_fade(k, PF_POLL);
        else poll_to_vblank();
        if (sound) cart_sound_frame(0, 0, chain, swap, spin, 0);
    }
}

static void fake_reset(void) {
    uint8_t k;
    for (k = 8; k; k--) frames(2, (uint8_t)(k - 1), 1);
    HIDE_SPRITES;
    line_win_next = 0;
    cart_sound_off();
    frames(40, 0xFF, 0);
    VBK_REG = VBK_BANK_1;
    fill_bkg_rect(0, 0, 32, 18, 0x00);  /* the status line goes too */
    fill_bkg_rect(0, 7, 22, 1, 0x06);   /* the title dim, NOT YET. in ink */
    VBK_REG = VBK_BANK_0;
    fill_bkg_rect(0, 0, 32, 18, ui_glyph[0]);
    row_clear();
    put_str(4, "THE CARTRIDGE");   /* at scroll 12 these columns centre it */
    set_bkg_tiles(1, 7, 20, 1, row_buf);
    row_clear();
    put_str(7, "NOT YET.");
    set_bkg_tiles(1, 10, 20, 1, row_buf);
    cart_sound_on(mood);
    for (k = 1; k <= 8; k++) frames(1, k, 1);
    frames(90, 0xFF, 1);
    for (k = 8; k; k--) frames(1, (uint8_t)(k - 1), 1);
    cart_vram_tunnel();
    hud_setup();
    w_state = WS_IDLE;   /* a word cut short by the reset is dropped */
    jobs &= (uint8_t)~(J_W1 | J_W2 | J_SCR | J_UNSCR);
    scr_left = 0;
    SHOW_SPRITES;
    for (k = 1; k <= 8; k++) frames(2, k, 1);
}

/* ---- the run ------------------------------------------------------------- */

static void reset_run(void) {
    uint8_t i;
    memset(sh_on, 0, sizeof sh_on);
    memset(prof, 0, sizeof prof);
    p_on = hold = cool = hodl_shown = 0;
    aim = 0; player = 0; hits = 0; chain = best_chain = 0; score = 0;
    swap = turn = spin = 0; fast_until = 0;
    od = shake = hot = 0;
    wv_left = 0; wv_next = 30;
    fly = FL_TUNNEL; pan = STAR_TOP; shx = CX; shy = CY;
    memset(star_hi, 0, sizeof star_hi);
    memset(star_lo, 0, sizeof star_lo);
    st_fly = st_od = 0;
    st_flights = st_ods = st_split = st_jump = st_turn = st_dash = 0;
    spark_t[0] = spark_t[1] = 0; spark_i = 0;
    drift = drift_t = rip_ph = pal_dirty = 0;
    prism_r = prism_v = prism_t = prism_vt = 0;
    cart_prism_point(0, 0);
    end_cause = REC_END_TIME;
    said_n = 0; w_state = WS_IDLE; last_word = 0;
    react = 0xFF; react_seen = 0; mash = 0; idle_f = 0; idle_said = 0;
    for (i = 0; i < 6; i++) react_ok[i] = 0;
    tear_left = scr_left = 0;
    shift_at = 0;
    sq = 0;
    keys = keys_seen = prev_keys = 0;
    nev = distinct = 0; lo_d = 0xFFFF; hi_d = 0;
    memset(seen, 0, sizeof seen);
    jobs = 0;
}

static uint8_t run(uint16_t limit) {
    uint16_t f = 0, s;
    uint32_t t0, t1, dt, snd_max = 0, snd_sum = 0, work_max = 0;
    uint16_t c_start, c_logic, c_snd;            /* this frame's parts, ticks */
    uint8_t c_job;
    uint16_t start_max = 0, logic_max = 0, draw_max = 0;   /* ticks, per part of a frame */
    uint8_t press, rel, l, k, heavy, was_double = plat_double;

    while (joypad()) wait_vbl_done();   /* the press that started the run is not a sample */
    reset_run();
    mix ^= 0x5A3Cu;
    if (!mix) mix = 1;
    secs_shown = (uint8_t)((limit + 59) / 60);
    next_hint = fly_first ? 120 : later(0, 240, 127);
    next_whisper = later(0, 240, 127);
    next_glitch = later(0, 480, 255);
    reset_at = (uint16_t)(1500u + (rnd() & 1023));
    plat_set_double(1);
    screen_on();
    cart_sound_on(mood);
    t_last = plat_ticks();
    poll_to_vblank();
    mb.progress = 1;      /* the harness starts playing from here */
    while (f < limit) {
        /* VBlank: the palettes first (they cannot wait for the display), then
         * the word, the scroll table and one VRAM job */
        t0 = plat_ticks();
        /* the prism: off in calm mode, and in flight, where only stars show */
        k = (uint8_t)(!calm && fly != FL_FLY);
        if (k != line_col_on) { line_col_on = k; pal_dirty = 1; }
        if (pal_dirty) {
            PROF(PR_PAL, if (!line_col_on) set_bkg_palette(1, 1, tun_pals + drift * 4);
                         set_bkg_palette(7, 1, tun_pals + drift * 4);
                         set_bkg_palette(5, 1, you_pals + (player ^ swap) * 4));
            pal_dirty = 0;
        }
        if (!calm) {
            word_frame();
            rip_ph += (uint8_t)(1 + od + (hot != 0));
            PROF(PR_RIPPLE, ripple());
            if (++drift_t >= (od ? 4 : (uint8_t)(16 - (chain > 10 ? 10 : chain)))) {   /* dark hues of one level */
                drift_t = 0;
                drift = (uint8_t)(drift == 5 ? 0 : drift + 1);
                pal_dirty = 1;
            }
            /* the wheel turns: in quarter entries a frame, half an entry
             * (a turn in about 2 s), faster with a chain, fastest in
             * OVERDRIVE; REVERSE turns it back. Its dark turns slowly. */
            prism_t = (uint8_t)(prism_t + (od ? 6 : chain >= 10 ? 4 : chain >= 5 ? 3 : 2));
            if (spin) prism_r = (uint8_t)((prism_r - (prism_t >> 2)) & (CART_PRISM_N - 1));
            else prism_r = (uint8_t)((prism_r + (prism_t >> 2)) & (CART_PRISM_N - 1));
            prism_t &= 3;
            if (++prism_vt == 3) { prism_vt = 0; prism_v = (uint8_t)((prism_v + 1) & (CART_PRISM_N - 1)); }
            cart_prism_point(prism_r, prism_v);
        }
        c_job = jobs;
        if (jobs) PROF(PR_JOB, vram_job());
        c_job &= (uint8_t)~jobs;                 /* the job done this frame */
        t1 = plat_ticks();
        c_start = (uint16_t)(t1 - t0);
        if (c_start > start_max) start_max = c_start;
        /* the game */
        press = (uint8_t)(keys_seen & (uint8_t)~prev_keys);
        rel = (uint8_t)(prev_keys & (uint8_t)~keys);
        keys_seen = keys;
        prev_keys = keys;
        if (press & J_SELECT) { end_cause = REC_END_LEFT; break; }
        if (press || rel) { idle_f = 0; idle_said = 0; } else if (idle_f != 0xFFFF) idle_f++;
        if (fly == FL_TUNNEL) {
            l = dpad_lane[keys & 0x0F];
            if (l != 0xFF) aim = (uint8_t)((l + turn) & 7);
        } else if (fly == FL_FLY) {   /* the D-pad moves the ship; TURN swaps up and down */
            k = keys;
            if (turn) k = (uint8_t)((k & 0xF3) | ((k & J_UP) << 1) | ((k & J_DOWN) >> 1));
            if ((k & J_UP) && shy > 12) shy -= 2;
            if ((k & J_DOWN) && shy < 116) shy += 2;
            if ((k & J_LEFT) && shx > 12) shx -= 2;
            if ((k & J_RIGHT) && shx < 120) shx += 2;
        } else {                      /* the ship glides to where the next part starts */
            k = fly == FL_UP ? FLY_X : CX;
            l = dist(shx, k);
            if (l > 3) l = 3;
            shx = shx > k ? (uint8_t)(shx - l) : (uint8_t)(shx + l);
            l = dist(shy, CY);
            if (l > 3) l = 3;
            shy = shy > CY ? (uint8_t)(shy - l) : (uint8_t)(shy + l);
            aim = fly == FL_UP ? 2 : 0;
        }
        if (press & J_B) { player ^= 1; pal_dirty = 1; }
        if (press & J_A) {
            if (mash != 255) mash++;
            if (!p_on && fly == FL_TUNNEL) { p_on = 1; p_lane = aim; p_r = 8; sq |= CS_FIRE; }
            if (!p_on && fly == FL_FLY) { p_on = 1; p_lane = shx; p_y = shy; p_r = 4; sq |= CS_FIRE; }
        }
        if (keys & J_A) { if (hold != 255) hold++; }
        if (rel & J_A) {
            if (hold >= CHARGE_FULL && !cool) blast();
            hold = 0;
        }
        if (cool) cool--;
        PROF(PR_PLAY, pulse(); shapes(f));
        /* At most one heavy optional job a frame (a spawn, a pan, a glitch,
         * a word): the rest wait a frame, so they never pile up in one. */
        PROF(PR_SPAWN, heavy = waves(f));
        if (fly == FL_UP || fly == FL_DOWN) heavy = 1;
        if (od && st_od != 0xFFFF) st_od++;
        if (hot) hot--;
        if (fly == FL_UP) {           /* the camera pans up into the stars */
            pan -= PAN_STEP;
            if (!pan) { fly = FL_FLY; fly_end = f + FLY_FRAMES; wv_left = 0; wv_next = f + 20; dive_due = 1; }
        } else if (fly == FL_FLY) {
            if (st_fly != 0xFFFF) st_fly++;
            if (f == fly_end) { clear_shapes(); fly = FL_DOWN; }
        } else if (fly == FL_DOWN) {  /* and back down into the tunnel */
            pan += PAN_STEP;
            if (pan == STAR_TOP) {
                fly = FL_TUNNEL;
                shx = CX; shy = CY;
                memset(line_scy, 0, BANDS);
                wv_left = 0; wv_next = f + 20;
            }
        }
        if (pan != STAR_TOP)
            for (l = 0; l < CART_STAR_ROWS; l++) {
                s = (uint16_t)(star_lo[l] + star_v[l]);
                star_lo[l] = (uint8_t)s;
                star_hi[l] += (uint8_t)(s >> 8);
            }
        if (!calm) {
            if (!(uint8_t)(f & 127)) {   /* every ~2 s: was that mashing? */
                if (mash >= 14 && react == 0xFF) react = W_SLOW;
                mash = 0;
            }
            if (idle_f >= 180 && !idle_said && react == 0xFF) { react = W_STILL; idle_said = 1; }
            if (shift_at && f == shift_at) {
                apply_shift(shift_kind);
                if (shift2 != 0xFF) apply_shift(shift2);
                shift_at = 0;
            }
            if (scr_left && !--scr_left) jobs |= J_UNSCR;
            if (f >= next_glitch && !heavy) { PROF(PR_GLITCH, glitch(f)); heavy = 1; }
            if (last_word && last_word != 0xFFFF) last_word++;
            if (!heavy) PROF(PR_MOODS, moods(f));
        }
        s = (uint16_t)((limit - f + 59) / 60);
        if (s != secs_shown) { secs_shown = (uint8_t)s; jobs |= J_TIME; }
        t1 = plat_ticks();
        c_logic = (uint16_t)(t1 - t0);
        if (c_logic > logic_max) logic_max = c_logic;
        cart_sound_frame(sq, break_note, chain, swap, spin, f < fast_until);
        sq = 0;
        dt = plat_ticks() - t1;
        snd_sum += dt;
        if (dt > snd_max) snd_max = dt;
        c_snd = (uint16_t)dt;
        t1 = plat_ticks();
        draw(f);
        if (harness) PROF(PR_REPORT, report());
        dt = plat_ticks() - t1;
        if (dt > draw_max) draw_max = (uint16_t)dt;
        t1 = plat_ticks() - t1;
        dt = plat_ticks() - t0;
        if (dt > work_max) {   /* the worst frame's own parts, for the harness */
            work_max = dt;
            wf[0] = c_start; wf[1] = c_logic; wf[2] = c_snd; wf[3] = (uint16_t)t1; wf[4] = f;
            wf_b[0] = fly; wf_b[1] = heavy; wf_b[2] = c_job; wf_b[3] = 0;
            for (l = 0; l < NSH; l++) wf_b[3] += sh_on[l];
        }
        f++;
        if (!calm && f == reset_at && fly) reset_at += 30;   /* never in flight */
        if (!calm && f == reset_at) {
            fake_reset();
            jobs |= J_SCORE | J_CHAIN | J_HITS | J_TIME;
        }
        poll_to_vblank();
    }
    mb.progress = 0;
    cart_sound_off();
    screen_off();
    plat_set_double(was_double);
    mb.ticks[0] = nev;
    mb.ticks[1] = score;
    mb.ticks[2] = snd_max;
    mb.ticks[3] = snd_sum;
    mb.ticks[4] = work_max;
    mb.ticks[5] = logic_max;   /* from the frame's start: VBlank work and the game */
    mb.ticks[6] = nev ? lo_d : 0;
    mb.ticks[7] = distinct;
    mb.frames[0] = f;
    mb.frames[1] = start_max;
    mb.frames[2] = draw_max;
    mb.frames[3] = hi_d;
    mb.frames[4] = best_chain;
    mb.frames[5] = hits;
    mb.frames[6] = said_n;
    mb.frames[7] = end_cause;
    memcpy(mb.scratch, said, sizeof said);
    memcpy(mb.msg, prof, sizeof prof);   /* then what happened, for the harness */
    mb.msg[16] = (uint8_t)st_fly; mb.msg[17] = (uint8_t)(st_fly >> 8);
    mb.msg[18] = (uint8_t)st_od; mb.msg[19] = (uint8_t)(st_od >> 8);
    mb.msg[20] = st_flights; mb.msg[21] = st_ods; mb.msg[22] = st_split;
    mb.msg[23] = st_jump; mb.msg[24] = st_turn; mb.msg[25] = st_dash;
    memcpy(mb.msg + 26, wf, sizeof wf);
    memcpy(mb.msg + 36, wf_b, sizeof wf_b);
    mb.msg_len = sizeof prof + 10 + sizeof wf + sizeof wf_b;
    return end_cause;
}

/* ---- the screens around a run --------------------------------------------- */

static void dark_screen(void) {
    ui_clear();
    wait_vbl_done();   /* palette RAM is only writable outside drawing */
    set_bkg_palette(0, 1, bg_pals);
    set_bkg_palette(6, 1, bg_pals + 24);
}

static void dim_rows(uint8_t y, uint8_t n) {
    VBK_REG = VBK_BANK_1;
    fill_bkg_rect(0, y, 20, n, 0x06);
    VBK_REG = VBK_BANK_0;
}

/* Row 17: the A and B marks with their words, in the dark palette. */
static void keys_row(const char *a, const char *b) {
    ui_line(17, "");
    ui_tile(0, 17, UI_T_A, 0);
    ui_text(2, 17, a, 0);
    ui_tile(9, 17, UI_T_B, 0);
    ui_text(11, 17, b, 0);
}

/* The greeting and the warning, before every run. Returns J_A to play,
 * J_B to go back. SELECT switches calm mode. */
static uint8_t greet(void) {
    uint8_t k;
    dark_screen();
    ui_line(0, "THE CARTRIDGE");   /* it speaks in capitals; the warning is ours */
    if (rec_ok && rec.runs) {
        ui_line(2, "YOU CAME BACK.");
        ui_at(0, 3); ui_puts("Run "); ui_dec(rec.runs + 1u); ui_puts(", best chain "); ui_dec(rec.best_chain);
        dim_rows(3, 1);
        if (rec.last_end == REC_END_TIME) { ui_line(4, "LAST TIME YOU"); ui_line(5, "LASTED THE MINUTE."); }
        else if (rec.last_end == REC_END_LEFT) { ui_line(4, "LAST TIME YOU"); ui_line(5, "LEFT EARLY."); }
        if (rec.hits) { ui_at(0, 6); ui_puts("I KEPT "); ui_dec(rec.hits); ui_puts(rec.hits == 1 ? " HIT." : " HITS."); }
    } else {
        ui_line(2, "HELLO, STRANGER.");
    }
    ui_line(8, "It shifts, flies and");
    ui_line(9, "whispers. Words");
    ui_line(10, "flash for two frames");
    ui_line(11, "and colours flow.");
    ui_line(12, "Its faults are fake.");
    ui_line(14, "Bothered by light or");
    ui_line(15, "motion? Calm mode.");
    dim_rows(14, 2);
    keys_row("Play", "Back");
    for (;;) {
        ui_line(16, calm ? "Select: calm is on" : "Select: calm is off");
        while (joypad()) { wait_vbl_done(); if (mb.cmd) return J_B; }
        ui_poll_key();
        do {
            wait_vbl_done();
            if (mb.cmd) return J_B;
            k = ui_poll_key();
        } while (!k);
        if (k & J_SELECT) { calm ^= 1; continue; }
        if (k & (J_A | J_B)) return k;
    }
}

static void remember(void) {
    if (rec.runs != 0xFFFF) rec.runs++;
    if (best_chain > rec.best_chain) rec.best_chain = best_chain;
    if (score > rec.best_score) rec.best_score = score;
    rec.hits = (uint16_t)(rec.hits + hits) < rec.hits ? 0xFFFF : (uint16_t)(rec.hits + hits);
    rec.last_end = end_cause;
    rec.flags = (uint8_t)((rec.flags & (uint8_t)~REC_CALM) | (calm ? REC_CALM : 0));
    plat_record_save(&rec);
    rec_ok = 1;
}

static uint8_t word_rows(const char *s) {
    while (*s) if (*s++ == '|') return 2;
    return 1;
}

static void said_screen(void) {
    uint8_t i, y = 4, n;
    const char *s;
    char line[21];
    dark_screen();
    ui_line(0, end_cause == REC_END_TIME ? "TIME UP" : "ENDED");
    ui_at(0, 1); ui_puts("Score "); ui_dec(score);
    ui_at(12, 1); ui_puts("Hits "); ui_dec(hits);
    dim_rows(1, 1);
    if (calm) {
        ui_line(3, "Calm mode:");
        ui_line(4, "it said nothing.");
        y = 5;
    } else {
        ui_line(3, said_n ? "The cartridge said:" : "The cartridge said");
        if (!said_n) { ui_line(4, "NOTHING. YET."); y = 5; }
        for (i = 0; i < said_n; i++) {
            s = words[said[i]];
            /* rows 4 to 12; row 12 is kept for the count of the rest */
            if (y + word_rows(s) > (i + 1 == said_n ? 13 : 12)) break;
            while (*s) {
                for (n = 0; *s && *s != '|' && n < 20; n++) line[n] = *s++;
                line[n] = 0;
                if (*s == '|') s++;
                ui_line(y, line);
                dim_rows(y, 1);
                y++;
            }
        }
        if (i < said_n) {
            ui_at(0, y); ui_puts("and "); ui_dec(said_n - i); ui_puts(" more.");
            dim_rows(y, 1);
        }
    }
    ui_line(14, "No key was made.");
    ui_at(0, 15); ui_puts("Button changes "); ui_dec(nev);
    dim_rows(15, 1);
    keys_row("Again", "Back");
}

/* Waits for every button to be released, then for a press of one in want.
 * Others are ignored: a turn still pressed as a run ends must not skip the
 * end screen. */
static uint8_t wait_released_then_key(uint8_t want) {
    uint8_t k;
    while (joypad()) { wait_vbl_done(); if (mb.cmd) return J_B; }
    ui_poll_key();
    for (;;) {
        wait_vbl_done();
        if (mb.cmd) return J_B;
        k = ui_poll_key();
        if (k & want) return k;
    }
}

static void leave(void) {
    ui_clear();
    wait_vbl_done();
    set_bkg_palette(0, 1, mono_pal);
}

void cart_screen(uint8_t mode) BANKED {
    rec_ok = plat_record_load(&rec);
    calm = (rec.flags & REC_CALM) ? 1 : 0;
    mix ^= (uint16_t)plat_ticks();
    harness = mode == CART_HARNESS;
    fly_first = 0;
    if (harness) {
        calm = mb.vector & 1;
        fly_first = (mb.vector & 0x10) ? 1 : 0;   /* bit 4: the first shift is FLY, at two seconds */
        mood = (uint8_t)((mb.vector >> 2) & 3);   /* bits 2-3: the music, for recording samples */
        if (mood >= CART_MOODS) mood = 0;
        run(mb.vector & 2 ? RUN_FRAMES : CART_HARNESS_FRAMES);
        remember();
        leave();
        return;
    }
    if (mode == CART_FOUND) {
        rec.flags |= REC_FOUND;
        plat_record_save(&rec);
        rec_ok = 1;
    }
    for (;;) {
        if (!(greet() & J_A)) break;
        mood = (uint8_t)(rec.runs % CART_MOODS);   /* a different song each run */
        run(RUN_FRAMES);
        remember();
        said_screen();
        if (!(wait_released_then_key(J_A | J_B) & J_A)) break;
    }
    leave();
}

/* ---- both games ------------------------------------------------------------ */

/* The Play folder: both games, from the start. The cartridge's entry is
 * in its own colours, teal, and dark when chosen: wrong on purpose. */
static const ui_item_t games_rows[] = {
    { UI_GAP, 0, 0 },
    { UI_T_NOTE, "Jam", "Jam over a backing\ntrack. Four sounds." },
    { UI_GAP, 0, 0 },
    { UI_T_CART, "The cartridge", "Something is wrong\nwith this one." },
};
static const ui_menu_t games_menu = {
    "Play", 0, games_rows, sizeof games_rows / sizeof games_rows[0],
    "Both record your\nbutton timing.\n\nAn experiment:\nno key is made.",
    "Play", "Back", 0, 1
};

void games_screen(void) BANKED {
    uint8_t sel = 0, k;
    for (;;) {
        k = ui_menu(&games_menu, sel);
        if (k == 0xFE || k == 0xFF) return;
        sel = k;
        if (sel) cart_screen(CART_MENU);
        else jam_screen(0);
    }
}

/* ---- the line interrupt's cost ------------------------------------------ */

/* Iterations of an empty loop until CART_PROBE_FRAMES VBlanks have passed:
 * proportional to the CPU time left over by interrupts. */
static uint16_t spin_loop(void) {
    uint16_t n = 0;
    uint8_t f;
    wait_vbl_done();
    f = (uint8_t)sys_time;
    while ((uint8_t)((uint8_t)sys_time - f) < CART_PROBE_FRAMES) n++;
    return n;
}

void cart_probe(void) BANKED {
    static const uint8_t steps[4] = { 8, 4, 2, 1 };
    uint8_t i, was = plat_double;
    plat_set_double(1);
    for (i = 0; i <= 128; i++) { line_scx[i] = (uint8_t)(8 + (i & 7)); line_scy[i] = 0; }
    mb.ticks[0] = spin_loop();
    for (i = 0; i < 4; i++) {
        line_start_y(steps[i], 128);   /* the game's handler: both scrolls */
        mb.ticks[1 + i] = spin_loop();
        line_stop();
    }
    cart_prism_point(0, 0);            /* and with the prism's colours, as the game runs it */
    line_start_y(BAND_LINES, 128);
    line_col_on = 1;
    mb.ticks[5] = spin_loop();
    line_stop();
    ui_pals_put();                     /* palette 1 back to the menu's */
    SCX_REG = 0;
    SCY_REG = 0;
    plat_set_double(was);
}
