/* Sound for Jam: Pocket Synth's engine (src/third_party/pocketsynth) driving
 * the console's sound chip. Channels: 0 the player's first voice (pulse 1),
 * 1 the second voice of a chord (pulse 2), 2 the backing bass (wave),
 * 3 the backing drums (noise).
 *
 * Call snd_start, then any snd_note and snd_sound calls for a frame, then
 * snd_frame once per frame, which writes that frame's registers. snd_stop
 * powers the sound chip off. */
#ifndef SOUND_SOUND_H
#define SOUND_SOUND_H

#include <stdint.h>
#include "platform/bank.h"

#define SND_SOUNDS     4   /* Jam's instrument sets */
#define SND_SCENARIOS  6   /* 0: Pocket Synth's golden scenario; 1-4: each Jam sound; 5: the beat */
#define SND_GOLDEN     0x35308923UL   /* scenario 0's hash in Pocket Synth's own test */

void snd_start(uint8_t sound) BANKED;
/* A sound change in two steps, so it can be spread over two frames:
 * snd_sound builds the instrument set, snd_sound_apply hands it to the
 * engine (a new wave reloads at the next snd_frame). */
void snd_sound(uint8_t sound) BANKED;
void snd_sound_apply(void) BANKED;
void snd_note(uint8_t ch, uint8_t note, uint8_t on) BANKED;  /* MIDI note number */
/* A drum hit on the noise channel: the note picks the noise (lower is
 * deeper), the velocity 1..127 its loudness. It fades by itself. */
void snd_drum(uint8_t note, uint8_t vel) BANKED;
void snd_frame(void) BANKED;
void snd_stop(void) BANKED;

/* Replays fixed scenario `which` through the engine without touching the
 * chip. Returns the FNV-1a hash of every register write (Pocket Synth's
 * gbr_hash) and stores the number of writes in *writes. The host test runs
 * the same code, so the console must give the same hashes. */
uint32_t snd_scenario(uint8_t which, uint16_t *writes) BANKED;

#endif
