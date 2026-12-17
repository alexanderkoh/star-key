/* Field arithmetic modulo p = 2^255 - 19, radix 2^8.
 * After AVRNaCl 20130514 highspeed/include/fe25519.h (public domain). */
#ifndef FE25519_H
#define FE25519_H

#include <stdint.h>
#include "platform/bank.h"

typedef struct {
    uint8_t v[32];
} fe25519;

void fe25519_freeze(fe25519 *r);
void fe25519_unpack(fe25519 *r, const uint8_t x[32]);
void fe25519_pack(uint8_t r[32], const fe25519 *x);
uint8_t fe25519_iszero(const fe25519 *x);
uint8_t fe25519_iseq_vartime(const fe25519 *x, const fe25519 *y);
void fe25519_cmov(fe25519 *r, const fe25519 *x, uint8_t b);
void fe25519_setone(fe25519 *r);
void fe25519_setzero(fe25519 *r);
void fe25519_neg(fe25519 *r, const fe25519 *x);
uint8_t fe25519_getparity(const fe25519 *x);
/* The leak-free ROM (make leakfree, FE_LEAKFREE) multiplies without tables
 * (build/gen/fe_ct_sm83.s from tools/gen/fe_ct_sm83.py). That code is in
 * bank 1: code in other banks calls the _far versions. */
#ifdef FE_LEAKFREE
#define fe25519_mul    fe25519_mul_ct
#define fe25519_square fe25519_square_ct
void fe25519_mul_far(fe25519 *r, const fe25519 *x, const fe25519 *y) BANKED;
void fe25519_square_far(fe25519 *r, const fe25519 *x) BANKED;
#endif
void fe25519_mul(fe25519 *r, const fe25519 *x, const fe25519 *y);
void fe25519_square(fe25519 *r, const fe25519 *x);
void fe25519_invert(fe25519 *r, const fe25519 *x) BANKED;
void fe25519_pow2523(fe25519 *r, const fe25519 *x);

/* Primitives (C in bigint.c, or SM83 assembly). */
void fe25519_add(fe25519 *r, const fe25519 *x, const fe25519 *y);
void fe25519_sub(fe25519 *r, const fe25519 *x, const fe25519 *y);
void fe25519_red(fe25519 *r, const uint8_t *t);

/* Field multiplications performed since the last reset (for benchmarks). */
extern uint16_t fe25519_mul_count;

#endif
