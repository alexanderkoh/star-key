/* Key-stretching and encryption candidates, see kdf.h. Portable C: the same
 * file builds for the host test. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <string.h>
#include "sha512.h"
#include "sha256.h"
#include "kdf.h"

/* --- HMAC-SHA-512, PBKDF2-HMAC-SHA-512 ------------------------------------ */

static void hmac512_keys(sha512_ctx *in, sha512_ctx *out, const uint8_t *key, uint8_t klen) {
    uint8_t pad[128], kh[64], i;
    if (klen > 128) { sha512(kh, key, klen); key = kh; klen = 64; }
    for (i = 0; i < 128; i++) pad[i] = (uint8_t)((i < klen ? key[i] : 0) ^ 0x36);
    sha512_init(in);
    sha512_update(in, pad, 128);
    for (i = 0; i < 128; i++) pad[i] ^= 0x36 ^ 0x5C;
    sha512_init(out);
    sha512_update(out, pad, 128);
}

void hmac_sha512(uint8_t out[64], const uint8_t *key, uint8_t klen, const uint8_t *m, uint16_t n) BANKED {
    sha512_ctx in, o;
    hmac512_keys(&in, &o, key, klen);
    sha512_update(&in, m, n);
    sha512_final(&in, out);
    sha512_update(&o, out, 64);
    sha512_final(&o, out);
}

void pbkdf2_sha512(uint8_t out[64], const uint8_t *pw, uint8_t pwlen,
                   const uint8_t *salt, uint8_t slen, uint16_t iters) BANKED {
    /* on the stack, not a static const: sha512_update is banked, and a
     * pointer into this file's ROM bank would read whatever bank it maps */
    uint8_t one[4] = {0, 0, 0, 1};
    sha512_ctx in, o, t;
    uint8_t u[64], i;
    uint16_t k;
    hmac512_keys(&in, &o, pw, pwlen);
    t = in;
    sha512_update(&t, salt, slen);
    sha512_update(&t, one, 4);
    sha512_final(&t, u);
    for (k = 0;;) {
        t = o;
        sha512_update(&t, u, 64);
        sha512_final(&t, u);
        if (!k) memcpy(out, u, 64); else for (i = 0; i < 64; i++) out[i] ^= u[i];
        if (++k == iters) break;
        t = in;                        /* each iteration: two compressions */
        sha512_update(&t, u, 64);
        sha512_final(&t, u);
    }
}

/* --- BLAKE2s-256 ------------------------------------------------------------ */

static const uint32_t b2s_iv[8] = {
    0x6A09E667UL, 0xBB67AE85UL, 0x3C6EF372UL, 0xA54FF53AUL,
    0x510E527FUL, 0x9B05688CUL, 0x1F83D9ABUL, 0x5BE0CD19UL};
static const uint8_t b2s_sigma[10][16] = {
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3},
    {11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4},
    {7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8},
    {9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13},
    {2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9},
    {12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11},
    {13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10},
    {6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5},
    {10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0}};

static uint32_t ld32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void st32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

#define ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
#define ROTL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))

static void b2s_g(uint32_t *v, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint32_t x, uint32_t y) {
    v[a] = v[a] + v[b] + x; v[d] = ROTR(v[d] ^ v[a], 16);
    v[c] = v[c] + v[d];     v[b] = ROTR(v[b] ^ v[c], 12);
    v[a] = v[a] + v[b] + y; v[d] = ROTR(v[d] ^ v[a], 8);
    v[c] = v[c] + v[d];     v[b] = ROTR(v[b] ^ v[c], 7);
}

