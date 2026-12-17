/* Ed25519 keygen, sign and verify per RFC 8032 section 5.1, over the
 * AVRNaCl field, scalar and group code. Structure after AVRNaCl 20130514
 * highspeed/ed25519/ed25519.c (public domain); changed to a streaming
 * SHA-512 so messages need no copy into a combined buffer, and to the
 * seed/pk API instead of NaCl's sm = sig||m. */
#if defined(__SDCC)
#pragma bank 1  /* crypto core, see platform/bank.h */
#endif
#include <string.h>
#include "ed25519.h"
#include "sha512.h"
#include "sc25519.h"
#include "ge25519.h"

/* RFC 8032 5.1.5: h = SHA-512(seed); s = clamp(h[0..31]); prefix = h[32..63] */
static void expand(uint8_t h[64], const uint8_t seed[32]) {
    sha512(h, seed, 32);
    h[0] &= 248;
    h[31] &= 127;
    h[31] |= 64;
}

void ed25519_pubkey(uint8_t pk[32], const uint8_t seed[32]) BANKED {
    uint8_t h[64];
    sc25519 a;
    ge25519 A;
    expand(h, seed);
    sc25519_from32bytes(&a, h);
    ge25519_scalarmult_base(&A, &a);
    ge25519_pack(pk, &A);
    memset(h, 0, sizeof h);
}

void ed25519_sign(uint8_t sig[64], const uint8_t *m, uint16_t mlen, const uint8_t seed[32], const uint8_t pk[32]) BANKED {
    uint8_t h[64], d[64];
    sha512_ctx c;
    sc25519 a, r, k;
    ge25519 R;

    expand(h, seed);
    sc25519_from32bytes(&a, h);

    /* r = SHA-512(prefix || M) mod L */
    sha512_init(&c);
    sha512_update(&c, h + 32, 32);
    sha512_update(&c, m, mlen);
    sha512_final(&c, d);
    sc25519_from64bytes(&r, d);

    /* R = [r]B */
    ge25519_scalarmult_base(&R, &r);
    ge25519_pack(sig, &R);

    /* k = SHA-512(R || A || M) mod L */
    sha512_init(&c);
    sha512_update(&c, sig, 32);
    sha512_update(&c, pk, 32);
    sha512_update(&c, m, mlen);
    sha512_final(&c, d);
    sc25519_from64bytes(&k, d);

    /* S = (r + k * a) mod L */
    sc25519_mul(&k, &k, &a);
    sc25519_add(&k, &k, &r);
    sc25519_to32bytes(sig + 32, &k);

    memset(h, 0, sizeof h);
    memset(&a, 0, sizeof a);
    memset(&r, 0, sizeof r);
}

/* RFC 8032 5.1.7, cofactorless check [S]B = R + [k]A, done as
 * encode([S]B - [k]A) == R. */
uint8_t ed25519_verify(const uint8_t sig[64], const uint8_t *m, uint16_t mlen, const uint8_t pk[32]) BANKED {
    uint8_t d[64], chk[32];
    sha512_ctx c;
    ge25519 negA, Rc;
    sc25519 k, S;

    if (!sc25519_lt_L(sig + 32)) return 1;
    if (ge25519_unpackneg_vartime(&negA, pk)) return 1;

    sha512_init(&c);
    sha512_update(&c, sig, 32);
    sha512_update(&c, pk, 32);
    sha512_update(&c, m, mlen);
    sha512_final(&c, d);
    sc25519_from64bytes(&k, d);
    sc25519_from32bytes(&S, sig + 32);

    ge25519_double_scalarmult_vartime(&Rc, &negA, &k, &S);
    ge25519_pack(chk, &Rc);
    return memcmp(chk, sig, 32) != 0;
}
