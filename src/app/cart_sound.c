/* The cartridge game's sound, see cart_sound.h. Moved out of cart.c, whose
 * bank was full.
 *
 * Written straight to the sound chip: Jam's engine costs 6 to 9 ms a frame
 * there (measured in emulation), over half of what the game has left; this
 * costs a few register writes a frame.
 *
 * The music is a loop of eight chords in a minor key: a bass line on the
 * wave channel and a melody on pulse 1, both wobbling slowly (faster as the
 * chain grows; calm mode keeps it, as it is sound, not light). The game
 * plays along in the same chord: a break plucks its next tone up, the longer
 * the chain the higher (pulse 1), a shot is its root, high and short, a hit
 * the semitone above the root, low and long (pulse 2), and a word a breath
 * of noise. The rule shifts bend it: FAST quickens it, REVERSE runs the
 * melody backwards, SWAP drops it all a semitone. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <gb/hardware.h>
#include "cart_sound.h"

#define NOTE_LO 36   /* the pulse channels go no lower than about 64 Hz */
#define NOTE_HI 96
/* note_x[n - NOTE_LO]: the pulse channels' period for MIDI note n,
 * 2048 - 131072 / Hz. The wave channel plays an octave lower for the same
 * period. */
static const uint16_t note_x[NOTE_HI - NOTE_LO + 1] = {
    44, 157, 263, 363, 457, 547, 631, 711, 786, 856, 923, 986,
    1046, 1102, 1155, 1205, 1253, 1297, 1339, 1379, 1417, 1452, 1486, 1517,
    1547, 1575, 1602, 1627, 1650, 1673, 1694, 1714, 1732, 1750, 1767, 1783,
    1798, 1812, 1825, 1837, 1849, 1860, 1871, 1881, 1890, 1899, 1907, 1915,
    1923, 1930, 1936, 1943, 1949, 1954, 1959, 1964, 1969, 1974, 1978, 1982,
    1985,
};
static const uint8_t tri_wave[16] = { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
                                      0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10 };
/* The wobble: a sine, scaled per note to about 12 cents either way. */
static const int8_t lfo[16] = { 0, 3, 6, 7, 8, 7, 6, 3, 0, -3, -6, -7, -8, -7, -6, -3 };
static const uint8_t lfo_speed[4] = { 6, 9, 14, 22 };   /* 43, 28, 18, 12 frames a cycle */

/* A mood: its chords (three notes a bar, root first), and two bars of bass
 * and melody, a step each. A step names a chord tone: 0 to 2 the chord, 3 to
 * 5 an octave up, 6 to 8 two; the bass plays an octave below the chord, the
 * melody lead_oct above. */
#define HOLD 0xFF
#define REST 0xFE
typedef struct {
    uint8_t step;         /* frames a step */
    uint8_t bar;          /* steps a bar */
    uint8_t lead_oct;     /* semitones above the chord */
    uint8_t lead_duty;    /* NR11 */
    uint8_t lead_env;     /* NR12: the melody's level and how fast it dies */
    uint8_t beat;         /* a thump on the noise channel at these steps of a bar */
    const uint8_t *chords;
    const uint8_t *bass;
    const uint8_t *lead;
} mood_t;
#define CHORDS 8
#define H HOLD
/* 0, music box: A minor, i VI iv V i III iv V, a falling and rising
 * arpeggio two octaves up, 90 beats a minute. */
static const uint8_t box_chords[CHORDS * 3] = { 57, 60, 64,  53, 57, 60,  50, 53, 57,  52, 56, 59,
                                                57, 60, 64,  48, 52, 55,  50, 53, 57,  52, 56, 59 };
static const uint8_t box_bass[16] = { 0, H, H, H, 2, H, 3, H,  0, H, H, H, 2, H, H, H };
static const uint8_t box_lead[16] = { 3, 4, 5, 4, 6, 5, 4, 5,  3, 5, 6, 7, 6, 5, 4, H };
/* 1, waltz: D minor in three, with the flat second (E flat) a step away
 * from home, 82 beats a minute. */
static const uint8_t waltz_chords[CHORDS * 3] = { 50, 53, 57,  51, 55, 58,  50, 53, 57,  45, 49, 52,
                                                  43, 46, 50,  51, 55, 58,  45, 49, 52,  45, 49, 52 };
static const uint8_t waltz_bass[12] = { 0, H, H, H, H, H,  0, H, H, H, 2, H };
static const uint8_t waltz_lead[12] = { 6, H, 4, H, 5, H,  7, H, 4, H, 5, 4 };
/* 2, heartbeat: E minor with its flat second (F), a pulsing bass, long held
 * notes and a thump on the first two steps of a bar, 112 beats a minute. */
static const uint8_t beat_chords[CHORDS * 3] = { 52, 55, 59,  53, 57, 60,  52, 55, 59,  47, 51, 54,
                                                 52, 55, 59,  48, 52, 55,  45, 48, 52,  47, 51, 54 };
static const uint8_t beat_bass[16] = { 0, H, 0, H, 0, 3, 0, H,  0, H, 0, H, 0, 3, 2, H };
static const uint8_t beat_lead[16] = { 6, H, H, H, H, H, 5, H,  7, H, H, H, 4, H, H, H };
#undef H
static const mood_t moods_tab[CART_MOODS] = {
    { 10, 8, 12, 0x40, 0xA1, 0x00, box_chords, box_bass, box_lead },
    { 11, 6, 0, 0x40, 0x83, 0x00, waltz_chords, waltz_bass, waltz_lead },
    { 8, 8, 0, 0x80, 0x87, 0x03, beat_chords, beat_bass, beat_lead },
};
static const uint8_t tone_i[9] = { 0, 1, 2, 0, 1, 2, 0, 1, 2 };
static const uint8_t tone_o[9] = { 0, 0, 0, 12, 12, 12, 24, 24, 24 };