static void b2s_compress(uint32_t h[8], const uint8_t block[64], uint32_t t, uint8_t last) {
    uint32_t v[16], m[16];
    uint8_t i;
    const uint8_t *s;
    for (i = 0; i < 16; i++) m[i] = ld32(block + 4 * i);
    for (i = 0; i < 8; i++) { v[i] = h[i]; v[i + 8] = b2s_iv[i]; }
    v[12] ^= t;                        /* messages here stay below 4 GiB */
    if (last) v[14] = ~v[14];
    for (i = 0; i < 10; i++) {
        s = b2s_sigma[i];
        b2s_g(v, 0, 4, 8, 12, m[s[0]], m[s[1]]);
        b2s_g(v, 1, 5, 9, 13, m[s[2]], m[s[3]]);
        b2s_g(v, 2, 6, 10, 14, m[s[4]], m[s[5]]);
        b2s_g(v, 3, 7, 11, 15, m[s[6]], m[s[7]]);
        b2s_g(v, 0, 5, 10, 15, m[s[8]], m[s[9]]);
        b2s_g(v, 1, 6, 11, 12, m[s[10]], m[s[11]]);
        b2s_g(v, 2, 7, 8, 13, m[s[12]], m[s[13]]);
        b2s_g(v, 3, 4, 9, 14, m[s[14]], m[s[15]]);
    }
    for (i = 0; i < 8; i++) h[i] ^= v[i] ^ v[i + 8];
}

void blake2s(uint8_t out[32], const uint8_t *key, uint8_t klen, const uint8_t *m, uint16_t n) BANKED {
    uint32_t h[8], t = 0;
    uint8_t buf[64], i;
    for (i = 0; i < 8; i++) h[i] = b2s_iv[i];
    h[0] ^= 0x01010000UL ^ ((uint32_t)klen << 8) ^ 32;
    if (klen) {                        /* the key, zero-padded, is the first block */
        memset(buf, 0, 64);
        memcpy(buf, key, klen);
        t = 64;
        b2s_compress(h, buf, t, n == 0);
    }
    while (n > 64) {
        t += 64;
        b2s_compress(h, m, t, 0);
        m += 64;
        n -= 64;
    }
    if (n || !klen) {                  /* the last block, zero-padded */
        memset(buf, 0, 64);
        memcpy(buf, m, n);
        t += n;
        b2s_compress(h, buf, t, 1);
    }
    for (i = 0; i < 8; i++) st32(out + 4 * i, h[i]);
}

/* --- scrypt, r = 1, p = 1 ----------------------------------------------------- */

static void hmac256_keys(sha256_ctx *in, sha256_ctx *out, const uint8_t *key, uint8_t klen) {
    uint8_t pad[64], kh[32], i;
    if (klen > 64) { sha256(kh, key, klen); key = kh; klen = 32; }
    for (i = 0; i < 64; i++) pad[i] = (uint8_t)((i < klen ? key[i] : 0) ^ 0x36);
    sha256_init(in);
    sha256_update(in, pad, 64);
    for (i = 0; i < 64; i++) pad[i] ^= 0x36 ^ 0x5C;
    sha256_init(out);
    sha256_update(out, pad, 64);
}

/* PBKDF2-HMAC-SHA-256 with one iteration, dklen bytes */
static void pbkdf2_sha256_1(uint8_t *out, uint8_t dklen, const uint8_t *pw, uint8_t pwlen,
                            const uint8_t *salt, uint8_t slen) {
    sha256_ctx in, o, t;
    uint8_t u[32], blk[4] = {0, 0, 0, 0}, done = 0, k;
    hmac256_keys(&in, &o, pw, pwlen);
    while (done < dklen) {
        blk[3]++;
        t = in;
        sha256_update(&t, salt, slen);
        sha256_update(&t, blk, 4);
        sha256_final(&t, u);
        t = o;
        sha256_update(&t, u, 32);
        sha256_final(&t, u);
        k = dklen - done < 32 ? dklen - done : 32;
        memcpy(out + done, u, k);
        done += k;
    }
}

