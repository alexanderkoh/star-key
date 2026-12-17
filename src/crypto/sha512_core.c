/* SHA-512's compression function: the BANKED entry to the SM83 assembly that
 * tools/gen/sha512_sm83.py generates into build/gen/sha512_sm83.s. Both sit in
 * bank 1 with the crypto core, so this calls the assembly with a plain call,
 * and the assembly reads its round constants from the bank it runs in. The
 * host build uses the C compression function in sha512.c instead. */
#if defined(__SDCC)
#pragma bank 1  /* crypto core, see platform/bank.h */
#include "sha512.h"

void sha512_block_sm83(uint64_t h[8], const uint8_t *block);

void sha512_block_banked(uint64_t h[8], const uint8_t *block) BANKED {
    sha512_block_sm83(h, block);
}
#endif
