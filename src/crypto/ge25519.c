/* After AVRNaCl 20130514 highspeed/ed25519/ge25519.c (Michael Hutter,
 * Peter Schwabe; public domain). Changes: stdint types; tables read
 * directly from ROM (no PROGMEM copies); negative() without 64-bit math;
 * unpackneg returns 1 on failure; a progress hook. */
#if defined(__SDCC)
#pragma bank 1  /* crypto core, see platform/bank.h */
#endif
#include <string.h>
#include "config.h"
#include "fe25519.h"
#include "sc25519.h"
#include "ge25519.h"

void (*ge25519_progress)(uint8_t);

/* d */
static const fe25519 ge25519_ecd = {{0xA3, 0x78, 0x59, 0x13, 0xCA, 0x4D, 0xEB, 0x75, 0xAB, 0xD8, 0x41, 0x41, 0x4D, 0x0A, 0x70, 0x00,
                                     0x98, 0xE8, 0x79, 0x77, 0x79, 0x40, 0xC7, 0x8C, 0x73, 0xFE, 0x6F, 0x2B, 0xEE, 0x6C, 0x03, 0x52}};
/* 2*d */
static const fe25519 ge25519_ec2d = {{0x59, 0xF1, 0xB2, 0x26, 0x94, 0x9B, 0xD6, 0xEB, 0x56, 0xB1, 0x83, 0x82, 0x9A, 0x14, 0xE0, 0x00,
                                      0x30, 0xD1, 0xF3, 0xEE, 0xF2, 0x80, 0x8E, 0x19, 0xE7, 0xFC, 0xDF, 0x56, 0xDC, 0xD9, 0x06, 0x24}};
/* sqrt(-1) */
static const fe25519 ge25519_sqrtm1 = {{0xB0, 0xA0, 0x0E, 0x4A, 0x27, 0x1B, 0xEE, 0xC4, 0x78, 0xE4, 0x2F, 0xAD, 0x06, 0x18, 0x43, 0x2F,
                                        0xA7, 0xD7, 0xFB, 0x3D, 0x99, 0x00, 0x4D, 0x2B, 0x0B, 0xDF, 0xC1, 0x4F, 0x80, 0x24, 0x83, 0x2B}};

#define ge25519_p3 ge25519

typedef struct {
    fe25519 x;
    fe25519 z;
    fe25519 y;
    fe25519 t;
} ge25519_p1p1;

typedef struct {
    fe25519 x;
    fe25519 y;
    fe25519 z;
} ge25519_p2;

typedef struct {
    fe25519 x;
    fe25519 y;
} ge25519_aff;

