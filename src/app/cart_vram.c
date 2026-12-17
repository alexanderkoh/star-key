/* The cartridge game's art into VRAM, see cart_vram.h. Moved out of cart.c,
 * whose bank was full. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <gb/cgb.h>
#define CART_ART_TABLES
#include "cart_art.h"
#include "cart_vram.h"

void cart_vram_load(uint8_t spr0) BANKED {
    uint8_t r;
    VBK_REG = VBK_BANK_1;
    set_bkg_data(0, CART_TUN_TILES, cart_tun_tiles);
    for (r = 0; r < CART_STAR_ROWS; r++)
        fill_bkg_rect(0, (uint8_t)(CART_STAR_ROW0 + r), 32, 1, cart_star_attr[r]);
    VBK_REG = VBK_BANK_0;
    set_bkg_tiles(0, CART_STAR_ROW0, 32, CART_STAR_ROWS, cart_star_map);
    set_sprite_data(spr0, CART_SPR_TILES, cart_spr_tiles);
}

void cart_vram_tunnel(void) BANKED {
    VBK_REG = VBK_BANK_1;
    set_bkg_tiles(0, 0, CART_TUN_W, CART_TUN_H, cart_tun_attr);
    fill_bkg_rect(CART_TUN_W, 0, 32 - CART_TUN_W, CART_TUN_H, CART_TUN_ATTR);
    VBK_REG = VBK_BANK_0;
    set_bkg_tiles(0, 0, CART_TUN_W, CART_TUN_H, cart_tun_map);
    fill_bkg_rect(CART_TUN_W, 0, 32 - CART_TUN_W, CART_TUN_H, CART_T_BLANK);
}

void cart_vram_restore(const uint8_t *xs, const uint8_t *ys, uint8_t n) BANKED {
    uint8_t i;
    for (i = 0; i < n; i++) set_bkg_tile_xy(xs[i], ys[i], cart_tun_map[ys[i] * CART_TUN_W + xs[i]]);
}

void cart_vram_unload(uint8_t blank) BANKED {
    VBK_REG = VBK_BANK_1;
    fill_bkg_rect(0, CART_STAR_ROW0, 32, CART_STAR_ROWS, 0);
    VBK_REG = VBK_BANK_0;
    fill_bkg_rect(0, CART_STAR_ROW0, 32, CART_STAR_ROWS, blank);
}
