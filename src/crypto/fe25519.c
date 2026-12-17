/* After AVRNaCl 20130514 highspeed/shared/fe25519.c, fe25519_invert.c and
 * fe25519_pow2523.c (Michael Hutter, Peter Schwabe; public domain).
 * Changes: stdint types, no long-sized cmov mask, a multiplication
 * counter, a dedicated squaring entry point. */
#if defined(__SDCC)
#pragma bank 1  /* crypto core, see platform/bank.h */
#endif
#include "config.h"
#include "bigint.h"
#include "fe25519.h"

uint16_t fe25519_mul_count;

/* p = 2^255-19 */
static const uint8_t ECCParam_p[32] = {
    0xED, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F};

static uint8_t equal(uint8_t a, uint8_t b) {
    uint8_t x = a ^ b; /* 0: yes; >0: no */
    x -= 1;            /* 255: yes; 0..254: no */
    x >>= 7;           /* 1: yes; 0: no */
    return x;
}

/* Full reduction of a value below 2^256 = 2p + 38 into [0, p). */
void fe25519_freeze(fe25519 *r) {
    uint8_t c;
    fe25519 rt;
    c = bigint_sub(rt.v, r->v, ECCParam_p, 32);
    fe25519_cmov(r, &rt, 1 - c);
    c = bigint_sub(rt.v, r->v, ECCParam_p, 32);
    fe25519_cmov(r, &rt, 1 - c);
}

void fe25519_setzero(fe25519 *r) {
    uint8_t i;
    for (i = 0; i < 32; i++) r->v[i] = 0;
}

void fe25519_setone(fe25519 *r) {
    uint8_t i;
    r->v[0] = 1;
    for (i = 1; i < 32; i++) r->v[i] = 0;
}

uint8_t fe25519_getparity(const fe25519 *x) {
    fe25519 t = *x;
    fe25519_freeze(&t);
    return t.v[0] & 1;
}

uint8_t fe25519_iszero(const fe25519 *x) {
    uint8_t i, r;
    fe25519 t = *x;
    fe25519_freeze(&t);
    r = equal(t.v[0], 0);
    for (i = 1; i < 32; i++) r &= equal(t.v[i], 0);
    return r;
}

uint8_t fe25519_iseq_vartime(const fe25519 *x, const fe25519 *y) {
    fe25519 t1 = *x;
    fe25519 t2 = *y;
    uint8_t i;
    fe25519_freeze(&t1);
    fe25519_freeze(&t2);
    for (i = 0; i < 32; i++)
        if (t1.v[i] != t2.v[i]) return 0;
    return 1;
}

void fe25519_neg(fe25519 *r, const fe25519 *x) {
    fe25519 t;
    fe25519_setzero(&t);
    fe25519_sub(r, &t, x);
}

#ifndef CRYPTO_SM83   /* SM83: fe_sm83.s */
void fe25519_cmov(fe25519 *r, const fe25519 *x, uint8_t b) {
    bigint_cmov(r->v, x->v, b, 32);
}
#endif

void fe25519_unpack(fe25519 *r, const uint8_t x[32]) {
    uint8_t i;
    for (i = 0; i < 32; i++) r->v[i] = x[i];
    r->v[31] &= 127;
}

void fe25519_pack(uint8_t r[32], const fe25519 *x) {
    uint8_t i;
    fe25519 y = *x;
    fe25519_freeze(&y);
    for (i = 0; i < 32; i++) r[i] = y.v[i];
}

#ifndef CRYPTO_SM83   /* SM83: fe_sm83.s */
void fe25519_mul(fe25519 *r, const fe25519 *x, const fe25519 *y) {
    uint8_t t[64];
    fe25519_mul_count++;
    bigint_mul256(t, x->v, y->v);
    fe25519_red(r, t);
}

void fe25519_square(fe25519 *r, const fe25519 *x) {
    fe25519_mul(r, x, x);
}
#endif

