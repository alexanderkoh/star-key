# Payment intent v1

This is what the console shows, the user confirms, and the console signs natively. It is a research format, not a Stellar transaction. Its job is to show that every field a wallet would ask a user to approve can be bound by a native signature.

The source of truth is `src/wallet/intent.h` (encoder) and `tools/verify/verify.mjs` (an independent parser).

## Encoding

All integers are big-endian, with no padding. The length is 53 + n bytes.

| Offset | Size | Field | Allowed values |
|---|---|---|---|
| 0 | 1 | version | `1` |
| 1 | 1 | network | `1` = Stellar testnet. Nothing else is accepted. |
| 2 | 1 | action | `1` = payment |
| 3 | 32 | signer public key | Ed25519. This is the wallet id, shown as its G address. |
| 35 | 1 | recipient length n | 1..32 |
| 36 | n | recipient name | `a-z 0-9 . - _` (for example `demo.id`) |
| 36+n | 1 | asset | `0` = native XLM |
| 37+n | 8 | amount | stroops, nonzero (1 XLM = 10,000,000 stroops) |
| 45+n | 4 | nonce | battery-RAM counter, see below |
| 49+n | 4 | expiry | Unix seconds, UTC |

## What is signed

```
M         = "star-key:payment-intent:v1" || 0x00 || network_id || encoding
network_id = SHA-256(network passphrase)   # "Test SDF Network ; September 2015"
signature  = Ed25519(seed, SHA-256("Stellar Signed Message:\n" || M))   # SEP-53
```

- **Domain separation.** There are two layers:
  - The SEP-53 prefix means the signature can never pass as a Stellar transaction signature. Those sign `SHA-256(network_id || envelope type || tx)`, and no transaction preimage starts with that prefix.
  - Star Key's own tag and version keep v1 intents apart from any other message signed with the same key.
- **Network binding.** The id is computed on the console from the passphrase, in the same way Stellar binds transactions to a network. Changing the network byte, or verifying with another passphrase, breaks the signature.
- **Verification** uses the Stellar SDK's `Keypair.verifyMessage(M, sig)` (SEP-53). The second, independent path hashes with Node's SHA-256 and verifies with OpenSSL.

## On the wire (QR)

The QR text is `"SKEY:" + Base45(0x02 || encoding || signature)`, using RFC 9285 Base45 and the QR alphanumeric mode.

For `alice.my` the frame is 126 bytes, which makes 194 characters. That fits a version 6-L symbol, drawn at 3 px per module. Names of up to 8 characters in all keep that size; 9 or more need version 7, drawn at 2 px.

The account screen's QR is the bare G address, so any Stellar wallet app can read it.

## Limits, stated plainly

- **The key is RFC 8032 TEST 1.** It is published, so anyone can produce these signatures. That is deliberate: no secret exists anywhere in this project.
- **The nonce is a counter in cartridge RAM.** The review screen shows the next value (`plat_nonce_peek`), and only Sign takes it (`plat_nonce_next`), so a cancelled intent leaves the counter where it was. It restarts at 1 when that RAM is blank or damaged (a new save file, or a dead battery). It orders intents from one cartridge, but replay protection needs the receiving side to track nonces per key.
- **The expiry is fixed** in the demo (2028-01-01T00:00:00Z). The console has no clock: an MBC5 cartridge has no RTC. A real flow would take the expiry from the request being approved.
- **The recipient is a name.** Resolving `demo.id` to an account is out of scope. The name and amount are typed on the console's keyboard (`src/app/pay.h`): a name of up to 18 characters of a-z, 0-9, `.`, `-` and `_`; up to 9 whole digits and 7 decimals. The keyboard refuses a name that does not end in `.id` (a public name) or `.my` (your own contact). The format allows names up to 32 characters, with any ending; the keyboard stops at one screen row.
