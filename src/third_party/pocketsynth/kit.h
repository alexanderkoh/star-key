/* kit.h - the Pocket Synth "kit": four channel instruments, one wave and four step tables in the 192 bytes of engine
 * data of one OP-1 sound, plus the 16-word record. Layout v1, exactly as research/INSTRUMENT_SPECIFICATION.md
 * sections 2 and 3 give it (D-04). Integer only, no libc, no heap, C99.
 *
 * Copyright (C) 2026 the Pocket Synth authors. GPL-3.0-or-later with the OP-1 firmware permission
 * (GPL-3.0 section 7; see upstream/LICENSE and upstream/NOTICE). */
#ifndef POCKET_KIT_H
#define POCKET_KIT_H
#include <stdint.h>

#define KIT_DATA_SIZE    192     /* engine data size, bytes */
#define KIT_MAGIC0       0x50    /* 'P' */
#define KIT_MAGIC1       0x4B    /* 'K' */
#define KIT_VERSION      1
#define KIT_CHANNELS     4       /* 0 pulse 1, 1 pulse 2, 2 wave, 3 noise */
#define KIT_STEPS        7       /* steps in one step table */
#define KIT_REC_WORDS    16      /* int16 words of the engine record */

/* byte offsets inside the 192 bytes (spec section 3) */
#define KIT_OFF_MAGIC    0
#define KIT_OFF_VERSION  2
#define KIT_OFF_FLAGS    3
#define KIT_OFF_INST     4       /* 4 x 20 bytes */
#define KIT_INST_SIZE    20
#define KIT_OFF_WAVE     84      /* 16 bytes, high nibble first, the order of $FF30-$FF3F */
#define KIT_OFF_STEPS    100     /* 4 x 16 bytes */
#define KIT_STEP_SIZE    16
#define KIT_OFF_RESERVED 164     /* 28 bytes, 0 */

/* channel types (instrument byte 0) */
#define KIT_TYPE_PULSE   0
#define KIT_TYPE_WAVE    1
#define KIT_TYPE_NOISE   2

/* flags (byte 3) */
#define KIT_FLAG_WAVE_EDITED 0x01

/* One channel instrument (spec section 3.1). Fields holding a register value use that register's bit layout. */
typedef struct {
    uint8_t type;          /* KIT_TYPE_*; must match the channel (pulse 0/1, wave 2, noise 3) */
    uint8_t env;           /* NRx2 layout: bits 7-4 initial volume, bit 3 up, bits 2-0 pace (pulse, noise) */
    uint8_t duty;          /* NRx1 bits 7-6 (pulse); other bits 0 */
    uint8_t wave_level;    /* NR32 bits 6-5: 0 mute, 0x20 100 %, 0x40 50 %, 0x60 25 % (wave) */
    uint8_t sweep;         /* NR10 layout (pulse 1): bits 6-4 pace, bit 3 down, bits 2-0 step */
    uint8_t noise;         /* NR43 layout: bits 7-4 shift (0-13), bit 3 7-bit mode, bits 2-0 divider (noise) */
    uint8_t noise_fixed;   /* 0 noise pitch follows the keyboard, 1 fixed to `noise` */
    uint8_t pan;           /* NR51 bits for this channel: bit 0 right, bit 1 left; 0 counts as both */
    int8_t  transpose;     /* semitones, -24..+24 */
    int8_t  detune;        /* period steps after the semitone lookup, -8..+8 (not noise) */
    uint8_t velocity;      /* 0 ignore, 1 scale the initial volume by velocity */
    uint8_t note_end;      /* key-up: wave 0 cut, 1 ring; pulse and noise 0 cut, 1..7 fade out (pace n, each volume step n/64 s); gbr.c rings() */
    uint8_t vib_depth;     /* period steps, 0 off */
    uint8_t vib_timing;    /* low nibble: frames per quarter cycle 1..15; high nibble: delay in frames */
    int8_t  pitch_sweep;   /* software sweep, period steps per frame, 0 off */
    uint8_t step_speed;    /* frames per step 1..15, 0 = step table off */
    uint8_t hw_length;     /* hardware length, 0 off (profile-native only). Wave stores the step count minus 1, so a
                            * wave length of exactly 1 step cannot be expressed (stored 0 means off); noise 1..64 can */
} kit_inst;

