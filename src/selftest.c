/* Native self-tests and benchmarks: everything here runs on the SM83. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <gb/gb.h>
#include <string.h>
#include "platform/gbc.h"
#include "platform/wram.h"
#include "ui/ui.h"
#include "crypto/ed25519.h"
#include "crypto/sha512.h"
#include "crypto/sha256.h"
#include "crypto/fe25519.h"
#include "crypto/ge25519.h"
#include "crypto/sc25519.h"
#include "crypto/test_vectors.h"
#include "crypto/sha_kat.h"
#include "crypto/kdf.h"
#include "selftest.h"

/* Mailbox check bits */
#define CHK_PK   0x01
#define CHK_SIG  0x02
#define CHK_SHA  0x04
#define CHK_SHA256 0x08

/* WRAM copies: banked constants cannot be handed to another bank. They
 * live in work RAM bank 3 (platform/wram.h), where the tests run. */
struct test_wram {
    uint8_t seed[32];
    uint8_t work[1024];
    fe25519 x, y, z;      /* bench operands */
    uint8_t buf[64];
};
#if defined(__SDCC)
_Static_assert(WRAM_TEST + sizeof(struct test_wram) <= WRAM_DATA_END, "self-test buffers past the bank data");
#define T (*(struct test_wram *)WRAM_TEST)
#else
static struct test_wram T;
#endif
#define seed T.seed
#define work T.work

/* Arguments and results of the bank-3 sections. arg_cross: sign with the
 * seed in mb.scratch, not the vector's own. */
static uint8_t arg_vi, arg_show, arg_ok, arg_cross;

static void mark(uint8_t bit, uint8_t ok) {
    if (ok) mb.pass_mask |= bit; else mb.fail_mask |= bit;
}

/* Runs the RFC 8032 vector `vi`: derives the public key from the seed and
 * signs the message, timing both, then compares against the RFC values.
 * The computed values (not the expected ones) go to the mailbox. */
static uint8_t vector(uint8_t vi, uint8_t show) {
    const test_vector_t *v = &test_vectors[vi];
    uint32_t t0;
    uint16_t f0;
    uint8_t ok_pk, ok_sig;

    mb.vector = vi;
    mb.pass_mask = mb.fail_mask = 0;
    mb.double_speed = plat_double;
    ge25519_progress = ui_progress;
    memcpy(seed, arg_cross ? mb.scratch : v->sk, 32);
    memcpy(work, v->msg, v->msg_len);

    if (show) {
        ui_frame("Crypto tests", 0);
        ui_text(1, 2, "Ed25519, RFC 8032", UI_P_DIM);
        ui_text(1, 3, "test", UI_P_DIM); ui_text(6, 3, v->name, UI_P_DIM);
        ui_text(1, 5, "Public key...", UI_P_TEXT);
        ui_progress_start(6);
    } else ui_progress_start(0);

    fe25519_mul_count = 0;
    f0 = sys_time; t0 = plat_ticks();
    ed25519_pubkey(mb.pk, seed);
    mb.ticks[MB_T_KEYGEN] = plat_ticks() - t0;
    mb.frames[MB_T_KEYGEN] = sys_time - f0;
    /* a crossed run has no expected values, and memcmp stops early */
    ok_pk = !arg_cross && memcmp(mb.pk, v->pk, 32) == 0;
    mark(CHK_PK, ok_pk);

    if (show) {
        ui_text(1, 5, "Public key   ", UI_P_TEXT); ui_result(14, 5, ok_pk);
        ui_text(1, 8, "Signature...", UI_P_TEXT);
        ui_progress_start(9);
    }

    f0 = sys_time; t0 = plat_ticks();
    ed25519_sign(mb.sig, work, v->msg_len, seed, mb.pk);
    mb.ticks[MB_T_SIGN] = plat_ticks() - t0;
    mb.frames[MB_T_SIGN] = sys_time - f0;
    ok_sig = !arg_cross && memcmp(mb.sig, v->sig, 64) == 0;
    mark(CHK_SIG, ok_sig);
    mb.msg_len = v->msg_len;
    memcpy(mb.msg, work, v->msg_len > sizeof mb.msg ? sizeof mb.msg : v->msg_len);

    ge25519_progress = 0;
    ui_progress_start(0);
    if (show) {
        ui_text(1, 8, "Signature    ", UI_P_TEXT); ui_result(14, 8, ok_sig);
        ui_line(6, ""); ui_line(9, "");
        ui_text(1, 11, plat_double ? "Time, double speed" : "Time, normal speed", UI_P_DIM);
        ui_text(1, 12, "Keygen\nSign", UI_P_TEXT);
        ui_at(9, 12); ui_tenths(plat_tenths(mb.ticks[MB_T_KEYGEN])); ui_puts(" s");
        ui_at(9, 13); ui_tenths(plat_tenths(mb.ticks[MB_T_SIGN])); ui_puts(" s");
        ui_text(1, 15, "PK\nSG", UI_P_DIM);
        ui_at(4, 15); ui_hex(mb.pk, 7); ui_puts("..");   /* to column 19 */
        ui_at(4, 16); ui_hex(mb.sig, 7); ui_puts("..");
        ui_footer("QR", "Back", 0);
    }
    return ok_pk && ok_sig;
}

