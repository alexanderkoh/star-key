/* A different horizontal scroll for each band of screen lines, for the
 * cartridge game's rippling tunnel (and Jam's takeover tear).
 *
 * line_start(step, lines) splits lines 0..lines-1 into bands of `step`
 * lines; band k scrolls by line_scx[k], and every line from `lines` down by
 * line_scx[lines / step]. The table may be rewritten at any time: the
 * interrupt reads it as the screen is drawn. line_start_y does the same and
 * also scrolls band k vertically by line_scy[k] (the cartridge's camera,
 * between its tunnel and its star field); line_start leaves SCY alone.
 *
 * Cost: one STAT interrupt per band, straight from its vector (lines.c).
 * cart_probe measures it: at double speed, bands of 4 lines take 12.9% of
 * the CPU (15.4% through GBDK's dispatcher), 18.4% with the colours below.
 * For a clean edge
 * every value should keep SCX's top five bits (8..15, say): a band's write
 * lands in mid-line, and only the low three bits are latched at the line's
 * start.
 *
 * Colours band by band (the cartridge's prism, app/cart_prism.h), with
 * line_start_y only: while line_col_on, every two bands make a colour band
 * (8 lines with step 4), and background palette LINE_COL_PAL takes, for
 * colour band j, colour 0 from line_col_void0 + j * LINE_COL_STRIDE and
 * colours 1 to 3 from line_col_ring0 + j * LINE_COL_STRIDE + 0, 1 and 2
 * times LINE_COL_SLOT (bytes: RGB555, low byte first). Palette RAM ignores
 * writes while a line is drawn, so the interrupt starting a colour band
 * waits for the end of the line before it (mode 0), then writes the four
 * colours: 51 M-cycles plus the wait's 8, inside that line's end and the
 * next line's start (at least 83 at double speed), when palette RAM takes
 * writes. If another interrupt holds it up past that line, the colours
 * land a line late. Colour band 0 is written at VBlank. The wait costs CPU
 * time, which is why only every other band waits (cart_probe measures it);
 * the tables must be in bank 0 or work RAM, as the interrupt switches no
 * bank. The pointers are read at VBlank: set them in one go (CRITICAL). */
#ifndef PLATFORM_LINES_H
#define PLATFORM_LINES_H

#include <stdint.h>

#define LINE_BANDS_MAX 128   /* a band a line over 128 lines: the probe's finest */

extern uint8_t line_scx[LINE_BANDS_MAX + 1];
extern uint8_t line_scy[LINE_BANDS_MAX + 1];
/* The window as a band. 0xFF (set by line_start and line_stop): the window
 * is left alone. 0: switched off at each VBlank. Otherwise switched on at
 * each VBlank (from WY down) and off again by band line_win_next's
 * interrupt, so it covers lines WY to 4 * line_win_next - 1 (with step 4),
 * the last one partly. Read at VBlank, so a change shows a frame later. */
extern uint8_t line_win_next;

#define LINE_COL_PAL    1   /* the palette the colours go to */
#define LINE_COL_STRIDE 8   /* bytes from one colour band's colours to the next's */
#define LINE_COL_SLOT   42  /* bytes from colour 1 to 2, and 2 to 3 */
extern uint8_t line_col_on;
extern const uint8_t *line_col_ring0, *line_col_void0;

void line_start(uint8_t step, uint8_t lines);
void line_start_y(uint8_t step, uint8_t lines);
void line_stop(void);

#endif
