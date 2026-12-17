/* Base45, RFC 9285 section 4. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include "base45.h"

static const char alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

uint16_t base45_encode(char *out, const uint8_t *in, uint16_t n) BANKED {
    char *o = out;
    uint16_t i, v;
    for (i = 0; i + 1 < n; i += 2) {   /* two bytes -> c, d, e with v = c + 45d + 2025e */
        v = ((uint16_t)in[i] << 8) | in[i + 1];
        *o++ = alphabet[v % 45]; v /= 45;
        *o++ = alphabet[v % 45]; v /= 45;
        *o++ = alphabet[v];
    }
    if (i < n) {                       /* a final byte -> c, d */
        v = in[i];
        *o++ = alphabet[v % 45];
        *o++ = alphabet[v / 45];
    }
    *o = 0;
    return (uint16_t)(o - out);
}
