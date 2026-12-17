/* The title screen, Home and the Tools folder, see menus.h. Banked: their words
 * and tables stay out of bank 0, and ui_menu (bank 0) reads them while
 * this bank is mapped. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include "platform/gbc.h"
#include "ui/ui.h"
#include "look.h"
#include "wallet.h"
#include "menus.h"

#ifdef EXPERIMENTAL_EXPORT
#define BADGE "EXP"
#else
#define BADGE 0
#endif

/* ---- Home -------------------------------------------------------------------
 * The account first, as a card four rows tall with the character in it,
 * then what to do with it, then the two folders. Without an account the
 * card offers to make one, and Send and Receive wait for it. */
static const uint8_t home_made[5] = { H_ACCOUNT, H_SEND, H_RECEIVE, H_PLAY, H_TOOLS };
static const uint8_t home_new[3] = { H_CREATE, H_PLAY, H_TOOLS };
static const uint8_t rows_made[5] = { 2, 7, 8, 10, 11 };
static const uint8_t rows_new[3] = { 2, 7, 8 };
static const char *const home_hint[6] = {
    "Your look, address\nand its QR.",
    "Sign a test payment\nand show it as QR.",
    "Your address as QR,\nfor others to scan.",
    "Jam and the\ncartridge.",
    "Self-tests and the\nentropy lab.",
    "Pick how you look.\nIt takes a minute.",
};

static void home_item(uint8_t code, uint8_t y, uint8_t on) {
    uint8_t p = on ? UI_P_SEL : UI_P_TEXT, i;
    if (code == H_ACCOUNT || code == H_CREATE) {
        for (i = 0; i < 4; i++) ui_attr(0, (uint8_t)(y + i), 20, p);
        if (code == H_ACCOUNT) {
            ui_text(4, 3, "My account", p);
            wallet_put_short(4, 4, on ? UI_P_SEL : UI_P_DIM);
        } else {
            ui_tile(1, 3, UI_T_PLUS, on ? p : UI_P_ICON);
            ui_text(4, 3, "Create account", p);
            ui_text(4, 4, "Pick your look", on ? p : UI_P_DIM);
        }
    } else {
        ui_attr(0, y, 20, p);
        ui_tile(1, y, code == H_SEND ? UI_T_SEND : code == H_RECEIVE ? UI_T_KEY : code == H_PLAY ? UI_T_PAD : UI_T_CHIP,
                on ? p : UI_P_ICON);
        ui_text(3, y, code == H_SEND ? "Send" : code == H_RECEIVE ? "Receive" : code == H_PLAY ? "Play" : "Tools", p);
        if (code == H_PLAY || code == H_TOOLS) ui_tile(18, y, UI_T_CHEV, on ? p : UI_P_ICON);
    }
    if (on) {
        ui_line(15, ""); ui_line(16, "");
        ui_text(1, 15, home_hint[code], UI_P_DIM);
    }
}

uint8_t home_menu(uint8_t *sel) BANKED {
    uint8_t made = prof_load(0) & PROF_MADE, n = made ? 5 : 3, i, k, s = *sel;
    const uint8_t *codes = made ? home_made : home_new, *rows = made ? rows_made : rows_new;
    if (s >= n) s = 0;
    ui_frame("Star Key", BADGE);
    if (made) look_sprites(8, 16);
    for (i = 0; i < n; i++) home_item(codes[i], rows[i], i == s);
    ui_footer("Open", 0, "Testnet");
    for (;;) {
        k = ui_wait_key();
        if (!k) { *sel = s; return 0xFE; }
        if (k & (J_UP | J_DOWN)) {
            home_item(codes[s], rows[s], 0);
            if (k & J_UP) s = s ? s - 1 : n - 1;
            else s = (uint8_t)(s + 1 == n ? 0 : s + 1);
            home_item(codes[s], rows[s], 1);
            ui_sfx(UI_SFX_MOVE);
        } else if (k & J_A) {
            ui_sfx(UI_SFX_OK);
            ui_fade_out();
            *sel = s;
            return codes[s];
        }
    }
}

/* ---- Tools ------------------------------------------------------------------- */

static const ui_item_t tools_rows[] = {
    { UI_HEAD, "CHECKS", 0 },
    { UI_T_CHECK, "Crypto tests", "Ed25519 against the\nRFC 8032 vectors." },
    { UI_T_HASH, "SHA-2 tests", "SHA-256 and SHA-512\nchecked and timed." },
    { UI_T_CHIP, "Hardware info", "The CPU, its clock\nand the buttons." },
    { UI_GAP, 0, 0 },
    { UI_HEAD, "LAB", 0 },
    { UI_T_DICE, "Entropy lab", "Time your presses.\nRaw statistics only" },
};
static const ui_menu_t tools = {
    "Tools", BADGE, tools_rows, sizeof tools_rows / sizeof tools_rows[0], 0, "Open", "Back", 0, 0xFF
};

uint8_t tools_menu(uint8_t sel) BANKED {
    return ui_menu(&tools, sel);
}

/* Shown once at power-on, until START or A (or a harness command). "Press
 * START" turns grey and back once every 1.3 s: far below any flash rate. */
void title_screen(void) BANKED {
    uint8_t k, f = 0;
    ui_begin();
    ui_tile(9, 2, UI_T_STAR, UI_P_ICON);
    ui_tile(10, 2, UI_T_STAR + 1, UI_P_ICON);
    ui_tile(9, 3, UI_T_STAR + 2, UI_P_ICON);
    ui_tile(10, 3, UI_T_STAR + 3, UI_P_ICON);
    ui_text(6, 5, "STAR KEY", UI_P_TEXT);
    ui_text(1, 7, "Ed25519 signing on\nan 8-bit console.", UI_P_DIM);
    ui_attr(1, 10, 18, UI_P_BADGE);
    ui_tile(2, 10, UI_T_WARN, UI_P_BADGE);
    ui_text(4, 10, "TEST KEYS ONLY", UI_P_BADGE);
    ui_text(4, 11, "Never fund them.", UI_P_DIM);
#ifdef EXPERIMENTAL_EXPORT
    ui_text(1, 13, "Raw data export: on", UI_P_DIM);
#endif
    ui_text(4, 15, "Press  START", UI_P_TEXT);
    ui_text(1, 17, "Research prototype", UI_P_DIM);
    for (;;) {
        wait_vbl_done();
        if (mb.cmd) return;
        k = ui_poll_key();
        if (k & (J_START | J_A)) { ui_sfx(UI_SFX_OK); return; }
        if (!(++f & 63)) ui_attr(4, 15, 12, (f & 64) ? UI_P_DIM : UI_P_TEXT);
    }
}
