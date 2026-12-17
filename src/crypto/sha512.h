#ifndef SHA512_H
#define SHA512_H

#include <stdint.h>
#include "platform/bank.h"

typedef struct {
    uint64_t h[8];
    uint8_t buf[128];
    uint8_t buflen;
    uint32_t total;      /* bytes hashed so far */
} sha512_ctx;

/* Banked: data pointers must point at WRAM or bank 0. */
void sha512_init(sha512_ctx *c) BANKED;
void sha512_update(sha512_ctx *c, const uint8_t *m, uint16_t n) BANKED;
void sha512_final(sha512_ctx *c, uint8_t out[64]) BANKED;
void sha512(uint8_t out[64], const uint8_t *m, uint16_t n) BANKED;
/* One block into the state. On the console it is SM83 assembly in bank 1
 * (sha512_block_banked, tools/gen/sha512_sm83.py); SHA512_C_BLOCK keeps the
 * C one. */
void sha512_block(uint64_t h[8], const uint8_t *block);
#if defined(__SDCC)
void sha512_block_banked(uint64_t h[8], const uint8_t *block) BANKED;
#endif

#endif
