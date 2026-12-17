/* Per-band horizontal scroll, see lines.h. Bank 0: the handlers run
 * without switching ROM banks.
 *
 * This module owns the STAT interrupt's vector (ISR_VECTOR, line_stat
 * below) instead of going through GBDK's dispatcher, which cost most of
 * each band's 150 M-cycles: nothing else in the ROM uses that interrupt.
 * The VBlank part still goes through GBDK (add_VBL). tools/romsize.py
 * fails the build if the vector is not line_stat's. */
#include <gb/gb.h>
#include <gb/isr.h>
#include "lines.h"

uint8_t line_scx[LINE_BANDS_MAX + 1];
uint8_t line_scy[LINE_BANDS_MAX + 1];
uint8_t line_win_next = 0xFF;
uint8_t line_col_on;
const uint8_t *line_col_ring0, *line_col_void0;
static const uint8_t *line_col_ring, *line_col_void;   /* the next band's */
static uint8_t line_i, line_step, line_last, line_on, line_y, line_win = 0xFF;

/* LYC matched on the last line of band line_i - 1: the write lands during
 * that line, so it takes effect from the next one. Only SCX's low three bits
 * may differ between bands (see lines.h), so a write in mid-line changes
 * nothing already drawn. */
static void line_isr(void) {
    uint8_t i = line_i;
    SCX_REG = line_scx[i];
    if (i == line_win) LCDC_REG &= (uint8_t)~LCDCF_WINON;
    if (i == line_last) {
        LYC_REG = 0xFF;   /* never matches: done for this frame */
    } else {
        line_i = (uint8_t)(i + 1);
        LYC_REG = (uint8_t)(LYC_REG + line_step);
    }
}

/* The same with the band's vertical scroll (line_start_y), and with the
 * colours while line_col_on (see lines.h): every other band, from band 2,
 * starts a colour band. In assembly, so the time after the wait is fixed:
 * the scrolls and the window go first, as they always have, then the
 * colour pointers are read and moved on, then it waits for mode 0 and
 * writes the four colours (51 M-cycles from the wait to the last one,
 * plus the wait's own 8). */
static void line_isr_y(void) __naked {
    __asm
    ld   a, (_line_i)
    ld   c, a
    ld   b, #0
    ld   hl, #_line_scx
    add  hl, bc
    ld   a, (hl)
    ldh  (_SCX_REG + 0), a
    ld   hl, #_line_scy
    add  hl, bc
    ld   a, (hl)
    ldh  (_SCY_REG + 0), a
    ld   a, (_line_win)
    cp   a, c
    jr   nz, 1$
    ldh  a, (_LCDC_REG + 0)
    and  a, #0xDF                 ; the window off
    ldh  (_LCDC_REG + 0), a
1$:
    ld   a, (_line_col_on)
    or   a, a
    jr   z, 5$
    bit  0, c
    jr   nz, 5$                   ; an odd band: no colours
    ld   hl, #_line_col_ring
    ld   a, (hl+)
    ld   c, a
    ld   b, (hl)                  ; bc: the ring colours of this colour band
    add  a, #8                    ; LINE_COL_STRIDE
    ld   (_line_col_ring), a
    ld   a, b
    adc  a, #0
    ld   (_line_col_ring + 1), a
    ld   hl, #_line_col_void
    ld   a, (hl+)
    ld   h, (hl)
    ld   l, a                     ; hl: its colour 0
    add  a, #8
    ld   (_line_col_void), a
    ld   a, h
    adc  a, #0
    ld   (_line_col_void + 1), a
    ld   de, #40                  ; LINE_COL_SLOT - 2
2$:
    ldh  a, (_STAT_REG + 0)
    and  a, #3
    jr   nz, 2$                   ; to mode 0, the end of the line
    ld   a, #0x88                 ; BCPS: auto-increment, palette 1, colour 0
    ldh  (_BCPS_REG + 0), a
    ld   a, (hl+)
    ldh  (_BCPD_REG + 0), a
    ld   a, (hl)
    ldh  (_BCPD_REG + 0), a
    ld   h, b
    ld   l, c
    ld   a, (hl+)
    ldh  (_BCPD_REG + 0), a
    ld   a, (hl+)
    ldh  (_BCPD_REG + 0), a
    add  hl, de
    ld   a, (hl+)
    ldh  (_BCPD_REG + 0), a
    ld   a, (hl+)
    ldh  (_BCPD_REG + 0), a
    add  hl, de
    ld   a, (hl+)
    ldh  (_BCPD_REG + 0), a
    ld   a, (hl)
    ldh  (_BCPD_REG + 0), a
5$:
    ld   a, (_line_i)
    ld   c, a
    ld   a, (_line_last)
    cp   a, c
    jr   nz, 6$
    ld   a, #0xFF                 ; never matches: done for this frame
    ldh  (_LYC_REG + 0), a
    ret
6$:
    inc  c
    ld   a, c
    ld   (_line_i), a
    ld   a, (_line_step)
    ld   b, a
    ldh  a, (_LYC_REG + 0)
    add  a, b
    ldh  (_LYC_REG + 0), a
    ret
    __endasm;
}

