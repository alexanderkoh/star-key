/* QR export screens, see export.h. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <string.h>
#include "platform/gbc.h"
#include "ui/ui.h"
#include "qr/qr.h"
#include "qr/base45.h"
#include "platform/wram.h"
#include "export.h"

#define PREFIX     "SKEY:"
#define PREFIX_LEN 5
#define FRAME_MAX  160

#define TEXT_MAX   (PREFIX_LEN + BASE45_LEN(FRAME_MAX))

/* The callers fill frame in fixed memory; the text, the encoder and the
 * drawing are in work RAM bank 2 (platform/wram.h), where show_section runs. */
static uint8_t frame[FRAME_MAX];
#if defined(__SDCC)
_Static_assert(WRAM_EXPORT + TEXT_MAX <= WRAM_DATA_END, "export text past the bank data");
#define text ((char *)WRAM_EXPORT)
#else
static char text[TEXT_MAX];
#endif
static uint16_t frame_len;      /* frame bytes; 0: frame holds a text */
static const char *frame_title; /* a literal, in this bank */
static uint8_t frame_quiet;
/* What Start does while this code is up, for a reader that can act on it (the
 * page's wallet, docs/PAY.md); a literal in this bank, or 0. The console
 * itself does nothing on Start here. */
static const char *frame_hint;

/* Encodes `text` and draws it. Unless `quiet`, the mailbox gets the text,
 * the QR facts (scratch[0..5]: version, size, scale, ecc, mask, margin) and
 * the encode and draw times (ticks[2], ticks[3]). */
static void show_text(const char *title, uint8_t quiet) {
    uint32_t t0;
    uint16_t len = strlen(text);
    if (!quiet) {
        mb.msg_len = len;
        memcpy(mb.msg, text, len > sizeof mb.msg ? sizeof mb.msg : len);
    }

    t0 = plat_ticks();
    qr_encode_text(text);
    if (!quiet) mb.ticks[2] = plat_ticks() - t0;
    ui_begin();
    ui_text(2, 0, title, UI_P_TEXT);
    t0 = plat_ticks();
    qr_draw();
    if (!quiet) {
        mb.ticks[3] = plat_ticks() - t0;
        memcpy(mb.scratch, &qr_info, sizeof qr_info);
    }

    ui_at(2, 17);   /* columns 2 to 17, the code's: never 19, so no scroll */
    if (!qr_info.version) { ui_puts("QR does not fit"); return; }
    if (frame_hint) {
        /* The hint takes the place of the code's facts; Back moves right. */
        ui_text(1, 17, frame_hint, UI_P_TEXT);
        ui_tile(14, 17, UI_T_B, UI_P_TEXT);
        ui_text(15, 17, "Back", UI_P_TEXT);
        return;
    }
    ui_putc('V'); ui_dec(qr_info.version);
    ui_putc('-'); ui_putc("LMQH"[qr_info.ecc]);
    ui_puts(" x"); ui_dec(qr_info.scale);
    ui_attr(2, 17, 8, UI_P_DIM);
    ui_tile(12, 17, UI_T_B, UI_P_TEXT);
    ui_text(14, 17, "Back", UI_P_TEXT);
}

static void show_section(void) {
    if (frame_len) {
        memcpy(text, PREFIX, PREFIX_LEN);
        base45_encode(text + PREFIX_LEN, frame, frame_len);
    } else {
        strcpy(text, (const char *)frame);
    }
    show_text(frame_title, frame_quiet);
}

static void show_frame(uint16_t n, const char *title, const char *hint, uint8_t quiet) {
    frame_len = n;
    frame_title = title;
    frame_hint = hint;
    frame_quiet = quiet;
    plat_wram_call(WRAM_QR_BANK, show_section);
}

void export_rfc_sig_qr(uint8_t vi) BANKED {
    frame[0] = FRAME_RFC_SIG;
    frame[1] = vi;
    memcpy(frame + 2, mb.pk, 32);
    memcpy(frame + 34, mb.sig, 64);
    show_frame(98, "RFC 8032 signature", 0, 0);
}

void export_intent_qr(const uint8_t *enc, uint8_t n, const uint8_t sig[64]) BANKED {
    frame[0] = FRAME_INTENT;
    memcpy(frame + 1, enc, n);
    memcpy(frame + 1 + n, sig, 64);
    show_frame(1 + n + 64, "Signed intent", "START pay", 0);
}

void export_address_qr(const char *addr) BANKED {
    strcpy((char *)frame, addr);   /* 56 characters */
    show_frame(0, "Account address", "START wallet", 0);
}

#ifdef EXPERIMENTAL_EXPORT
void export_entropy_qr(const uint8_t *body, uint8_t n) BANKED {
    frame[0] = FRAME_ENTROPY;
    memcpy(frame + 1, body, n);
    show_frame(1 + n, "Raw samples (exp.)", 0, 1);   /* keeps the mailbox samples */
}
#endif
