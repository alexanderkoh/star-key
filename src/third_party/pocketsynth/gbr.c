/* gbr.c - the gbr controller. See gbr.h. Integer only; no division, no libc.
 *
 * Copyright (C) 2026 the Pocket Synth authors. GPL-3.0-or-later with the OP-1 firmware permission
 * (GPL-3.0 section 7; see upstream/LICENSE and upstream/NOTICE).
 *
 * Modified 2026-12-11 for Star Key: the volume scale (sc, vsc and level_value's argument) is int32_t,
 * because it reaches 128 * 32768, which overflows a 16-bit int (SDCC on the Game Boy). Same results where
 * int is 32 bits. */
#include "gbr.h"
#include "gbr_tables.h"

/* first register of each channel's block: NRx1 = base+1, NRx2 = base+2, period low = base+3, high = base+4 */
static const uint8_t base_reg[KIT_CHANNELS] = { 0x00, 0x05, 0x0A, 0x0F };
/* 65536/q rounded up, for q = 0..15 (index 0 unused): turns "x / q" into a multiply (q >= 1) */
static const uint32_t recip[16] = {
    65536, 65536, 32768, 21846, 16384, 13108, 10923, 9363, 8192, 7282, 6554, 5958, 5462, 5042, 4682, 4370
};
static const uint8_t wave_seq[4] = { 0x20, 0x40, 0x60, 0x00 };

typedef struct { gbr_write *w; uint32_t n; uint32_t frame; } sink;

