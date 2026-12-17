/* Star Key: native Ed25519 signing on the Game Boy Color, its screens and its test harness. */
#include <gb/gb.h>
#include <stdint.h>
#include "platform/gbc.h"
#include "ui/ui.h"
#include "selftest.h"
#include "app/export.h"
#include "app/wallet.h"
#include "app/entropy.h"
#include "app/jam.h"
#include "app/cart.h"
#include "app/menus.h"
#include "app/splash.h"
#include "app/account.h"
#include "sound/sound.h"

/* Harness commands (mb.cmd). */
enum { CMD_NONE = 0, CMD_CALIBRATE = 1, CMD_VECTOR = 2, CMD_SHA = 3, CMD_INTENT = 4, CMD_QR_SIG = 5,
       CMD_BENCH = 6, CMD_ACCOUNT = 7, CMD_ENTROPY = 8, CMD_SPEED = 9, CMD_SOUND = 10, CMD_JAM = 11,
       CMD_RIPPLE = 12, CMD_CART = 13, CMD_PROFILE = 14, CMD_CROSS = 15, CMD_KDF = 16 };

static void wait_back(void) {
    for (;;) {
        wait_vbl_done();
        if ((ui_poll_key() & (J_B | J_A)) || mb.cmd) return;
    }
}

/* Count timer ticks across `frames` VBlanks at the current speed. */
static uint32_t measure_frames(uint8_t frames) {
    uint32_t t0;
    wait_vbl_done();
    t0 = plat_ticks();
    while (frames--) wait_vbl_done();
    return plat_ticks() - t0;
}

/* Measures both speeds, then returns to the speed in use, which the
 * screen's A button toggles for the tests that follow. */
static void run_calibration(uint8_t show) {
    uint8_t was = plat_double;
    plat_set_double(0);
    mb.ticks[0] = measure_frames(60);
    plat_set_double(1);
    mb.ticks[1] = measure_frames(60);
    plat_set_double(was);
    mb.pass_mask = 0;
    /* 60 frames = 1.00456 s: 16459 ticks normal, 32917 double. Allow 1%. */
    if (mb.ticks[0] > 16294UL && mb.ticks[0] < 16624UL) mb.pass_mask |= 1;
    if (mb.ticks[1] > 32588UL && mb.ticks[1] < 33246UL) mb.pass_mask |= 2;
    mb.fail_mask = (uint8_t)(~mb.pass_mask) & 3;
    if (!show) return;
    ui_frame("Hardware info", 0);
    ui_text(1, 2, "CPU", UI_P_DIM); ui_text(11, 2, plat_is_cgb ? "CGB" : "DMG", UI_P_TEXT);
    ui_text(1, 3, "Tests run", UI_P_DIM);
    ui_text(1, 5, "Ticks in 60 frames", UI_P_DIM);
    ui_text(1, 6, "Normal", UI_P_DIM); ui_at(9, 6); ui_dec(mb.ticks[0]); ui_result(15, 6, mb.pass_mask & 1);
    ui_text(1, 7, "Double", UI_P_DIM); ui_at(9, 7); ui_dec(mb.ticks[1]); ui_result(15, 7, (mb.pass_mask >> 1) & 1);
    ui_text(1, 8, "Expect  16459/32917", UI_P_DIM);
    ui_text(1, 10, "Buttons", UI_P_DIM);
    ui_text(1, 12, "Hold a button and\nwatch it appear.", UI_P_DIM);
    ui_footer("Speed", "Back", 0);
    for (;;) {
        uint8_t k = joypad(), p;
        ui_at(11, 3); ui_puts(plat_double ? "double" : "normal");
        ui_at(9, 10);
        ui_puts(k & J_A ? "A" : "-"); ui_puts(k & J_B ? "B" : "-");
        ui_puts(k & J_SELECT ? "S" : "-"); ui_puts(k & J_START ? "T" : "-");
        ui_puts(k & J_UP ? "U" : "-"); ui_puts(k & J_DOWN ? "D" : "-");
        ui_puts(k & J_LEFT ? "L" : "-"); ui_puts(k & J_RIGHT ? "R" : "-");
        wait_vbl_done();
        p = ui_poll_key();
        if (p & J_A) plat_set_double(!plat_double);
        if ((p & J_B) || mb.cmd) return;
    }
}

