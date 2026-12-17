/* Text-mode UI helpers on the background layer (20x18 tiles). */
#ifndef UI_H
#define UI_H

#include <stdint.h>
#include "ui_art.h"   /* the icon tile numbers, UI_T_* */

void ui_init(void);
/* Clears the screen and its attributes, and gives the palettes away: for
 * screens that set their own colours (the games). Others use ui_frame. */
void ui_clear(void);
void ui_at(uint8_t x, uint8_t y);
void ui_puts(const char *s);
void ui_putc(char c);
void ui_hex8(uint8_t v);
void ui_hex(const uint8_t *p, uint8_t n);
void ui_dec(uint32_t v);
void ui_dec_r(uint8_t xr, uint8_t y, uint32_t v);   /* right-aligned: the last digit in column xr (< 19) */
void ui_tenths(uint16_t t);        /* prints 12.3 */
void ui_line(uint8_t y, const char *s);
uint8_t ui_wait_key(void);         /* waits for a press, returns J_* mask */
uint8_t ui_poll_key(void);         /* new presses since last poll, no wait */
/* Progress bar on `row` (0: none), columns 2 to 17. ui_progress is the
 * ge25519 progress hook; it lives in bank 0 so banked crypto can call it.
 * ui_progress_start also fades in a screen waiting to (ui_show), so call it
 * before starting a clock. */
void ui_progress_start(uint8_t row);
void ui_progress(uint8_t p);

/* The font's tile numbers for characters 32..95, for layers the text
 * functions cannot print on (the window, sprites), and the highest of them.
 * ui_read_glyphs fills them: it prints the characters and reads the map
 * back, so it clears the screen. One table for every screen that needs it. */
extern uint8_t ui_glyph[64];
extern uint8_t ui_glyph_max;
void ui_read_glyphs(void);

/* ---- the frame every screen outside the games sits in ---------------------
 *
 * One light theme in the eight background palettes; a cell's attribute
 * picks one. Text is colour 3 on colour 0 of its palette. */
#define UI_P_TEXT   0   /* ink on paper */
#define UI_P_DIM    1   /* grey on paper: secondary text */
#define UI_P_BAR    2   /* light on the dark title and footer bars */
#define UI_P_SEL    3   /* white on blue: the selected menu row */
#define UI_P_ICON   4   /* blue on paper: icons, progress */
#define UI_P_BADGE  5   /* ink on amber: TEST, warnings, a failure */
#define UI_P_ODD    6   /* teal on paper: the cartridge's entry, a pass */
#define UI_P_ODDSEL 7   /* teal on the bar colour: the cartridge selected, footer notes */

/* Starts a screen: fades the last one out, clears, and draws the title bar
 * (row 0) with an amber badge at its right (NULL: none). The new screen
 * stays blank while it is drawn and fades in at the next key wait, progress
 * bar or ui_show: draw first, then wait. */
void ui_frame(const char *title, const char *badge);
/* The same without a title bar (the QR screens: a dark bar would crowd
 * the code's quiet zone). */
void ui_begin(void);
void ui_show(void);          /* fades in a screen ui_frame started, if it waits to */
void ui_fade_out(void);      /* fades the theme out; nothing if a game owns the palettes */
/* For the screen just started (ui_frame or ui_begin drop both): background
 * palettes 5 to 7 (BADGE, ODD, ODDSEL) take these twelve colours instead,
 * and sprite palettes 0 to n-1 (n at most 6) these n * 4; they fade in and
 * out with the theme. Plain RGB555, copied, so they may be on the stack.
 * ui_pals_put writes a change at once, on a screen already shown. */
void ui_pals_bkg(const uint16_t *c12);
void ui_pals_obj(const uint16_t *c, uint8_t n);
void ui_pals_put(void);
/* While nonzero (a screen starts it at 0), ui_progress bobs sprites 0 to 7,
 * two columns by four rows of 8x8, and 8 and 9 on the fourth row (as
 * look_sprites places them), a pixel up and back: their OAM y at rest, the
 * top row's. */
extern uint8_t ui_bob_y;
/* The footer bar (row 17): A and B with their labels (NULL: leave out),
 * and a note at the right in teal (NULL: none). */
void ui_footer(const char *a, const char *b, const char *right);
/* Text at (x, y) in palette `pal`; '\n' starts the next row at x. Never
 * writes past column 19, so it never scrolls. */
void ui_text(uint8_t x, uint8_t y, const char *s, uint8_t pal);
void ui_attr(uint8_t x, uint8_t y, uint8_t w, uint8_t pal);   /* w cells of row y */
void ui_tile(uint8_t x, uint8_t y, uint8_t tile, uint8_t pal);
void ui_result(uint8_t x, uint8_t y, uint8_t ok);   /* "Pass" in teal or "Fail" on amber */

/* Quiet menu sounds on pulse channels 1 and 2. */
#define UI_SFX_MOVE 0
#define UI_SFX_OK   1
#define UI_SFX_BACK 2
void ui_sfx(uint8_t s);

/* ---- menus ------------------------------------------------------------- */

#define UI_HEAD 0   /* ui_item_t.icon: a heading, dim, not selectable */
#define UI_GAP  1   /* a blank row */
typedef struct {
    uint8_t icon;          /* a UI_T_* tile, or UI_HEAD, UI_GAP */
    const char *label;
    const char *hint;      /* rows 15 and 16, '\n' between; NULL: none */
} ui_item_t;

typedef struct {
    const char *title, *badge;
    const ui_item_t *rows; /* from row 2 */
    uint8_t n;
    const char *body;      /* dim text two rows under the last row; NULL: none */
    const char *a, *b, *right;   /* the footer */
    uint8_t odd;           /* the item drawn in the cartridge's colours; 0xFF: none */
} ui_menu_t;

/* Returns the chosen item's index (headings and gaps not counted), 0xFF on
 * B, 0xFE when the harness posted a command (the caller dispatches it). It
 * fades out before returning A or B. `sel`: the item highlighted first. */
uint8_t ui_menu(const ui_menu_t *m, uint8_t sel);

#endif
