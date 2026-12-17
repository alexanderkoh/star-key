/* Portable C versions of the AVRNaCl bigint primitives (see bigint.h). */
#if defined(__SDCC)
#pragma bank 1  /* crypto core, see platform/bank.h */
#endif
#include "config.h"
#include "bigint.h"
#include "fe25519.h"

uint8_t bigint_add(uint8_t *r, const uint8_t *a, const uint8_t *b, uint8_t len) {
    uint16_t t = 0;
    uint8_t i;
    for (i = 0; i < len; i++) {
        t += (uint16_t)a[i] + b[i];
        r[i] = (uint8_t)t;
        t >>= 8;
    }
    return (uint8_t)t;
}

uint8_t bigint_sub(uint8_t *r, const uint8_t *a, const uint8_t *b, uint8_t len) {
    uint8_t borrow = 0, i;
    for (i = 0; i < len; i++) {
        uint16_t d = (uint16_t)a[i] - b[i] - borrow;
        r[i] = (uint8_t)d;
        borrow = (uint8_t)(d >> 8) & 1;
    }
    return borrow;
}

void bigint_cmov(uint8_t *r, const uint8_t *x, uint8_t b, uint8_t len) {
    uint8_t mask = (uint8_t)-b, i;
    for (i = 0; i < len; i++) r[i] ^= mask & (x[i] ^ r[i]);
}

void bigint_mul(uint8_t *r, const uint8_t *a, const uint8_t *b, uint8_t len) {
    uint8_t i, j;
    for (i = 0; i < 2 * len; i++) r[i] = 0;
    for (i = 0; i < len; i++) {
        uint16_t c = 0;
        uint8_t ai = a[i];
        for (j = 0; j < len; j++) {
#ifdef FE_LEAKFREE   /* SDCC's helper skips adds on clear bits: time and fetches show them */
            c += mul8_ct(ai, b[j]) + r[i + j];
#else
            c += (uint16_t)ai * b[j] + r[i + j];
#endif
            r[i + j] = (uint8_t)c;
            c >>= 8;
        }
        r[i + len] = (uint8_t)c;
    }
}

#ifndef CRYPTO_SM83   /* SM83: fe_sm83.s */
void bigint_mul256(uint8_t *r, const uint8_t *a, const uint8_t *b) {
    bigint_mul(r, a, b, 32);
}
#endif

/* Arithmetic modulo 2^256 - 38 (= 2p): values stay below 2^256 and are
 * only fully reduced by fe25519_freeze. Same contract as AVRNaCl's
 * fe25519_add.S, fe25519_sub.S and fe25519_red.S. All are safe when r
 * aliases an input: each byte is read before it is written. */

#ifndef CRYPTO_SM83   /* SM83: fe_sm83.s */
void fe25519_add(fe25519 *r, const fe25519 *x, const fe25519 *y) {
    uint16_t t = 0;
    uint8_t i;
    for (i = 0; i < 32; i++) {
        t += (uint16_t)x->v[i] + y->v[i];
        r->v[i] = (uint8_t)t;
        t >>= 8;
    }
    t *= 38;                       /* 2^256 = 38 mod 2p */
    for (i = 0; i < 32; i++) {
        t += r->v[i];
        r->v[i] = (uint8_t)t;
        t >>= 8;
    }
    /* A second carry leaves r < 38, so this cannot carry again. */
    r->v[0] += (uint8_t)(t * 38);
}

void fe25519_sub(fe25519 *r, const fe25519 *x, const fe25519 *y) {
    uint8_t borrow = 0, i, sub;
    for (i = 0; i < 32; i++) {
        uint16_t d = (uint16_t)x->v[i] - y->v[i] - borrow;
        r->v[i] = (uint8_t)d;
        borrow = (uint8_t)(d >> 8) & 1;
    }
    sub = (uint8_t)(borrow * 38);
    borrow = 0;
    for (i = 0; i < 32; i++) {
        uint16_t d = (uint16_t)r->v[i] - sub - borrow;
        r->v[i] = (uint8_t)d;
        borrow = (uint8_t)(d >> 8) & 1;
        sub = 0;
    }
    /* A second borrow leaves r >= 2^256 - 38, so r0 >= 218: no borrow. */
    r->v[0] -= (uint8_t)(borrow * 38);
}
#endif

#ifndef FE25519_ASM_RED
/* r = t[0..31] + 38 * t[32..63] mod 2^256 - 38 */
void fe25519_red(fe25519 *r, const uint8_t *t) {
    uint16_t c = 0;
    uint8_t i;
    for (i = 0; i < 32; i++) {
        c += (uint16_t)t[i] + (uint16_t)t[32 + i] * 38;
        r->v[i] = (uint8_t)c;
        c >>= 8;
    }
    c *= 38;                       /* c <= 39 here */
    for (i = 0; i < 32; i++) {
        c += r->v[i];
        r->v[i] = (uint8_t)c;
        c >>= 8;
    }
    /* A carry here leaves r < 1482, so it fits in r0..r1. */
    c *= 38;
    c += r->v[0];
    r->v[0] = (uint8_t)c;
    r->v[1] += (uint8_t)(c >> 8);
}
#endif
