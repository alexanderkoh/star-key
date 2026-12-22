/* Account and payment intent screens, see wallet.h. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <string.h>
#include "platform/gbc.h"
#include "ui/ui.h"
#include "crypto/ed25519.h"
#include "crypto/ge25519.h"
#include "wallet/strkey.h"
#include "wallet/intent.h"
#include "export.h"
#include "look.h"
#include "account.h"
#include "pay.h"
#include "wallet.h"

/* RFC 8032 section 7.1 TEST 1 secret key. Published: anyone can sign with
 * it, so it can never hold funds. */
static const uint8_t test_seed[32] = {0x9d, 0x61, 0xb1, 0x9d, 0xef, 0xfd, 0x5a, 0x60, 0xba, 0x84, 0x4a, 0xf4, 0x92, 0xec, 0x2c, 0xc4, 0x44, 0x49, 0xc5, 0x69, 0x7b, 0x32, 0x69, 0x19, 0x70, 0x3b, 0xac, 0x03, 0x1c, 0xae, 0x7f, 0x60};

/* The harness's fixed intent: 25 XLM to demo.id on testnet. Every intent,
 * typed or not, is valid until 2028-01-01: the console has no clock. */
#define DEMO_RECIPIENT "demo.id"
#define DEMO_AMOUNT    250000000ULL
#define DEMO_EXPIRES   1830297600UL

static uint8_t seed[32], pk[32], pk_ready, pk_checked;
static char addr[STRKEY_LEN + 1];
static intent_t it;
static uint8_t enc[INTENT_MAX_LEN], netid[32], h[32], sig[64];
static char line[24];

/* harness 1 answers A, 2 answers B (the tests' cancel). */
static uint8_t wait_ab(uint8_t harness) {
    if (harness) return harness == 2 ? J_B : J_A;
    for (;;) {
        uint8_t k;
        wait_vbl_done();
        if (mb.cmd) return J_B;
        k = ui_poll_key();
        if (k & (J_A | J_B)) return k;
    }
}

static void warn(uint8_t y, const char *a, const char *b);

/* While a QR is up: as wait_ab, and shows what its reader says came of it
 * (plat_msg_take). A note goes in the footer, under the code; a result takes
 * the screen, the code with it, until A or B. */
static char msg[MSG_MAX + 1];
static void wait_qr(void) {
    uint8_t k, kind;
    char *body;
    plat_msg_take(msg);   /* one left from an earlier screen is not about this code */
    for (;;) {
        wait_vbl_done();
        if (mb.cmd) return;
        k = ui_poll_key();
        if (k & (J_A | J_B)) return;
        kind = plat_msg_take(msg);
        if (kind == MSG_NOTE) {
            ui_line(17, "");
            ui_text(1, 17, msg, UI_P_TEXT);
        } else if (kind == MSG_RESULT) {
            body = msg;
            while (*body && *body != '\n') body++;
            if (*body) *body++ = 0;
            ui_frame(msg, "TEST");
            ui_text(1, 3, body, UI_P_TEXT);
            ui_footer(0, "Back", 0);
            ui_show();
            ui_sfx(UI_SFX_OK);
        }
    }
}

/* Derives the public key from the seed once per power-on (6.8 s at double
 * speed), before a full address is shown or anything is signed. The account
 * record's copy (wallet_set_pk) only spares Home that wait: if it differs
 * from the derived key, the record is mended and the screen says so. */
static void ensure_key(uint8_t row) {
    uint32_t t0;
    uint8_t wrong;
    mb.ticks[0] = 0;
    memcpy(seed, test_seed, 32);
    if (pk_checked) return;
    memcpy(sig, pk, 32);   /* the record's key, to compare (sig is free here) */
    ui_text(1, row, pk_ready ? "Checking the key..." : "Deriving the key...", UI_P_DIM);
    ui_progress_start(row + 1);
    ge25519_progress = ui_progress;
    t0 = plat_ticks();
    ed25519_pubkey(pk, seed);
    mb.ticks[0] = plat_ticks() - t0;
    ge25519_progress = 0;
    ui_progress_start(0);
    ui_line(row, ""); ui_line(row + 1, "");
    strkey_account(addr, pk);
    wrong = pk_ready && memcmp(sig, pk, 32);
    pk_ready = pk_checked = 1;
    if (!wrong) return;
    prof_save(prof_load(0), pk);   /* the same look and flags, the right key */
    warn(row, "Saved key wrong", "Fixed from seed.");
    ui_footer("OK", 0, 0);   /* the screen's own footer replaces it */
    if (mb.state != MB_RUNNING) wait_ab(0);   /* a harness command reads it and goes on */
    ui_line(row, ""); ui_line(row + 1, "");
}

