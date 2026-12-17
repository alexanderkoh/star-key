/* QR encoder, see qrenc.h. The steps and their order follow ISO/IEC 18004
 * as Nayuki's encoder implements it (encodeSegmentsAdvanced), so the two can
 * be compared module for module. The block interleave, codeword placement,
 * light function modules and format bits are adapted from that encoder,
 * whose notice follows; the byte-aligned matrix, table-driven Reed-Solomon
 * and byte-wise mask are this project's.
 *
 * QR Code generator library (C)
 * Copyright (c) Project Nayuki. (MIT License)
 * https://www.nayuki.io/page/qr-code-generator-library
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
 * the Software, and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 * - The above copyright notice and this permission notice shall be included in
 *   all copies or substantial portions of the Software.
 * - The Software is provided "as is", without warranty of any kind, express or
 *   implied, including but not limited to the warranties of merchantability,
 *   fitness for a particular purpose and noninfringement. In no event shall the
 *   authors or copyright holders be liable for any claim, damages or other
 *   liability, whether in an action of contract, tort or otherwise, arising from,
 *   out of or in connection with the Software or the use or other dealings in the
 *   Software.
 */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <string.h>
#include "qrenc_mem.h"
#include "gf256.h"

#if defined(__SDCC)
/* In work RAM bank 2, placed by qrenc_wram.c (see there why). Keep them
 * separate variables, not one struct: the code SDCC makes depends on it. */
extern union qrenc_cwfunc qrenc_cwfunc;
extern uint8_t qrenc_seq[QRENC_MAX_CODEWORDS];
extern uint8_t qrenc_gen[30], qrenc_rem[30], qrenc_glog[30];
extern uint16_t qrenc_bitpos;
extern uint8_t qrenc_n;
#else
qrenc_info_t qrenc_info;
uint8_t qrenc_matrix[QRENC_FUNC_BYTES];
static union qrenc_cwfunc qrenc_cwfunc;
static uint8_t qrenc_seq[QRENC_MAX_CODEWORDS];
static uint8_t qrenc_gen[30], qrenc_rem[30], qrenc_glog[30];
static uint16_t qrenc_bitpos;
static uint8_t qrenc_n;
#endif
#define cw     qrenc_cwfunc.cw
#define func   qrenc_cwfunc.func
#define seq    qrenc_seq      /* data and ECC, interleaved */
#define gen    qrenc_gen      /* RS generator (all nonzero) */
#define rem    qrenc_rem      /* RS remainder */
#define glog   qrenc_glog     /* log of each generator coefficient */
#define bitpos qrenc_bitpos
#define n      qrenc_n        /* size of the symbol being built */

static const uint8_t bit[8] = {0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01};

/* Versions 1..10, from ISO/IEC 18004 table 9 (as in Nayuki's tables). */
static const uint16_t raw_cw[10] = {26, 44, 70, 100, 134, 172, 196, 242, 292, 346};
static const uint8_t ecc_per_block[4][10] = {
    { 7, 10, 15, 20, 26, 18, 20, 24, 30, 18},   /* L */
    {10, 16, 26, 18, 24, 16, 18, 22, 22, 26},   /* M */
    {13, 22, 18, 26, 18, 24, 18, 22, 20, 24},   /* Q */
    {17, 28, 22, 16, 22, 28, 26, 26, 24, 28},   /* H */
};
static const uint8_t num_blocks[4][10] = {
    {1, 1, 1, 1, 1, 2, 2, 2, 2, 4},
    {1, 1, 1, 2, 2, 4, 4, 4, 5, 5},
    {1, 1, 2, 2, 4, 4, 6, 6, 8, 8},
    {1, 1, 2, 4, 4, 4, 5, 6, 8, 8},
};
/* Alignment centres after the first (6): versions 2..6 have one more,
 * 7..10 two more. */
static const uint8_t align_mid[10]  = {0, 18, 22, 26, 30, 34, 22, 24, 26, 28};
static const uint8_t align_last[10] = {0,  0,  0,  0,  0,  0, 38, 42, 46, 50};
/* Version information (18 bits; versions 7..10 fit in 16). */
static const uint16_t version_bits[4] = {0x7C94, 0x85BC, 0x9A99, 0xA4D3};

