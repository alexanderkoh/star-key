/* Little-endian byte-array integers: the primitives every curve operation
 * reduces to. Interface after AVRNaCl 20130514 (Hutter, Schwabe; public
 * domain), whose versions are AVR assembly. Here: portable C in bigint.c,
 * SM83 assembly in bigint_sm83.s where BIGINT_ASM is defined. */
#ifndef BIGINT_H
#define BIGINT_H

#include <stdint.h>

uint8_t bigint_add(uint8_t *r, const uint8_t *a, const uint8_t *b, uint8_t len);
uint8_t bigint_sub(uint8_t *r, const uint8_t *a, const uint8_t *b, uint8_t len);
/* r[2*len] = a[len] * b[len]; r must not overlap a or b. */
void bigint_mul(uint8_t *r, const uint8_t *a, const uint8_t *b, uint8_t len);
#ifdef FE_LEAKFREE   /* fe_ct_sm83.s, bank 1: no tables, no branches on data */
#define bigint_mul256 bigint_mul256_ct
uint16_t mul8_ct(uint8_t x, uint8_t y);
#endif
void bigint_mul256(uint8_t *r, const uint8_t *a, const uint8_t *b);
void bigint_cmov(uint8_t *r, const uint8_t *x, uint8_t b, uint8_t len);

#endif
