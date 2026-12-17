/* The cartridge game's art into VRAM: the tables of cart_art.h live in
 * cart_vram.c's bank, and these copy them. Pointers passed in point at WRAM
 * (platform/bank.h). */
#ifndef APP_CART_VRAM_H
#define APP_CART_VRAM_H

#include <stdint.h>
#include "platform/bank.h"

/* Display off: the background tiles (tunnel, status, stars) into VRAM
 * bank 1, the sprite tiles into bank 0 from tile spr0, and the star field
 * (map rows CART_STAR_ROW0 on, below the status line). */
void cart_vram_load(uint8_t spr0) BANKED;
/* The tunnel's map, rows 0 to 15, tiles and attributes. Longer than a
 * VBlank: with the display off or faded out. */
void cart_vram_tunnel(void) BANKED;
/* n tunnel cells back from ROM, at columns xs[i], rows ys[i]: in VBlank. */
void cart_vram_restore(const uint8_t *xs, const uint8_t *ys, uint8_t n) BANKED;
/* The star field's rows blank again, tiles and attributes, for the screens
 * that follow. Display faded out. */
void cart_vram_unload(uint8_t blank) BANKED;

#endif
