/* Entropy experiment: the timing of button transitions, read from the
 * console timer. A diagnostic of the input as a possible entropy source, not
 * an entropy source: nothing here feeds a key, and no entropy figure is
 * shown, because none is measured. */
#ifndef APP_ENTROPY_H
#define APP_ENTROPY_H

#include <stdint.h>
#include "platform/bank.h"

#define ENTROPY_EVENTS 120   /* transitions per session */
#define ENTROPY_PAGE    60   /* deltas per export QR */

/* harness: 1 collects from the harness's scripted presses, shows the
 * statistics and returns without waiting for keys. */
void entropy_screen(uint8_t harness) BANKED;

#endif
