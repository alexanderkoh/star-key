/* gbr.h - the "gbr" controller (D-12): turns note events and a kit into Game Boy register writes, one frame at a
 * time. It is the single source of the sound for the OP-1 preview, the desktop render and the VGM exporter.
 * Integer only, no libc, no heap, no statics, no clock: the caller passes the frame number. C99.
 *
 * Use: gbr_init, then gbr_init_writes (frame 0 power-on), then for every frame f in order: any number of
 * gbr_note_on / gbr_note_off / gbr_cc / gbr_set_* calls for that frame, then gbr_end_frame(f, ...), which returns the
 * register writes of that frame. Same calls give the same writes, in the same order (see gbr_end_frame).
 *
 * Copyright (C) 2026 the Pocket Synth authors. GPL-3.0-or-later with the OP-1 firmware permission
 * (GPL-3.0 section 7; see upstream/LICENSE and upstream/NOTICE). */
#ifndef POCKET_GBR_H
#define POCKET_GBR_H
#include <stdint.h>
#include "kit.h"

/* One register write. reg is the VGM address byte: register address minus 0xFF10 (NR10 = 0 ... NR52 = 0x16,
 * wave RAM $FF30..$FF3F = 0x20..0x2F). */
typedef struct { uint32_t frame; uint8_t reg; uint8_t val; } gbr_write;

#define GBR_MAX_FRAME_WRITES 48   /* upper bound of the writes one gbr_end_frame can return */
#define GBR_INIT_WRITES      21   /* writes of gbr_init_writes */

/* register numbers (VGM addressing) */
enum {
    GBR_NR10 = 0x00, GBR_NR11 = 0x01, GBR_NR12 = 0x02, GBR_NR13 = 0x03, GBR_NR14 = 0x04,
    GBR_NR21 = 0x06, GBR_NR22 = 0x07, GBR_NR23 = 0x08, GBR_NR24 = 0x09,
    GBR_NR30 = 0x0A, GBR_NR31 = 0x0B, GBR_NR32 = 0x0C, GBR_NR33 = 0x0D, GBR_NR34 = 0x0E,
    GBR_NR41 = 0x10, GBR_NR42 = 0x11, GBR_NR43 = 0x12, GBR_NR44 = 0x13,
    GBR_NR50 = 0x14, GBR_NR51 = 0x15, GBR_NR52 = 0x16, GBR_WAVE = 0x20
};

typedef struct {
    uint8_t  on;          /* a note sounds (or rings) */
    uint8_t  ring, rel;   /* the note rings after its key-up (decided at its trigger); its key is up and it rings or fades */
    uint8_t  env0, fade;  /* pulse, noise: the NRx2 the trigger wrote; the fade pace chosen at the trigger (0 none) */
    uint8_t  hilen;       /* 0x40 when the trigger enabled the chip's length counter (kept for the note's later writes) */
    uint8_t  note, vel;   /* the sounding note */
    uint8_t  trig_pend, pnote, pvel;  /* a note-on waits for the frame end */
    uint8_t  off_pend;    /* a note-off waits (a note-off never acts in the frame of its own trigger: DX-4) */
    uint8_t  step_idx, step_cnt, vib_pos, has_val, hw;
    uint8_t  duty, val;   /* current step values: NRx1 duty bits; NR32 level or NR43 */
    int8_t   semi;        /* current step semitone offset */
    uint16_t age;         /* frames since the trigger */
    uint16_t sw_acc;      /* software chip-sweep accumulator */
    int16_t  period;      /* last written 11-bit period */
    int16_t  psw, esw;    /* accumulated pitch sweep, emulated chip sweep (period steps) */
    uint8_t  w_duty, w_lvl, w_nr43;  /* last written duty bits, NR32, NR43 */
    uint16_t level;       /* channel level, 0..32767 (CC 53-56) */
} gbr_ch;

typedef struct {
    kit      k;
    kit_rec  rec;
    gbr_ch   c[KIT_CHANNELS];
    uint8_t  nr50, nr51, nr10;       /* last written */
    uint8_t  wave_reload;            /* wave RAM must be rewritten at the next frame end */
} gbr;

