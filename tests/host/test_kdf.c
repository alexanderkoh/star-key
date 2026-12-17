/* Prints the KDF candidates' outputs for a spread of inputs, one per line
 * with the inputs in hex: check_kdf.py recomputes each with hashlib. */
#include <stdio.h>
#include "crypto/kdf.h"

static void hex(const uint8_t *p, int n) {
    for (int i = 0; i < n; i++) printf("%02x", p[i]);
    putchar(' ');
}

static void fill(uint8_t *p, int n, int seed) {
    for (int i = 0; i < n; i++) p[i] = (uint8_t)(i * 7 + seed * 31 + 3);
}

int main(void) {
    uint8_t k[200], m[300], out[64];
    static const int klen[] = {0, 1, 32, 64, 128, 129, 200};
    static const int mlen[] = {0, 1, 63, 64, 65, 128, 129, 300};
    for (unsigned a = 0; a < sizeof klen / sizeof *klen; a++)
        for (unsigned b = 0; b < sizeof mlen / sizeof *mlen; b++) {
            fill(k, klen[a], (int)a); fill(m, mlen[b], (int)b + 9);
            hmac_sha512(out, k, (uint8_t)klen[a], m, (uint16_t)mlen[b]);
            printf("hmac "); hex(k, klen[a]); hex(m, mlen[b]); hex(out, 64); putchar('\n');
            if (klen[a] <= 32) {
                blake2s(out, k, (uint8_t)klen[a], m, (uint16_t)mlen[b]);
                printf("blake2s "); hex(k, klen[a]); hex(m, mlen[b]); hex(out, 32); putchar('\n');
            }
        }
    static const int iters[] = {1, 2, 3, 10, 100};
    for (unsigned a = 0; a < sizeof iters / sizeof *iters; a++) {
        fill(k, 8 + (int)a, (int)a); fill(m, 16, (int)a + 1);
        pbkdf2_sha512(out, k, (uint8_t)(8 + a), m, 16, (uint16_t)iters[a]);
        printf("pbkdf2 "); hex(k, 8 + (int)a); hex(m, 16); printf("%d ", iters[a]); hex(out, 64); putchar('\n');
    }
    static const int ns[] = {2, 4, 16, 64, 128};
    for (unsigned a = 0; a < sizeof ns / sizeof *ns; a++) {
        fill(k, 8, (int)a); fill(m, 4 + (int)a, (int)a + 5);
        scrypt_r1p1(out, k, 8, m, (uint8_t)(4 + a), (uint16_t)ns[a]);
        printf("scrypt "); hex(k, 8); hex(m, 4 + (int)a); printf("%d ", ns[a]); hex(out, 32); putchar('\n');
    }
    return 0;
}
