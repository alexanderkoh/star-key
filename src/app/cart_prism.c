/* The cartridge's prism tables, in bank 0: the line interrupt reads them
 * band by band and switches no bank (platform/lines.h). Generated colours,
 * see tools/gen/cart_prism.py. No bank pragma, on purpose. */
#include <gb/gb.h>
#include "platform/lines.h"
#define CART_PRISM_TABLES
#include "cart_prism.h"
#include "cart.h"

#if CART_PRISM_SLOT * 2 != LINE_COL_SLOT || CART_PRISM_STEP * 2 != LINE_COL_STRIDE
#error "cart_prism.h and platform/lines.h disagree on the table layout"
#endif

void cart_prism_point(uint8_t ring, uint8_t dark) {
    CRITICAL {
        line_col_ring0 = cart_prism_ring + 2 * ring;
        line_col_void0 = cart_prism_void + 2 * dark;
    }
}
