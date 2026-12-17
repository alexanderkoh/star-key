/* Host run of src/sound/sound.c: Pocket Synth's engine through Jam's sound
 * layer. Checks scenario 0 against Pocket Synth's golden hash and prints
 * every scenario's hash for the ROM test to compare (`--list`). */
#include <stdio.h>
#include <string.h>
#include "sound/sound.h"

int main(int argc, char **argv) {
    int list = argc > 1 && strcmp(argv[1], "--list") == 0, fails = 0;
    uint8_t i;
    for (i = 0; i < SND_SCENARIOS; i++) {
        uint16_t n = 0;
        uint32_t h = snd_scenario(i, &n);
        if (list) printf("%u %u %08x\n", i, n, (unsigned)h);
        if (i == 0 && h != SND_GOLDEN) {
            printf("FAIL scenario 0: hash %08x, Pocket Synth's golden is %08x\n", (unsigned)h, (unsigned)SND_GOLDEN);
            fails++;
        }
        if (n == 0) { printf("FAIL scenario %u: no writes\n", i); fails++; }
    }
    if (!list) printf("Sound engine: %d scenarios, scenario 0 matches Pocket Synth's golden hash: %s\n",
                      SND_SCENARIOS, fails ? "NO" : "yes");
    return fails ? 1 : 0;
}
