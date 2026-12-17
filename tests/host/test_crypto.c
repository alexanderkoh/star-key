/* Host-side tests of the portable crypto code: RFC 8032 vectors, SHA-512
 * known answers, and rejection of tampered inputs. Not native GBC results. */
#include <stdio.h>
#include <string.h>
#include "crypto/ed25519.h"
#include "crypto/sha512.h"
#include "crypto/fe25519.h"
#include "crypto/test_vectors.h"
#include "crypto/sha_kat.h"
#include "qr/base45.h"
#include "crypto/sha256.h"
#include "wallet/strkey.h"
#include "wallet/intent.h"

static int fails;

static void unhex(uint8_t *out, const char *hex) {
    while (*hex) { unsigned v; sscanf(hex, "%2x", &v); *out++ = (uint8_t)v; hex += 2; }
}
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    uint8_t pk[32], sig[64], h[64], buf[1024];
    int i;
    for (i = 0; i < SHA_KAT_COUNT; i++) {
        sha512(h, sha_kats[i].msg, sha_kats[i].len);
        CHECK(!memcmp(h, sha_kats[i].sha512, 64), "sha512 kat %d", i);
    }
    for (i = 0; i < TEST_VECTOR_COUNT; i++) {
        const test_vector_t *v = &test_vectors[i];
        fe25519_mul_count = 0;
        ed25519_pubkey(pk, v->sk);
        CHECK(!memcmp(pk, v->pk, 32), "pubkey TEST %s", v->name);
        unsigned keygen_muls = fe25519_mul_count;
        fe25519_mul_count = 0;
        ed25519_sign(sig, v->msg, v->msg_len, v->sk, v->pk);
        CHECK(!memcmp(sig, v->sig, 64), "signature TEST %s", v->name);
        unsigned sign_muls = fe25519_mul_count;
        CHECK(ed25519_verify(v->sig, v->msg, v->msg_len, v->pk) == 0, "verify TEST %s", v->name);
        /* tampering */
        memcpy(buf, v->msg, v->msg_len);
        if (v->msg_len) { buf[0] ^= 1; CHECK(ed25519_verify(v->sig, buf, v->msg_len, v->pk) != 0, "modified msg accepted TEST %s", v->name); }
        else { buf[0] = 0; CHECK(ed25519_verify(v->sig, buf, 1, v->pk) != 0, "extended msg accepted TEST %s", v->name); }
        memcpy(sig, v->sig, 64); sig[5] ^= 0x10;
        CHECK(ed25519_verify(sig, v->msg, v->msg_len, v->pk) != 0, "modified R accepted TEST %s", v->name);
        memcpy(sig, v->sig, 64); sig[40] ^= 0x01;
        CHECK(ed25519_verify(sig, v->msg, v->msg_len, v->pk) != 0, "modified S accepted TEST %s", v->name);
        CHECK(ed25519_verify(v->sig, v->msg, v->msg_len, test_vectors[(i + 1) % TEST_VECTOR_COUNT].pk) != 0, "wrong pk accepted TEST %s", v->name);
        printf("TEST %-8s keygen %u muls, sign %u muls\n", v->name, keygen_muls, sign_muls);
    }
    {   /* RFC 9285 section 4.3 examples */
        static const char *const b45[][2] = {
            {"AB", "BB8"}, {"Hello!!", "%69 VD92EX0"}, {"base-45", "UJCLQE7W581"}, {"ietf!", "QED8WEX0"}, {"", ""}};
        char out[32];
        for (i = 0; i < 5; i++) {
            uint16_t n = base45_encode(out, (const uint8_t *)b45[i][0], (uint16_t)strlen(b45[i][0]));
            CHECK(n == strlen(b45[i][1]) && !strcmp(out, b45[i][1]), "base45 '%s' gave '%s'", b45[i][0], out);
        }
    }
    for (i = 0; i < SHA_KAT_COUNT; i++) {
        uint8_t h2[32];
        sha256(h2, sha_kats[i].msg, sha_kats[i].len);
        CHECK(!memcmp(h2, sha_kats[i].sha256, 32), "sha256 kat %d", i);
    }
    {   /* Expected values below come from @stellar/stellar-sdk 17.5.0 (StrKey,
         * Networks.TESTNET, Keypair.signMessage) with the public RFC 8032 TEST 1
         * seed, not from this code. */
        char addr[STRKEY_LEN + 1], amt[24], date[24];
        uint8_t netid[32], want[64], enc[INTENT_MAX_LEN], h2[32], s2[64];
        intent_t it;
        const test_vector_t *v = &test_vectors[0];
        strkey_account(addr, v->pk);
        CHECK(!strcmp(addr, "GDLVVGABQKYQVN6VJP7NHSLEA45A5YLS6PNKMIZFV4BBU2HXA5IRVHUR"), "strkey gave %s", addr);
        CHECK(intent_network_id(netid, INTENT_NET_TESTNET), "testnet id");
        unhex(want, "cee0302d59844d32bdca915c8203dd44b33fbb7edc19051ea37abedf28ecd472");
        CHECK(!memcmp(netid, want, 32), "testnet network id");
        CHECK(!intent_network_id(netid, 0) && !intent_network_id(netid, 2), "unknown network accepted");
        intent_network_id(netid, INTENT_NET_TESTNET);
        memset(&it, 0, sizeof it);
        it.network = INTENT_NET_TESTNET; it.action = INTENT_ACT_PAYMENT; it.asset = INTENT_ASSET_NATIVE;
        memcpy(it.pk, v->pk, 32);
        it.recipient_len = 7; memcpy(it.recipient, "demo.id", 7);
        it.amount = 250000000; it.nonce = 7; it.expires = 1830297600;
        CHECK(intent_encode(enc, &it) == 60, "intent length");
        unhex(want, "010101d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a0764656d6f2e696400000000000ee6b280000000076d182000");
        CHECK(!memcmp(enc, want, 60), "intent encoding");
        intent_sep53_hash(h2, enc, 60, netid);
        unhex(want, "3659ebe4c44e8d746ab45599f5c12e147f7c0fb3111d0d9f496afec11e9b0b86");
        CHECK(!memcmp(h2, want, 32), "SEP-53 hash");
        ed25519_sign(s2, h2, 32, v->sk, v->pk);
        unhex(want, "1a02d3398aa541a11885f0b826fcd8ef50e48ce565b51787f92b76f12fb564afa33abcaa645e08749f978a9755ffb5c9d57f4e0b88ecc5bb79cac0d588edc402");
        CHECK(!memcmp(s2, want, 64), "SEP-53 signature differs from the SDK's signMessage");
        intent_amount_str(amt, it.amount);
        CHECK(!strcmp(amt, "25.0000000"), "amount %s", amt);
        intent_amount_str(amt, 1);
        CHECK(!strcmp(amt, "0.0000001"), "amount %s", amt);
        intent_date_str(date, it.expires);
        CHECK(!strcmp(date, "2028-01-01 00:00Z"), "date %s", date);
        intent_date_str(date, 951782400);  /* 2000-02-29 */
        CHECK(!strcmp(date, "2000-02-29 00:00Z"), "date %s", date);
        /* refused intents */
        it.recipient[0] = 'D'; CHECK(!intent_encode(enc, &it), "uppercase recipient accepted"); it.recipient[0] = 'd';
        it.amount = 0; CHECK(!intent_encode(enc, &it), "zero amount accepted"); it.amount = 1;
        it.network = 2; CHECK(!intent_encode(enc, &it), "other network accepted"); it.network = 1;
        it.recipient_len = 0; CHECK(!intent_encode(enc, &it), "empty recipient accepted");
    }
    printf(fails ? "HOST TESTS FAILED (%d)\n" : "HOST TESTS PASSED\n", fails);
    return fails != 0;
}
