/* SHA-256 (FIPS 180-4), streaming. Used for the Stellar network id and the
 * SEP-53 message hash. */
#ifndef SHA256_H
#define SHA256_H

#include <stdint.h>
#include "platform/bank.h"

typedef struct {
    uint32_t h[8];
    uint8_t buf[64];
    uint8_t buflen;
    uint32_t total;      /* bytes hashed so far */
} sha256_ctx;

/* Banked: data pointers must point at WRAM or bank 0. */
void sha256_init(sha256_ctx *c) BANKED;
void sha256_update(sha256_ctx *c, const uint8_t *m, uint16_t n) BANKED;
void sha256_final(sha256_ctx *c, uint8_t out[32]) BANKED;
void sha256(uint8_t out[32], const uint8_t *m, uint16_t n) BANKED;

#endif
