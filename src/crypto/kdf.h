/* Key-stretching and encryption candidates, built to be measured: the
 * wallet stores no key and derives nothing from a password.
 * Checked against Python's hashlib on the host (tests/host/check_kdf.py) and
 * on the ROM (rom_test.py --kdf), timed by the ROM's CMD_KDF.
 *
 *  - HMAC-SHA-512 and PBKDF2-HMAC-SHA-512 (RFC 2104, RFC 8018) on the
 *    assembly SHA-512: two compressions an iteration.
 *  - BLAKE2s-256, keyed (RFC 7693): 32-bit add-rotate-xor, the same kind of
 *    core as ChaCha20, for which no reference is available offline here.
 *  - scrypt with r = 1, p = 1 (RFC 7914): N blocks of 128 bytes, on the
 *    console in work RAM banks 4-7 (N up to 128). Its second loop reads
 *    the table at a secret index, by design of scrypt. */
#ifndef CRYPTO_KDF_H
#define CRYPTO_KDF_H

#include <stdint.h>
#include "platform/bank.h"

#define SCRYPT_MAX_N 128

void hmac_sha512(uint8_t out[64], const uint8_t *key, uint8_t klen, const uint8_t *m, uint16_t n) BANKED;
/* The first 64-byte block of PBKDF2-HMAC-SHA-512 */
void pbkdf2_sha512(uint8_t out[64], const uint8_t *pw, uint8_t pwlen,
                   const uint8_t *salt, uint8_t slen, uint16_t iters) BANKED;
void blake2s(uint8_t out[32], const uint8_t *key, uint8_t klen, const uint8_t *m, uint16_t n) BANKED;
/* N a power of two, 2..SCRYPT_MAX_N; 32 bytes out */
void scrypt_r1p1(uint8_t out[32], const uint8_t *pw, uint8_t pwlen,
                 const uint8_t *salt, uint8_t slen, uint16_t N) BANKED;

#endif
