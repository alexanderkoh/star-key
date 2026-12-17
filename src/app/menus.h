/* The title screen, Home and the Tools folder. */
#ifndef APP_MENUS_H
#define APP_MENUS_H

#include <stdint.h>
#include "platform/bank.h"

/* What Home offers: H_CREATE until the account is made, then the rest. */
enum { H_ACCOUNT, H_SEND, H_RECEIVE, H_PLAY, H_TOOLS, H_CREATE };
/* The Tools folder's items, in order. */
enum { T_CRYPTO, T_SHA, T_HARDWARE, T_ENTROPY };

/* Shown once at power-on; returns on START or A, or a harness command. */
void title_screen(void) BANKED;
/* Home: returns an H_* code, or 0xFE when the harness posted a command.
 * *sel: the item highlighted first, and the one chosen. */
uint8_t home_menu(uint8_t *sel) BANKED;
/* The Tools folder: ui_menu's return (a T_* item, 0xFF on B, 0xFE). */
uint8_t tools_menu(uint8_t sel) BANKED;

#endif