static void short_addr(void) {   /* GDLVVG..VHUR */
    memcpy(line, addr, 6);
    line[6] = line[7] = '.';
    memcpy(line + 8, addr + STRKEY_LEN - 4, 4);
    line[12] = 0;
}

static void put_addr_short(void) {
    short_addr();
    ui_puts(line);
}

void wallet_key(uint8_t row) BANKED {
    ensure_key(row);
}

void wallet_copy_pk(uint8_t *out) BANKED {
    memcpy(out, pk, 32);
}

void wallet_set_pk(const uint8_t *p) BANKED {
    memcpy(pk, p, 32);
    strkey_account(addr, pk);
    pk_ready = 1;
    pk_checked = 0;
}

void wallet_put_short(uint8_t x, uint8_t y, uint8_t pal) BANKED {
    if (!pk_ready) return;
    short_addr();
    ui_text(x, y, line, pal);
}

/* An amber line with the warning sign, and a grey one under it. */
static void warn(uint8_t y, const char *a, const char *b) {
    ui_attr(1, y, 18, UI_P_BADGE);
    ui_tile(2, y, UI_T_WARN, UI_P_BADGE);
    ui_text(4, y, a, UI_P_BADGE);
    ui_text(4, y + 1, b, UI_P_DIM);
}

/* Waits for A, B or (when `sel`) SELECT. */
static uint8_t wait_abs(uint8_t sel) {
    uint8_t k;
    for (;;) {
        wait_vbl_done();
        if (mb.cmd) return J_B;
        k = ui_poll_key();
        if (k & (J_A | J_B | (sel ? J_SELECT : 0))) return k;
    }
}

/* The character (when the account is made), the address, A for its QR,
 * SELECT to change the look; back here after either. */
void wallet_account_screen(uint8_t harness) BANKED {
    uint8_t made, k;
    for (;;) {
        made = prof_load(0) & PROF_MADE;
        ui_frame("My account", "TEST");
        if (made) look_sprites(8, 16);   /* before ensure_key's bar shows the screen, which loads its colours */
        ensure_key(8);
        memcpy(mb.pk, pk, 32);
        ui_text(4, 2, "Testnet", UI_P_ODD);
        ui_text(4, 3, "Public test key", UI_P_DIM);
        ui_text(1, 7, "Address", UI_P_DIM);
        memcpy(line, addr, 20); line[20] = 0; ui_line(8, line);
        memcpy(line, addr + 20, 20); line[20] = 0; ui_line(9, line);
        ui_line(10, addr + 40);
        warn(12, "Never fund it", "Anyone can sign.");
        if (made) ui_text(1, 15, "Select: change how\nyou look.", UI_P_DIM);
        ui_footer("QR", "Back", 0);
        k = harness ? J_A : wait_abs(made);
        if (k & J_SELECT) { ui_sfx(UI_SFX_OK); account_setup(ACC_EDIT); continue; }
        if (!(k & J_A)) { ui_sfx(UI_SFX_BACK); return; }
        ui_sfx(UI_SFX_OK);
        export_address_qr(addr);
        if (harness) return;
        wait_qr();   /* the QR stays up until A or B */
    }
}

void wallet_receive_screen(void) BANKED {
    if (!pk_checked) {
        ui_frame("Receive", "TEST");
        ensure_key(8);
    }
    export_address_qr(addr);
    wait_qr();
}

/* The amount as signed, its trailing zeros dropped: "20.5", "25". */
static void amount_short(char *out, uint64_t v) {
    char *e;
    intent_amount_str(out, v);
    e = out + strlen(out);
    while (e[-1] == '0') e--;
    if (e[-1] == '.') e--;
    *e = 0;
}

/* Send. harness 0: typed by you on the keyboard, then the review (B goes back to the
 * entry, as it was). 1: the fixed intent, signed; 2: the fixed intent,
 * cancelled at the review; 3: typed by the test, then signed. */