/* VBlank: band 0's scroll and colours, the window for this frame, and the
 * first match of the next frame. */
static void line_vbl(void) {
    const uint8_t *r = line_col_ring0, *v = line_col_void0;
    SCX_REG = line_scx[0];
    if (line_y) SCY_REG = line_scy[0];
    if (line_col_on) {
        BCPS_REG = BCPSF_AUTOINC | (LINE_COL_PAL * 8);
        BCPD_REG = v[0];
        BCPD_REG = v[1];
        BCPD_REG = r[0];
        BCPD_REG = r[1];
        BCPD_REG = r[LINE_COL_SLOT];
        BCPD_REG = r[LINE_COL_SLOT + 1];
        BCPD_REG = r[2 * LINE_COL_SLOT];
        BCPD_REG = r[2 * LINE_COL_SLOT + 1];
    }
    line_col_ring = r + LINE_COL_STRIDE;
    line_col_void = v + LINE_COL_STRIDE;
    line_win = line_win_next;
    if (line_win == 0xFF) {
        /* the window is the caller's */
    } else if (line_win) {
        LCDC_REG |= LCDCF_WINON;
    } else {
        LCDC_REG &= (uint8_t)~LCDCF_WINON;
    }
    line_i = 1;
    LYC_REG = (uint8_t)(line_step - 1);
}

/* GBDK's text console (gb.lib font.o, setting text mode) calls remove_LCD
 * to drop the graphics mode's LCD handler, which this ROM never adds. That
 * one call would link GBDK's LCD dispatcher (gb.lib lcd.o), which claims
 * the STAT vector too. Defined here as doing nothing, it keeps that
 * dispatcher out. add_LCD is not defined: using it would link lcd.o again,
 * and romsize.py would stop the build. */
void line_no_lcd(void) __naked {
    __asm
.remove_LCD::
_remove_LCD::
    ret
    __endasm;
}

/* The STAT vector: saves the registers, runs the band's handler, returns
 * with interrupts back on. Reached only while line_start or line_start_y
 * has the interrupt enabled. Not static: romsize.py looks it up. */
void line_stat(void) CRITICAL INTERRUPT {
    if (line_y) line_isr_y();
    else line_isr();
}
ISR_VECTOR(VECTOR_STAT, line_stat)

static void start(uint8_t step, uint8_t lines, uint8_t y) {
    if (line_on) line_stop();
    line_y = y;
    line_step = step;
    line_win_next = line_win = 0xFF;
    line_last = (uint8_t)(lines / step);   /* line_scx[line_last] holds from line `lines` on */
    CRITICAL {
        line_i = 1;
        LYC_REG = 0xFF;
        STAT_REG = STATF_LYC;
        IF_REG &= (uint8_t)~LCD_IFLAG;   /* no STAT request left over from before */
        add_VBL(line_vbl);
    }
    set_interrupts(VBL_IFLAG | TIM_IFLAG | LCD_IFLAG);
    line_on = 1;
}

void line_start(uint8_t step, uint8_t lines) { start(step, lines, 0); }
void line_start_y(uint8_t step, uint8_t lines) { start(step, lines, 1); }

void line_stop(void) {
    if (!line_on) return;
    set_interrupts(VBL_IFLAG | TIM_IFLAG);
    line_win_next = line_win = 0xFF;
    CRITICAL {
        STAT_REG = 0;
        LYC_REG = 0xFF;
        remove_VBL(line_vbl);
    }
    line_on = line_y = line_col_on = 0;
}
