#include <gb/gb.h>
#include <gb/cgb.h>
#include <string.h>
#include "gbc.h"

uint8_t plat_is_cgb;
uint8_t plat_double;
mailbox_t mb;

static volatile uint32_t tim_overflows;

static void tim_isr(void) {
    tim_overflows++;
}

/* The switch runs with the LCD off: switching speed while the PPU runs
 * leaves it half a cycle out of step on real hardware ("odd mode"), which
 * emulators do not all model. The screen blanks for one frame. */
void plat_set_double(uint8_t on) {
    uint8_t lcd;
    if (!plat_is_cgb || (on ? 1 : 0) == plat_double) return;
    lcd = LCDC_REG & LCDCF_ON;
    if (lcd) DISPLAY_OFF;
    if (on) cpu_fast(); else cpu_slow();
    plat_double = on ? 1 : 0;
    mb.double_speed = plat_double;
    if (lcd) DISPLAY_ON;
}

void plat_init(void) {
    plat_is_cgb = (_cpu == CGB_TYPE) ? 1 : 0;
    plat_double = 0;
    memset(&mb, 0, sizeof mb);
    memcpy(mb.magic, MB_MAGIC, 8);
    mb.is_cgb = plat_is_cgb;

    CRITICAL {
        tim_overflows = 0;
        TMA_REG = 0;
        TIMA_REG = 0;
        TAC_REG = 0x07;          /* enable, CPU clock / 256 */
        add_TIM(tim_isr);
    }
    set_interrupts(VBL_IFLAG | TIM_IFLAG);
}

/* 256 * overflows + TIMA, read consistently: if TIMA wrapped while we read,
 * the pending interrupt flag tells us to count one more overflow. */
uint32_t plat_ticks(void) {
    uint32_t hi;
    uint8_t lo, iflag;
    disable_interrupts();
    hi = tim_overflows;
    lo = TIMA_REG;
    iflag = IF_REG;
    if (iflag & TIM_IFLAG) {
        lo = TIMA_REG;   /* re-read after the wrap */
        hi++;
    }
    enable_interrupts();
    return (hi << 8) | lo;
}

uint16_t plat_ticks16(void) {
    uint8_t hi, lo;
    disable_interrupts();
    hi = (uint8_t)tim_overflows;
    lo = TIMA_REG;
    if (IF_REG & TIM_IFLAG) {
        lo = TIMA_REG;
        hi++;
    }
    enable_interrupts();
    return (uint16_t)((uint16_t)hi << 8 | lo);
}

uint32_t plat_ticks_per_sec(void) {
    return plat_double ? TICKS_PER_SEC_DOUBLE : TICKS_PER_SEC_NORMAL;
}

uint16_t plat_tenths(uint32_t ticks) {
    uint32_t r = plat_ticks_per_sec() / 10;
    return (uint16_t)((ticks + r / 2) / r);
}

uint32_t plat_ms(uint32_t ticks) {
    return (ticks * 1000UL) / plat_ticks_per_sec();
}

/* Cartridge RAM at 0xA000: "GBCN", counter (u32, little-endian), then the
 * XOR of those 8 bytes. The counter holds the last nonce taken. */
static uint32_t nonce_last(void) {
    volatile uint8_t *r = (volatile uint8_t *)0xA000;
    uint32_t n = 0;
    uint8_t i, x = 0;
    ENABLE_RAM;
    SWITCH_RAM(0);
    for (i = 0; i < 8; i++) x ^= r[i];
    if (r[0] == 'G' && r[1] == 'B' && r[2] == 'C' && r[3] == 'N' && x == r[8])
        n = r[4] | ((uint32_t)r[5] << 8) | ((uint32_t)r[6] << 16) | ((uint32_t)r[7] << 24);
    DISABLE_RAM;
    return n;
}

uint32_t plat_nonce_peek(void) {
    return nonce_last() + 1;
}

uint32_t plat_nonce_next(void) {
    volatile uint8_t *r = (volatile uint8_t *)0xA000;
    uint32_t n = nonce_last() + 1;
    uint8_t i, x;
    ENABLE_RAM;
    SWITCH_RAM(0);
    r[0] = 'G'; r[1] = 'B'; r[2] = 'C'; r[3] = 'N';
    r[4] = (uint8_t)n; r[5] = (uint8_t)(n >> 8); r[6] = (uint8_t)(n >> 16); r[7] = (uint8_t)(n >> 24);
    for (x = 0, i = 0; i < 8; i++) x ^= r[i];
    r[8] = x;
    DISABLE_RAM;
    return n;
}

