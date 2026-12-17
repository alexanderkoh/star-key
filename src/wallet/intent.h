/* Payment intent v1: the bytes the console shows, confirms and signs.
 *
 * Encoding (big-endian, no padding), 53 + n bytes:
 *    0  u8   version, 1
 *    1  u8   network, 1 = Stellar testnet (no other network is accepted)
 *    2  u8   action, 1 = payment
 *    3  32   signer public key: the wallet id, shown as its G address
 *   35  u8   recipient length n, 1..32
 *   36  n    recipient name, characters a-z 0-9 . - _
 * 36+n  u8   asset, 0 = native XLM
 * 37+n  u64  amount in stroops (1 XLM = 10,000,000 stroops)
 * 45+n  u32  nonce
 * 49+n  u32  expiry, Unix seconds UTC
 *
 * Signed message M = INTENT_DOMAIN || 0x00 || network id || encoding, where
 * the network id is SHA-256 of the network passphrase, as in Stellar
 * transaction signing. The signature follows SEP-53: Ed25519 over
 * SHA-256("Stellar Signed Message:\n" || M). docs/INTENT_FORMAT.md has the
 * rationale. */
#ifndef WALLET_INTENT_H
#define WALLET_INTENT_H

#include <stdint.h>
#include "platform/bank.h"

#define INTENT_VERSION        1
#define INTENT_NET_TESTNET    1
#define INTENT_ACT_PAYMENT    1
#define INTENT_ASSET_NATIVE   0
#define INTENT_RECIPIENT_MAX  32
#define INTENT_MAX_LEN        (53 + INTENT_RECIPIENT_MAX)
#define INTENT_DOMAIN         "star-key:payment-intent:v1"

typedef struct {
    uint8_t network;
    uint8_t action;
    uint8_t pk[32];
    uint8_t recipient_len;
    char recipient[INTENT_RECIPIENT_MAX];
    uint8_t asset;
    uint64_t amount;      /* stroops */
    uint32_t nonce;
    uint32_t expires;     /* Unix seconds UTC */
} intent_t;

/* All pointers: WRAM or bank 0. */

/* Writes the encoding; returns its length, 0 if a field is out of range. */
uint8_t intent_encode(uint8_t *out, const intent_t *it) BANKED;

/* SHA-256 of the network passphrase; 0 for an unknown network. */
uint8_t intent_network_id(uint8_t id[32], uint8_t network) BANKED;

/* The 32-byte SEP-53 hash of M for an encoding of n bytes. */
void intent_sep53_hash(uint8_t h[32], const uint8_t *enc, uint8_t n, const uint8_t netid[32]) BANKED;

/* "25.0000000" (no unit) and "2028-01-01 00:00Z". */
void intent_amount_str(char *out, uint64_t stroops) BANKED;
void intent_date_str(char *out, uint32_t t) BANKED;

#endif
