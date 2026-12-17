/* After AVRNaCl 20130514 highspeed/ed25519/sc25519.c (Michael Hutter,
 * Peter Schwabe; public domain). Changes: stdint types, explicit signed
 * window digits, a range check for verification, interleave as a loop. */
#if defined(__SDCC)
#pragma bank 1  /* crypto core, see platform/bank.h */
#endif
#include "bigint.h"
#include "sc25519.h"

static const uint8_t m[32] = {
    0xED, 0xD3, 0xF5, 0x5C, 0x1A, 0x63, 0x12, 0x58, 0xD6, 0x9C, 0xF7, 0xA2, 0xDE, 0xF9, 0xDE, 0x14,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10};

/* floor(2^512 / L) */
static const uint8_t mu[33] = {
    0x1B, 0x13, 0x2C, 0x0A, 0xA3, 0xE5, 0x9C, 0xED, 0xA7, 0x29, 0x63, 0x08, 0x5D, 0x21, 0x06, 0x21,
    0xEB, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F};

/* Barrett reduction of a 64-byte value (Hankerson et al., p. 36). */
static void barrett_reduction(uint8_t *r, const uint8_t *a) {
    uint8_t q1[66], q2[66], n1[33];
    uint8_t c, i;
    for (i = 0; i < 32; i++) n1[i] = m[i];
    n1[32] = 0;
    bigint_mul(q2, a + 31, mu, 33);
    bigint_mul(q1, q2 + 33, n1, 33);

    /* L has only 253 bits, so the remainder fits into 32 bytes */
    bigint_sub(r, a, q1, 32);

    c = bigint_sub(q2, r, m, 32);
    bigint_cmov(r, q2, 1 - c, 32);
    c = bigint_sub(q2, r, m, 32);
    bigint_cmov(r, q2, 1 - c, 32);
}

void sc25519_from32bytes(sc25519 *r, const uint8_t x[32]) {
    uint8_t i, t[64];
    for (i = 0; i < 32; i++) t[i] = x[i];
    for (i = 32; i < 64; ++i) t[i] = 0;
    barrett_reduction(r->v, t);
}

void sc25519_from64bytes(sc25519 *r, const uint8_t x[64]) BANKED {
    barrett_reduction(r->v, x);
}

void sc25519_to32bytes(uint8_t r[32], const sc25519 *x) {
    uint8_t i;
    for (i = 0; i < 32; i++) r[i] = x->v[i];
}

void sc25519_add(sc25519 *r, const sc25519 *x, const sc25519 *y) {
    uint8_t c, t[32];
    bigint_add(r->v, x->v, y->v, 32);
    c = bigint_sub(t, r->v, m, 32);
    bigint_cmov(r->v, t, 1 - c, 32);
}

void sc25519_mul(sc25519 *r, const sc25519 *x, const sc25519 *y) {
    uint8_t t[64];
    bigint_mul256(t, x->v, y->v);
    barrett_reduction(r->v, t);
}

void sc25519_2interleave1(uint8_t r[255], const sc25519 *s1, const sc25519 *s2) {
    uint8_t i, j, k = 0;
    for (i = 0; i < 32; i++)
        for (j = 0; j < 8 && k < 255; j++, k++)
            r[k] = ((s1->v[i] >> j) & 1) ^ (((s2->v[i] >> j) & 1) << 1);
}

/* 1 if the 32-byte little-endian s is below L (RFC 8032 5.1.7 check). */
uint8_t sc25519_lt_L(const uint8_t s[32]) {
    uint8_t t[32];
    return bigint_sub(t, s, m, 32);
}
