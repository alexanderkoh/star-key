/* ROM bank placement.
 *
 * Bank 0 (always mapped): the GBDK runtime, platform, UI, main menu and the
 * assembly field arithmetic. Bank 1: the C crypto core. Everything else
 * (SHA-512, self-tests, QR, intents) sits in a bank the linker picks and is
 * entered through BANKED functions, which map their bank and restore the
 * caller's on return.
 *
 * Rules that follow from this:
 * - Code outside bank 0 calls other banks only through BANKED functions.
 * - Pointers handed to another bank must point at WRAM, HRAM or bank 0:
 *   copy constants out of a banked module before passing them on.
 * - Callbacks (ge25519_progress) must point at bank-0 code. */
#ifndef PLATFORM_BANK_H
#define PLATFORM_BANK_H
#if defined(__SDCC)
#include <gb/gb.h>
#else
#ifndef BANKED
#define BANKED
#endif
#ifndef NONBANKED
#define NONBANKED
#endif
#endif
#endif