static uint8_t m_t, m_s, m_c, m_fast, lfo_ph, hiss_t;
static uint8_t swap, spin, chain;   /* the game's, as of this frame */
static const mood_t *mp;
static const uint8_t *chord;
static uint16_t bass_x, lead_x;   /* 0: silent, no wobble */

/* Chord tone k (0..8), moved by o semitones, as a pulse period; SWAP drops
 * it a semitone, and it is folded into the channels' range. */
static uint16_t tone_x(uint8_t k, uint8_t o) {
    uint8_t n = (uint8_t)(chord[tone_i[k]] + tone_o[k] + o - swap);
    while (n < NOTE_LO) n += 12;
    while (n > NOTE_HI) n -= 12;
    return note_x[n - NOTE_LO];
}

void cart_sound_on(uint8_t mood) BANKED {
    uint8_t i;
    NR52_REG = 0x80;           /* the chip on: switching it off cleared every register */
    NR50_REG = 0x77;
    NR51_REG = 0xFF;
    NR10_REG = 0x00;           /* no sweep */
    NR30_REG = 0x00;           /* wave RAM is written with the channel off */
    for (i = 0; i < 16; i++) AUD3WAVE[i] = tri_wave[i];
    NR30_REG = 0x80;
    NR32_REG = 0x00;           /* silent until the first bass note */
    mp = &moods_tab[mood];
    chord = mp->chords;
    m_t = m_s = 0;
    m_c = CHORDS - 1;          /* the first bar moves it to chord 0 */
    bass_x = lead_x = 0;
    lfo_ph = hiss_t = 0;
}

void cart_sound_off(void) BANKED { NR52_REG = 0x00; }

static void pulse1(uint16_t x, uint8_t duty, uint8_t env) {
    lead_x = x;
    NR11_REG = duty; NR12_REG = env; NR13_REG = (uint8_t)x; NR14_REG = (uint8_t)(0x80 | (x >> 8));
}
static void pulse2(uint16_t x, uint8_t duty, uint8_t env) {
    NR21_REG = duty; NR22_REG = env; NR23_REG = (uint8_t)x; NR24_REG = (uint8_t)(0x80 | (x >> 8));
}

/* Every waiting sound at once. */
static void sound_step(uint8_t sq, uint8_t break_note) {
    if (sq & CS_BREAK) pulse1(tone_x(break_note > 9 ? 8 : (uint8_t)(break_note - 1), 12), 0x80, 0xD2);
    if (sq & CS_HIT) pulse2(tone_x(0, (uint8_t)-11), 0x80, 0xB4);   /* the semitone above the root, an octave down */
    else if (sq & CS_FIRE) pulse2(tone_x(0, 24), 0x00, 0x81);
    if (sq & CS_HISS) { NR41_REG = 0; NR42_REG = 0x73; NR43_REG = 0x22; NR44_REG = 0x80; hiss_t = 20; }
}

/* One step of the music: a new bar moves to the next chord. */
static void music_step(void) {
    uint8_t k, two = (uint8_t)(mp->bar << 1);
    uint16_t x;
    if (m_s == two) m_s = 0;
    if (m_s == 0 || m_s == mp->bar) {
        if (++m_c == CHORDS) m_c = 0;
        chord = mp->chords + m_c * 3;
    }
    k = mp->bass[m_s];
    if (k == REST) { NR32_REG = 0x00; bass_x = 0; }
    else if (k != HOLD) {
        x = tone_x(k, 0);   /* the wave channel: an octave below the chord */
        bass_x = x;
        NR32_REG = 0x40;    /* half level */
        NR33_REG = (uint8_t)x; NR34_REG = (uint8_t)(0x80 | (x >> 8));
    }
    k = mp->lead[spin ? (uint8_t)(two - 1 - m_s) : m_s];
    if (k != HOLD) pulse1(tone_x(k, mp->lead_oct), mp->lead_duty, mp->lead_env);
    if (!hiss_t && (mp->beat & (uint8_t)(1 << (m_s < mp->bar ? m_s : m_s - mp->bar)))) {   /* not over a word */
        NR41_REG = 0; NR42_REG = 0x81; NR43_REG = 0x74; NR44_REG = 0x80;
    }
    m_s++;
}

static uint16_t wobble(uint16_t x, int8_t d) {
    uint8_t span = (uint8_t)((2048u - x) >> 7);
    return (uint16_t)(x + (int16_t)((int16_t)d * span) / 8);
}

/* Every frame: the music's next step when it is due, then the wobble. Only
 * the period changes, with no restart. */
static void music_frame(void) {
    uint8_t c = chain;
    int8_t d;
    uint16_t x;
    if (!m_t) {
        m_t = m_fast ? (uint8_t)(mp->step - (mp->step >> 2)) : mp->step;
        music_step();
    }
    m_t--;
    if (hiss_t) hiss_t--;
    lfo_ph += lfo_speed[c >= 10 ? 3 : c >= 6 ? 2 : c >= 3 ? 1 : 0];
    d = lfo[lfo_ph >> 4];
    if (bass_x) { x = wobble(bass_x, d); NR33_REG = (uint8_t)x; NR34_REG = (uint8_t)(x >> 8); }
    if (lead_x) { x = wobble(lead_x, d); NR13_REG = (uint8_t)x; NR14_REG = (uint8_t)(x >> 8); }
}

void cart_sound_frame(uint8_t q, uint8_t note, uint8_t c, uint8_t sw, uint8_t sp, uint8_t fast) BANKED {
    chain = c;
    swap = sw;
    spin = sp;
    m_fast = fast;
    if (q) sound_step(q, note);
    music_frame();
}
