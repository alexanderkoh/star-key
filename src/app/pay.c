/* Typing a payment in on an on-screen keyboard, see pay.h. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <string.h>
#include "platform/gbc.h"
#include "ui/ui.h"
#include "pay.h"

pay_t pay;

/* Four rows of ten keys (the third has nine), each drawn at column
 * 1 + 2c, row 8 + 2r; then a row of four wide keys at row 16. */
static const char keys[4][11] = {"abcdefghij", "klmnopqrst", "uvwxyz.-_", "1234567890"};
enum { K_ID, K_MY, K_DEL, K_OK };
static const uint8_t spec_c[4] = {0, 3, 6, 8};   /* the column each wide key starts at */
static const char *const spec_s[4] = {".id", ".my", "Del", "OK"};
#define DIRS (J_UP | J_DOWN | J_LEFT | J_RIGHT)

static const char *msg;   /* a refused key, shown until the next key */
static char ln[PAY_AMT_MAX + 2];

uint8_t pay_kind(const char *s, uint8_t n) BANKED {
    if (n < 4 || s[n - 3] != '.') return PAY_KIND_NONE;   /* a character, then the ending */
    if (s[n - 2] == 'i' && s[n - 1] == 'd') return PAY_KIND_ID;
    if (s[n - 2] == 'm' && s[n - 1] == 'y') return PAY_KIND_MY;
    return PAY_KIND_NONE;
}

void pay_reset(void) BANKED {
    memset(&pay, 0, sizeof pay);
}

static uint8_t spec_of(uint8_t c) {
    return c < 3 ? K_ID : c < 6 ? K_MY : c < 8 ? K_DEL : K_OK;
}

static void bad(const char *m) {
    msg = m;
    ui_sfx(UI_SFX_BACK);
}

/* A step along the row of wide keys, by key. */
static uint8_t spec_step(uint8_t c, uint8_t left) {
    uint8_t s = spec_of(c);
    if (left) s = s ? (uint8_t)(s - 1) : 3;
    else s = s < 3 ? (uint8_t)(s + 1) : 0;
    return spec_c[s];
}

/* A step along a row of character keys; the third row has nine. */
static uint8_t char_step(uint8_t r, uint8_t c, uint8_t left) {
    uint8_t last = r == 2 ? 8 : 9;
    if (left) return c ? (uint8_t)(c - 1) : last;
    return c < last ? (uint8_t)(c + 1) : 0;
}

/* Moves the cursor one key; every row wraps round. Kept in small
 * functions: SDCC 4.6.2 miscompiled one function that tested r == 4 in
 * several branches (the test's result, kept in L, was overwritten by a
 * stack address), so every row moved like the row of wide keys. */
static void move(uint8_t k) {
    uint8_t r = pay.r, c = pay.c;
    if (k & J_UP) r = r ? (uint8_t)(r - 1) : 4;
    else if (k & J_DOWN) r = r < 4 ? (uint8_t)(r + 1) : 0;
    else if (r < 4) c = char_step(r, c, k & J_LEFT);
    else c = spec_step(c, k & J_LEFT);
    if (r >= 4) c = spec_c[spec_of(c)];
    else if (c > 8 && r == 2) c = 8;
    pay.r = r;
    pay.c = c;
}

/* In the amount only digits, the point, Del and OK are taken. */
static uint8_t usable(uint8_t r, uint8_t c) {
    char ch;
    if (pay.field == PAY_NAME) return 1;
    if (r == 4) return spec_of(c) >= K_DEL;
    ch = keys[r][c];
    return ch == '.' || (ch >= '0' && ch <= '9');
}

static void draw_key(uint8_t r, uint8_t c) {
    uint8_t pal = r == pay.r && c == pay.c ? UI_P_SEL : usable(r, c) ? UI_P_TEXT : UI_P_DIM;
    if (r == 4) {
        ui_text((uint8_t)(1 + 2 * c), 16, spec_s[spec_of(c)], pal);
    } else {
        ln[0] = keys[r][c];
        ln[1] = 0;
        ui_text((uint8_t)(1 + 2 * c), (uint8_t)(8 + 2 * r), ln, pal);
    }
}

static void draw_keys(void) {
    uint8_t r, c;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 10 && keys[r][c]; c++) draw_key(r, c);
    for (c = 0; c < 4; c++) draw_key(4, spec_c[c]);
}

static void field_row(uint8_t y, const char *s, uint8_t n, uint8_t cur) {
    ui_line(y, "");
    memcpy(ln, s, n);
    ln[n] = 0;
    ui_text(1, y, ln, UI_P_TEXT);
    if (cur) ui_text((uint8_t)(1 + n), y, "_", UI_P_ICON);
}

static void draw_fields(void) {
    ui_line(2, "");
    ui_text(1, 2, "To", pay.field == PAY_NAME ? UI_P_ICON : UI_P_DIM);
    field_row(3, pay.name, pay.len, pay.field == PAY_NAME);
    ui_line(4, "");
    ui_text(1, 4, "Amount, XLM", pay.field == PAY_AMOUNT ? UI_P_ICON : UI_P_DIM);
    field_row(5, pay.amt, pay.na, pay.field == PAY_AMOUNT);
    ui_line(6, "");
    if (msg) ui_text(1, 6, msg, UI_P_BADGE);
}