/* Replays sound scenario mb.vector: hash, write count, console ticks. */
static void sound_scenario(void) {
    uint16_t n = 0;
    uint32_t t0 = plat_ticks();
    mb.ticks[0] = snd_scenario(mb.vector, &n);
    mb.ticks[2] = plat_ticks() - t0;
    mb.ticks[1] = n;
}

/* The harness writes state 0, then cmd; DONE is set only once the whole
 * command has finished. A QR stays on screen until the next command. */
static void dispatch(uint8_t cmd) {
    uint8_t hold = 0;
    mb.state = MB_RUNNING;
    mb.cmd = CMD_NONE;
    switch (cmd) {
    case CMD_CALIBRATE: run_calibration(0); break;
    case CMD_VECTOR: selftest_vector(mb.vector, 1); break;
    case CMD_SHA: selftest_sha(1); break;
    case CMD_QR_SIG: selftest_vector(mb.vector, 0); export_rfc_sig_qr(mb.vector); hold = 1; break;
    case CMD_BENCH: selftest_bench(); break;
    case CMD_INTENT:   /* vector 1: cancel at the review; 2: the test types the payment on the keyboard */
        wallet_intent_screen(mb.vector == 2 ? 3 : mb.vector == 1 ? 2 : 1); hold = 1; break;
    case CMD_ACCOUNT: wallet_account_screen(1); hold = 1; break;
    case CMD_ENTROPY: entropy_screen(1); hold = 1; break;
    case CMD_SPEED: plat_set_double(mb.vector ? 1 : 0); break;
    case CMD_SOUND: sound_scenario(); break;
    case CMD_JAM: jam_screen(1); break;
    case CMD_RIPPLE: cart_probe(); break;
    case CMD_CART: cart_screen(CART_HARNESS); break;
    case CMD_PROFILE: account_harness(); hold = 1; break;
    case CMD_CROSS: selftest_cross(mb.vector); break;   /* seed in mb.scratch */
    case CMD_KDF: selftest_kdf(mb.vector); break;
    default: mb.fail_mask = 0xFF; break;
    }
    ui_show();   /* a screen the command drew is on show before the harness looks */
    mb.state = MB_DONE;
    if (hold) wait_back();
}

/* A shows the result as a QR, B goes back. */
static void vector_screen(uint8_t vi) {
    selftest_vector(vi, 1);
    for (;;) {
        uint8_t k;
        wait_vbl_done();
        if (mb.cmd) return;
        k = ui_poll_key();
        if (k & J_B) return;
        if (k & J_A) { export_rfc_sig_qr(vi); wait_back(); return; }
    }
}

/* The Tools folder, until B (or a harness command). */
static void tools(void) {
    uint8_t sel = 0, r;
    for (;;) {
        r = tools_menu(sel);
        if (r == 0xFE || r == 0xFF) return;
        sel = r;
        switch (r) {
        case T_CRYPTO: vector_screen(0); break;
        case T_SHA: selftest_sha(1); wait_back(); break;
        case T_HARDWARE: run_calibration(1); break;
        case T_ENTROPY: entropy_screen(0); break;
        }
    }
}

void main(void) {
    uint8_t sel = 0;
    plat_init();
    ui_init();
    if (!plat_is_cgb) {
        ui_line(0, "COLOR CONSOLE ONLY");
        for (;;) wait_vbl_done();
    }
    plat_set_double(1);
    splash_screen();
    title_screen();
    account_boot();   /* the first power-on goes on to make the account */
    for (;;) {
        if (mb.cmd) { dispatch(mb.cmd); continue; }
        switch (home_menu(&sel)) {
        case H_CREATE: account_setup(ACC_NEW); break;
        case H_ACCOUNT: wallet_account_screen(0); break;
        case H_SEND: wallet_intent_screen(0); break;
        case H_RECEIVE: wallet_receive_screen(); break;
        case H_PLAY: games_screen(); break;
        case H_TOOLS: tools(); break;
        }
    }
}
