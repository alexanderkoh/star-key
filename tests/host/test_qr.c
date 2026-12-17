/* The ROM's QR encoder (src/qr/qrenc.c) against Project Nayuki's encoder
 * (src/third_party/qrcodegen), module for module, with the same choices:
 * versions 1..10, each starting error correction level raised while it
 * fits, mask 0, alphanumeric or byte mode. Random texts of every length up
 * to past version 10's capacity, in both modes, must give identical symbols
 * or both fail; every version and error correction level pair must be
 * exercised. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "qr/qrenc.h"
#include "third_party/qrcodegen/qrcodegen.h"

static const char ALNUM[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";
static int failures, checks, seen[11][4];

static void compare(const char *text, size_t len, int lvl) {
    static uint8_t ref[qrcodegen_BUFFER_LEN_FOR_VERSION(10)], tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
    static uint8_t segbuf[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
    static char z[1024];
    struct qrcodegen_Segment seg;
    bool ok;
    uint8_t n;
    memcpy(z, text, len);
    z[len] = 0;
    if (qrcodegen_isAlphanumeric(z)) {
        if (qrcodegen_calcSegmentBufferSize(qrcodegen_Mode_ALPHANUMERIC, len) > sizeof segbuf) return;
        seg = qrcodegen_makeAlphanumeric(z, segbuf);
    } else {
        seg = qrcodegen_makeBytes((const uint8_t *)z, len, segbuf);
    }
    ok = qrcodegen_encodeSegmentsAdvanced(&seg, 1, (enum qrcodegen_Ecc)lvl, 1, 10, qrcodegen_Mask_0, true, tmp, ref);
    n = qrenc_encode(z, (uint16_t)len, (uint8_t)lvl);
    checks++;
    if (!ok || !n) {
        if (ok != (n != 0)) {
            printf("FAIL len %zu: reference %s, ROM encoder %s\n", len, ok ? "fits" : "fails", n ? "fits" : "fails");
            failures++;
        }
        return;
    }
    if (n != qrcodegen_getSize(ref)) {
        printf("FAIL len %zu: size %d vs %u\n", len, qrcodegen_getSize(ref), n);
        failures++;
        return;
    }
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            int a = qrcodegen_getModule(ref, x, y);
            int b = (qrenc_matrix[y * QRENC_ROW_BYTES + x / 8] >> (7 - x % 8)) & 1;
            if (a != b) {
                printf("FAIL len %zu, version %u: module (%d,%d) is %d, reference %d\n",
                       len, qrenc_info.version, x, y, b, a);
                failures++;
                return;
            }
        }
    seen[qrenc_info.version][qrenc_info.ecc]++;
}

int main(void) {
    static char t[1024];
    srand(1);
    for (int lvl = 0; lvl < 4; lvl++) {
        for (size_t len = 1; len <= 420; len++)        /* alphanumeric: v10-L holds 395 */
            for (int rep = 0; rep < 3; rep++) {
                for (size_t i = 0; i < len; i++) t[i] = ALNUM[rand() % 45];
                compare(t, len, lvl);
            }
        for (size_t len = 1; len <= 290; len++)        /* bytes: v10-L holds 271 */
            for (int rep = 0; rep < 3; rep++) {
                for (size_t i = 0; i < len; i++) t[i] = (char)(32 + rand() % 95);
                t[0] = 'a';                            /* never alphanumeric */
                compare(t, len, lvl);
            }
    }
    compare("SKEY:", 5, 0);
    for (int v = 1; v <= 10; v++)
        for (int e = 0; e < 4; e++)
            if (!seen[v][e]) { printf("FAIL version %d level %c never exercised\n", v, "LMQH"[e]); failures++; }
    if (failures) { printf("QR TESTS FAILED (%d of %d)\n", failures, checks); return 1; }
    printf("QR encoder: %d texts, identical to the reference in every module, all 40 version/level pairs\n", checks);
    return 0;
}