#define IDX(x, y) ((uint16_t)((uint16_t)(y) << 3) + ((x) >> 3))

static uint16_t data_codewords(uint8_t v, uint8_t e) {
    return raw_cw[v - 1] - (uint16_t)ecc_per_block[e][v - 1] * num_blocks[e][v - 1];
}

/* Value in the alphanumeric set, 0xFF if the character is not in it. */
static uint8_t alnum(char c) {
    if (c >= '0' && c <= '9') return (uint8_t)(c - '0');
    if (c >= 'A' && c <= 'Z') return (uint8_t)(c - 'A' + 10);
    switch (c) {
    case ' ': return 36; case '$': return 37; case '%': return 38; case '*': return 39;
    case '+': return 40; case '-': return 41; case '.': return 42; case '/': return 43;
    case ':': return 44;
    }
    return 0xFF;
}

/* Bits of mode + count + data, 0xFFFF if the count field overflows. */
static uint16_t segment_bits(uint8_t is_alnum, uint16_t len, uint8_t v) {
    uint8_t ccbits = is_alnum ? (v < 10 ? 9 : 11) : (v < 10 ? 8 : 16);
    if (ccbits < 16 && len >= (uint16_t)1 << ccbits) return 0xFFFF;
    return 4 + ccbits + (is_alnum ? 11 * (len >> 1) + 6 * (len & 1) : 8 * len);
}

/* Appends the low nbits of val, most significant first. */
static void put(uint16_t val, uint8_t nbits) {
    val <<= 16 - nbits;
    while (nbits--) {
        if (val & 0x8000) cw[bitpos >> 3] |= bit[bitpos & 7];
        bitpos++;
        val <<= 1;
    }
}

/* Generator of degree deg: the product of (x - 2^i), i < deg, leading 1
 * dropped, highest power first (Nayuki's reedSolomonComputeDivisor). */
static void make_generator(uint8_t deg) {
    uint8_t i, j;
    memset(gen, 0, deg);
    gen[deg - 1] = 1;
    for (i = 0; i < deg; i++) {          /* multiply by (x - 2^i) */
        for (j = 0; j < deg; j++) {
            gen[j] = gen[j] ? gf_exp[gf_log[gen[j]] + i] : 0;
            if (j + 1 < deg) gen[j] ^= gen[j + 1];
        }
    }
    for (j = 0; j < deg; j++) glog[j] = gf_log[gen[j]];
}

/* rem = data * x^deg mod generator. */
static void rs_remainder(const uint8_t *data, uint8_t len, uint8_t deg) {
    uint8_t i, j, f, lf;
    memset(rem, 0, deg);
    for (i = 0; i < len; i++) {
        f = data[i] ^ rem[0];
        memmove(rem, rem + 1, deg - 1);
        rem[deg - 1] = 0;
        if (!f) continue;
        lf = gf_log[f];
        for (j = 0; j < deg; j++) rem[j] ^= gf_exp[(uint16_t)lf + glog[j]];
    }
}

static void func_rect(uint8_t x0, uint8_t y0, uint8_t w, uint8_t h) {
    uint8_t x, y;
    for (y = y0; y < y0 + h; y++)
        for (x = x0; x < x0 + w; x++) func[IDX(x, y)] |= bit[x & 7];
}

static void set_module(int8_t x, int8_t y, uint8_t dark) {
    uint16_t i;
    if (x < 0 || y < 0 || x >= (int8_t)n || y >= (int8_t)n) return;
    i = IDX((uint8_t)x, (uint8_t)y);
    if (dark) qrenc_matrix[i] |= bit[x & 7];
    else qrenc_matrix[i] &= (uint8_t)~bit[x & 7];
}

/* Alignment centres for version v; returns how many. */
static uint8_t align_pos(uint8_t v, uint8_t p[3]) {
    if (v == 1) return 0;
    p[0] = 6;
    p[1] = align_mid[v - 1];
    if (v < 7) return 2;
    p[2] = align_last[v - 1];
    return 3;
}

static uint8_t is_finder_corner(uint8_t i, uint8_t j, uint8_t na) {
    return (i == 0 && j == 0) || (i == 0 && j == na - 1) || (i == na - 1 && j == 0);
}