#ifdef FE_LEAKFREE
void fe25519_mul_far(fe25519 *r, const fe25519 *x, const fe25519 *y) BANKED { fe25519_mul(r, x, y); }
void fe25519_square_far(fe25519 *r, const fe25519 *x) BANKED { fe25519_square(r, x); }
#endif

void fe25519_invert(fe25519 *r, const fe25519 *x) BANKED {
    fe25519 z2, z11, z2_10_0, z2_50_0, z2_100_0, t0, t1;
    uint8_t i;

    /* 2 */ fe25519_square(&z2, x);
    /* 4 */ fe25519_square(&t1, &z2);
    /* 8 */ fe25519_square(&t0, &t1);
    /* 9 */ fe25519_mul(&z2_10_0, &t0, x);
    /* 11 */ fe25519_mul(&z11, &z2_10_0, &z2);
    /* 22 */ fe25519_square(&t0, &z11);
    /* 2^5 - 2^0 = 31 */ fe25519_mul(&z2_10_0, &t0, &z2_10_0);

    /* 2^6 - 2^1 */ fe25519_square(&t0, &z2_10_0);
    /* 2^7 - 2^2 */ fe25519_square(&t1, &t0);
    /* 2^8 - 2^3 */ fe25519_square(&t0, &t1);
    /* 2^9 - 2^4 */ fe25519_square(&t1, &t0);
    /* 2^10 - 2^5 */ fe25519_square(&t0, &t1);
    /* 2^10 - 2^0 */ fe25519_mul(&z2_10_0, &t0, &z2_10_0);

    /* 2^11 - 2^1 */ fe25519_square(&t0, &z2_10_0);
    /* 2^12 - 2^2 */ fe25519_square(&t1, &t0);
    /* 2^20 - 2^10 */ for (i = 2; i < 10; i += 2) { fe25519_square(&t0, &t1); fe25519_square(&t1, &t0); }
    /* 2^20 - 2^0 */ fe25519_mul(&z2_50_0, &t1, &z2_10_0);

    /* 2^21 - 2^1 */ fe25519_square(&t0, &z2_50_0);
    /* 2^22 - 2^2 */ fe25519_square(&t1, &t0);
    /* 2^40 - 2^20 */ for (i = 2; i < 20; i += 2) { fe25519_square(&t0, &t1); fe25519_square(&t1, &t0); }
    /* 2^40 - 2^0 */ fe25519_mul(&t0, &t1, &z2_50_0);

    /* 2^41 - 2^1 */ fe25519_square(&t1, &t0);
    /* 2^42 - 2^2 */ fe25519_square(&t0, &t1);
    /* 2^50 - 2^10 */ for (i = 2; i < 10; i += 2) { fe25519_square(&t1, &t0); fe25519_square(&t0, &t1); }
    /* 2^50 - 2^0 */ fe25519_mul(&z2_50_0, &t0, &z2_10_0);

    /* 2^51 - 2^1 */ fe25519_square(&t0, &z2_50_0);
    /* 2^52 - 2^2 */ fe25519_square(&t1, &t0);
    /* 2^100 - 2^50 */ for (i = 2; i < 50; i += 2) { fe25519_square(&t0, &t1); fe25519_square(&t1, &t0); }
    /* 2^100 - 2^0 */ fe25519_mul(&z2_100_0, &t1, &z2_50_0);

    /* 2^101 - 2^1 */ fe25519_square(&t1, &z2_100_0);
    /* 2^102 - 2^2 */ fe25519_square(&t0, &t1);
    /* 2^200 - 2^100 */ for (i = 2; i < 100; i += 2) { fe25519_square(&t1, &t0); fe25519_square(&t0, &t1); }
    /* 2^200 - 2^0 */ fe25519_mul(&t1, &t0, &z2_100_0);

    /* 2^201 - 2^1 */ fe25519_square(&t0, &t1);
    /* 2^202 - 2^2 */ fe25519_square(&t1, &t0);
    /* 2^250 - 2^50 */ for (i = 2; i < 50; i += 2) { fe25519_square(&t0, &t1); fe25519_square(&t1, &t0); }
    /* 2^250 - 2^0 */ fe25519_mul(&t0, &t1, &z2_50_0);

    /* 2^251 - 2^1 */ fe25519_square(&t1, &t0);
    /* 2^252 - 2^2 */ fe25519_square(&t0, &t1);
    /* 2^253 - 2^3 */ fe25519_square(&t1, &t0);
    /* 2^254 - 2^4 */ fe25519_square(&t0, &t1);
    /* 2^255 - 2^5 */ fe25519_square(&t1, &t0);
    /* 2^255 - 21 */ fe25519_mul(r, &t1, &z11);
}