/* One step table (spec section 3.2): up to 7 steps run at the frame rate. */
typedef struct {
    uint8_t length;        /* 0..7, 0 = empty */
    uint8_t loop;          /* loop step 0..6, 7 = no loop (hold the last step) */
    int8_t  semi[KIT_STEPS];   /* semitone offset of each step */
    uint8_t val[KIT_STEPS];    /* duty (NRx1 bits 7-6), NR32 level, or NR43; 0xFF = unchanged */
} kit_steps;

/* The whole kit. */
typedef struct {
    uint8_t   flags;                       /* KIT_FLAG_* */
    kit_inst  inst[KIT_CHANNELS];
    uint8_t   wave[16];                    /* 32 x 4-bit samples, high nibble first */
    kit_steps steps[KIT_CHANNELS];
} kit;

/* Kit-wide settings, the 16-word record (spec section 2). 0 always means the default. */
enum {
    KIT_R_VERSION = 0,   /* layout version, 0 = v1 */
    KIT_R_PROFILE = 1,   /* 0 GBA, 1 GBC, 2 DMG */
    KIT_R_COMPAT  = 2,   /* 0 common subset, 1 profile-native */
    KIT_R_MASTER  = 3,   /* NR50 volume, 0 = 7, else 1..7 */
    KIT_R_MAP     = 4,   /* channel map, 0 = strict, else 2 bits per track */
    KIT_R_SOURCE  = 5,   /* 0 on (a track's note plays that track's channel; any other note plays the edited channel), 1 off (every note plays the edited channel) */
    KIT_R_EDITED  = 6,   /* edited channel 0..3 */
    KIT_R_GRID    = 7,   /* 0 notes start on the export frame, 1 live keys immediate */
    KIT_R_COUNTER = 8    /* change counter */
};

typedef struct { int16_t r[KIT_REC_WORDS]; } kit_rec;

/* Result codes of kit_unpack. */
enum { KIT_OK = 0, KIT_ERR_SIZE = 1, KIT_ERR_MAGIC = 2, KIT_ERR_VERSION = 3 };

/* kit_default: fill `k` with the factory default kit (pulse 50 % and 25 %, wave triangle, noise, empty tables). */
void kit_default(kit *k);

/* kit_rec_default: all 16 words 0. */
void kit_rec_default(kit_rec *r);

/* kit_pack: write the 192-byte engine data for `k` into `out` (reserved bytes 0). */
void kit_pack(const kit *k, uint8_t out[KIT_DATA_SIZE]);

/* kit_unpack: read engine data of `n` bytes. On KIT_OK `k` holds the kit. On any error `k` is set to the factory
 * default and the code says why: KIT_ERR_SIZE (n != 192), KIT_ERR_MAGIC, KIT_ERR_VERSION. The caller shows that the
 * default is in use. Values are not range-checked here; see kit_check. */
int kit_unpack(kit *k, const uint8_t *in, uint32_t n);

/* kit_check: 0 if every field of `k` is in range, else a nonzero code for the first problem found (a stable number
 * per field, listed in kit.c). Used by importers and tests; the controller also clamps what it reads. */
int kit_check(const kit *k);

/* kit_period_writers: 1 if anything but the chip sweep writes pulse 1's period (vibrato, the software pitch sweep, a step
 * table that moves the pitch): then the chip sweep cannot be used (D-06). */
int kit_period_writers(const kit *k);

/* kit_chip_sweep_down: 1 if pulse 1 runs the chip's down sweep (pace and shift set, down bit, nothing else writing the
 * period). The up sweep depends on the note (it must not overflow) and is not decided here. */
int kit_chip_sweep_down(const kit *k);

/* kit_channel_type: the instrument type that channel ch (0..3) must have. */
uint8_t kit_channel_type(int ch);

/* kit_rec_check: 0 if the record's words are in range (spec section 2), else 1 + the word index. */
int kit_rec_check(const kit_rec *r);

/* kit_rec_master: the NR50 volume 1..7 the record asks for (word 3, 0 = 7). */
int kit_rec_master(const kit_rec *r);

/* kit_rec_channel_of_track: the channel (0..3) a MIDI Tape track 0..3 plays, from word 4 (0 = strict map, else
 * 2 bits per track, track 0 in bits 1-0). */
int kit_rec_channel_of_track(const kit_rec *r, int track);

/* kit_equal: 1 if every field of a and b is equal. */
int kit_equal(const kit *a, const kit *b);

#endif
