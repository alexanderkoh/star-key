/* The QR encoder's memory: the buffer it shares between two phases, and on
 * the console the address of each buffer in work RAM bank 2 (wram.h has
 * the bank's map). Private to qrenc.c and qrenc_wram.c. */
#ifndef QRENC_MEM_H
#define QRENC_MEM_H

#include "qrenc.h"

#define QRENC_FUNC_BYTES (QRENC_MAX_SIZE * QRENC_ROW_BYTES)

/* The data codewords are dead once interleaved into seq, before the
 * function map is built, so the two share memory. */
union qrenc_cwfunc {
    uint8_t cw[QRENC_MAX_CODEWORDS];   /* data codewords, in block order */
    uint8_t func[QRENC_FUNC_BYTES];    /* 1 = function module */
};

#define QRENC_A_CWFUNC QRENC_WRAM_WORK
#define QRENC_A_SEQ    (QRENC_A_CWFUNC + QRENC_FUNC_BYTES)
#define QRENC_A_GEN    (QRENC_A_SEQ + QRENC_MAX_CODEWORDS)
#define QRENC_A_REM    (QRENC_A_GEN + 30)
#define QRENC_A_GLOG   (QRENC_A_REM + 30)
#define QRENC_A_BITPOS (QRENC_A_GLOG + 30)
#define QRENC_A_N      (QRENC_A_BITPOS + 2)
#define QRENC_A_END    (QRENC_A_N + 1)

#endif
