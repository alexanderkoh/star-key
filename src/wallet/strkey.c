/* Stellar StrKey, see strkey.h and SEP-23. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include "strkey.h"

static const char b32[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

static uint16_t crc16_xmodem(const uint8_t *p, uint8_t n) {
    uint16_t crc = 0;
    uint8_t i;
    while (n--) {
        crc ^= (uint16_t)(*p++) << 8;
        for (i = 0; i < 8; i++) crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
    }
    return crc;
}

void strkey_account(char out[STRKEY_LEN + 1], const uint8_t pk[32]) BANKED {
    uint8_t raw[35], i, bits = 0;
    uint16_t acc = 0, crc;
    char *o = out;
    raw[0] = 6 << 3;                 /* ed25519 public key: 'G' */
    for (i = 0; i < 32; i++) raw[i + 1] = pk[i];
    crc = crc16_xmodem(raw, 33);
    raw[33] = (uint8_t)crc;
    raw[34] = (uint8_t)(crc >> 8);
    for (i = 0; i < 35; i++) {       /* 280 bits = 56 symbols exactly */
        acc = (acc << 8) | raw[i];
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            *o++ = b32[(acc >> bits) & 31];
        }
    }
    *o = 0;
}
