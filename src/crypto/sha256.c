/* SHA-256 (FIPS 180-4), streaming. Constants from tools/gen/sha_constants.py 32. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <string.h>
#include "sha256.h"

static const uint32_t K[64] = {
0x428a2f98UL, 0x71374491UL, 0xb5c0fbcfUL, 0xe9b5dba5UL,
0x3956c25bUL, 0x59f111f1UL, 0x923f82a4UL, 0xab1c5ed5UL,
0xd807aa98UL, 0x12835b01UL, 0x243185beUL, 0x550c7dc3UL,
0x72be5d74UL, 0x80deb1feUL, 0x9bdc06a7UL, 0xc19bf174UL,
0xe49b69c1UL, 0xefbe4786UL, 0x0fc19dc6UL, 0x240ca1ccUL,
0x2de92c6fUL, 0x4a7484aaUL, 0x5cb0a9dcUL, 0x76f988daUL,
0x983e5152UL, 0xa831c66dUL, 0xb00327c8UL, 0xbf597fc7UL,
0xc6e00bf3UL, 0xd5a79147UL, 0x06ca6351UL, 0x14292967UL,
0x27b70a85UL, 0x2e1b2138UL, 0x4d2c6dfcUL, 0x53380d13UL,
0x650a7354UL, 0x766a0abbUL, 0x81c2c92eUL, 0x92722c85UL,
0xa2bfe8a1UL, 0xa81a664bUL, 0xc24b8b70UL, 0xc76c51a3UL,
0xd192e819UL, 0xd6990624UL, 0xf40e3585UL, 0x106aa070UL,
0x19a4c116UL, 0x1e376c08UL, 0x2748774cUL, 0x34b0bcb5UL,
0x391c0cb3UL, 0x4ed8aa4aUL, 0x5b9cca4fUL, 0x682e6ff3UL,
0x748f82eeUL, 0x78a5636fUL, 0x84c87814UL, 0x8cc70208UL,
0x90befffaUL, 0xa4506cebUL, 0xbef9a3f7UL, 0xc67178f2UL
};

static const uint32_t H0[8] = {
0x6a09e667UL, 0xbb67ae85UL, 0x3c6ef372UL, 0xa54ff53aUL,
0x510e527fUL, 0x9b05688cUL, 0x1f83d9abUL, 0x5be0cd19UL
};

#define R(x, c) (((x) >> (c)) | ((x) << (32 - (c))))
#define Ch(x, y, z) (((x) & (y)) ^ (~(x) & (z)))
#define Maj(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
#define Sigma0(x) (R(x, 2) ^ R(x, 13) ^ R(x, 22))
#define Sigma1(x) (R(x, 6) ^ R(x, 11) ^ R(x, 25))
#define sigma0(x) (R(x, 7) ^ R(x, 18) ^ ((x) >> 3))
#define sigma1(x) (R(x, 17) ^ R(x, 19) ^ ((x) >> 10))

static void block(uint32_t z[8], const uint8_t *m) {
    uint32_t a[8], w[16], t1, t2;
    uint8_t i, j;
    for (i = 0; i < 8; i++) a[i] = z[i];
    for (i = 0; i < 16; i++, m += 4)
        w[i] = ((uint32_t)m[0] << 24) | ((uint32_t)m[1] << 16) | ((uint16_t)m[2] << 8) | m[3];
    for (i = 0; i < 64; i++) {
        if (i >= 16) {  /* rolling 16-word schedule */
            j = i & 15;
            w[j] += sigma1(w[(i - 2) & 15]) + w[(i - 7) & 15] + sigma0(w[(i - 15) & 15]);
        }
        t1 = a[7] + Sigma1(a[4]) + Ch(a[4], a[5], a[6]) + K[i] + w[i & 15];
        t2 = Sigma0(a[0]) + Maj(a[0], a[1], a[2]);
        for (j = 7; j > 0; j--) a[j] = a[j - 1];
        a[4] += t1;
        a[0] = t1 + t2;
    }
    for (i = 0; i < 8; i++) z[i] += a[i];
}

void sha256_init(sha256_ctx *c) BANKED {
    memcpy(c->h, H0, sizeof H0);
    c->buflen = 0;
    c->total = 0;
}

void sha256_update(sha256_ctx *c, const uint8_t *m, uint16_t n) BANKED {
    c->total += n;
    while (n) {
        uint8_t take = 64 - c->buflen;
        if (take > n) take = (uint8_t)n;
        memcpy(c->buf + c->buflen, m, take);
        c->buflen += take;
        m += take;
        n -= take;
        if (c->buflen == 64) {
            block(c->h, c->buf);
            c->buflen = 0;
        }
    }
}

void sha256_final(sha256_ctx *c, uint8_t out[32]) BANKED {
    uint32_t bits_hi = c->total >> 29;
    uint32_t bits_lo = c->total << 3;
    uint8_t i;
    c->buf[c->buflen++] = 0x80;
    if (c->buflen > 56) {
        memset(c->buf + c->buflen, 0, 64 - c->buflen);
        block(c->h, c->buf);
        c->buflen = 0;
    }
    memset(c->buf + c->buflen, 0, 64 - c->buflen);
    for (i = 0; i < 4; i++) {
        c->buf[63 - i] = (uint8_t)(bits_lo >> (8 * i));
        c->buf[59 - i] = (uint8_t)(bits_hi >> (8 * i));
    }
    block(c->h, c->buf);
    for (i = 0; i < 32; i++) out[i] = (uint8_t)(c->h[i >> 2] >> (24 - 8 * (i & 3)));
}

void sha256(uint8_t out[32], const uint8_t *m, uint16_t n) BANKED {
    sha256_ctx c;
    sha256_init(&c);
    sha256_update(&c, m, n);
    sha256_final(&c, out);
}
