/* The cartridge game's sound: a looping song in one of three moods, and the
 * game's sounds played along in its chord. Its own bank (see cart_sound.c). */
#ifndef APP_CART_SOUND_H
#define APP_CART_SOUND_H

#include <stdint.h>
#include "platform/bank.h"

#define CART_MOODS 3   /* 0 music box, 1 waltz, 2 heartbeat */

/* Requests for cart_sound_frame, any of them at once. */
#define CS_BREAK 1     /* a break: the chain's tone, plucked */
#define CS_HIT   2
#define CS_FIRE  4
#define CS_HISS  8     /* a word */

/* Switches the chip on and starts the song from its first bar. */
void cart_sound_on(uint8_t mood) BANKED;
void cart_sound_off(void) BANKED;
/* Every frame: the requests in q (note: the chain at a break), then the
 * music's step and wobble. chain speeds the wobble, swap drops the key a
 * semitone, spin runs the melody backwards, fast quickens it. */
void cart_sound_frame(uint8_t q, uint8_t note, uint8_t chain, uint8_t swap, uint8_t spin, uint8_t fast) BANKED;

#endif
