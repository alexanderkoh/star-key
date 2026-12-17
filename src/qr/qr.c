/* QR encode and draw, see qr.h. The encoder is qrenc.c; this file picks its
 * settings and turns the module matrix into background tiles. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <string.h>
#include "qr.h"
#include "qrenc.h"

#if !defined(__SDCC)
qr_info_t qr_info;
#endif

uint8_t qr_encode_text(const char *text) BANKED {
    /* ECC L as the starting level, raised while it fits; a fixed mask 0:
     * scoring all eight masks costs seconds on the SM83, and any mask is
     * valid (ISO/IEC 18004 7.8.2 only ranks them). */
    uint8_t n = qrenc_encode(text, (uint16_t)strlen(text), 0);
    qr_info.version = qrenc_info.version;
    qr_info.size = n;
    qr_info.ecc = qrenc_info.ecc;
    qr_info.mask = 0;
    return n;
}

struct qr_rows {
    uint8_t pixrow[16];        /* one pixel row of the box, MSB = left, 1 = dark */
    uint8_t tiles[16 * 16];    /* one row of 16 tiles, 2 bpp */
    uint8_t maprow[16];
};
#if defined(__SDCC)
/* Work RAM bank 2, see qr.h and platform/wram.h */
_Static_assert(sizeof(qr_info_t) <= QR_WRAM_ROWS - QR_WRAM_INFO, "qr_info overlaps the rows");
_Static_assert(QR_WRAM_ROWS + sizeof(struct qr_rows) <= WRAM_EXPORT, "qr.c overlaps export.c");
#define R (*(struct qr_rows *)QR_WRAM_ROWS)
#else
static struct qr_rows R;
#endif
#define pixrow R.pixrow
#define tiles  R.tiles
#define maprow R.maprow

/* pixrow from module row y (0xFF: a margin row): off light pixels, then each
 * module s pixels wide, then light pixels to 128. */
static void expand_row(uint8_t y, uint8_t n, uint8_t s, uint8_t off) {
    uint8_t *out = pixrow, *end = pixrow + 16, acc = 0, bits = 0, x, k, cur, m = 0x80;
    const uint8_t *p;
    if (y == 0xFF) { memset(pixrow, 0, 16); return; }
    p = qrenc_matrix + ((uint16_t)y << 3);
    for (k = 0; k < off; k++)
        if (++bits == 8) { *out++ = 0; bits = 0; }
    for (x = 0; x < n; x++) {
        cur = (*p & m) ? 1 : 0;
        m >>= 1;
        if (!m) { m = 0x80; p++; }
        for (k = 0; k < s; k++) {
            acc = (uint8_t)(acc << 1) | cur;
            if (++bits == 8) { *out++ = acc; acc = 0; bits = 0; }
        }
    }
    if (bits) *out++ = (uint8_t)(acc << (8 - bits));
    while (out < end) *out++ = 0;
}

void qr_draw(void) BANKED {
    uint8_t n = qr_info.size, s, t, off, end, ty, r, tx, my = 0xFF, k = 0, cur, last = 0xFE, py = 0;
    uint8_t *d;
    if (!qr_info.version) return;
    s = 128 / n;
    t = 144 / (n + 4);           /* keep two modules of margin top and bottom */
    if (t < s) s = t;
    qr_info.scale = s;
    off = (128 - s * n) / 2;
    end = off + s * n;           /* at most 128 */
    qr_info.margin = 8 + off;

    DISPLAY_OFF;
    VBK_REG = VBK_BANK_1;
    for (ty = 0; ty < 16; ty++) {
        for (r = 0; r < 8; r++, py++) {
            /* cur: module row under pixel row py, 0xFF in the margin; k: pixel
             * rows left in module row my */
            if (py < off || py >= end) {
                cur = 0xFF;
            } else {
                if (!k) { my = my == 0xFF ? 0 : my + 1; k = s; }
                k--;
                cur = my;
            }
            if (cur != last) { last = cur; expand_row(cur, n, s, off); }
            d = tiles + r * 2;   /* colour 3 (black) = both planes set */
            for (tx = 0; tx < 16; tx++, d += 16) d[0] = d[1] = pixrow[tx];
        }
        set_bkg_data(ty * 16, 16, tiles);
    }
    /* Map rows 1..16, columns 2..17: tile ty*16+tx from VRAM bank 1. */
    for (ty = 0; ty < 16; ty++) {
        for (tx = 0; tx < 16; tx++) maprow[tx] = ty * 16 + tx;
        VBK_REG = VBK_BANK_0;
        set_bkg_tiles(2, 1 + ty, 16, 1, maprow);
        VBK_REG = VBK_BANK_1;
        fill_bkg_rect(2, 1 + ty, 16, 1, 0x08);   /* attribute: tile bank 1, palette 0 */
    }
    VBK_REG = VBK_BANK_0;
    DISPLAY_ON;
}
