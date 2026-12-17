/* The cartridge: the second game. An abstract shooter in a rippling tunnel, where the haunted thing is
 * the cartridge itself. Like Jam it records the statistics of button timing,
 * and nothing here feeds a key. */
#ifndef APP_CART_H
#define APP_CART_H

#include <stdint.h>
#include "platform/bank.h"

/* mode: CART_MENU from the menu (greeting and warning, runs, end screen);
 * CART_FOUND the same, after Jam's takeover, which marks it found;
 * CART_HARNESS plays under the harness's presses, saves the record, reports
 * to the mailbox and returns. mb.vector bit 0: calm mode; bit 1: a whole
 * minute instead of CART_HARNESS_FRAMES; bits 2-3: the music (0 music box,
 * 1 waltz, 2 heartbeat). Outside the harness each run plays the next one. */
enum { CART_MENU, CART_HARNESS, CART_FOUND };
#define CART_HARNESS_FRAMES 1200
void cart_screen(uint8_t mode) BANKED;

/* The Play folder: Jam or the cartridge, until B. */
void games_screen(void) BANKED;

/* Measures the line interrupt's cost: free CPU per frame with no ripple,
 * then with a scroll change every 8, 4, 2 and 1 lines, then every 4 lines
 * with the prism's colours. Mailbox ticks[0..5]: loop iterations in
 * CART_PROBE_FRAMES frames at double speed. */
#define CART_PROBE_FRAMES 16
void cart_probe(void) BANKED;

/* The prism (cart_prism.c, in bank 0 for the line interrupt): points the
 * tunnel's band colours at phases `ring` and `dark` (0..CART_PRISM_N - 1)
 * of the generated tables, cart_prism.h. */
void cart_prism_point(uint8_t ring, uint8_t dark);

#endif
