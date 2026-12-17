/* Entropy experiment, see entropy.h.
 *
 * Every change of the joypad state (press, release, bounce) is timestamped
 * with plat_ticks(): 256 T-cycles a tick, 30.5 us at double speed. The lab
 * switches to double speed itself and gives the speed back on leaving, so a
 * tick is always 30.5 us here, on screen and in tools/entropy/analyze.py.
 * The sample is the delta between consecutive transitions, capped at 65535.
 * The polling loop takes a few ticks, which bounds the resolution.
 *
 * Raw deltas leave the console only from the experimental build
 * (EXPERIMENTAL_EXPORT): as QR pages and through the harness mailbox. The
 * default build shows statistics only. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <string.h>
#include "platform/gbc.h"
#include "ui/ui.h"
#include "entropy.h"
#ifdef EXPERIMENTAL_EXPORT
#include "export.h"
#endif

static uint16_t delta[ENTROPY_EVENTS];
static uint8_t nev, session;
static uint8_t seen[32];         /* low bytes seen, as a bitmap */
static uint8_t nib[16];          /* low-nibble histogram */

static void show_count(void) {   /* fixed width: nnn of 120 */
    ui_at(8, 3);
    if (nev < 100) ui_putc(' ');
    if (nev < 10) ui_putc(' ');
    ui_dec(nev);
}

static void collect(void) {
    uint8_t last, k;
    uint32_t t, t0;
    /* Start with every button up, so the release of the press that opened
     * this screen is not counted as a sample. */
    while (joypad()) wait_vbl_done();
    last = 0;
    t0 = plat_ticks();
    session = (uint8_t)t0;
    nev = 0;
    ui_text(1, 3, "Events", UI_P_DIM);
    ui_at(8, 3); ui_puts("  0 of "); ui_dec(ENTROPY_EVENTS);
    while (nev < ENTROPY_EVENTS) {
        k = joypad();
        if (k == last) continue;
        t = plat_ticks();
        delta[nev++] = (t - t0) > 0xFFFFUL ? 0xFFFF : (uint16_t)(t - t0);
        t0 = t;
        last = k;
        show_count();
        if ((k & (J_START | J_SELECT)) == (J_START | J_SELECT)) break;
    }
}

static void stats(void) {
    uint8_t i, distinct = 0;
    uint16_t lo = 0xFFFF, hi = 0;
    memset(seen, 0, sizeof seen);
    memset(nib, 0, sizeof nib);
    for (i = 0; i < nev; i++) {
        uint16_t d = delta[i];
        uint8_t b = (uint8_t)d;
        if (d < lo) lo = d;
        if (d > hi) hi = d;
        if (!(seen[b >> 3] & (1 << (b & 7)))) { seen[b >> 3] |= (uint8_t)(1 << (b & 7)); distinct++; }
        nib[b & 15]++;
    }
    mb.ticks[0] = nev;
    mb.ticks[1] = nev ? lo : 0;
    mb.ticks[2] = hi;
    mb.ticks[3] = distinct;
    mb.ticks[4] = plat_double;   /* the speed the samples were taken at */
    memcpy(mb.scratch, nib, 16);
#ifdef EXPERIMENTAL_EXPORT
    mb.msg_len = nev * 2;   /* raw deltas, little-endian: experimental build only */
    memcpy(mb.msg, delta, nev * 2);
#else
    mb.msg_len = 0;
#endif

    ui_text(1, 5, "Gaps, 30.5us ticks", UI_P_DIM);
    ui_at(1, 6); ui_puts("min "); ui_dec(nev ? lo : 0); ui_puts("  max "); ui_dec(hi);
    ui_at(1, 7); ui_puts("low bytes seen "); ui_dec(distinct);
    ui_text(1, 8, "Low 4 bits, counts", UI_P_DIM);
    for (i = 0; i < 16; i++) {
        ui_at(1 + (i & 3) * 5, 9 + (i >> 2));
        ui_putc("0123456789ABCDEF"[i]); ui_putc(':'); ui_dec(nib[i]);
    }
    ui_text(1, 14, "Raw stats, not an\nentropy estimate.", UI_P_DIM);
}

#ifdef EXPERIMENTAL_EXPORT
/* Page p as frame 0x03: session, page, pages, count, deltas (u16 BE). */
static void export_page(uint8_t p) {
    static uint8_t f[4 + 2 * ENTROPY_PAGE];
    uint8_t pages = (nev + ENTROPY_PAGE - 1) / ENTROPY_PAGE, i, n;
    if (!pages) return;
    n = nev - p * ENTROPY_PAGE;
    if (n > ENTROPY_PAGE) n = ENTROPY_PAGE;
    f[0] = session; f[1] = p; f[2] = pages; f[3] = n;
    for (i = 0; i < n; i++) {
        f[4 + 2 * i] = (uint8_t)(delta[p * ENTROPY_PAGE + i] >> 8);
        f[5 + 2 * i] = (uint8_t)delta[p * ENTROPY_PAGE + i];
    }
    export_entropy_qr(f, 4 + 2 * n);
}
#endif

static uint8_t wait_released_then_key(void) {
    uint8_t k;
    ui_show();
    while (joypad()) { wait_vbl_done(); if (mb.cmd) return J_B; }
    ui_poll_key();
    for (;;) {
        wait_vbl_done();
        if (mb.cmd) return J_B;
        k = ui_poll_key();
        if (k) return k;
    }
}

static void lab(uint8_t harness) {
    uint8_t k;
    for (;;) {
#ifdef EXPERIMENTAL_EXPORT
        ui_frame("Entropy lab", "EXP");
#else
        ui_frame("Entropy lab", 0);
#endif
        ui_text(1, 2, "Press any buttons.", UI_P_TEXT);
        ui_text(1, 4, "Start+Select: stop", UI_P_DIM);
        ui_show();
        collect();
        ui_line(4, "");
        stats();
        if (harness) {
#ifdef EXPERIMENTAL_EXPORT
            export_page(0);   /* lets the harness check the QR route too */
#endif
            return;
        }
#ifdef EXPERIMENTAL_EXPORT
        ui_text(1, 16, "Select: data as QR", UI_P_DIM);
        ui_footer("Again", "Back", 0);
#else
        ui_footer("Again", "Back", 0);
#endif
        k = wait_released_then_key();
        if (k & J_A) continue;
#ifdef EXPERIMENTAL_EXPORT
        if (k & J_SELECT) {
            uint8_t p = 0, pages = (nev + ENTROPY_PAGE - 1) / ENTROPY_PAGE;
            for (;;) {   /* LEFT/RIGHT pages, B back */
                export_page(p);
                k = wait_released_then_key();
                if ((k & J_RIGHT) && p + 1 < pages) p++;
                else if ((k & J_LEFT) && p) p--;
                else if (k & J_B) return;
            }
        }
#endif
        return;
    }
}

void entropy_screen(uint8_t harness) BANKED {
    uint8_t was = plat_double;
    plat_set_double(1);
    lab(harness);
    plat_set_double(was);
}
