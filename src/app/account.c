/* Making the account, see account.h. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <string.h>
#include "platform/gbc.h"
#include "ui/ui.h"
#include "look.h"
#include "wallet.h"
#include "account.h"

/* The creator's five steps: Up and Down change the part, Left and Right its
 * colour (for the face, the skin). */
static const uint8_t styles[5] = { LK_HAIR, LK_FACE, LK_TOP, LK_LEGS, LK_SHOES };
static const uint8_t colours[5] = { LK_HAIRC, LK_SKIN, LK_TOPC, LK_LEGSC, LK_SHOESC };
static const uint8_t bands[5] = { 0, 0, 1, 2, 2 };
static const char *const part_names[5] = { "Hair  ", "Face  ", "Top   ", "Legs  ", "Shoes " };

static uint8_t edit;   /* changing the look of an account already made */

/* The screen, in cells: the card in columns 6 to 13, rows 2 to 14, the
 * character (48 x 96) on it from column 7, row 2, its shadow on row 14;
 * the part and its option on the left, the five steps on the right, the
 * colours under the card on row 15 (sprites). */
#define SW_X 48
#define SW_Y 120

static void bt(uint8_t x, uint8_t y, uint8_t t, uint8_t pal) {
    ui_tile(x, y, t, (uint8_t)(pal | 0x08));   /* a tile of VRAM bank 1 */
}

/* The background palette of character row y (cells 2 to 13): the head's,
 * the top's, the legs'; on bare legs the legs' middle row takes the head's,
 * whose colour 1 is the skin (look.h). */
static uint8_t row_pal(uint8_t y) {
    if (y < 8) return 5;
    if (y < 11) return 6;
    return y == 12 && look_bare_legs() ? 5 : 7;
}

static void legs_row(void) {
    uint8_t x;
    for (x = 7; x < 13; x++) bt(x, 12, (uint8_t)(LOOK_BT_CHAR + 60 + x - 7), row_pal(12));
}

static void counter(uint8_t k) {
    ui_text(0, 10, "      ", UI_P_DIM);   /* not ui_line: the card is on this row */
    ui_at(0, 10);
    ui_dec(look.c[k] + 1u);
    ui_putc('/');
    ui_dec(look_count(k));
}

static void creator_draw(uint8_t part, uint8_t full) {
    uint8_t x, y, i;
    if (full) {
        ui_frame(edit ? "Your look" : "New account", 0);
        look_creator_tiles();
        for (y = 2; y < 15; y++)
            for (x = 6; x < 14; x++) bt(x, y, LOOK_BT_CARD, 5);
        for (y = 2; y < 14; y++)
            for (x = 7; x < 13; x++)
                bt(x, y, (uint8_t)(LOOK_BT_CHAR + (y - 2) * 6 + (x - 7)), row_pal(y));
        for (x = 7; x < 13; x++) bt(x, 14, (uint8_t)(LOOK_BT_SHADOW + x - 7), 7);
        bt(2, 6, LOOK_BT_UP, UI_P_ICON);
        bt(2, 8, LOOK_BT_DOWN, UI_P_ICON);
        bt(5, 15, LOOK_BT_LEFT, UI_P_ICON);
        bt(14, 15, LOOK_BT_RIGHT, UI_P_ICON);
        ui_text(0, 12, "Select\nmixes", UI_P_DIM);
    }
    for (i = 0; i < 5; i++) {
        y = (uint8_t)(3 + 2 * i);
        ui_attr(15, y, 3, i == part ? UI_P_SEL : UI_P_TEXT);
        bt(16, y, (uint8_t)(LOOK_BT_PART + i), i == part ? UI_P_SEL : i < part ? UI_P_DIM : UI_P_ICON);
    }
    ui_text(0, 3, part_names[part], UI_P_TEXT);
    look_put_name(styles[part], 0, 7, UI_P_TEXT);
    counter(styles[part]);
    ui_line(16, "");
    ui_text(1, 16, part == 1 ? "Skin:" : "Colour:", UI_P_DIM);
    look_put_name(colours[part], part == 1 ? 7 : 9, 16, UI_P_DIM);
    ui_footer(part == 4 && edit ? "Done" : "Next", "Back", 0);
    look_creator_pals(colours[part], SW_X, SW_Y);
}

