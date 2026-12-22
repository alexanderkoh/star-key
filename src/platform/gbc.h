/* GBC platform layer: speed switch, calibrated timer, test mailbox. */
#ifndef GBC_PLATFORM_H
#define GBC_PLATFORM_H

#include <stdint.h>

/* Timer ticks: TIMA runs at CPU clock / 256, so one tick is 256 CPU
 * T-cycles (64 M-cycles) at either speed. Normal speed: 16384 ticks/s.
 * Double speed: 32768 ticks/s. Overflow interrupts come every 16384
 * M-cycles, so code may keep interrupts off for less than that. */
#define TICKS_PER_SEC_NORMAL 16384UL
#define TICKS_PER_SEC_DOUBLE 32768UL
#define MCYCLES_PER_TICK 64

extern uint8_t plat_is_cgb;   /* 1 when the console reported CGB in A at boot */
extern uint8_t plat_double;   /* 1 while in double-speed mode */

void plat_init(void);
void plat_set_double(uint8_t on);
uint32_t plat_ticks(void);
/* The low 16 bits of plat_ticks, cheaper: for timing parts of a frame. */
uint16_t plat_ticks16(void);
uint32_t plat_ticks_per_sec(void);
/* Tenths of a second for a tick delta at the current speed. */
uint16_t plat_tenths(uint32_t ticks);
/* Milliseconds for a tick delta at the current speed (saturates). */
uint32_t plat_ms(uint32_t ticks);

/* Intent nonce: a counter kept in battery-backed cartridge RAM.
 * plat_nonce_peek gives the next one and stores nothing (the review screen);
 * plat_nonce_next takes it and stores it (on Sign, before signing). Starts
 * again at 1 if that RAM is blank or damaged (no battery, a fresh save
 * file), so it orders signatures from one cartridge but is not a replay
 * guarantee on its own. */
uint32_t plat_nonce_peek(void);
uint32_t plat_nonce_next(void);

/* The minigames' record, in cartridge RAM from 0xA100, well clear of the
 * nonce's nine bytes at 0xA000: "GBCR", a version byte (2), these ten bytes,
 * then a Fletcher-16 checksum of the fifteen before it. A version 1 record
 * (the same without hits) still loads, with no hits. It holds counts and
 * choices only, never a press or its timing. Load returns 0, with the record
 * zeroed, when the RAM is blank or damaged: the cartridge greets a stranger.
 * Pointers must be to WRAM. */
typedef struct {
    uint16_t runs;         /* cartridge runs finished */
    uint16_t best_score;
    uint8_t best_chain;
    uint8_t last_end;      /* REC_END_* */
    uint8_t flags;         /* REC_FOUND, REC_CALM */
    uint8_t jam_songs;     /* Jam songs finished, stops at 255 */
    uint16_t hits;         /* hits taken in the cartridge, all runs, stops at 65535 */
} plat_record_t;
#define REC_FOUND 1        /* Jam's takeover has happened: it comes once (both games are on the menu from the start) */
#define REC_CALM  2        /* calm mode chosen */
/* TRI to HEX: lost to that shape, in version 1, when a run could be lost. */
enum { REC_END_NONE, REC_END_TIME, REC_END_TRI, REC_END_SQUARE, REC_END_HEX, REC_END_LEFT };
#define REC_ADDR 0xA100u
/* dst[i] = src[i] at k/8 of its brightness (k 0..8), n colours (RGB555).
 * Bank 0, so src may be const data in the caller's bank. Palette RAM ignores
 * writes while a line is drawn, and this takes milliseconds: fill dst ahead,
 * then write it at the start of VBlank. */
void plat_pal_scale(uint16_t *dst, const uint16_t *src, uint8_t n, uint8_t k);
uint8_t plat_record_load(plat_record_t *r);
/* Fletcher-16 (mod 255) of n bytes: the records' checksum, low byte first
 * when stored. Bank 0: p may be cartridge RAM. */
uint16_t plat_fletcher16(volatile const uint8_t *p, uint8_t n);
void plat_record_save(const plat_record_t *r);

/* A note from whoever reads the QR codes and acts on them (the page's wallet,
 * docs/PAY.md), left in cartridge RAM at 0xA300, clear of the nonce, the
 * games' record and the account record: "SKM", a kind, a length (at most
 * MSG_MAX), then that many characters. The page's emulator writes it; a real
 * cartridge has nobody to write it and never sees one. plat_msg_take copies
 * the text to dst (MSG_MAX + 1 bytes of WRAM, NUL-ended), erases the note and
 * returns its kind, or 0 when there is none. Text only: it is shown, never
 * acted on. */
#define MSG_ADDR   0xA300u
#define MSG_MAX    108
#define MSG_RESULT 1   /* a screen of its own: first line the title, '\n' between lines */
#define MSG_NOTE   2   /* one line, in the footer under the code */
uint8_t plat_msg_take(char *dst);

/* Results mailbox in WRAM. The headless test harness finds it by its magic,
 * writes `cmd` to start a test and reads the results back. */
#define MB_MAGIC "STARKEY1"
enum { MB_IDLE = 0, MB_RUNNING = 1, MB_DONE = 2 };
enum { MB_T_KEYGEN, MB_T_SIGN, MB_T_SHA512, MB_T_SHA256, MB_T_VERIFYCAL, MB_T_QR, MB_T_EXTRA1, MB_T_EXTRA2 };

typedef struct {
    char magic[8];
    volatile uint8_t cmd;      /* host -> ROM: command id, cleared when taken */
    volatile uint8_t state;    /* MB_IDLE / MB_RUNNING / MB_DONE */
    uint8_t is_cgb;
    uint8_t double_speed;
    uint8_t pass_mask;         /* bit per check, set = pass */
    uint8_t fail_mask;         /* bit per check, set = fail */
    uint8_t progress;          /* coarse progress for long jobs */
    uint8_t vector;            /* which test vector the outputs belong to */
    uint32_t ticks[8];         /* timer ticks per measurement (see MB_T_*) */
    uint16_t frames[8];        /* VBlank counts per measurement */
    uint8_t pk[32];            /* last computed public key */
    uint8_t sig[64];           /* last computed signature */
    uint8_t hash[64];          /* last computed digest */
    uint16_t msg_len;
    uint8_t msg[256];          /* message that was signed (truncated to 256) */
    uint8_t scratch[64];
} mailbox_t;

extern mailbox_t mb;

#endif
