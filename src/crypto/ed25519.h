/* Ed25519 (RFC 8032, pure, no context). */
#ifndef ED25519_H
#define ED25519_H

#include <stdint.h>
#include "platform/bank.h"

/* pk = public key for a 32-byte secret seed. */
void ed25519_pubkey(uint8_t pk[32], const uint8_t seed[32]) BANKED;
/* sig = signature of m under (seed, pk); pk must belong to seed. */
void ed25519_sign(uint8_t sig[64], const uint8_t *m, uint16_t mlen, const uint8_t seed[32], const uint8_t pk[32]) BANKED;
/* 0 if sig is a valid signature of m under pk, nonzero otherwise. */
uint8_t ed25519_verify(const uint8_t sig[64], const uint8_t *m, uint16_t mlen, const uint8_t pk[32]) BANKED;

#endif