static const ge25519 ge25519_base = {
    {{0x1A, 0xD5, 0x25, 0x8F, 0x60, 0x2D, 0x56, 0xC9, 0xB2, 0xA7, 0x25, 0x95, 0x60, 0xC7, 0x2C, 0x69,
      0x5C, 0xDC, 0xD6, 0xFD, 0x31, 0xE2, 0xA4, 0xC0, 0xFE, 0x53, 0x6E, 0xCD, 0xD3, 0x36, 0x69, 0x21}},
    {{0x58, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
      0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66}},
    {{0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {{0xA3, 0xDD, 0xB7, 0xA5, 0xB3, 0x8A, 0xDE, 0x6D, 0xF5, 0x52, 0x51, 0x77, 0x80, 0x9F, 0xF0, 0x20,
      0x7D, 0xE3, 0xAB, 0x64, 0x8E, 0x4E, 0xEA, 0x66, 0x65, 0x76, 0x8B, 0xD7, 0x0F, 0x5F, 0x87, 0x67}}};

/* (y+x, y-x, 2dxy) of an affine point: one table entry. */
typedef struct {
    fe25519 ypx;
    fe25519 ymx;
    fe25519 xy2d;
} ge25519_niels;

/* k * 256^pos * B for pos 0..31, k 0..128 (tools/gen/basetab.py). On the
 * SM83 position pos fills ROM bank BASETAB_BANK0 + pos from 0x4000. */
#ifdef CRYPTO_SM83
#define BASETAB_BANK0 10
#ifdef FE_LEAKFREE
/* All 129 entries read, entry k kept: no secret address (fe_ct_sm83.s) */
void banked_scan96(uint8_t *dst, uint8_t k, uint8_t bank);
static void load_niels(ge25519_niels *t, uint8_t pos, uint8_t k) {
    banked_scan96((uint8_t *)t, k, BASETAB_BANK0 + pos);
}
#else
void banked_copy96(uint8_t *dst, const uint8_t *src, uint8_t bank);
static void load_niels(ge25519_niels *t, uint8_t pos, uint8_t k) {
    uint16_t off = ((uint16_t)k << 6) + ((uint16_t)k << 5);   /* k * 96, no multiply */
    banked_copy96((uint8_t *)t, (const uint8_t *)(0x4000 + off), BASETAB_BANK0 + pos);
}
#endif
#else
#include <string.h>
#include "basetab.h"
static void load_niels(ge25519_niels *t, uint8_t pos, uint8_t k) {
    memcpy(t, ge25519_basetab[pos][k], sizeof *t);
}
#endif

static void p1p1_to_p2(ge25519_p2 *r, const ge25519_p1p1 *p) {
    fe25519_mul(&r->x, &p->x, &p->t);
    fe25519_mul(&r->y, &p->y, &p->z);
    fe25519_mul(&r->z, &p->z, &p->t);
}

static void p1p1_to_p3(ge25519_p3 *r, const ge25519_p1p1 *p) {
    p1p1_to_p2((ge25519_p2 *)r, p);
    fe25519_mul(&r->t, &p->x, &p->y);
}

static void add_p1p1(ge25519_p1p1 *r, const ge25519_p3 *p, const ge25519_p3 *q) {
    fe25519 a, b, c, d;
    fe25519_sub(&a, &p->y, &p->x);
    fe25519_sub(&c, &q->y, &q->x);
    fe25519_mul(&a, &a, &c);
    fe25519_add(&b, &p->x, &p->y);
    fe25519_add(&c, &q->x, &q->y);
    fe25519_mul(&b, &b, &c);
    fe25519_mul(&c, &p->t, &q->t);
    fe25519_mul(&c, &c, &ge25519_ec2d);
    fe25519_mul(&d, &p->z, &q->z);
    fe25519_add(&d, &d, &d);
    fe25519_sub(&r->x, &b, &a);
    fe25519_sub(&r->t, &d, &c);
    fe25519_add(&r->z, &d, &c);
    fe25519_add(&r->y, &b, &a);
}

/* http://www.hyperelliptic.org/EFD/g1p/auto-twisted-extended-1.html#doubling-dbl-2008-hwcd */
static void dbl_p1p1(ge25519_p1p1 *r, const ge25519_p2 *p) {
    fe25519 a, b, c, d;
    fe25519_square(&a, &p->x);
    fe25519_square(&b, &p->y);
    fe25519_square(&c, &p->z);
    fe25519_add(&c, &c, &c);
    fe25519_neg(&d, &a);
    fe25519_add(&r->x, &p->x, &p->y);
    fe25519_square(&r->x, &r->x);
    fe25519_sub(&r->x, &r->x, &a);
    fe25519_sub(&r->x, &r->x, &b);
    fe25519_add(&r->z, &d, &b);
    fe25519_sub(&r->t, &r->z, &c);
    fe25519_sub(&r->y, &d, &b);
}

/* Entry |b| of position pos, negated when b < 0. -(x, y) = (-x, y), so
 * negation swaps y+x with y-x and negates 2dxy. The index is secret, but
 * SM83 reads take the same time at any address and there is no cache. */
static void choose_niels(ge25519_niels *t, uint8_t pos, int8_t b) {
    fe25519 v;
    uint8_t neg = (uint8_t)b >> 7;
    uint8_t mask = (uint8_t)-neg;
    uint8_t u = (uint8_t)(((uint8_t)b + mask) ^ mask);   /* |b|, 0..128 */
    load_niels(t, pos, u);
    v = t->ypx;
    fe25519_cmov(&t->ypx, &t->ymx, neg);
    fe25519_cmov(&t->ymx, &v, neg);
    fe25519_neg(&v, &t->xy2d);
    fe25519_cmov(&t->xy2d, &v, neg);
}

/* r = p + q (unified mixed addition, add-2008-hwcd-3 for a = -1). 3M. */
static void madd_p1p1(ge25519_p1p1 *r, const ge25519_p3 *p, const ge25519_niels *q) {
    fe25519 a, b, c, d;
    fe25519_add(&a, &p->y, &p->x);
    fe25519_sub(&b, &p->y, &p->x);
    fe25519_mul(&a, &a, &q->ypx);
    fe25519_mul(&b, &b, &q->ymx);
    fe25519_mul(&c, &q->xy2d, &p->t);
    fe25519_add(&d, &p->z, &p->z);
    fe25519_sub(&r->x, &a, &b);
    fe25519_add(&r->y, &a, &b);
    fe25519_add(&r->z, &d, &c);
    fe25519_sub(&r->t, &d, &c);
}

static void setneutral(ge25519 *r) {
    fe25519_setzero(&r->x);
    fe25519_setone(&r->y);
    fe25519_setone(&r->z);
    fe25519_setzero(&r->t);
}

/* 0 on success, 1 if p is not a valid point encoding */
uint8_t ge25519_unpackneg_vartime(ge25519_p3 *r, const uint8_t p[32]) {
    uint8_t par = p[31] >> 7;
    fe25519 t, chk, num, den, den2, den4, den6;

    fe25519_setone(&r->z);
    fe25519_unpack(&r->y, p);
    fe25519_square(&num, &r->y);
    fe25519_mul(&den, &num, &ge25519_ecd);
    fe25519_sub(&num, &num, &r->z);
    fe25519_add(&den, &r->z, &den);

    /* sqrt(num/den) = (num*den^7)^((p-5)/8) * num * den^3 */
    fe25519_square(&den2, &den);
    fe25519_square(&den4, &den2);
    fe25519_mul(&den6, &den4, &den2);
    fe25519_mul(&t, &den6, &num);
    fe25519_mul(&t, &t, &den);
    fe25519_pow2523(&t, &t);
    fe25519_mul(&t, &t, &num);
    fe25519_mul(&t, &t, &den);
    fe25519_mul(&t, &t, &den);
    fe25519_mul(&r->x, &t, &den);

    fe25519_square(&chk, &r->x);
    fe25519_mul(&chk, &chk, &den);
    if (!fe25519_iseq_vartime(&chk, &num))
        fe25519_mul(&r->x, &r->x, &ge25519_sqrtm1);

    fe25519_square(&chk, &r->x);
    fe25519_mul(&chk, &chk, &den);
    if (!fe25519_iseq_vartime(&chk, &num))
        return 1;

    if (fe25519_getparity(&r->x) != (1 - par))
        fe25519_neg(&r->x, &r->x);

    fe25519_mul(&r->t, &r->x, &r->y);
    return 0;
}

void ge25519_pack(uint8_t r[32], const ge25519_p3 *p) {
    fe25519 tx, ty, zi;
    fe25519_invert(&zi, &p->z);
    fe25519_mul(&tx, &p->x, &zi);
    fe25519_mul(&ty, &p->y, &zi);
    fe25519_pack(r, &ty);
    r[31] ^= fe25519_getparity(&tx) << 7;
}

/* [s1]p1 + [s2]B, variable time: public inputs only (verification). */
void ge25519_double_scalarmult_vartime(ge25519_p3 *r, const ge25519_p3 *p1, const sc25519 *s1, const sc25519 *s2) {
    ge25519_p1p1 tp1p1;
    ge25519_p3 pre;
    uint8_t b[255];
    int16_t i;
    const ge25519 *p2 = &ge25519_base;

    add_p1p1(&tp1p1, p1, p2);
    p1p1_to_p3(&pre, &tp1p1);

    sc25519_2interleave1(b, s1, s2);

    if (b[254] == 0) setneutral(r);
    else if (b[254] == 1) *r = *p1;
    else if (b[254] == 2) *r = *p2;
    else *r = pre;

    for (i = 253; i >= 0; i--) {
        dbl_p1p1(&tp1p1, (ge25519_p2 *)r);
        if (b[i] == 1) {
            p1p1_to_p3(r, &tp1p1);
            add_p1p1(&tp1p1, r, p1);
        } else if (b[i] == 2) {
            p1p1_to_p3(r, &tp1p1);
            add_p1p1(&tp1p1, r, p2);
        } else if (b[i] == 3) {
            p1p1_to_p3(r, &tp1p1);
            add_p1p1(&tp1p1, r, &pre);
        }
        if (i != 0) p1p1_to_p2((ge25519_p2 *)r, &tp1p1);
        else p1p1_to_p3(r, &tp1p1);
        if (ge25519_progress && !(i & 3)) ge25519_progress((uint8_t)(255 - i));
    }
}

/* [s]B, s < L, with signed radix-256 digits e_i in [-128, 127]:
 * [s]B = sum e_i * (256^i B), 32 table lookups and 32 mixed additions,
 * no doublings. The result's t is not computed (pack does not need it). */
void ge25519_scalarmult_base(ge25519_p3 *r, const sc25519 *s) {
    int8_t e[32];
    uint8_t i, carry = 0;
    ge25519_niels t;
    ge25519_p1p1 tp;
    for (i = 0; i < 32; i++) {
        uint16_t v = (uint16_t)s->v[i] + carry;          /* 0..256 */
        carry = (uint8_t)((v + 128) >> 8);
        e[i] = (int8_t)(uint8_t)v;                      /* low byte: v - 256 * carry */
    }
    /* s < L < 2^253 leaves no carry out of e[31] */
    setneutral(r);
    for (i = 0; i < 32; i++) {
        choose_niels(&t, i, e[i]);
        madd_p1p1(&tp, r, &t);
        if (i < 31) p1p1_to_p3(r, &tp);
        else p1p1_to_p2((ge25519_p2 *)r, &tp);
        if (ge25519_progress) ge25519_progress((uint8_t)(i * 8));
    }
    memset(e, 0, sizeof e);
}
