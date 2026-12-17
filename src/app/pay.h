/* Typing a payment in on an on-screen keyboard: the recipient's name, then
 * the amount.
 *
 * The D-pad moves over the keys, A types the one under the cursor, B
 * deletes the last character (with nothing left in the amount it goes back
 * to the name; with no name it leaves). START, or the OK key, goes on: from
 * the name to the amount, from the amount to the review.
 *
 * A name ends in .id, a public name anyone can register, or .my, a
 * contact in your own address book; the .id and .my keys type the ending in
 * one press, and the name is refused without one. In the amount only digits
 * and one point are taken.
 *
 * The review spells back what is signed: that is the check against a
 * phone that shows a different payment from the one you meant. */
#ifndef APP_PAY_H
#define APP_PAY_H

#include <stdint.h>
#include "platform/bank.h"

#define PAY_NAME_MAX  18   /* one row, with the cursor after it */
#define PAY_WHOLE_MAX 9    /* whole XLM: up to 999,999,999 */
#define PAY_FRAC_MAX  7    /* decimals: a stroop is 0.0000001 XLM */
#define PAY_AMT_MAX   (PAY_WHOLE_MAX + 1 + PAY_FRAC_MAX)

enum { PAY_NAME, PAY_AMOUNT };

typedef struct {
    char name[PAY_NAME_MAX];       /* a-z 0-9 . - _; no terminator */
    uint8_t len;
    char amt[PAY_AMT_MAX];         /* digits and at most one '.'; no terminator */
    uint8_t na;
    uint8_t field;                 /* PAY_NAME or PAY_AMOUNT */
    uint8_t r, c;                  /* the key under the cursor: row 0-4, column 0-9 */
} pay_t;

extern pay_t pay;                  /* work RAM: any bank may read it */

enum { PAY_KIND_NONE, PAY_KIND_ID, PAY_KIND_MY };

/* Which kind of name the n characters at s are, by their ending: .id, .my,
 * or neither. s in work RAM. */
uint8_t pay_kind(const char *s, uint8_t n) BANKED;

/* Empties the entry, for a new payment. */
void pay_reset(void) BANKED;

/* Runs the keyboard from where it stands (after pay_reset, or kept when
 * the review sends you back). Returns 1 once the amount is confirmed and
 * above zero, 0 when B is pressed with no name, or when a harness command
 * arrives. */
uint8_t pay_entry(void) BANKED;

/* The amount in stroops, from the characters typed: 8 bytes, big-endian,
 * as the intent encodes it (SDCC's 64-bit arithmetic is avoided). */
void pay_stroops_be(uint8_t out[8]) BANKED;

#endif
