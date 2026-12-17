/* Group arithmetic on the twisted Edwards curve -x^2 + y^2 = 1 + d x^2 y^2.
 * After AVRNaCl 20130514 highspeed/ed25519/ge25519.h (public domain). */
#ifndef GE25519_H
#define GE25519_H

#include "fe25519.h"
#include "sc25519.h"

typedef struct {
    fe25519 x;
    fe25519 y;
    fe25519 z;
    fe25519 t;
} ge25519;

uint8_t ge25519_unpackneg_vartime(ge25519 *r, const uint8_t p[32]);
void ge25519_pack(uint8_t r[32], const ge25519 *p);
void ge25519_double_scalarmult_vartime(ge25519 *r, const ge25519 *p1, const sc25519 *s1, const sc25519 *s2);
void ge25519_scalarmult_base(ge25519 *r, const sc25519 *s);

/* Optional progress hook, called with 0..255 during scalar multiplication. */
extern void (*ge25519_progress)(uint8_t);

#endif
