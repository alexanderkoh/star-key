/* Making the account: the character creator (one part a step: hair, face,
 * top, legs, shoes), a note on the key, then the key itself. The key is the
 * public RFC 8032 test key in every build:
 * the account is a look and that key's public half, kept in cartridge RAM
 * (look.h). */
#ifndef APP_ACCOUNT_H
#define APP_ACCOUNT_H

#include <stdint.h>
#include "platform/bank.h"

/* At power-on, after the title: loads the account; with none, and the
 * setup never left, starts it. Returns at once if the harness has a
 * command waiting. */
void account_boot(void) BANKED;

/* ACC_NEW makes an account (B on the first step leaves; at power-on that
 * is remembered, so Home offers it instead). ACC_EDIT changes the look of
 * the one there is. Returns 1 when something was saved. */
enum { ACC_NEW, ACC_EDIT };
uint8_t account_setup(uint8_t mode) BANKED;

/* The harness's CMD_PROFILE: the look from mailbox scratch[0..9] (each
 * taken modulo its count), the account made and saved without a key wait,
 * then the creator drawn at step mb.vector (0 to 4) and left on screen;
 * mb.vector 5 shows the small character alone, top left at (72, 40);
 * mb.vector 6 only reads the record again as at power-on (account_boot),
 * for the test of a saved key that is not the seed's. */
void account_harness(void) BANKED;

#endif