static void type_char(char ch) {
    uint8_t i, dot = 0xFF;
    if (pay.field == PAY_NAME) {
        if (pay.len == PAY_NAME_MAX) { bad("The name is full."); return; }
        pay.name[pay.len++] = ch;
        ui_sfx(UI_SFX_MOVE);
        return;
    }
    if (ch != '.' && (ch < '0' || ch > '9')) { bad("Digits only here."); return; }
    for (i = 0; i < pay.na; i++) if (pay.amt[i] == '.') dot = i;
    if (ch == '.') {
        if (dot != 0xFF) { bad("One point only."); return; }
        if (!pay.na) { bad("A digit first."); return; }
    } else if (dot == 0xFF) {
        if (pay.na == PAY_WHOLE_MAX) { bad("Too many digits."); return; }
        if (pay.na == 1 && pay.amt[0] == '0') { bad("No leading zero."); return; }
    } else if (pay.na - dot - 1 == PAY_FRAC_MAX) {
        bad("7 decimals at most.");
        return;
    }
    pay.amt[pay.na++] = ch;
    ui_sfx(UI_SFX_MOVE);
}

static void ending(uint8_t s) {
    const char *e = spec_s[s];
    uint8_t n = (uint8_t)strlen(e);
    if (pay.field != PAY_NAME) { bad("Digits only here."); return; }
    if (!pay.len) { bad("Type a name first."); return; }
    if (pay_kind(pay.name, pay.len)) { bad("It has its ending."); return; }
    if (pay.len + n > PAY_NAME_MAX) { bad("The name is full."); return; }
    memcpy(pay.name + pay.len, e, n);
    pay.len += n;
    ui_sfx(UI_SFX_MOVE);
}

/* B, or the Del key: the last character. With an empty amount it goes back
 * to the name; with no name, B leaves (returns 0) and Del does nothing. */
static uint8_t del(uint8_t may_leave) {
    if (pay.field == PAY_AMOUNT) {
        if (pay.na) pay.na--;
        else { pay.field = PAY_NAME; pay.r = 0; pay.c = 0; }
    } else if (pay.len) {
        pay.len--;
    } else {
        if (may_leave) return 0;
        bad("Nothing to delete.");
        return 1;
    }
    ui_sfx(UI_SFX_BACK);
    return 1;
}

static uint8_t above_zero(void) {
    uint8_t i;
    for (i = 0; i < pay.na; i++) if (pay.amt[i] > '0' && pay.amt[i] <= '9') return 1;
    return 0;
}

/* START, or the OK key: on to the amount; 1 once the payment is complete. */
static uint8_t ok(void) {
    if (pay.field == PAY_NAME) {
        if (!pay.len) { bad("Type a name first."); return 0; }
        if (!pay_kind(pay.name, pay.len)) { bad("Needs .id or .my."); return 0; }
        pay.field = PAY_AMOUNT;
        pay.r = 3;   /* the cursor goes to the digits */
        pay.c = 0;
        ui_sfx(UI_SFX_OK);
        return 0;
    }
    if (!above_zero()) { bad(pay.na ? "The amount is zero." : "Type an amount."); return 0; }
    ui_sfx(UI_SFX_OK);
    return 1;
}

static uint8_t press_key(void) {
    uint8_t s;
    if (pay.r < 4) { type_char(keys[pay.r][pay.c]); return 0; }
    s = spec_of(pay.c);
    if (s == K_OK) return ok();
    if (s == K_DEL) del(0);
    else ending(s);
    return 0;
}

uint8_t pay_entry(void) BANKED {
    uint8_t k, held = 0, pr, pc, field;
    ui_frame("Send", "TEST");
    ui_footer("Type", "Delete", 0);
    msg = 0;
    draw_fields();
    draw_keys();
    for (;;) {
        wait_vbl_done();
        if (mb.cmd) return 0;
        k = ui_poll_key();
        /* A held direction repeats after a third of a second, every 4 frames. */
        if (joypad() & DIRS) {
            if (++held == 20) { held = 16; k |= joypad() & DIRS; }
        } else {
            held = 0;
        }
        if (!k) continue;
        pr = pay.r;
        pc = pay.c;
        if (k & DIRS) {
            move(k);
            draw_key(pr, pc);
            draw_key(pay.r, pay.c);
            continue;
        }
        field = pay.field;
        msg = 0;
        if (k & J_B) {
            if (!del(1)) { ui_sfx(UI_SFX_BACK); return 0; }
        } else if (k & J_START) {
            if (ok()) return 1;
        } else if (k & J_A) {
            if (press_key()) return 1;
        } else {
            continue;
        }
        draw_fields();
        if (pay.field != field) draw_keys();   /* which keys are taken changed, and the cursor */
    }
}

static void mul10_add(uint8_t *out, uint8_t d) {   /* out = out * 10 + d, big-endian */
    uint8_t j;
    uint16_t r;
    for (j = 8; j > 0; j--) {
        r = (uint16_t)(out[j - 1] * 10u + d);
        out[j - 1] = (uint8_t)r;
        d = (uint8_t)(r >> 8);
    }
}

void pay_stroops_be(uint8_t out[8]) BANKED {
    uint8_t i, nf = 0, frac = 0;
    memset(out, 0, 8);
    for (i = 0; i < pay.na; i++) {
        if (pay.amt[i] == '.') { frac = 1; continue; }
        mul10_add(out, (uint8_t)(pay.amt[i] - '0'));
        nf += frac;
    }
    for (; nf < PAY_FRAC_MAX; nf++) mul10_add(out, 0);   /* decimals padded to 7 */
}