/* Returns 1 on A at the last step, 0 on B at the first, 0xFE for the harness. */
static uint8_t creator(uint8_t part) {
    uint8_t k, c, n;
    creator_draw(part, 1);
    for (;;) {
        k = ui_wait_key();
        if (!k) return 0xFE;
        if (k & (J_UP | J_DOWN)) {
            c = styles[part];
            n = look_count(c);
            if (k & J_DOWN) look.c[c] = (uint8_t)(look.c[c] + 1 == n ? 0 : look.c[c] + 1);
            else look.c[c] = (uint8_t)(look.c[c] ? look.c[c] - 1 : n - 1);
            look_big(bands[part]);
            if (part >= 3) legs_row();
            look_put_name(c, 0, 7, UI_P_TEXT);
            counter(c);
            ui_sfx(UI_SFX_MOVE);
        } else if (k & (J_LEFT | J_RIGHT)) {
            c = colours[part];
            n = look_count(c);
            if (k & J_RIGHT) look.c[c] = (uint8_t)(look.c[c] + 1 == n ? 0 : look.c[c] + 1);
            else look.c[c] = (uint8_t)(look.c[c] ? look.c[c] - 1 : n - 1);
            look_put_name(c, part == 1 ? 7 : 9, 16, UI_P_DIM);
            look_creator_pals(c, SW_X, SW_Y);
            ui_sfx(UI_SFX_MOVE);
        } else if (k & J_SELECT) {
            look_random();
            look_big(0); look_big(1); look_big(2);
            legs_row();
            creator_draw(part, 0);
            ui_sfx(UI_SFX_OK);
        } else if (k & J_A) {
            ui_sfx(UI_SFX_OK);
            if (part == 4) { ui_fade_out(); return 1; }
            creator_draw(++part, 0);
        } else if (k & J_B) {
            ui_sfx(UI_SFX_BACK);
            if (!part) { ui_fade_out(); return 0; }
            creator_draw(--part, 0);
        }
    }
}

/* The key, said plainly before it is made. J_A, J_B, or 0xFE. */
static uint8_t key_screen(void) {
    uint8_t k;
    ui_frame("New account", "TEST");
    look_sprites(8, 16);
    ui_text(4, 2, "Your key", UI_P_TEXT);
    ui_text(4, 3, "Last step", UI_P_DIM);
    ui_text(1, 6, "For now it is the\npublic RFC 8032\ntest key: anyone\ncan sign with it.", UI_P_TEXT);
    ui_text(1, 11, "Your play may make\nthe key later, once\nit is measured on\nhardware.", UI_P_DIM);
    ui_footer("Create", "Back", 0);
    for (;;) {
        k = ui_wait_key();
        if (!k) return 0xFE;
        if (k & J_A) { ui_sfx(UI_SFX_OK); ui_fade_out(); return J_A; }
        if (k & J_B) { ui_sfx(UI_SFX_BACK); ui_fade_out(); return J_B; }
    }
}

/* The public key, derived here (6.8 s at double speed, once a power-on)
 * while the character bobs, then the account saved with it. */
static void making(uint8_t *pk) {
    ui_frame("New account", "TEST");
    look_sprites(72, 40);
    ui_text(1, 10, "Making your account", UI_P_TEXT);
    ui_bob_y = 40 + 16;
    wallet_key(12);
    ui_bob_y = 0;
    look_sprites(72, 40);   /* the bob may have left it a pixel up */
    wallet_copy_pk(pk);
    prof_save(PROF_MADE, pk);
}

void account_boot(void) BANKED {
    uint8_t pk[32], f = prof_load(pk);
    if (f & PROF_MADE) { wallet_set_pk(pk); return; }
    if ((f & PROF_SKIPPED) || mb.cmd) return;
    account_setup(ACC_NEW);
}

uint8_t account_setup(uint8_t mode) BANKED {
    uint8_t pk[32], f, r, part = 0;
    edit = mode == ACC_EDIT;
    f = prof_load(pk);   /* the look to start from */
    for (;;) {
        r = creator(part);
        if (r == 0xFE) { prof_load(0); return 0; }
        if (!r) {
            if (!edit && !(f & (PROF_MADE | PROF_SKIPPED))) prof_save(PROF_SKIPPED, 0);
            prof_load(0);   /* the saved look back */
            return 0;
        }
        if (edit) { prof_save(f, pk); return 1; }
        r = key_screen();
        if (r == 0xFE) { prof_load(0); return 0; }
        if (r == J_B) { part = 4; continue; }
        making(pk);
        wallet_account_screen(0);
        return 1;
    }
}

void account_harness(void) BANKED {
    uint8_t i, pk[32];
    if (mb.vector == 6) { account_boot(); return; }   /* the record read again, as at power-on */
    for (i = 0; i < LK_N; i++) look.c[i] = (uint8_t)(mb.scratch[i] % look_count(i));
    edit = 0;
    making(pk);
    memcpy(mb.pk, pk, 32);
    if (mb.vector < 5) {
        creator_draw(mb.vector, 1);
        return;
    }
    ui_frame("Your look", 0);   /* 5: the small character alone, top left at (72, 40) */
    look_sprites(72, 40);
    ui_show();
}
