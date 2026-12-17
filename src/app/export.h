/* Results leave the console as QR codes: the text "SKEY:" followed by the
 * Base45 encoding of a frame whose first byte names its content. */
#ifndef APP_EXPORT_H
#define APP_EXPORT_H

#include <stdint.h>
#include "platform/bank.h"

#define FRAME_RFC_SIG  0x01   /* vector index, public key, signature */
#define FRAME_INTENT   0x02   /* payment intent v1, SEP-53 signature */

/* Shows the RFC 8032 result in mb.pk and mb.sig for vector `vi` as a QR. */
void export_rfc_sig_qr(uint8_t vi) BANKED;

/* Shows a signed intent (encoding, SEP-53 signature) as a QR. */
void export_intent_qr(const uint8_t *enc, uint8_t n, const uint8_t sig[64]) BANKED;

/* Shows a Stellar address as a plain QR (no frame), readable by any wallet. */
void export_address_qr(const char *addr) BANKED;

#ifdef EXPERIMENTAL_EXPORT
#define FRAME_ENTROPY  0x03   /* raw entropy-experiment samples: experimental build only */
void export_entropy_qr(const uint8_t *body, uint8_t n) BANKED;
#endif

#endif
