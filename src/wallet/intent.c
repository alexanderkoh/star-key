/* Payment intent v1, see intent.h. */
#if defined(__SDCC)
#pragma bank 255  /* linker-placed, see platform/bank.h */
#endif
#include <string.h>
#include "crypto/sha256.h"
#include "intent.h"

static const char testnet_passphrase[] = "Test SDF Network ; September 2015";
static const char sep53_prefix[] = "Stellar Signed Message:\n";
static const char domain[] = INTENT_DOMAIN;

static uint8_t *put_be(uint8_t *p, uint64_t v, uint8_t n) {
    uint8_t i;
    for (i = n; i > 0; i--) { p[i - 1] = (uint8_t)v; v >>= 8; }
    return p + n;
}

static uint8_t name_char_ok(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
}

uint8_t intent_encode(uint8_t *out, const intent_t *it) BANKED {
    uint8_t *p = out, i;
    if (it->network != INTENT_NET_TESTNET || it->action != INTENT_ACT_PAYMENT || it->asset != INTENT_ASSET_NATIVE)
        return 0;
    if (!it->recipient_len || it->recipient_len > INTENT_RECIPIENT_MAX || !it->amount) return 0;
    for (i = 0; i < it->recipient_len; i++)
        if (!name_char_ok(it->recipient[i])) return 0;
    *p++ = INTENT_VERSION;
    *p++ = it->network;
    *p++ = it->action;
    memcpy(p, it->pk, 32); p += 32;
    *p++ = it->recipient_len;
    memcpy(p, it->recipient, it->recipient_len); p += it->recipient_len;
    *p++ = it->asset;
    p = put_be(p, it->amount, 8);
    p = put_be(p, it->nonce, 4);
    p = put_be(p, it->expires, 4);
    return (uint8_t)(p - out);
}

uint8_t intent_network_id(uint8_t id[32], uint8_t network) BANKED {
    char pass[sizeof testnet_passphrase];   /* WRAM copy for the SHA-256 bank */
    if (network != INTENT_NET_TESTNET) return 0;
    memcpy(pass, testnet_passphrase, sizeof pass);
    sha256(id, (const uint8_t *)pass, sizeof pass - 1);
    return 1;
}

void intent_sep53_hash(uint8_t h[32], const uint8_t *enc, uint8_t n, const uint8_t netid[32]) BANKED {
    sha256_ctx c;
    char tmp[sizeof domain];                /* both strings fit: WRAM copies */
    sha256_init(&c);
    memcpy(tmp, sep53_prefix, sizeof sep53_prefix - 1);
    sha256_update(&c, (const uint8_t *)tmp, sizeof sep53_prefix - 1);
    memcpy(tmp, domain, sizeof domain);     /* includes the NUL separator */
    sha256_update(&c, (const uint8_t *)tmp, sizeof domain);
    sha256_update(&c, netid, 32);
    sha256_update(&c, enc, n);
    sha256_final(&c, h);
}

void intent_amount_str(char *out, uint64_t v) BANKED {
    /* Long division of the big-endian bytes by 10: SDCC has no 64-bit
     * division on the SM83. */
    uint8_t b[8], d[20], n = 0, i, nz;
    put_be(b, v, 8);
    do {
        uint16_t r = 0;
        nz = 0;
        for (i = 0; i < 8; i++) {
            r = (r << 8) | b[i];
            b[i] = (uint8_t)(r / 10);
            r %= 10;
            nz |= b[i];
        }
        d[n++] = (uint8_t)('0' + r);
    } while (nz || n < 8);   /* at least 0.0000000 */
    for (i = n; i > 0; i--) {
        *out++ = (char)d[i - 1];
        if (i == 8) *out++ = '.';
    }
    *out = 0;
}

static char *put2(char *o, uint8_t v) { *o++ = '0' + v / 10; *o++ = '0' + v % 10; return o; }

void intent_date_str(char *out, uint32_t t) BANKED {
    /* days to civil date, after H. Hinnant's days_from_civil inverse */
    uint32_t z = t / 86400 + 719468, era = z / 146097, doe = z - era * 146097;
    uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    uint32_t y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint32_t mp = (5 * doy + 2) / 153, s = t % 86400;
    uint8_t d = (uint8_t)(doy - (153 * mp + 2) / 5 + 1), m = (uint8_t)(mp < 10 ? mp + 3 : mp - 9);
    if (m <= 2) y++;
    out = put2(out, (uint8_t)(y / 100));
    out = put2(out, (uint8_t)(y % 100));
    *out++ = '-'; out = put2(out, m);
    *out++ = '-'; out = put2(out, d);
    *out++ = ' '; out = put2(out, (uint8_t)(s / 3600));
    *out++ = ':'; out = put2(out, (uint8_t)(s / 60 % 60));
    *out++ = 'Z';
    *out = 0;
}