uint8_t plat_msg_take(char *dst) {
    volatile uint8_t *r = (volatile uint8_t *)MSG_ADDR;
    uint8_t kind = 0, n, i, c;
    ENABLE_RAM;
    SWITCH_RAM(0);
    if (r[0] == 'S' && r[1] == 'K' && r[2] == 'M') {
        kind = r[3];
        n = r[4];
        if (n > MSG_MAX || (kind != MSG_RESULT && kind != MSG_NOTE)) kind = 0;
        if (kind) {
            for (i = 0; i < n; i++) {
                c = r[5 + i];
                dst[i] = (c == '\n' || (c >= 32 && c < 127)) ? c : '?';
            }
            dst[n] = 0;
        }
        r[0] = 0;   /* taken, or not a note */
    }
    DISABLE_RAM;
    return kind;
}

/* The record, see gbc.h. Written payload first, checksum last: a power cut
 * in between leaves a checksum that fails, never a damaged nonce. */
static const uint8_t rec_tag[5] = { 'G', 'B', 'C', 'R', 2 };

uint16_t plat_fletcher16(volatile const uint8_t *p, uint8_t n) {
    uint8_t i;
    uint16_t a = 0, b = 0;
    for (i = 0; i < n; i++) {
        a = (uint16_t)((a + p[i]) % 255);
        b = (uint16_t)((b + a) % 255);
    }
    return (uint16_t)((b << 8) | a);
}

uint8_t plat_record_load(plat_record_t *r) {
    volatile uint8_t *p = (volatile uint8_t *)REC_ADDR;
    uint8_t i, ok = 1, n;
    ENABLE_RAM;
    SWITCH_RAM(0);
    for (i = 0; i < 4; i++)
        if (p[i] != rec_tag[i]) ok = 0;
    n = p[4] == 2 ? 15 : p[4] == 1 ? 13 : 0;   /* the bytes the checksum covers */
    if (!n) ok = 0;
    if (ok && plat_fletcher16(p, n) != (uint16_t)(p[n] | (p[n + 1] << 8))) ok = 0;
    if (ok) {
        r->runs = (uint16_t)(p[5] | (p[6] << 8));
        r->best_score = (uint16_t)(p[7] | (p[8] << 8));
        r->best_chain = p[9];
        r->last_end = p[10];
        r->flags = p[11];
        r->jam_songs = p[12];
        r->hits = n == 15 ? (uint16_t)(p[13] | (p[14] << 8)) : 0;
    }
    DISABLE_RAM;
    if (!ok) memset(r, 0, sizeof *r);
    return ok;
}

void plat_record_save(const plat_record_t *r) {
    volatile uint8_t *p = (volatile uint8_t *)REC_ADDR;
    uint8_t i;
    uint16_t s;
    ENABLE_RAM;
    SWITCH_RAM(0);
    for (i = 0; i < 5; i++) p[i] = rec_tag[i];
    p[5] = (uint8_t)r->runs; p[6] = (uint8_t)(r->runs >> 8);
    p[7] = (uint8_t)r->best_score; p[8] = (uint8_t)(r->best_score >> 8);
    p[9] = r->best_chain;
    p[10] = r->last_end;
    p[11] = r->flags;
    p[12] = r->jam_songs;
    p[13] = (uint8_t)r->hits; p[14] = (uint8_t)(r->hits >> 8);
    s = plat_fletcher16(p, 15);
    p[15] = (uint8_t)s;
    p[16] = (uint8_t)(s >> 8);
    DISABLE_RAM;
}

void plat_pal_scale(uint16_t *dst, const uint16_t *src, uint8_t n, uint8_t k) {
    uint16_t c;
    uint8_t r, g, b;
    while (n--) {
        c = *src++;
        r = (uint8_t)((uint8_t)((uint8_t)(c & 31) * k) >> 3);
        g = (uint8_t)((uint8_t)((uint8_t)((c >> 5) & 31) * k) >> 3);
        b = (uint8_t)((uint8_t)((uint8_t)((c >> 10) & 31) * k) >> 3);
        *dst++ = (uint16_t)(r | ((uint16_t)g << 5) | ((uint16_t)b << 10));
    }
}
