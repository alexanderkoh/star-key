/* Stellar StrKey for an Ed25519 account public key (the "G..." address):
 * base32(version byte 6<<3, key, CRC16-XModem little-endian), no padding. */
#ifndef WALLET_STRKEY_H
#define WALLET_STRKEY_H

#include <stdint.h>
#include "platform/bank.h"

#define STRKEY_LEN 56

/* out gets 56 characters and a NUL. Buffers in WRAM or bank 0. */
void strkey_account(char out[STRKEY_LEN + 1], const uint8_t pk[32]) BANKED;

#endif
