/* Sound for Jam, see sound.h.
 *
 * Pocket Synth's engine is compiled into this module, so it lands in one
 * bank with the code that calls it. Its files are GPL-3.0-or-later; see
 * src/third_party/pocketsynth/README.md. This file is project code. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <stdint.h>
#include "sound.h"
#include "../third_party/pocketsynth/gbr.c"
#include "../third_party/pocketsynth/kit.c"

static gbr eng;
static kit kt;
static kit_rec rec;
static gbr_write wbuf[GBR_MAX_FRAME_WRITES];
static uint32_t frame_no;

/* The four instrument sets. Each starts from Pocket Synth's default kit. */
static void jam_kit(kit *k, uint8_t s) {
    kit_inst *lead = &k->inst[0], *duo = &k->inst[1], *bass = &k->inst[2], *drum = &k->inst[3];
    uint8_t i;
    kit_default(k);
    for (i = 0; i < KIT_CHANNELS; i++) k->inst[i].velocity = 0;   /* full volume always */
    drum->velocity = 1;     /* drums: the hit's velocity sets its volume */
    drum->env = 0xF1;       /* volume 15, falling one step every 1/64 s */
    drum->note_end = 0;
    switch (s) {
    default:   /* SOFT: steady tones with a late vibrato, short fades */
        lead->duty = 0x80; lead->env = 0xA0; lead->note_end = 3;
        lead->vib_depth = 3; lead->vib_timing = 0xC3;              /* 12 frames late, 3 frames a quarter */
        duo->duty = 0x40; duo->env = 0x70; duo->note_end = 3;
        bass->note_end = 0;                                         /* triangle, cut */
        break;
    case 1:    /* BRIGHT: thin pulses that decay, a saw bass */
        lead->duty = 0x00; lead->env = 0xF1; lead->note_end = 2;
        duo->duty = 0x00; duo->env = 0xB1; duo->note_end = 2;
        for (i = 0; i < 8; i++) {                                   /* saw: 0..F twice */
            k->wave[i] = (uint8_t)(((2 * i) << 4) | (2 * i + 1));
            k->wave[8 + i] = k->wave[i];
        }
        k->flags |= KIT_FLAG_WAVE_EDITED;
        break;
    case 2:    /* ARP: the lead runs root, fifth, octave; a square bass at half level */
        lead->duty = 0x40; lead->env = 0xC0; lead->note_end = 1;
        k->steps[0].length = 3; k->steps[0].loop = 0;
        k->steps[0].semi[0] = 0; k->steps[0].semi[1] = 7; k->steps[0].semi[2] = 12;
        k->steps[0].val[0] = k->steps[0].val[1] = k->steps[0].val[2] = 0xFF;
        lead->step_speed = 3;
        duo->duty = 0x80; duo->env = 0x60; duo->note_end = 1;
        for (i = 0; i < 16; i++) k->wave[i] = i < 8 ? 0xFF : 0x00;
        k->flags |= KIT_FLAG_WAVE_EDITED;
        bass->wave_level = 0x40;
        break;
    case 3:    /* PLUCK: fast decays; the bass level steps down */
        lead->duty = 0x40; lead->env = 0xF2; lead->note_end = 1;
        duo->duty = 0x80; duo->env = 0xC2; duo->note_end = 1;
        k->steps[2].length = 5; k->steps[2].loop = 7;
        for (i = 0; i < 5; i++) k->steps[2].semi[i] = 0;
        k->steps[2].val[0] = 0x20; k->steps[2].val[1] = 0x20; k->steps[2].val[2] = 0x40;
        k->steps[2].val[3] = 0x40; k->steps[2].val[4] = 0x60;
        bass->step_speed = 4;
        break;
    }
}

static void apply(const gbr_write *w, uint16_t n) {
#if defined(__SDCC)
    while (n--) {
        *(volatile uint8_t *)(0xFF10u + w->reg) = w->val;
        w++;
    }
#else
    (void)w; (void)n;
#endif
}

void snd_start(uint8_t sound) BANKED {
    uint16_t n;
    jam_kit(&kt, sound);
    kit_rec_default(&rec);
    gbr_init(&eng, &kt, &rec);
    n = (uint16_t)gbr_init_writes(&eng, wbuf);
    apply(wbuf, n);
    frame_no = 1;
}

void snd_sound(uint8_t sound) BANKED {
    jam_kit(&kt, sound);
}

void snd_sound_apply(void) BANKED {
    gbr_set_kit(&eng, &kt);
}

void snd_note(uint8_t ch, uint8_t note, uint8_t on) BANKED {
    if (on) gbr_note_on(&eng, ch, note, 127);
    else gbr_note_off(&eng, ch, note);
}

void snd_frame(void) BANKED {
    uint16_t n = (uint16_t)gbr_end_frame(&eng, frame_no++, wbuf);
    apply(wbuf, n);
}

void snd_drum(uint8_t note, uint8_t vel) BANKED {
    gbr_note_on(&eng, 3, note, vel);
}

void snd_stop(void) BANKED {
#if defined(__SDCC)
    *(volatile uint8_t *)0xFF26u = 0x00;   /* NR52: sound chip off, every register cleared */
#endif
}

