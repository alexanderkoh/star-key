/* Arithmetic modulo the group order L = 2^252 + 27742317777372353535851937790883648493.
 * After AVRNaCl 20130514 highspeed/ed25519/sc25519.h (public domain). */
#ifndef SC25519_H
#define SC25519_H

#include <stdint.h>
#include "platform/bank.h"

typedef struct {
    uint8_t v[32];
} sc25519;

void sc25519_from32bytes(sc25519 *r, const uint8_t x[32]);
void sc25519_from64bytes(sc25519 *r, const uint8_t x[64]) BANKED;
void sc25519_to32bytes(uint8_t r[32], const sc25519 *x);
void sc25519_add(sc25519 *r, const sc25519 *x, const sc25519 *y);
void sc25519_mul(sc25519 *r, const sc25519 *x, const sc25519 *y);
void sc25519_2interleave1(uint8_t r[255], const sc25519 *s1, const sc25519 *s2);
uint8_t sc25519_lt_L(const uint8_t s[32]);

#endif
