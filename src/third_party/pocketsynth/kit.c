/* kit.c - kit layout v1 (see kit.h). Integer only, no libc.
 * Copyright (C) 2026 the Pocket Synth authors. GPL-3.0-or-later with the OP-1 firmware permission
 * (GPL-3.0 section 7; see upstream/LICENSE and upstream/NOTICE). */
#include "kit.h"

static void zero(uint8_t *p, uint32_t n) { while (n--) *p++ = 0; }

uint8_t kit_channel_type(int ch)
{
    return ch == 2 ? KIT_TYPE_WAVE : ch == 3 ? KIT_TYPE_NOISE : KIT_TYPE_PULSE;
}

void kit_rec_default(kit_rec *r)
{
    int i;
    for (i = 0; i < KIT_REC_WORDS; i++) r->r[i] = 0;
}

void kit_default(kit *k)
{
    int c, i;
    uint8_t *p = (uint8_t *)k;
    for (i = 0; i < (int)sizeof *k; i++) p[i] = 0;
    for (c = 0; c < KIT_CHANNELS; c++) {
        kit_inst *n = &k->inst[c];
        n->type = kit_channel_type(c);
        n->env = 0xF3;                 /* volume 15, down, pace 3 */
        n->velocity = 1;
        n->vib_timing = 4;
        n->step_speed = 1;
        k->steps[c].loop = 7;
    }
    k->inst[0].duty = 0x80;            /* 50 % */
    k->inst[1].duty = 0x40;            /* 25 % */
    k->inst[2].env = 0;
    k->inst[2].wave_level = 0x20;      /* 100 % */
    k->inst[3].env = 0xF1;
    k->inst[3].noise = 0x51;           /* shift 5, 15-bit, divider 1 */
    for (i = 0; i < 8; i++) {          /* triangle: 0 1 2 .. F F E .. 0 as 32 nibbles */
        k->wave[i] = (uint8_t)(((2 * i) << 4) | (2 * i + 1));
        k->wave[8 + i] = (uint8_t)(((15 - 2 * i) << 4) | (14 - 2 * i));
    }
}

void kit_pack(const kit *k, uint8_t out[KIT_DATA_SIZE])
{
    int c, i;
    zero(out, KIT_DATA_SIZE);
    out[KIT_OFF_MAGIC] = KIT_MAGIC0;
    out[KIT_OFF_MAGIC + 1] = KIT_MAGIC1;
    out[KIT_OFF_VERSION] = KIT_VERSION;
    out[KIT_OFF_FLAGS] = (uint8_t)(k->flags & KIT_FLAG_WAVE_EDITED);
    for (c = 0; c < KIT_CHANNELS; c++) {
        const kit_inst *n = &k->inst[c];
        uint8_t *o = out + KIT_OFF_INST + c * KIT_INST_SIZE;
        o[0] = n->type;        o[1] = n->env;         o[2] = n->duty;        o[3] = n->wave_level;
        o[4] = n->sweep;       o[5] = n->noise;       o[6] = n->noise_fixed; o[7] = n->pan;
        o[8] = (uint8_t)n->transpose;                 o[9] = (uint8_t)n->detune;
        o[10] = n->velocity;   o[11] = n->note_end;   o[12] = n->vib_depth;  o[13] = n->vib_timing;
        o[14] = (uint8_t)n->pitch_sweep;              o[15] = n->step_speed; o[16] = n->hw_length;
    }
    for (i = 0; i < 16; i++) out[KIT_OFF_WAVE + i] = k->wave[i];
    for (c = 0; c < KIT_CHANNELS; c++) {
        const kit_steps *s = &k->steps[c];
        uint8_t *o = out + KIT_OFF_STEPS + c * KIT_STEP_SIZE;
        o[0] = (uint8_t)((s->length & 7) | ((s->loop & 7) << 4));
        for (i = 0; i < KIT_STEPS; i++) {
            o[1 + 2 * i] = (uint8_t)s->semi[i];
            o[2 + 2 * i] = s->val[i];
        }
    }
}