uint8_t qrenc_encode(const char *text, uint16_t len, uint8_t min_ecc) BANKED {
    uint8_t is_alnum = 1, v, e, i, j, nb, eb, na, p[3], short_data, nshort, dlen, pat, b, rb;
    int8_t right, dx, dy, x, y;
    uint16_t k, bits, data, raw, used, total, idx;
    uint8_t *src;

    qrenc_info.version = 0;
    for (k = 0; k < len; k++)
        if (alnum(text[k]) == 0xFF) { is_alnum = 0; break; }

    /* Smallest version at min_ecc, then the highest level that still fits. */
    for (v = 1; ; v++) {
        if (v > QRENC_MAX_VERSION) return 0;
        used = segment_bits(is_alnum, len, v);
        if (used != 0xFFFF && used <= data_codewords(v, min_ecc) * 8) break;
    }
    e = min_ecc;
    for (i = min_ecc + 1; i <= 3; i++)
        if (used <= data_codewords(v, i) * 8) e = i;
    n = 4 * v + 17;
    raw = raw_cw[v - 1];
    data = data_codewords(v, e);

    /* Data codewords: mode, count, characters, terminator, pad. */
    memset(cw, 0, raw);
    bitpos = 0;
    put(is_alnum ? 2 : 4, 4);
    put(len, is_alnum ? (v < 10 ? 9 : 11) : (v < 10 ? 8 : 16));
    if (is_alnum) {
        for (k = 0; k + 1 < len; k += 2) {
            uint16_t a = alnum(text[k]);
            put((a << 5) + (a << 3) + (a << 2) + a + alnum(text[k + 1]), 11);   /* 45a + b */
        }
        if (len & 1) put(alnum(text[len - 1]), 6);
    } else {
        for (k = 0; k < len; k++) put((uint8_t)text[k], 8);
    }
    bits = data * 8 - bitpos;
    bitpos += bits > 4 ? 4 : bits;             /* terminator (zeros) */
    bitpos = (bitpos + 7) & ~(uint16_t)7;      /* to a byte boundary */
    for (k = bitpos >> 3, pat = 0xEC; k < data; k++, pat ^= 0xEC ^ 0x11) cw[k] = pat;

    /* Error correction per block, then interleave (Nayuki's addEccAndInterleave). */
    nb = num_blocks[e][v - 1];
    eb = ecc_per_block[e][v - 1];
    make_generator(eb);
    nshort = nb - (uint8_t)(raw % nb);
    short_data = (uint8_t)(raw / nb) - eb;
    src = cw;
    for (i = 0; i < nb; i++) {
        dlen = short_data + (i < nshort ? 0 : 1);
        rs_remainder(src, dlen, eb);
        for (j = 0, k = i; j < dlen; j++, k += nb) {
            if (j == short_data) k -= nshort;
            seq[k] = src[j];
        }
        for (j = 0, k = data + i; j < eb; j++, k += nb) seq[k] = rem[j];
        src += dlen;
    }

    /* Function modules: timing row and column, finders with separators and
     * format areas, alignment patterns, version areas. */
    memset(func, 0, (uint16_t)n * QRENC_ROW_BYTES);
    memset(qrenc_matrix, 0, (uint16_t)n * QRENC_ROW_BYTES);
    func_rect(6, 0, 1, n);
    func_rect(0, 6, n, 1);
    func_rect(0, 0, 9, 9);
    func_rect(n - 8, 0, 8, 9);
    func_rect(0, n - 8, 9, 8);
    na = align_pos(v, p);
    for (i = 0; i < na; i++)
        for (j = 0; j < na; j++)
            if (!is_finder_corner(i, j, na)) func_rect(p[i] - 2, p[j] - 2, 5, 5);
    if (v >= 7) {
        func_rect(n - 11, 0, 3, 6);
        func_rect(0, n - 11, 6, 3);
    }

    /* Codewords in the zigzag order, upward and downward column pairs from
     * the right, skipping the timing column (Nayuki's drawCodewords). */
    total = raw * 8;
    k = 0;
    for (right = (int8_t)n - 1; right >= 1; right -= 2) {
        uint8_t upward;
        if (right == 6) right = 5;
        upward = ((right + 1) & 2) == 0;
        for (i = 0; i < n; i++) {
            uint8_t yy = upward ? n - 1 - i : i;
            for (j = 0; j < 2; j++) {
                uint8_t xx = (uint8_t)right - j;
                idx = IDX(xx, yy);
                if (!(func[idx] & bit[xx & 7]) && k < total) {
                    if (seq[k >> 3] & bit[k & 7]) qrenc_matrix[idx] |= bit[xx & 7];
                    k++;
                }
            }
        }
    }

    /* Mask 0, (x + y) even, on data modules only; then every function module
     * dark, and the light ones cleared below (Nayuki's order, same result). */
    rb = (n + 7) >> 3;
    for (i = 0; i < n; i++) {
        pat = (i & 1) ? 0x55 : 0xAA;
        for (b = 0; b < rb; b++) {
            uint8_t valid = (b + 1 < rb || !(n & 7)) ? 0xFF : (uint8_t)(0xFF << (8 - (n & 7)));
            idx = ((uint16_t)i << 3) + b;
            qrenc_matrix[idx] ^= pat & (uint8_t)~func[idx] & valid;
            qrenc_matrix[idx] |= func[idx];
        }
    }

    /* Light function modules (Nayuki's drawLightFunctionModules). */
    for (i = 7; i < n - 7; i += 2) {
        set_module(6, (int8_t)i, 0);
        set_module((int8_t)i, 6, 0);
    }
    for (dy = -4; dy <= 4; dy++) {
        for (dx = -4; dx <= 4; dx++) {
            uint8_t ax = (uint8_t)(dx < 0 ? -dx : dx), ay = (uint8_t)(dy < 0 ? -dy : dy);
            uint8_t dist = ax > ay ? ax : ay;
            if (dist == 2 || dist == 4) {
                set_module(3 + dx, 3 + dy, 0);
                set_module((int8_t)n - 4 + dx, 3 + dy, 0);
                set_module(3 + dx, (int8_t)n - 4 + dy, 0);
            }
        }
    }
    for (i = 0; i < na; i++)
        for (j = 0; j < na; j++) {
            if (is_finder_corner(i, j, na)) continue;
            for (dy = -1; dy <= 1; dy++)
                for (dx = -1; dx <= 1; dx++)
                    set_module((int8_t)p[i] + dx, (int8_t)p[j] + dy, dx == 0 && dy == 0);
        }
    if (v >= 7) {
        uint16_t vb = version_bits[v - 7];
        for (i = 0; i < 6; i++)
            for (j = 0; j < 3; j++) {
                x = (int8_t)(n - 11 + j);
                set_module(x, (int8_t)i, vb & 1);
                set_module((int8_t)i, x, vb & 1);
                vb >>= 1;
            }
    }

    /* Format bits: level and mask 0, BCH(15,5), XOR 0x5412 (Nayuki's
     * drawFormatBits). */
    {
        static const uint8_t level_bits[4] = {1, 0, 3, 2};
        uint16_t fdata = (uint16_t)level_bits[e] << 3, r = fdata, f;
        for (i = 0; i < 10; i++) r = (r & 0x200) ? (uint16_t)((r << 1) ^ 0x537) : (uint16_t)(r << 1);
        f = ((fdata << 10) | (r & 0x3FF)) ^ 0x5412;
        for (i = 0; i <= 5; i++) set_module(8, (int8_t)i, (f >> i) & 1);
        set_module(8, 7, (f >> 6) & 1);
        set_module(8, 8, (f >> 7) & 1);
        set_module(7, 8, (f >> 8) & 1);
        for (i = 9; i < 15; i++) set_module((int8_t)(14 - i), 8, (f >> i) & 1);
        y = (int8_t)n;
        for (i = 0; i < 8; i++) set_module(y - 1 - (int8_t)i, 8, (f >> i) & 1);
        for (i = 8; i < 15; i++) set_module(8, y - 15 + (int8_t)i, (f >> i) & 1);
        set_module(8, y - 8, 1);   /* always dark */
    }

    qrenc_info.version = v;
    qrenc_info.size = n;
    qrenc_info.ecc = e;
    return n;
}
