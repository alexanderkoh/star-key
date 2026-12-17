/* The account's look: a 16 x 32 character made of parts (look_art.h, from
 * tools/gen/look_art.py), and the record in cartridge RAM that keeps it. */
#ifndef APP_LOOK_H
#define APP_LOOK_H

#include <stdint.h>
#include "platform/bank.h"
#include "look_art.h"   /* LK_*, LOOK_BT_*: the choices and the creator's tiles */

typedef struct { uint8_t c[LK_N]; } look_t;
extern look_t look;   /* the look shown and edited: prof_load sets it */

uint8_t look_count(uint8_t k) BANKED;   /* the options of choice k */
void look_random(void) BANKED;

/* The look as sprites 0 to 7 (8x8, two columns by four rows) from OBJ
 * tile 0, top left at screen pixel (x, y), in sprite palettes 0 to 2, and
 * sprites 8 and 9 on the legs' row (OBJ tiles 11 and 12, palette 0) for the
 * skin of bare legs, empty otherwise; sprites 10 to 39 are hidden. Call
 * after ui_frame: they fade with it. */
void look_sprites(uint8_t x, uint8_t y) BANKED;
/* 1 if the legs and shoes chosen leave bare legs (shorts or a skirt with
 * plain shoes). The legs band has no colour for skin: the small character
 * draws it with sprites 8 and 9 in the head's palette, and the creator's big
 * one gives the legs' middle tile row background palette 5, the head's,
 * where look_art.py keeps only skin and outline. */
uint8_t look_bare_legs(void) BANKED;

/* ---- the creator ----------------------------------------------------------
 * Its background tiles (look_ui) and the character three times its size go
 * to VRAM bank 1; look_big redraws one band (0 head, 1 top, 2 legs) after a
 * change of part, in rows of six tiles from LOOK_BT_CHAR. look_creator_pals
 * sets background palettes 5 to 7 to the look on its card and draws the
 * colours of choice k as swatches (sprites 1 to n, 8 pixels apart from
 * screen pixel x, y) with the cursor (sprite 0, on top) on the chosen one,
 * in sprite palettes 0 to 4; on a screen already shown it writes them at
 * once. */
void look_creator_tiles(void) BANKED;
void look_big(uint8_t band) BANKED;
void look_creator_pals(uint8_t k, uint8_t x, uint8_t y) BANKED;
/* The current option of choice k by name ("Spiky", "Brown", "tone 2"),
 * padded to six cells. The names live in this bank, so only it prints them. */
void look_put_name(uint8_t k, uint8_t x, uint8_t y, uint8_t pal) BANKED;

/* ---- the account record -----------------------------------------------------
 * Cartridge RAM from 0xA200, clear of the nonce (0xA000) and the games'
 * record (0xA100): "GBCP", version 1, the ten choices, flags, the account's
 * public key (32 bytes, zero until made), then a Fletcher-16 of the 48 bytes
 * before it. The public key only: the secret is the RFC 8032 test seed in
 * ROM, published, and never stored. Load returns the flags, 0 when blank or
 * damaged, and sets `look` (the default then). pk: WRAM, or NULL. */
#define PROF_ADDR    0xA200u
#define PROF_LEN     50
#define PROF_MADE    1   /* the account is made */
#define PROF_SKIPPED 2   /* the first-run setup was left: Home offers it */
uint8_t prof_load(uint8_t *pk) BANKED;
void prof_save(uint8_t flags, const uint8_t *pk) BANKED;

#endif