/* SHA-512 and SHA-256 known answers, then a timed 1 KiB SHA-512. */
static uint8_t sha(uint8_t show) {
    uint8_t i, ok = 1, ok256 = 1;
    uint16_t j;
    uint32_t t0;
    mb.pass_mask = mb.fail_mask = 0;
    if (show) {   /* about 12 s at double speed: say so before starting */
        ui_frame("SHA-2 tests", 0);
        ui_text(1, 2, "Running, about 12 s\n(25 s at normal).", UI_P_DIM);
        ui_show();
    }
    for (i = 0; i < SHA_KAT_COUNT; i++) {
        memcpy(work, sha_kats[i].msg, sha_kats[i].len);
        sha512(mb.hash, work, sha_kats[i].len);
        if (memcmp(mb.hash, sha_kats[i].sha512, 64)) ok = 0;
    }
    mark(CHK_SHA, ok);
    for (i = 0; i < SHA_KAT_COUNT; i++) {
        memcpy(work, sha_kats[i].msg, sha_kats[i].len);
        sha256(mb.hash, work, sha_kats[i].len);
        if (memcmp(mb.hash, sha_kats[i].sha256, 32)) ok256 = 0;
    }
    mark(CHK_SHA256, ok256);
    for (j = 0; j < sizeof work; j++) work[j] = (uint8_t)j;
    t0 = plat_ticks();
    sha256(mb.hash, work, 1024);
    mb.ticks[3] = plat_ticks() - t0;
    t0 = plat_ticks();
    sha512(mb.hash, work, 1024);
    mb.ticks[MB_T_SHA512] = plat_ticks() - t0;
    if (show) {
        ui_line(2, ""); ui_line(3, "");
        ui_text(1, 2, "Known answers", UI_P_DIM);
        ui_text(1, 3, "SHA-512", UI_P_TEXT); ui_result(14, 3, ok);
        ui_text(1, 4, "SHA-256", UI_P_TEXT); ui_result(14, 4, ok256);
        ui_text(1, 6, "Hashing 1 KiB", UI_P_DIM);
        ui_text(1, 7, "SHA-512\nSHA-256", UI_P_TEXT);
        ui_at(10, 7); ui_dec(plat_ms(mb.ticks[MB_T_SHA512])); ui_puts(" ms");
        ui_at(10, 8); ui_dec(plat_ms(mb.ticks[3])); ui_puts(" ms");
        ui_footer(0, "Back", 0);
    }
    ok &= ok256;
    return ok;
}

/* Per-primitive costs. Each slot holds console timer ticks for the stated
 * repetitions; one tick is 256 T-cycles = 64 M-cycles at either speed. */
#ifdef FE_LEAKFREE   /* the table-free multiply is in bank 1 */
#define bench_mul    fe25519_mul_far
#define bench_square fe25519_square_far
#else
#define bench_mul    fe25519_mul
#define bench_square fe25519_square
#endif