int kit_unpack(kit *k, const uint8_t *in, uint32_t n)
{
    int c, i, err = KIT_OK;
    if (n != KIT_DATA_SIZE) err = KIT_ERR_SIZE;
    else if (in[KIT_OFF_MAGIC] != KIT_MAGIC0 || in[KIT_OFF_MAGIC + 1] != KIT_MAGIC1) err = KIT_ERR_MAGIC;
    else if (in[KIT_OFF_VERSION] != KIT_VERSION) err = KIT_ERR_VERSION;
    if (err) { kit_default(k); return err; }
    kit_default(k);
    k->flags = (uint8_t)(in[KIT_OFF_FLAGS] & KIT_FLAG_WAVE_EDITED);
    for (c = 0; c < KIT_CHANNELS; c++) {
        kit_inst *d = &k->inst[c];
        const uint8_t *o = in + KIT_OFF_INST + c * KIT_INST_SIZE;
        d->type = o[0];        d->env = o[1];         d->duty = o[2];        d->wave_level = o[3];
        d->sweep = o[4];       d->noise = o[5];       d->noise_fixed = o[6]; d->pan = o[7];
        d->transpose = (int8_t)o[8];                  d->detune = (int8_t)o[9];
        d->velocity = o[10];   d->note_end = o[11];   d->vib_depth = o[12];  d->vib_timing = o[13];
        d->pitch_sweep = (int8_t)o[14];               d->step_speed = o[15]; d->hw_length = o[16];
    }
    for (i = 0; i < 16; i++) k->wave[i] = in[KIT_OFF_WAVE + i];
    for (c = 0; c < KIT_CHANNELS; c++) {
        kit_steps *s = &k->steps[c];
        const uint8_t *o = in + KIT_OFF_STEPS + c * KIT_STEP_SIZE;
        s->length = (uint8_t)(o[0] & 7);
        s->loop = (uint8_t)((o[0] >> 4) & 7);
        for (i = 0; i < KIT_STEPS; i++) {
            s->semi[i] = (int8_t)o[1 + 2 * i];
            s->val[i] = o[2 + 2 * i];
        }
    }
    return KIT_OK;
}

int kit_check(const kit *k)
{
    int c, i;
    for (c = 0; c < KIT_CHANNELS; c++) {
        const kit_inst *n = &k->inst[c];
        const kit_steps *s = &k->steps[c];
        if (n->type != kit_channel_type(c)) return 1;
        if (n->duty & 0x3F) return 3;
        if ((n->wave_level & 0x9F) || n->wave_level > 0x60) return 4;
        if (n->sweep & 0x80) return 5;
        if ((n->noise >> 4) > 13) return 6;
        if (n->noise_fixed > 1) return 7;
        if (n->pan > 3) return 8;
        if (n->transpose < -24 || n->transpose > 24) return 9;
        if (n->detune < -8 || n->detune > 8) return 10;
        if (n->velocity > 1) return 11;
        if (n->note_end > (c == 2 ? 1 : 7)) return 12;
        if ((n->vib_timing & 15) == 0 && n->vib_depth) return 14;
        if (n->step_speed > 15) return 16;
        if (s->length > KIT_STEPS) return 18;
        if (s->loop > 7 || (s->loop != 7 && s->loop >= s->length && s->length)) return 19;
        for (i = 0; i < KIT_STEPS; i++)
            if (s->semi[i] < -64 || s->semi[i] > 64) return 20;
    }
    return 0;
}

int kit_rec_check(const kit_rec *r)
{
    const int16_t *w = r->r;
    if (w[KIT_R_VERSION] != 0) return 1 + KIT_R_VERSION;
    if (w[KIT_R_PROFILE] < 0 || w[KIT_R_PROFILE] > 2) return 1 + KIT_R_PROFILE;
    if (w[KIT_R_COMPAT] < 0 || w[KIT_R_COMPAT] > 1) return 1 + KIT_R_COMPAT;
    if (w[KIT_R_MASTER] < 0 || w[KIT_R_MASTER] > 7) return 1 + KIT_R_MASTER;
    if (w[KIT_R_MAP] < 0 || w[KIT_R_MAP] > 255) return 1 + KIT_R_MAP;
    if (w[KIT_R_SOURCE] < 0 || w[KIT_R_SOURCE] > 1) return 1 + KIT_R_SOURCE;
    if (w[KIT_R_EDITED] < 0 || w[KIT_R_EDITED] > 3) return 1 + KIT_R_EDITED;
    if (w[KIT_R_GRID] < 0 || w[KIT_R_GRID] > 1) return 1 + KIT_R_GRID;
    return 0;
}

int kit_rec_master(const kit_rec *r)
{
    int v = r->r[KIT_R_MASTER];
    return (v >= 1 && v <= 7) ? v : 7;
}

int kit_rec_channel_of_track(const kit_rec *r, int track)
{
    int m = r->r[KIT_R_MAP];
    if (track < 0 || track > 3) return 0;
    if (m == 0) return track;
    return (m >> (2 * track)) & 3;
}

int kit_equal(const kit *a, const kit *b)
{
    uint8_t x[KIT_DATA_SIZE], y[KIT_DATA_SIZE];
    int i;
    kit_pack(a, x);
    kit_pack(b, y);
    for (i = 0; i < KIT_DATA_SIZE; i++)
        if (x[i] != y[i]) return 0;
    return 1;
}

int kit_period_writers(const kit *k)
{
    const kit_inst *in = &k->inst[0];
    const kit_steps *t = &k->steps[0];
    int i;
    if (in->vib_depth || in->pitch_sweep) return 1;
    if (in->step_speed && t->length) for (i = 0; i < t->length && i < KIT_STEPS; i++) if (t->semi[i]) return 1;
    return 0;
}

int kit_chip_sweep_down(const kit *k)
{
    const kit_inst *in = &k->inst[0];
    return ((in->sweep >> 4) & 7) && (in->sweep & 7) && (in->sweep & 8) && !kit_period_writers(k);
}