static void emit(sink *s, uint8_t reg, uint8_t val)
{
    s->w[s->n].frame = s->frame;
    s->w[s->n].reg = reg;
    s->w[s->n].val = val;
    s->n++;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void copy_bytes(void *dst, const void *src, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *p = (const uint8_t *)src;
    volatile uint8_t *vd = d;   /* volatile: keep the compiler from turning this loop into a memcpy call */
    uint32_t i;
    for (i = 0; i < n; i++) vd[i] = p[i];
}

static int native(const gbr *g) { return g->rec.r[KIT_R_COMPAT] == 1; }

static uint8_t pan_of(const kit_inst *in) { return (uint8_t)((in->pan & 3) ? (in->pan & 3) : 3); }

static uint8_t nr51_of(const gbr *g)
{
    int c;
    uint8_t v = 0;
    for (c = 0; c < KIT_CHANNELS; c++) {
        uint8_t p = pan_of(&g->k.inst[c]);
        v = (uint8_t)(v | ((p & 1) << c) | (((p >> 1) & 1) << (c + 4)));
    }
    return v;
}

static uint8_t nr50_of(const gbr *g) { return (uint8_t)(kit_rec_master(&g->rec) * 0x11); }

void gbr_init(gbr *g, const kit *k, const kit_rec *r)
{
    uint32_t i;
    uint8_t *p = (uint8_t *)g;
    volatile uint8_t *vp = p;
    for (i = 0; i < sizeof(*g); i++) vp[i] = 0;
    copy_bytes(&g->k, k, sizeof(kit));
    copy_bytes(&g->rec, r, sizeof(kit_rec));
    for (i = 0; i < KIT_CHANNELS; i++) g->c[i].level = 32767;
    g->nr50 = nr50_of(g);
    g->nr51 = nr51_of(g);
}

uint32_t gbr_init_writes(gbr *g, gbr_write *out)
{
    sink s;
    int i;
    s.w = out; s.n = 0; s.frame = 0;
    emit(&s, GBR_NR52, 0x80);
    g->nr50 = nr50_of(g);
    g->nr51 = nr51_of(g);
    emit(&s, GBR_NR50, g->nr50);
    emit(&s, GBR_NR51, g->nr51);
    emit(&s, GBR_NR30, 0x00);
    for (i = 0; i < 16; i++) emit(&s, (uint8_t)(GBR_WAVE + i), g->k.wave[i]);
    emit(&s, GBR_NR30, 0x80);
    g->wave_reload = 0;
    return s.n;
}

/* frame = floor(pos * 65536 / 48388725), which is pos * 262144 / 193554900 in lowest terms. M = floor(2^48 / 48388725)
 * makes q one frame low at most; one exact comparison fixes it. No 64-bit divide. */
static void mul32(uint32_t a, uint32_t b, uint32_t *hi, uint32_t *lo)   /* 32x32 -> 64 bit, no libgcc call */
{
    uint32_t a0 = a & 0xFFFF, a1 = a >> 16, b0 = b & 0xFFFF, b1 = b >> 16;
    uint32_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    uint32_t mid = (p00 >> 16) + (p01 & 0xFFFF) + (p10 & 0xFFFF);
    *lo = (p00 & 0xFFFF) | (mid << 16);
    *hi = p11 + (p01 >> 16) + (p10 >> 16) + (mid >> 16);
}

uint32_t gbr_frame_of(uint32_t pos)
{
    uint32_t h, l, q, nh = pos >> 16, nl = pos << 16;     /* pos * 65536 as nh:nl */
    mul32(pos, 5816953u, &h, &l);                          /* M = floor(2^48 / 48388725) */
    q = h;
    for (;;) {
        mul32(q + 1, 48388725u, &h, &l);
        if (h < nh || (h == nh && l <= nl)) q++;
        else break;
    }
    return q;
}

int gbr_track_channel(const gbr *g, int track) { return kit_rec_channel_of_track(&g->rec, track); }

void gbr_set_kit(gbr *g, const kit *k)
{
    int i, same = 1;
    for (i = 0; i < 16; i++) if (g->k.wave[i] != k->wave[i]) same = 0;
    copy_bytes(&g->k, k, sizeof(kit));
    if (!same) g->wave_reload = 1;   /* the reload and the retrigger of a sounding note happen at the frame end */
}

void gbr_set_inst(gbr *g, int ch, const kit_inst *in)
{
    if (ch < 0 || ch >= KIT_CHANNELS) return;
    copy_bytes(&g->k.inst[ch], in, sizeof(kit_inst));
}

void gbr_set_rec(gbr *g, const kit_rec *r) { copy_bytes(&g->rec, r, sizeof(kit_rec)); }

void gbr_note_on(gbr *g, int ch, int note, int vel)
{
    gbr_ch *c;
    if (ch < 0 || ch >= KIT_CHANNELS) return;
    c = &g->c[ch];
    c->trig_pend = 1;
    c->pnote = (uint8_t)clampi(note, 0, 127);
    c->pvel = (uint8_t)clampi(vel, 0, 127);
    c->off_pend = 0;     /* a note-off at or before the next note-on is dropped */
}

void gbr_note_off(gbr *g, int ch, int note)
{
    gbr_ch *c;
    if (ch < 0 || ch >= KIT_CHANNELS) return;
    c = &g->c[ch];
    note = clampi(note, 0, 127);
    /* a note that is already released (a fade or a ring runs on: c->rel) takes no second key-up: it would fade again from its trigger's volume */
    if (c->trig_pend ? (note == c->pnote) : (c->on && !c->rel && note == c->note)) c->off_pend = 1;
}

void gbr_cc(gbr *g, int ch, int level)
{
    if (ch < 0 || ch >= KIT_CHANNELS) return;
    g->c[ch].level = (uint16_t)clampi(level, 0, 32767);
}

/* the 11-bit period of `note` plus this step's offset, transpose and detune (pulse, wave); octave-folded up */
static int note_period(const gbr *g, int ch, int note, int semi)
{
    const kit_inst *in = &g->k.inst[ch];
    int n = clampi(note + in->transpose + semi, 0, 127);
    const int16_t *tbl = ch == 2 ? gbr_wave_period : gbr_pulse_period;
    int p = tbl[n];
    while (p < 0 && n + 12 <= 127) { n += 12; p = tbl[n]; }
    if (p < 0) p = 0;
    return clampi(p + clampi(in->detune, -8, 8), 0, 2047);
}

static uint8_t noise_nr43(const gbr *g, int note, int semi)
{
    const kit_inst *in = &g->k.inst[3];
    uint8_t v;
    if (in->noise_fixed) v = in->noise;
    else v = (uint8_t)(gbr_noise_nr43[clampi(note + in->transpose + semi, 0, 127)] | (in->noise & 8));   /* the table never has the type bit */
    if ((v >> 4) > 13) v = (uint8_t)((v & 0x0F) | 0xD0);
    return v;
}

static uint8_t level_value(const gbr *g, int ch, int32_t sc)   /* NR32 from the instrument level and the Q15 scale */
{
    int s = 3, shift = sc >= 0x6000 ? 0 : (sc >= 0x3000 ? 1 : (sc >= 0x1000 ? 2 : 3));
    int i;
    for (i = 0; i < 4; i++) if (wave_seq[i] == (g->k.inst[ch].wave_level & 0x60)) s = i;
    s += shift;
    return wave_seq[s > 3 ? 3 : s];
}

static int periodic_offset(const kit_inst *in, const gbr_ch *c, uint8_t *pos_out)
{
    int depth = in->vib_depth, q = in->vib_timing & 15, delay = in->vib_timing >> 4, x, neg = 0, pos;
    if (!depth || c->age <= delay) { *pos_out = 0; return 0; }
    if (q < 1) q = 1;
    pos = c->vib_pos;
    if (pos < q) x = pos;
    else if (pos < 3 * q) x = 2 * q - pos;
    else x = pos - 4 * q;
    if (x < 0) { neg = 1; x = -x; }
    x = (int)(((uint32_t)depth * (uint32_t)x * recip[q]) >> 16);
    *pos_out = (uint8_t)(pos + 1 >= 4 * q ? 0 : pos + 1);
    return neg ? -x : x;
}

/* total period now: note + step + vibrato + pitch sweep + emulated chip sweep */
static int total_period(gbr *g, int ch, int advance)
{
    gbr_ch *c = &g->c[ch];
    const kit_inst *in = &g->k.inst[ch];
    int base = note_period(g, ch, c->note, c->semi);
    int vib;
    uint8_t np;
    vib = periodic_offset(in, c, &np);
    if (advance) c->vib_pos = np;
    if (advance) c->psw = (int16_t)clampi(c->psw + in->pitch_sweep, -2047, 2047);
    if (ch == 0 && !c->hw && (in->sweep & 0x70) && (in->sweep & 7)) {
        int pace = (in->sweep >> 4) & 7, shift = in->sweep & 7, guard = 0;
        if (advance) {
            c->sw_acc = (uint16_t)(c->sw_acc + 137);    /* 128 Hz ticks per 59.7 Hz frame, in 1/64 ticks */
            while (c->sw_acc >= pace * 64 && guard++ < 4) {
                int cur = clampi(base + c->esw, 0, 2047);
                c->sw_acc = (uint16_t)(c->sw_acc - pace * 64);
                c->esw = (int16_t)clampi(c->esw + ((in->sweep & 8) ? -(cur >> shift) : (cur >> shift)), -2047, 2047);
            }
        }
    }
    return clampi(base + vib + c->psw + c->esw, 0, 2047);
}

static void write_length_regs(const gbr *g, int ch, sink *s)   /* wave and noise length, native profile only */
{
    int len = g->k.inst[ch].hw_length;
    if (!native(g) || !len) return;
    /* wave length is stored minus 1 (spec 3.1): stored s counts s+1 steps, so NR31 = 256 - (s+1) */
    if (ch == 2) emit(s, GBR_NR31, (uint8_t)(255 - clampi(len, 0, 255)));
    else if (ch == 3) emit(s, GBR_NR41, (uint8_t)(64 - clampi(len, 1, 64)));
}

/* The chip's own rule (spec 5.3): the channel is switched off when period + (period >> shift) passes 2047, checked at
 * the trigger and again after every sweep write. Up-sweeping from `period` must therefore never reach that: follow the
 * sweep to its end (a stall once period >> shift is 0, or the overflow). 1 if it overflows.
 * So a native chip up-sweep qualifies only when its period does not change (period >> shift is 0). Any up-sweep that
 * moves even once keeps adding on every step, so it eventually overflows. */
static int up_sweep_overflows(int period, int shift)
{
    for (int i = 0; i < 4096; i++) {
        int d = period >> shift;
        if (period + d > 2047) return 1;
        if (!d) return 0;
        period += d;
    }
    return 1;
}

static int rings(const gbr *g, int ch);

static void trigger(gbr *g, int ch, sink *s)
{
    gbr_ch *c = &g->c[ch];
    const kit_inst *in = &g->k.inst[ch];
    const kit_steps *t = &g->k.steps[ch];
    uint8_t b = base_reg[ch];
    int32_t sc, vsc;
    int period = 0, hilen = 0;
    c->on = 1; c->trig_pend = 0;
    c->note = c->pnote; c->vel = c->pvel;
    c->age = 0; c->step_idx = 0; c->step_cnt = 0; c->vib_pos = 0; c->psw = 0; c->esw = 0; c->sw_acc = 0;
    c->semi = 0; c->has_val = 0; c->duty = (uint8_t)(in->duty & 0xC0); c->val = 0;
    if (in->step_speed && t->length) {
        c->semi = t->semi[0];
        if (t->val[0] != 0xFF) { c->has_val = 1; c->val = t->val[0]; if (ch < 2) c->duty = (uint8_t)(t->val[0] & 0xC0); }
    }
    vsc = in->velocity ? c->vel + 1 : 128;
    sc = (vsc * ((int32_t)c->level + 1)) >> 7;
    if (native(g) && in->hw_length) hilen = 0x40;
    c->hilen = (uint8_t)hilen; c->rel = 0;
    if (ch == 0) {   /* chip sweep: down only in the common subset, and only if nothing else writes the period */
        int pace = (in->sweep >> 4) & 7, shift = in->sweep & 7, down = (in->sweep & 8) != 0;
        /* up to the chip only in the native profile on a DMG or GBC; on the GBA, software (spec section 6) */
        int chip_up = native(g) && g->rec.r[KIT_R_PROFILE] != 0;
        /* an up-sweep also needs its end: the period it would run to must stay within 2047, else the software sweep */
        int chip_ok = down || (chip_up && !up_sweep_overflows(total_period(g, 0, 0), shift));
        int use = pace && shift && !kit_period_writers(&g->k) && chip_ok;
        uint8_t want = use ? (uint8_t)(in->sweep & 0x7F) : 0;
        c->hw = (uint8_t)use;
        if (want != g->nr10) { emit(s, GBR_NR10, want); g->nr10 = want; }
    }
    c->ring = (uint8_t)rings(g, ch);   /* after the chip sweep: rings() asks whether pulse 1 has it (c->hw) */
    c->fade = (uint8_t)((ch != 2 && in->note_end && !c->ring && !(ch == 0 && c->hw)) ? (in->note_end > 7 ? 7 : in->note_end) : 0);
    if (ch < 2) {
        uint8_t len = (uint8_t)((native(g) && in->hw_length) ? (64 - clampi(in->hw_length, 1, 64)) : 0);
        int vol = (int)(((in->env >> 4) * sc) >> 15);
        emit(s, (uint8_t)(b + 1), (uint8_t)(c->duty | len));
        c->env0 = (uint8_t)((in->env & 0x0F) | (vol << 4));
        emit(s, (uint8_t)(b + 2), c->env0);
        c->w_duty = c->duty;
    } else if (ch == 2) {
        uint8_t lvl = c->has_val ? (uint8_t)(c->val & 0x60) : level_value(g, 2, sc);
        write_length_regs(g, ch, s);
        emit(s, GBR_NR32, lvl);
        c->w_lvl = lvl;
    } else {
        int vol = (int)(((in->env >> 4) * sc) >> 15);
        uint8_t nr43 = c->has_val ? (uint8_t)((c->val >> 4) > 13 ? ((c->val & 0x0F) | 0xD0) : c->val)
                                  : noise_nr43(g, c->note, c->semi);
        write_length_regs(g, ch, s);
        c->env0 = (uint8_t)((in->env & 0x0F) | (vol << 4));
        emit(s, GBR_NR42, c->env0);
        emit(s, GBR_NR43, nr43);
        c->w_nr43 = nr43;
    }
    if (ch == 3) {
        emit(s, GBR_NR44, (uint8_t)(0x80 | hilen));
        return;
    }
    period = total_period(g, ch, 0);
    c->period = (int16_t)period;
    emit(s, (uint8_t)(b + 3), (uint8_t)(period & 0xFF));
    emit(s, (uint8_t)(b + 4), (uint8_t)(0x80 | hilen | (period >> 8)));
}

/* What happens to a note at its key-up, decided at its trigger (c->ring, c->fade) from the kit the chip got: an edit while
 * the key is held reaches neither.
 * - note_end 0: cut.
 * - the native profile with a hardware length: ring (the length ends the note by itself).
 * - the wave channel without a length: cut (note_end is 0 or 1 there: 1 only matters with a length).
 * - pulse 1 with the chip sweep: a retrigger would start the sweep again, so it keeps the old rule: ring when the
 *   envelope falls (the note ends by itself), else cut.
 * - everything else (pulse 1 and 2, noise, note_end 1..7): the note fades out, see note_end() and c->fade. */
static int rings(const gbr *g, int ch)
{
    const kit_inst *in = &g->k.inst[ch];
    if (!in->note_end) return 0;
    if (native(g) && in->hw_length) return 1;
    if (ch == 2) return 0;
    if (ch == 0 && g->c[0].hw) return !(in->env & 0x08) && (in->env & 0x07);
    return 0;
}

/* The chip envelope's volume now, estimated from the NRx2 the trigger wrote and the frames since. The envelope ticks at
 * 64 Hz and a frame is 1/59.7275 s, so one frame is 64 / 59.7275 = 1.0715 ticks = 4389 / 4096 (integer math, no
 * division: x / e uses the recip table, x is capped at 120 so the product stays in 32 bits and 15 steps are always
 * reached). */
static int env_now(const gbr_ch *c)
{
    int v0 = c->env0 >> 4, e = c->env0 & 7, steps;
    uint32_t x;
    if (!e) return v0;
    x = (((uint32_t)c->age + 1) * 4389u) >> 12;   /* +1: the key-up frame runs note_end(), not run(), so age has not counted it */
    if (x > 120) x = 120;
    steps = (int)((x * recip[e]) >> 16);
    return (c->env0 & 8) ? clampi(v0 + steps, 0, 15) : clampi(v0 - steps, 0, 15);
}

static void note_end(gbr *g, int ch, sink *s)
{
    gbr_ch *c = &g->c[ch];
    uint8_t b = base_reg[ch];
    c->off_pend = 0;
    if (c->ring) { c->rel = 1; return; }     /* ring: runs on until it fades or the next note */
    /* fade: the chip only takes a new envelope at a trigger, so the key-up triggers the note again, from the volume it
     * has now, with a falling envelope of the release pace (no length bit: a note with a running length rings and never
     * gets here). The cost: the pulse duty phase and the noise LFSR restart, a small click on the tail. A note that is
     * already silent is cut below. */
    if (c->fade) {
        int cur = env_now(c);
        if (cur > 0) {
            uint8_t nr2 = (uint8_t)((cur << 4) | c->fade);       /* falling, pace = release */
            if (ch == 3) { emit(s, GBR_NR42, nr2); emit(s, GBR_NR44, 0x80); }
            else { emit(s, (uint8_t)(b + 2), nr2); emit(s, (uint8_t)(b + 4), (uint8_t)(0x80 | (c->period >> 8))); }
            c->rel = 1;
            return;
        }
    }
    c->on = 0;
    if (ch == 2) {
        emit(s, GBR_NR32, 0x00);
        c->w_lvl = 0;
    } else if (ch == 3) {
        emit(s, GBR_NR42, 0x08);
        emit(s, GBR_NR44, 0x80);
    } else {
        if (ch == 0 && g->nr10) { emit(s, GBR_NR10, 0); g->nr10 = 0; }   /* the retrigger must not restart a running sweep */
        emit(s, (uint8_t)(b + 2), 0x08);
        emit(s, (uint8_t)(b + 4), (uint8_t)(0x80 | (c->period >> 8)));
    }
}

static void run(gbr *g, int ch, sink *s)
{
    gbr_ch *c = &g->c[ch];
    const kit_inst *in = &g->k.inst[ch];
    const kit_steps *t = &g->k.steps[ch];
    uint8_t b = base_reg[ch];
    int p, stepped = 0;
    if (c->age < 0xFFFF) c->age++;   /* saturates: the vibrato delay (at most 15) and env_now both read it */
    if (in->step_speed && t->length) {
        int len = t->length > KIT_STEPS ? KIT_STEPS : t->length;
        if (++c->step_cnt >= in->step_speed) {
            int next = c->step_idx + 1;
            c->step_cnt = 0;
            if (next >= len) next = (t->loop < 7 && t->loop < len) ? t->loop : c->step_idx;
            if (next != c->step_idx) {
                c->step_idx = (uint8_t)next;
                c->semi = t->semi[next];
                if (t->val[next] != 0xFF) { c->has_val = 1; c->val = t->val[next]; stepped = 1; }
            }
        }
    }
    if (ch < 2) {
        uint8_t d = (uint8_t)(stepped ? (c->val & 0xC0) : c->duty);
        if (stepped) c->duty = d;
        if (d != c->w_duty) { emit(s, (uint8_t)(b + 1), d); c->w_duty = d; }
    } else if (ch == 2) {
        uint8_t l = (uint8_t)(c->val & 0x60);
        if (stepped && l != c->w_lvl) { emit(s, GBR_NR32, l); c->w_lvl = l; }
    }
    if (ch == 3) {
        uint8_t v;
        if (stepped) v = (uint8_t)((c->val >> 4) > 13 ? ((c->val & 0x0F) | 0xD0) : c->val);
        else if (c->has_val) v = c->w_nr43;
        else v = noise_nr43(g, c->note, c->semi);
        if (v != c->w_nr43) { emit(s, GBR_NR43, v); c->w_nr43 = v; }
        return;
    }
    p = total_period(g, ch, 1);
    if (p != c->period) {
        if ((p & 0xFF) != (c->period & 0xFF)) emit(s, (uint8_t)(b + 3), (uint8_t)(p & 0xFF));
        if ((p >> 8) != (c->period >> 8))     /* no trigger bit, but the length-enable bit stays (native) */
            emit(s, (uint8_t)(b + 4), (uint8_t)(c->hilen | (p >> 8)));
        c->period = (int16_t)p;
    }
}

uint32_t gbr_end_frame(gbr *g, uint32_t frame, gbr_write *out)
{
    sink s;
    int ch, i;
    uint8_t v;
    s.w = out; s.n = 0; s.frame = frame;
    for (ch = 0; ch < KIT_CHANNELS; ch++) {
        gbr_ch *c = &g->c[ch];
        if (ch == 2 && g->wave_reload) {
            emit(&s, GBR_NR30, 0x00);
            for (i = 0; i < 16; i++) emit(&s, (uint8_t)(GBR_WAVE + i), g->k.wave[i]);
            emit(&s, GBR_NR30, 0x80);
            g->wave_reload = 0;
            /* NR30 0x80 does not restart the channel: a held note is triggered again in the same frame (spec 5.5). A
             * note-on queued earlier in the frame already does that. A note whose key is up (a pending note-off, or a
             * ring) ends here, cut: a trigger would start its length again, so each wave edit would sound it anew. */
            if (c->on && !c->trig_pend) {
                if (!c->off_pend && !c->rel) { c->trig_pend = 1; c->pnote = c->note; c->pvel = c->vel; }
                else { c->ring = 0; c->off_pend = 1; }
            }
        }
        if (c->trig_pend) {
            trigger(g, ch, &s);              /* a note-off of this frame waits until the next frame (DX-4) */
        } else {
            int was_on = c->on;
            if (c->on && c->off_pend) note_end(g, ch, &s);
            else if (was_on) run(g, ch, &s);
        }
    }
    v = nr50_of(g);
    if (v != g->nr50) { emit(&s, GBR_NR50, v); g->nr50 = v; }
    v = nr51_of(g);
    if (v != g->nr51) { emit(&s, GBR_NR51, v); g->nr51 = v; }
    return s.n;
}

uint32_t gbr_hash_add(uint32_t h, const gbr_write *w)
{
    uint8_t b[6];
    int i;
    b[0] = (uint8_t)w->frame; b[1] = (uint8_t)(w->frame >> 8); b[2] = (uint8_t)(w->frame >> 16);
    b[3] = (uint8_t)(w->frame >> 24); b[4] = w->reg; b[5] = w->val;
    for (i = 0; i < 6; i++) { h ^= b[i]; h *= 16777619u; }
    return h;
}

uint32_t gbr_hash(const gbr_write *w, uint32_t n)
{
    uint32_t h = GBR_HASH_INIT, i;
    for (i = 0; i < n; i++) h = gbr_hash_add(h, &w[i]);
    return h;
}

int gbr_write_ok(uint8_t reg, uint8_t val, int native_profile)
{
    if (reg >= GBR_WAVE && reg <= GBR_WAVE + 15) return 1;
    if (reg > GBR_NR52 || reg == 0x05 || reg == 0x0F) return 0;
    switch (reg) {
    case GBR_NR30: return val == 0x00 || val == 0x80;
    case GBR_NR32: return (val & 0x9F) == 0;
    case GBR_NR52: return val == 0x80;
    case GBR_NR14: case GBR_NR24: case GBR_NR34: case GBR_NR44:
        return native_profile || !(val & 0x40);
    case GBR_NR43: return (val >> 4) <= 13;
    default: return 1;
    }
}
