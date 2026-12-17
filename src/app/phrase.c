/* Jam's phrases, see phrase.h. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include "phrase.h"

ph_result ph_res;

static uint16_t store[PH_STORE];
static uint8_t n_store, len;
static uint8_t cur[PH_GLYPH];
static uint32_t h;
static uint16_t last_onset, last_held;

#define FNV_BASIS 2166136261UL
#define FNV_PRIME 16777619UL

void ph_reset(void) BANKED {
    n_store = 0;
    len = 0;
    last_held = 0;
}

void ph_note(uint16_t frame, uint8_t lane, uint8_t high) BANKED {
    uint8_t q = 0, b = (uint8_t)(lane | (high ? 8 : 0));
    if (len) {   /* eighths since the last start, to the nearest, at most 7 */
        uint16_t gap = (uint16_t)(frame - last_onset);
        q = gap >= 7 * PH_EIGHTH ? 7 : (uint8_t)((gap + PH_EIGHTH / 2) / PH_EIGHTH);
    } else {
        h = FNV_BASIS;
    }
    h = (h ^ (uint8_t)(b | (q << 4))) * FNV_PRIME;
    if (len < PH_GLYPH) cur[len] = b;
    len++;
    last_onset = last_held = frame;
}

static uint8_t finish(void) {
    uint16_t k;
    uint8_t i, r;
    ph_res.notes = len;
    for (i = 0; i < PH_GLYPH; i++) ph_res.glyph[i] = i < len ? cur[i] : 0xFF;
    if (len < PH_MIN_NOTES) {
        r = PH_SHORT;
    } else {
        k = (uint16_t)(h ^ (h >> 16));
        r = PH_NEW;
        for (i = 0; i < n_store; i++) {
            if (store[i] == k) { r = PH_HEARD; break; }
        }
        if (r == PH_NEW && n_store < PH_STORE) store[n_store++] = k;
    }
    len = 0;
    return r;
}

uint8_t ph_tick(uint16_t frame, uint8_t held) BANKED {
    if (held) last_held = frame;
    if (!len) return PH_NONE;
    if (len < PH_MAX_NOTES && (uint16_t)(frame - last_held) < PH_REST) return PH_NONE;
    return finish();
}

uint8_t ph_flush(void) BANKED {
    return len ? finish() : PH_NONE;
}
