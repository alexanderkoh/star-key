/* Base45 (RFC 9285): binary to the 45-character QR alphanumeric set, so a
 * QR code can carry binary at 5.5 bits a character instead of 8. */
#ifndef QR_BASE45_H
#define QR_BASE45_H

#include <stdint.h>
#include "platform/bank.h"

/* Room for n bytes of input, with the terminating NUL. */
#define BASE45_LEN(n) (((n) / 2) * 3 + ((n) & 1) * 2 + 1)

/* Writes the encoding of in[0..n) and a NUL to out; returns the length
 * without the NUL. Buffers must sit in WRAM or bank 0. */
uint16_t base45_encode(char *out, const uint8_t *in, uint16_t n) BANKED;

#endif