static void bench(void) {
    sc25519 s;
    uint8_t i;
    uint32_t t0;
    for (i = 0; i < 32; i++) { T.x.v[i] = i * 7 + 1; T.y.v[i] = 255 - i * 3; T.buf[i] = i; T.buf[i + 32] = i ^ 0x5A; }

    t0 = plat_ticks(); for (i = 0; i < 100; i++) bench_mul(&T.z, &T.x, &T.y);     mb.ticks[0] = plat_ticks() - t0;
    t0 = plat_ticks(); for (i = 0; i < 100; i++) bench_square(&T.z, &T.x);      mb.ticks[1] = plat_ticks() - t0;
    t0 = plat_ticks(); for (i = 0; i < 100; i++) fe25519_add(&T.z, &T.x, &T.y);   mb.ticks[2] = plat_ticks() - t0;
    t0 = plat_ticks(); for (i = 0; i < 100; i++) fe25519_sub(&T.z, &T.x, &T.y);   mb.ticks[3] = plat_ticks() - t0;
    t0 = plat_ticks(); sha512(mb.hash, T.buf, 32);                            mb.ticks[4] = plat_ticks() - t0;
    t0 = plat_ticks(); sc25519_from64bytes(&s, T.buf);                        mb.ticks[5] = plat_ticks() - t0;
    t0 = plat_ticks(); fe25519_invert(&T.z, &T.x);                              mb.ticks[6] = plat_ticks() - t0;
    t0 = plat_ticks(); for (i = 0; i < 100; i++) fe25519_cmov(&T.z, &T.x, i & 1); mb.ticks[7] = plat_ticks() - t0;
    ui_frame("Primitive bench", 0);
    ui_text(1, 2, "See the mailbox.", UI_P_DIM);
}

static void vector_section(void) { arg_ok = vector(arg_vi, arg_show); }
static void sha_section(void) { arg_ok = sha(arg_show); }

uint8_t selftest_vector(uint8_t vi, uint8_t show) BANKED {
    arg_vi = vi;
    arg_show = show;
    plat_wram_call(WRAM_TEST_BANK, vector_section);
    return arg_ok;
}

/* Vector msg_vi's message signed with the seed the harness put in
 * mb.scratch[0..31] (a public test seed), without the screen: from one fixed
 * address, so tools/emulator/ct_trace.py can compare what the console does
 * with two secrets. */
void selftest_cross(uint8_t msg_vi) BANKED {
    arg_cross = 1;
    arg_vi = msg_vi;
    arg_show = 0;
    plat_wram_call(WRAM_TEST_BANK, vector_section);
    arg_cross = 0;
}

/* One key-stretching or MAC candidate on the harness's inputs (crypto/kdf.h:
 * measured, not used). The password is mb.msg[0..msg_len),
 * the salt mb.scratch[2..17], the parameter mb.scratch[0..1]: PBKDF2's
 * iterations, BLAKE2s's message length (a fixed pattern) or scrypt's N.
 * The output goes to mb.hash, the time to ticks[0]. */
static void kdf(void) {
    uint16_t param = mb.scratch[0] | ((uint16_t)mb.scratch[1] << 8), i;
    uint8_t pwlen = (uint8_t)mb.msg_len;
    const uint8_t *salt = mb.scratch + 2;
    uint32_t t0;
    memset(mb.hash, 0, 64);
    for (i = 0; i < 1024; i++) work[i] = (uint8_t)(i * 7 + 3);
    if ((arg_vi == 2 && (param > 1024 || pwlen > 32)) ||
        (arg_vi == 3 && (param < 2 || param > SCRYPT_MAX_N || (param & (param - 1))))) {
        mb.fail_mask = 1;
        return;
    }
    t0 = plat_ticks();
    switch (arg_vi) {
    case 0: hmac_sha512(mb.hash, mb.msg, pwlen, salt, 16); break;
    case 1: pbkdf2_sha512(mb.hash, mb.msg, pwlen, salt, 16, param); break;
    case 2: blake2s(mb.hash, mb.msg, pwlen, work, param); break;
    case 3: scrypt_r1p1(mb.hash, mb.msg, pwlen, salt, 16, param); break;
    }
    mb.ticks[0] = plat_ticks() - t0;
}

void selftest_kdf(uint8_t kind) BANKED {
    mb.fail_mask = 0;
    arg_vi = kind;
    plat_wram_call(WRAM_TEST_BANK, kdf);
}

uint8_t selftest_sha(uint8_t show) BANKED {
    arg_show = show;
    plat_wram_call(WRAM_TEST_BANK, sha_section);
    return arg_ok;
}

void selftest_bench(void) BANKED {
    plat_wram_call(WRAM_TEST_BANK, bench);
}