void fe25519_pow2523(fe25519 *r, const fe25519 *x) {
    fe25519 z2, z9, z11, z2_5_0, z2_10_0, z2_20_0, z2_50_0, z2_100_0, t;
    uint8_t i;

    /* 2 */ fe25519_square(&z2, x);
    /* 4 */ fe25519_square(&t, &z2);
    /* 8 */ fe25519_square(&t, &t);
    /* 9 */ fe25519_mul(&z9, &t, x);
    /* 11 */ fe25519_mul(&z11, &z9, &z2);
    /* 22 */ fe25519_square(&t, &z11);
    /* 2^5 - 2^0 = 31 */ fe25519_mul(&z2_5_0, &t, &z9);

    /* 2^6 - 2^1 */ fe25519_square(&t, &z2_5_0);
    /* 2^10 - 2^5 */ for (i = 1; i < 5; i++) fe25519_square(&t, &t);
    /* 2^10 - 2^0 */ fe25519_mul(&z2_10_0, &t, &z2_5_0);

    /* 2^11 - 2^1 */ fe25519_square(&t, &z2_10_0);
    /* 2^20 - 2^10 */ for (i = 1; i < 10; i++) fe25519_square(&t, &t);
    /* 2^20 - 2^0 */ fe25519_mul(&z2_20_0, &t, &z2_10_0);

    /* 2^21 - 2^1 */ fe25519_square(&t, &z2_20_0);
    /* 2^40 - 2^20 */ for (i = 1; i < 20; i++) fe25519_square(&t, &t);
    /* 2^40 - 2^0 */ fe25519_mul(&t, &t, &z2_20_0);

    /* 2^41 - 2^1 */ fe25519_square(&t, &t);
    /* 2^50 - 2^10 */ for (i = 1; i < 10; i++) fe25519_square(&t, &t);
    /* 2^50 - 2^0 */ fe25519_mul(&z2_50_0, &t, &z2_10_0);

    /* 2^51 - 2^1 */ fe25519_square(&t, &z2_50_0);
    /* 2^100 - 2^50 */ for (i = 1; i < 50; i++) fe25519_square(&t, &t);
    /* 2^100 - 2^0 */ fe25519_mul(&z2_100_0, &t, &z2_50_0);

    /* 2^101 - 2^1 */ fe25519_square(&t, &z2_100_0);
    /* 2^200 - 2^100 */ for (i = 1; i < 100; i++) fe25519_square(&t, &t);
    /* 2^200 - 2^0 */ fe25519_mul(&t, &t, &z2_100_0);

    /* 2^201 - 2^1 */ fe25519_square(&t, &t);
    /* 2^250 - 2^50 */ for (i = 1; i < 50; i++) fe25519_square(&t, &t);
    /* 2^250 - 2^0 */ fe25519_mul(&t, &t, &z2_50_0);

    /* 2^251 - 2^1 */ fe25519_square(&t, &t);
    /* 2^252 - 2^2 */ fe25519_square(&t, &t);
    /* 2^252 - 3 */ fe25519_mul(r, &t, x);
}