static void salsa20_8(uint32_t b[16]) {
    uint32_t x[16];
    uint8_t i;
    for (i = 0; i < 16; i++) x[i] = b[i];
    for (i = 0; i < 8; i += 2) {
        x[4] ^= ROTL(x[0] + x[12], 7);   x[8] ^= ROTL(x[4] + x[0], 9);
        x[12] ^= ROTL(x[8] + x[4], 13);  x[0] ^= ROTL(x[12] + x[8], 18);
        x[9] ^= ROTL(x[5] + x[1], 7);    x[13] ^= ROTL(x[9] + x[5], 9);
        x[1] ^= ROTL(x[13] + x[9], 13);  x[5] ^= ROTL(x[1] + x[13], 18);
        x[14] ^= ROTL(x[10] + x[6], 7);  x[2] ^= ROTL(x[14] + x[10], 9);
        x[6] ^= ROTL(x[2] + x[14], 13);  x[10] ^= ROTL(x[6] + x[2], 18);
        x[3] ^= ROTL(x[15] + x[11], 7);  x[7] ^= ROTL(x[3] + x[15], 9);
        x[11] ^= ROTL(x[7] + x[3], 13);  x[15] ^= ROTL(x[11] + x[7], 18);
        x[1] ^= ROTL(x[0] + x[3], 7);    x[2] ^= ROTL(x[1] + x[0], 9);
        x[3] ^= ROTL(x[2] + x[1], 13);   x[0] ^= ROTL(x[3] + x[2], 18);
        x[6] ^= ROTL(x[5] + x[4], 7);    x[7] ^= ROTL(x[6] + x[5], 9);
        x[4] ^= ROTL(x[7] + x[6], 13);   x[5] ^= ROTL(x[4] + x[7], 18);
        x[11] ^= ROTL(x[10] + x[9], 7);  x[8] ^= ROTL(x[11] + x[10], 9);
        x[9] ^= ROTL(x[8] + x[11], 13);  x[10] ^= ROTL(x[9] + x[8], 18);
        x[12] ^= ROTL(x[15] + x[14], 7); x[13] ^= ROTL(x[12] + x[15], 9);
        x[14] ^= ROTL(x[13] + x[12], 13); x[15] ^= ROTL(x[14] + x[13], 18);
    }
    for (i = 0; i < 16; i++) b[i] += x[i];
}

static void blockmix(uint32_t b[32]) {   /* r = 1: (Y0, Y1) */
    uint32_t x[16];
    uint8_t i;
    for (i = 0; i < 16; i++) x[i] = b[16 + i] ^ b[i];
    salsa20_8(x);
    for (i = 0; i < 16; i++) { b[i] = x[i]; x[i] ^= b[16 + i]; }
    salsa20_8(x);
    for (i = 0; i < 16; i++) b[16 + i] = x[i];
}

/* The table: 128-byte blocks. On the console, 32 to a work RAM bank in
 * banks 4-7, moved 64 bytes at a time through HRAM (platform/wram.h). */
#if defined(__SDCC)
#include "platform/wram.h"
extern uint8_t mul_r[64];
static void v_io(uint16_t i, uint32_t *x, uint8_t put) {
    uint8_t bank = WRAM_KDF_BANK + (uint8_t)(i >> 5), half;
    uint8_t *at = (uint8_t *)(0xD000u + ((i & 31) << 7));
    for (half = 0; half < 2; half++) {
        if (put) { memcpy(mul_r, (uint8_t *)x + 64 * half, 64); plat_wram_put(bank, at + 64 * half); }
        else { plat_wram_get(bank, at + 64 * half); memcpy((uint8_t *)x + 64 * half, mul_r, 64); }
    }
}
#else
static uint32_t vtab[SCRYPT_MAX_N][32];
static void v_io(uint16_t i, uint32_t *x, uint8_t put) {
    if (put) memcpy(vtab[i], x, 128); else memcpy(x, vtab[i], 128);
}
#endif

void scrypt_r1p1(uint8_t out[32], const uint8_t *pw, uint8_t pwlen,
                 const uint8_t *salt, uint8_t slen, uint16_t N) BANKED {
    uint8_t b[128];
    uint32_t x[32], t[32];
    uint16_t i, j;
    uint8_t k;
    pbkdf2_sha256_1(b, 128, pw, pwlen, salt, slen);
    for (k = 0; k < 32; k++) x[k] = ld32(b + 4 * k);
    for (i = 0; i < N; i++) { v_io(i, x, 1); blockmix(x); }
    for (i = 0; i < N; i++) {
        j = (uint16_t)x[16] & (N - 1);   /* Integerify: a secret index */
        v_io(j, t, 0);
        for (k = 0; k < 32; k++) x[k] ^= t[k];
        blockmix(x);
    }
    for (k = 0; k < 32; k++) st32(b + 4 * k, x[k]);
    pbkdf2_sha256_1(out, 32, pw, pwlen, b, 128);
}
