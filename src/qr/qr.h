/* QR codes on the GBC screen.
 *
 * Encoder: qrenc.c, a subset fast on the SM83 and equal module for module to
 * Project Nayuki's encoder (the host test's reference). Drawing: each module
 * becomes an s x s block of pixels, s the largest integer that keeps the
 * symbol inside a 128x128 box with at least two light modules of margin on
 * the 144-pixel-high screen.
 * The box is 16x16 background tiles taken from CGB VRAM bank 1, so the font
 * in bank 0 stays untouched. */
#ifndef QR_QR_H
#define QR_QR_H

#include <stdint.h>
#include "platform/wram.h"
#include "platform/bank.h"

#define QR_MAX_VERSION 10   /* 57x57 modules: still 2 pixels a module */

typedef struct {
    uint8_t version;   /* 1..QR_MAX_VERSION, 0 if the last encode failed */
    uint8_t size;      /* modules per side */
    uint8_t scale;     /* pixels per module */
    uint8_t ecc;       /* 0 L, 1 M, 2 Q, 3 H */
    uint8_t mask;      /* 0..7 */
    uint8_t margin;    /* light pixels between the symbol and the screen edge, top */
} qr_info_t;

/* In work RAM bank 2 on the console, like the encoder's memory: read it
 * only inside plat_wram_call(WRAM_QR_BANK, ...). qr_encode_text and qr_draw
 * run there too. */
#define QR_WRAM_INFO WRAM_QRDRAW
#define QR_WRAM_ROWS (WRAM_QRDRAW + 8)
#if defined(__SDCC)
#define qr_info (*(qr_info_t *)QR_WRAM_INFO)
#else
extern qr_info_t qr_info;
#endif

/* Encodes `text` (alphanumeric mode if every character is in the QR
 * alphanumeric set, byte mode otherwise), smallest version first, error
 * correction raised while it still fits. `text` must sit in WRAM or bank 0.
 * Returns the symbol size in modules, 0 if it needs more than version 10. */
uint8_t qr_encode_text(const char *text) BANKED;

/* Draws the last encoded symbol on tile rows 1..16; rows 0 and 17 stay free
 * for text. The display is off while the tiles are written. */
void qr_draw(void) BANKED;

#endif
