/* QR encoder for the SM83: the subset the ROM draws, fast on an 8-bit CPU.
 *
 * Versions 1..10, mask 0, the smallest version at the given error correction
 * level (the ROM uses L) with the level then raised while the data still
 * fits; alphanumeric mode when every character is in the QR alphanumeric
 * set, byte mode otherwise. The output is bit-for-bit
 * what Project Nayuki's encoder produces for the same choices: the host test
 * checks it against that encoder (vendored in src/third_party/qrcodegen as the
 * oracle, not linked into the ROM).
 *
 * Why its own: the general encoder spends most of its 3.9 s on the SM83 in
 * bit-by-bit field multiplication and a software multiply per module access.
 * Here rows are byte-aligned (no multiply to find a module) and the field
 * arithmetic uses exp/log tables. */
#ifndef QR_QRENC_H
#define QR_QRENC_H

#include <stdint.h>
#include "platform/bank.h"
#include "platform/wram.h"

#define QRENC_MAX_VERSION   10
#define QRENC_MAX_SIZE      57    /* 4 * 10 + 17 modules */
#define QRENC_ROW_BYTES     8     /* one row: 57 modules in 8 bytes */
#define QRENC_MAX_CODEWORDS 346   /* raw codewords of version 10 */

typedef struct {
    uint8_t version;   /* 1..10, 0 if the last encode failed */
    uint8_t size;      /* modules per side */
    uint8_t ecc;       /* 0 L, 1 M, 2 Q, 3 H */
} qrenc_info_t;

/* The symbol: module (x, y) is dark when
 * qrenc_matrix[y * QRENC_ROW_BYTES + x / 8] has bit 7 - x % 8 set.
 *
 * On the console the encoder's memory is in work RAM bank 2 (wram.h): use
 * qrenc_info and qrenc_matrix only inside plat_wram_call(WRAM_QR_BANK, ...). */
#define QRENC_WRAM_INFO   WRAM_QRENC
#define QRENC_WRAM_MATRIX (WRAM_QRENC + 4)
#define QRENC_WRAM_WORK   (QRENC_WRAM_MATRIX + QRENC_MAX_SIZE * QRENC_ROW_BYTES)
#ifndef QRENC_WRAM_DEFINE   /* qrenc_wram.c places them in bank 2 */
extern qrenc_info_t qrenc_info;
extern uint8_t qrenc_matrix[QRENC_MAX_SIZE * QRENC_ROW_BYTES];
#endif

/* Encodes len characters of text (which must sit in WRAM or bank 0) at
 * min_ecc (0 L .. 3 H) or higher. Returns the size in modules, 0 when it
 * needs more than version 10. */
uint8_t qrenc_encode(const char *text, uint16_t len, uint8_t min_ecc) BANKED;

#endif
