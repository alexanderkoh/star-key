/* The QR encoder's memory on the console, in work RAM bank 2 at the
 * addresses in qrenc_mem.h. It is defined here, apart from qrenc.c, so the
 * encoder is compiled against plain symbols. Shown the addresses as
 * numbers, or its buffers as one struct, SDCC kept the encoder's loop
 * variables on the stack, and a 37x37 symbol took 0.67 to 0.74 s to encode
 * instead of 0.54 s. Use these only inside plat_wram_call(WRAM_QR_BANK, ...). */
#if defined(__SDCC)
#define QRENC_WRAM_DEFINE   /* qrenc.h: no plain declarations here */
#include "qrenc_mem.h"
#include "platform/wram.h"

_Static_assert(sizeof(qrenc_info_t) <= QRENC_WRAM_MATRIX - QRENC_WRAM_INFO, "qrenc info overlaps the matrix");
_Static_assert(QRENC_MAX_CODEWORDS <= QRENC_FUNC_BYTES, "codewords outgrow the shared buffer");
_Static_assert(QRENC_A_END <= WRAM_QRDRAW, "qrenc work overlaps qr.c");

qrenc_info_t __at(QRENC_WRAM_INFO) qrenc_info;
uint8_t __at(QRENC_WRAM_MATRIX) qrenc_matrix[QRENC_FUNC_BYTES];
union qrenc_cwfunc __at(QRENC_A_CWFUNC) qrenc_cwfunc;
uint8_t __at(QRENC_A_SEQ) qrenc_seq[QRENC_MAX_CODEWORDS];
uint8_t __at(QRENC_A_GEN) qrenc_gen[30];
uint8_t __at(QRENC_A_REM) qrenc_rem[30];
uint8_t __at(QRENC_A_GLOG) qrenc_glog[30];
uint16_t __at(QRENC_A_BITPOS) qrenc_bitpos;
uint8_t __at(QRENC_A_N) qrenc_n;
#endif
