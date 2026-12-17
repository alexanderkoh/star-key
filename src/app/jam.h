/* Jam: a music toy, the first game. Sound
 * from Pocket Synth's engine (src/sound). It records the same statistics of
 * button timing as the entropy lab, and like the lab nothing here feeds a
 * key. */
#ifndef APP_JAM_H
#define APP_JAM_H

#include <stdint.h>
#include "platform/bank.h"

/* harness: 1 plays for JAM_HARNESS_FRAMES under the harness's scripted
 * presses, reports to the mailbox and returns without waiting for keys. */
#define JAM_HARNESS_FRAMES 600
void jam_screen(uint8_t harness) BANKED;

#endif
