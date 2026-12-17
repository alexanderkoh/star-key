/* Jam's phrases: what a player plays between two rests, and whether it was
 * played before in this game.
 *
 * A phrase is its notes (which button, and whether B raised it an octave) and
 * the rhythm of their starts, counted in eighths of a beat. The same notes in
 * another rhythm are another phrase; the same rhythm a few frames looser is
 * the same phrase. How long a note is held does not count.
 *
 * A phrase ends after PH_REST frames with no note button held, or at its
 * PH_MAX_NOTES-th note. Phrases are remembered as 16-bit hashes, so about one
 * game in a hundred may call a new phrase heard. Pure logic: the host test
 * builds it too (tests/host/test_phrase.c). */
#ifndef APP_PHRASE_H
#define APP_PHRASE_H

#include <stdint.h>
#include "platform/bank.h"

#define PH_EIGHTH     15u                  /* frames an eighth: 119.5 beats a minute */
#define PH_REST       (3u * PH_EIGHTH)     /* frames of silence that end a phrase */
#define PH_MIN_NOTES  2                    /* shorter phrases neither score nor count */
#define PH_MAX_NOTES  16
#define PH_STORE      64                   /* phrases remembered; later new ones still score */
#define PH_GLYPH      6                    /* notes kept for the phrase book's picture */

enum { PH_NONE = 0, PH_NEW, PH_HEARD, PH_SHORT };

typedef struct {
    uint8_t notes;              /* in the phrase that just ended */
    uint8_t glyph[PH_GLYPH];    /* its first notes: lane 0..4, plus 8 if an octave up; 0xFF none */
} ph_result;
extern ph_result ph_res;

void ph_reset(void) BANKED;
/* A note starts at `frame`: lane 0..4 (Down, Left, Right, Up, A), high 1 if an octave up. */
void ph_note(uint16_t frame, uint8_t lane, uint8_t high) BANKED;
/* Once a frame, after that frame's notes; held is 1 while any note button is
 * down. Returns PH_NONE, or how the phrase that just ended counts (ph_res). */
uint8_t ph_tick(uint16_t frame, uint8_t held) BANKED;
/* Ends the phrase in progress, if any, as ph_tick would. */
uint8_t ph_flush(void) BANKED;

#endif