/* ---- scenarios ---------------------------------------------------------- */

typedef struct { uint8_t frame, ch, note, on; } ev_t;

/* Jam-like playing for each sound: lead with pitch changes and a short tap,
 * the second voice, the bass, overlaps, and a sound change at frame 150
 * (a new wave reloads mid-note). */
static const ev_t jam_events[] = {
    { 2, 0, 60, 1 }, { 2, 2, 36, 1 },
    { 14, 0, 64, 1 }, { 14, 0, 60, 0 },          /* pitch up while held: the off is for the old note */
    { 30, 0, 64, 0 }, { 31, 2, 36, 0 },
    { 40, 0, 67, 1 }, { 40, 1, 72, 1 }, { 40, 2, 43, 1 },
    { 41, 0, 67, 0 },                             /* a tap one frame long */
    { 70, 1, 72, 0 }, { 75, 2, 43, 0 },
    { 90, 0, 69, 1 }, { 96, 0, 72, 1 }, { 96, 0, 69, 0 },
    { 120, 0, 72, 0 },
    { 140, 0, 62, 1 }, { 140, 2, 38, 1 },
    { 175, 0, 62, 0 }, { 180, 2, 38, 0 },
};

/* The backing beat: kick, snare and hat at their velocities on the noise
 * channel over a bass line, with retriggers before the last hit faded. */
typedef struct { uint8_t frame, ch, note, vel; } hit_t;   /* vel 0: note off */
static const hit_t beat_events[] = {
    { 1, 3, 46, 120 }, { 1, 2, 36, 127 },
    { 16, 3, 78, 36 },
    { 31, 3, 62, 90 }, { 31, 2, 36, 0 },
    { 46, 3, 78, 36 }, { 46, 2, 43, 127 },
    { 61, 3, 46, 120 }, { 66, 3, 46, 120 },     /* a hit while the last one still rings */
    { 76, 3, 78, 36 }, { 76, 2, 43, 0 }, { 76, 2, 48, 127 },
    { 91, 3, 62, 90 },
    { 106, 3, 78, 36 }, { 106, 2, 48, 0 },
    { 121, 3, 46, 1 }, { 136, 3, 62, 127 },     /* the quietest and loudest velocities */
};

static uint32_t hash_writes(uint32_t h, uint16_t n, uint16_t *count) {
    uint16_t i;
    for (i = 0; i < n; i++) h = gbr_hash_add(h, &wbuf[i]);
    *count += n;
    return h;
}

uint32_t snd_scenario(uint8_t which, uint16_t *writes) BANKED {
    uint32_t h = GBR_HASH_INIT, f;
    uint16_t count = 0;
    uint8_t e = 0, sound = (uint8_t)(which - 1);
    if (which == 0) kit_default(&kt); else jam_kit(&kt, which == 5 ? 3 : sound);
    kit_rec_default(&rec);
    gbr_init(&eng, &kt, &rec);
    h = hash_writes(h, (uint16_t)gbr_init_writes(&eng, wbuf), &count);
    for (f = 1; f <= (which == 0 ? 120u : 200u); f++) {
        if (which == 0) {   /* Pocket Synth tests/host/gbr/gbr_test.c, scenario() */
            if (f == 2) { gbr_note_on(&eng, 0, 60, 100); gbr_note_on(&eng, 1, 64, 127); gbr_note_on(&eng, 2, 48, 90); gbr_note_on(&eng, 3, 40, 80); }
            if (f == 10) { gbr_note_on(&eng, 0, 62, 100); gbr_note_off(&eng, 0, 60); }
            if (f == 20) { gbr_note_off(&eng, 0, 62); gbr_note_off(&eng, 1, 64); gbr_note_off(&eng, 2, 48); gbr_note_off(&eng, 3, 40); }
            if (f == 30) { gbr_note_on(&eng, 0, 70, 50); gbr_note_off(&eng, 0, 70); }
            if (f == 40) gbr_cc(&eng, 1, 8000);
            if (f == 41) gbr_note_on(&eng, 1, 67, 127);
        } else if (which == 5) {
            while (e < sizeof beat_events / sizeof beat_events[0] && beat_events[e].frame == f) {
                const hit_t *b = &beat_events[e++];
                if (b->vel) gbr_note_on(&eng, b->ch, b->note, b->vel);
                else gbr_note_off(&eng, b->ch, b->note);
            }
        } else {
            while (e < sizeof jam_events / sizeof jam_events[0] && jam_events[e].frame == f) {
                if (jam_events[e].on) gbr_note_on(&eng, jam_events[e].ch, jam_events[e].note, 127);
                else gbr_note_off(&eng, jam_events[e].ch, jam_events[e].note);
                e++;
            }
            if (f == 150) { jam_kit(&kt, (uint8_t)((sound + 1) % SND_SOUNDS)); gbr_set_kit(&eng, &kt); }
        }
        h = hash_writes(h, (uint16_t)gbr_end_frame(&eng, f, wbuf), &count);
    }
    *writes = count;
    return h;
}
