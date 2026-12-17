# Changelog

## 0.2.0 - 2026-12-17

The first public release.

- Ed25519 key derivation, signing and verification on the console, checked against the RFC 8032 vectors: 6.3 s a key, 7.5 s a signature at double speed, in emulation.
- A payment typed on an on-screen keyboard, reviewed, signed as a SEP-53 message and shown as a QR code.
- An independent verifier that reads the QR and checks it with OpenSSL and the Stellar SDK.
- A leak-free build, to measure what it costs to keep secret-dependent data off the cartridge bus.
- A character creator for the account, two games, an entropy lab and hardware checks.
- A web page that runs the ROM in the browser.

Known limits: the key is a public test key, nothing has run on real hardware, and nothing has been audited.

## 0.1.0 - 2026-12-11

A private build, not published. The reports compare against it: 6.8 s a key and 9.0 s a signature.
