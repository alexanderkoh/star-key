#ifndef SELFTEST_H
#define SELFTEST_H

#include <stdint.h>
#include "platform/bank.h"

uint8_t selftest_vector(uint8_t vi, uint8_t show) BANKED;
uint8_t selftest_sha(uint8_t show) BANKED;
void selftest_cross(uint8_t msg_vi) BANKED;
void selftest_kdf(uint8_t kind) BANKED;
void selftest_bench(void) BANKED;

#endif
