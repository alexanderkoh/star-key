/* Work RAM banks 2-7: room beyond the 8 KiB the CPU always sees.
 *
 * The CGB has 32 KiB of work RAM. 0xC000-0xCFFF is always bank 0; the
 * window 0xD000-0xDFFF shows the bank SVBK selects, bank 1 by default.
 * The layout:
 *
 *   0xC000-0xCFFF  every static the linker places (romsize.py checks that
 *                  s__HEAP ends by 0xD000), so any code can reach them
 *                  whichever bank the window shows
 *   bank 1         the stack, 0xDFFF down, and nothing else
 *   bank 2         the QR encoder, the QR drawing and the export text
 *   bank 3         the self-test's buffers (also the KDF bench's stack)
 *   banks 4-7      the scrypt bench's table (crypto/kdf.c), 16 KiB
 *
 * Code that uses bank n's buffers runs through plat_wram_call(n, fn): it
 * selects bank n, gives fn a stack of its own at the top of bank n, and
 * puts the caller's bank and stack back when fn returns. Bank 1's stack is
 * out of sight meanwhile, so fn takes no arguments and nothing it reads may
 * point at the caller's locals: the callers put what fn needs in statics.
 * A call into the bank already selected is a plain call. A call into
 * another bank from inside fn works too, and sees only that bank.
 *
 * Interrupts stay on throughout. The switcher selects the bank before
 * moving the stack and moves the stack back before restoring the bank, so
 * an interrupt between the two pushes into the newly selected bank at the
 * address the stack had. Every stack stays above WRAM_DATA_END, and bank
 * data ends below it, so those bytes land in unused stack space.
 *
 * Banks 2-7 hold garbage at power-on on the console (emulators zero them):
 * everything placed here is written before it is read. */
#ifndef PLATFORM_WRAM_H
#define PLATFORM_WRAM_H

#include <stdint.h>

#define WRAM_QR_BANK    2
#define WRAM_QRENC      0xD000u   /* qrenc.c: info, matrix, work, to 0xD600 */
#define WRAM_QRDRAW     0xD600u   /* qr.c: info and row buffers, to 0xD740 */
#define WRAM_EXPORT     0xD740u   /* export.c: the QR text, to 0xD840 */

#define WRAM_TEST_BANK  3
#define WRAM_TEST       0xD000u   /* selftest.c: seed, message, bench, to 0xD500 */

#define WRAM_KDF_BANK   4         /* scrypt's table: banks 4-7, 32 blocks a bank */

/* Bank data ends here; the stacks get the rest of the window (1,792 B).
 * The deepest stack measured is 1,286 B (FEASIBILITY): bank 3's, in the
 * KDF bench; bank 1's reaches 1,190 B. */
#define WRAM_DATA_END   0xD900u

/* Runs fn with work RAM bank `bank` (2..7) in the window, on a stack at the
 * top of that bank. In bank 0, so it can be called from any ROM bank and
 * fn may live in the caller's bank. */
#if defined(__SDCC)
void plat_wram_call(uint8_t bank, void (*fn)(void));
/* 64 bytes between work RAM bank `bank` (at p, 0xD000-0xDFFF) and the HRAM
 * buffer mul_r (crypto/fe_sm83.s), from code running in any bank's window.
 * Interrupts are off meanwhile (about 700 M-cycles): the stack may be out
 * of sight. Call with interrupts on. */
void plat_wram_get(uint8_t bank, const uint8_t *p);
void plat_wram_put(uint8_t bank, uint8_t *p);
#else
#define plat_wram_call(bank, fn) ((void)(bank), (fn)())
#endif

#endif
