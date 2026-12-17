/* The wallet demo screens. The only key is the public RFC 8032 TEST 1 key:
 * nothing secret is generated, stored or shown. */
#ifndef APP_WALLET_H
#define APP_WALLET_H

#include <stdint.h>
#include "platform/bank.h"

/* Each screen returns once the user leaves it. harness: 2 cancels the
 * intent at its review (the nonce test); 1 skips every key
 * wait, goes straight to the QR and returns with it on screen. */
void wallet_account_screen(uint8_t harness) BANKED;
void wallet_intent_screen(uint8_t harness) BANKED;
/* Receive: the address as a QR, until A or B. */
void wallet_receive_screen(void) BANKED;

/* The account's public key: wallet_key derives it from the seed unless it
 * was derived this power-on (text on `row`, a progress bar on the next);
 * wallet_set_pk takes the account record's copy for Home's short address
 * until then (public; the seed is always the test seed in ROM). A record
 * copy that differs from the derived key is mended, with a warning; wallet_copy_pk copies it out (out: WRAM). wallet_put_short prints
 * GDLVVG..VHUR, nothing while the key is unknown. */
void wallet_key(uint8_t row) BANKED;
void wallet_set_pk(const uint8_t *p) BANKED;
void wallet_copy_pk(uint8_t *out) BANKED;
void wallet_put_short(uint8_t x, uint8_t y, uint8_t pal) BANKED;

#endif