/* gbr_init: reset the controller with kit `k` and record `r` (copied). Nothing sounds; no write is made. */
void gbr_init(gbr *g, const kit *k, const kit_rec *r);

/* gbr_init_writes: the frame-0 power-on writes into out[GBR_INIT_WRITES]: NR52 0x80, NR50, NR51, NR30 0x00, the 16
 * wave bytes ending at $FF3F, NR30 0x80. Returns GBR_INIT_WRITES. */
uint32_t gbr_init_writes(gbr *g, gbr_write *out);

/* gbr_frame_of: the export frame of a midiseq position (DX-2 option B), floor(pos * 262144 / 193554900), exact,
 * without a 64-bit divide. */
uint32_t gbr_frame_of(uint32_t pos);

/* gbr_track_channel: the channel 0..3 that MIDI Tape track 0..3 plays (record word 4). */
int gbr_track_channel(const gbr *g, int track);

/* gbr_set_kit: replace the whole kit (a kit change). A changed wave is reloaded at the next frame end (channel 3
 * stops, 16 bytes load, it is switched on again and a sounding note is triggered again in the same frame, spec 5.5;
 * a note-on queued in that frame is kept). Sounding notes keep their old values until their next trigger. */
void gbr_set_kit(gbr *g, const kit *k);

/* gbr_set_inst: replace one channel instrument; it takes effect at that channel's next trigger. */
void gbr_set_inst(gbr *g, int ch, const kit_inst *in);

/* gbr_set_rec: replace the record (master volume, profile, compatibility, map). */
void gbr_set_rec(gbr *g, const kit_rec *r);

/* gbr_note_on: channel ch 0..3 plays `note` (0..127, clamped) with velocity `vel` (0..127, clamped). Monophonic: the
 * last note-on of a frame wins. */
void gbr_note_on(gbr *g, int ch, int note, int vel);

/* gbr_note_off: key-up of `note` on channel ch. Dropped when `note` is not the channel's current note (a later
 * note-on took the channel). It acts at the next frame end, but never in the frame of the note's own trigger. */
void gbr_note_off(gbr *g, int ch, int note);

/* gbr_cc: channel level 0..32767 (CC 53-56), scales the initial volume of the next trigger. */
void gbr_cc(gbr *g, int ch, int level);

/* gbr_end_frame: close frame `frame`. Appends the frame's writes to out (at most GBR_MAX_FRAME_WRITES), all stamped
 * `frame`, and returns how many. Order: channel 0, 1, 2, 3, then master (NR50, NR51 when changed). Within a channel:
 * sweep and instrument registers (NR10 when changed; duty; envelope or wave level or noise shape), then period low,
 * then period high (with the trigger bit on a trigger). A note end is, by the instrument's note_end: nothing (a ring), a
 * falling NRx2 of the release pace from the volume now then the retrigger (a fade, pulse and noise), or NRx2 0x08 then
 * the retrigger (a cut, DX-5) or NR32 0x00 (wave). */
uint32_t gbr_end_frame(gbr *g, uint32_t frame, gbr_write *out);

/* gbr_hash_add / gbr_hash: FNV-1a (32 bit) over the writes' (frame little-endian, reg, val); start with
 * GBR_HASH_INIT. */
#define GBR_HASH_INIT 2166136261u
uint32_t gbr_hash_add(uint32_t h, const gbr_write *w);
uint32_t gbr_hash(const gbr_write *w, uint32_t n);

/* gbr_write_ok: 1 if the write is inside the Butano-safe register profile (VGM_EXPORT_SPECIFICATION section 5):
 * a known register (not NR20, NR40 or $FF27-$FF2F), NR30 0x00 or 0x80, NR32 bit 7 clear, NRx4 length bit clear,
 * NR43 shift <= 13, NR52 only 0x80. With native != 0 the hardware length bits (NRx4 bit 6) are allowed. */
int gbr_write_ok(uint8_t reg, uint8_t val, int native);

#endif
