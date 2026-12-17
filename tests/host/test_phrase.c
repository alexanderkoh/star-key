/* Host test of src/app/phrase.c, Jam's phrase logic: what ends a phrase,
 * what makes two phrases the same, the 16-note cap, the store, the book's
 * picture. Each case plays notes frame by frame, as the ROM calls it. */
#include <stdio.h>
#include <string.h>
#include "app/phrase.h"

enum { D = 0, L = 1, R = 2, U = 3, A = 4 };

typedef struct { uint16_t at; uint8_t lane, high, hold; } nt;   /* at: frames after the start */

static uint16_t clock_f = 100;
static int fails, checks;

/* Plays `cnt` notes from the clock on, ticking every frame, until PH_REST
 * frames after the last release. Stores each result and its frame offset. */
static int run(const nt *n, int cnt, uint8_t *res, uint16_t *at) {
    uint16_t t, last = 0;
    int i, k = 0;
    uint8_t held, r;
    for (i = 0; i < cnt; i++) if (n[i].at + n[i].hold > last) last = (uint16_t)(n[i].at + n[i].hold);
    for (t = 0; t <= last + PH_REST + 2; t++) {
        uint16_t fr = (uint16_t)(clock_f + t);
        held = 0;
        for (i = 0; i < cnt; i++) {
            if (n[i].at == t) ph_note(fr, n[i].lane, n[i].high);
            if (t >= n[i].at && t < n[i].at + n[i].hold) held = 1;
        }
        r = ph_tick(fr, held);
        if (r != PH_NONE) { res[k] = r; at[k] = t; k++; }
    }
    clock_f = (uint16_t)(clock_f + t + 7);
    return k;
}

static const char *name(uint8_t r) {
    return r == PH_NEW ? "NEW" : r == PH_HEARD ? "HEARD" : r == PH_SHORT ? "SHORT" : "NONE";
}

/* One phrase expected: its result and note count. */
static void one(const char *what, const nt *n, int cnt, uint8_t want, uint8_t notes) {
    uint8_t res[8];
    uint16_t at[8];
    int k = run(n, cnt, res, at);
    checks++;
    if (k != 1 || res[0] != want || ph_res.notes != notes) {
        printf("FAIL %s: %d results, first %s with %u notes; want one %s with %u\n",
               what, k, k ? name(res[0]) : "-", ph_res.notes, name(want), notes);
        fails++;
    }
}

static void expect(const char *what, int ok) {
    checks++;
    if (!ok) { printf("FAIL %s\n", what); fails++; }
}

int main(void) {
    static const nt tune[] = { { 0, U, 0, 5 }, { 15, A, 0, 5 }, { 30, R, 0, 5 } };
    static const nt tune_loose[] = { { 0, U, 0, 3 }, { 17, A, 0, 9 }, { 30, R, 0, 2 } };
    static const nt tune_slow[] = { { 0, U, 0, 5 }, { 30, A, 0, 5 }, { 60, R, 0, 5 } };
    static const nt tune_high[] = { { 0, U, 0, 5 }, { 15, A, 1, 5 }, { 30, R, 0, 5 } };
    static const nt single[] = { { 0, L, 0, 20 } };
    static const nt chord[] = { { 0, U, 0, 10 }, { 0, A, 0, 10 }, { 15, R, 0, 5 } };
    static const nt chord_late[] = { { 0, U, 0, 10 }, { 1, A, 0, 10 }, { 15, R, 0, 5 } };
    static const nt long_hold[] = { { 0, D, 0, 60 }, { 70, U, 0, 5 } };
    static const nt just_in[] = { { 0, D, 0, 5 }, { 5 + PH_REST - 1, L, 0, 5 } };
    static const nt just_out[] = { { 0, D, 0, 5 }, { 5 + PH_REST, L, 0, 5 } };
    nt many[20], two[2];
    uint8_t res[8];
    uint16_t at[8];
    int i, k, all;

    ph_reset();
    one("a new phrase", tune, 3, PH_NEW, 3);
    expect("its picture: Up, A, Right",
           ph_res.glyph[0] == U && ph_res.glyph[1] == A && ph_res.glyph[2] == R && ph_res.glyph[3] == 0xFF);
    one("the same phrase again", tune, 3, PH_HEARD, 3);
    one("the same rhythm a few frames looser", tune_loose, 3, PH_HEARD, 3);
    one("the same notes, half as fast", tune_slow, 3, PH_NEW, 3);
    one("the same notes with A an octave up", tune_high, 3, PH_NEW, 3);
    expect("the picture marks the octave", ph_res.glyph[1] == (A | 8));
    one("a single note", single, 1, PH_SHORT, 1);
    one("a chord, then a note", chord, 3, PH_NEW, 3);
    one("the chord's second note a frame late", chord_late, 3, PH_HEARD, 3);
    one("a long held note keeps the phrase open", long_hold, 2, PH_NEW, 2);

    k = run(just_in, 2, res, at);
    expect("silence one frame short of a rest: one phrase", k == 1 && res[0] == PH_NEW && ph_res.notes == 2);
    k = run(just_out, 2, res, at);
    expect("silence of a full rest: two single notes", k == 2 && res[0] == PH_SHORT && res[1] == PH_SHORT);

    for (i = 0; i < 20; i++) {   /* no rest at all: the cap ends the phrase */
        many[i].at = (uint16_t)(i * 8);
        many[i].lane = (uint8_t)(i % 5);
        many[i].high = (uint8_t)(i / 5 % 2);
        many[i].hold = 4;
    }
    k = run(many, 20, res, at);
    expect("20 notes without a rest: 16, then 4",
           k == 2 && res[0] == PH_NEW && at[0] == 15 * 8 && res[1] == PH_NEW && ph_res.notes == 4);

    clock_f = 65500;   /* the frame counter wraps mid-phrase */
    one("across the frame counter's wrap", tune_slow, 3, PH_HEARD, 3);

    ph_reset();   /* the store: PH_STORE new phrases, then more */
    all = 1;
    for (i = 0; i < PH_STORE + 1; i++) {
        two[0].at = 0; two[0].lane = (uint8_t)(i % 5); two[0].high = 0; two[0].hold = 3;
        two[1].at = (uint16_t)(PH_EIGHTH * (1 + i / 50)); two[1].lane = (uint8_t)(i / 5 % 5);
        two[1].high = (uint8_t)(i / 25 % 2); two[1].hold = 3;
        k = run(two, 2, res, at);
        if (k != 1 || res[0] != PH_NEW) all = 0;
    }
    expect("65 different phrases are all new", all);
    k = run(two, 2, res, at);
    expect("past the store, a new phrase is not remembered", k == 1 && res[0] == PH_NEW);
    two[0].lane = 0; two[1].lane = 0; two[1].high = 0; two[1].at = PH_EIGHTH;
    k = run(two, 2, res, at);
    expect("the first phrase is still remembered", k == 1 && res[0] == PH_HEARD);

    ph_note(clock_f, U, 1);   /* the game ends mid-phrase, in a phrase not played before */
    ph_note((uint16_t)(clock_f + 15), D, 0);
    expect("flush ends the phrase in progress", ph_flush() == PH_NEW && ph_res.notes == 2);
    expect("flush with nothing in progress", ph_flush() == PH_NONE);
    ph_reset();
    one("reset forgets every phrase", tune, 3, PH_NEW, 3);

    printf("Jam phrases: %d checks, %s\n", checks, fails ? "FAILED" : "all pass");
    return fails ? 1 : 0;
}