void wallet_intent_screen(uint8_t harness) BANKED {
    uint32_t t0;
    uint8_t n, k, be[8];
    uint8_t demo = harness == 1 || harness == 2;
    ui_frame("Send", "TEST");
    ensure_key(2);
    pay_reset();

    for (;;) {
        if (!demo && !pay_entry()) return;
        memset(&it, 0, sizeof it);
        it.network = INTENT_NET_TESTNET;
        it.action = INTENT_ACT_PAYMENT;
        memcpy(it.pk, pk, 32);
        it.asset = INTENT_ASSET_NATIVE;
        it.expires = DEMO_EXPIRES;
        it.nonce = plat_nonce_peek();      /* taken only on Sign, below */
        if (demo) {
            it.recipient_len = sizeof DEMO_RECIPIENT - 1;
            memcpy(it.recipient, DEMO_RECIPIENT, it.recipient_len);
            it.amount = DEMO_AMOUNT;
        } else {
            it.recipient_len = pay.len;
            memcpy(it.recipient, pay.name, pay.len);
            pay_stroops_be(be);
            for (n = 0; n < 8; n++) it.amount = (it.amount << 8) | be[n];
        }

        /* The review spells back what will be signed, from the intent itself. */
        ui_frame("Send", "TEST");
        ui_text(1, 2, "Check, then sign.", UI_P_TEXT);
        ui_text(1, 4, "To", UI_P_DIM);
        memcpy(line, it.recipient, it.recipient_len);
        line[it.recipient_len] = 0;
        ui_text(1, 5, line, UI_P_TEXT);
        /* In words, which book the name is looked up in: a public name
         * anyone can register, or a contact you saved. */
        n = pay_kind(it.recipient, it.recipient_len);
        ui_text(1, 6, n == PAY_KIND_MY ? "Your own contact" : n == PAY_KIND_ID ? "A public name" : "Unknown kind",
                n ? UI_P_ICON : UI_P_BADGE);
        ui_text(1, 8, "Amount", UI_P_DIM);
        amount_short(line, it.amount);
        ui_text(1, 9, line, UI_P_TEXT);
        ui_text((uint8_t)(2 + strlen(line)), 9, "XLM", UI_P_TEXT);
        ui_text(1, 11, "From\nNo.\nUntil", UI_P_DIM);
        ui_at(7, 11); put_addr_short();
        ui_at(7, 12); ui_dec(it.nonce);
        intent_date_str(line, it.expires);              /* "2028-01-01 00:00Z" */
        line[10] = 0;
        ui_at(7, 13); ui_puts(line);
        warn(15, "Public test key", "RFC 8032 test 1.");
        ui_footer("Sign", demo ? "Cancel" : "Back", 0);
        ui_show();   /* signing happens under this screen, the harness's too */
        k = wait_ab(harness == 3 ? 1 : harness);
        if (k & J_A) break;
        ui_sfx(UI_SFX_BACK);
        if (demo) return;
    }
    /* Taken now, before the signature exists: a signed intent can always be
     * seen, so its nonce is never used again. Nothing else takes one between
     * the review and here, so it is the one shown. */
    it.nonce = plat_nonce_next();

    ui_footer(0, 0, 0);
    ui_line(15, ""); ui_line(16, "");
    ui_text(1, 15, "Signing (SEP-53)...", UI_P_DIM);
    t0 = plat_ticks();
    intent_network_id(netid, it.network);
    n = intent_encode(enc, &it);
    intent_sep53_hash(h, enc, n, netid);
    mb.ticks[4] = plat_ticks() - t0;
    ui_progress_start(16);
    ge25519_progress = ui_progress;
    t0 = plat_ticks();
    ed25519_sign(sig, h, 32, seed, pk);
    mb.ticks[1] = plat_ticks() - t0;
    ge25519_progress = 0;
    ui_progress_start(0);
    mb.ticks[5] = it.nonce;
    memcpy(mb.pk, pk, 32);
    memcpy(mb.sig, sig, 64);
    memcpy(mb.hash, h, 32);
    export_intent_qr(enc, n, sig);
    if (!harness) wait_qr();   /* the QR stays up until A or B */
}
