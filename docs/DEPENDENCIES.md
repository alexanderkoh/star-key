# Dependencies and licenses

## In the ROM

| Component | Where | Origin | License |
|---|---|---|---|
| Field, scalar and group arithmetic, Ed25519 | `src/crypto/fe25519.c`, `sc25519.c`, `ge25519.c`, `ed25519.c` | Adapted from AVRNaCl 20130514 (Hutter, Schwabe). Each file's header lists the changes. | Public domain |
| SHA-512 compression | `src/crypto/sha512.c` | After TweetNaCl 20140427 | Public domain |
| SHA-256, StrKey, intent, Base45, UI, platform, SM83 assembly, generated tables | `src/`, `tools/gen/` | This project | GPL-3.0-or-later |
| QR encoder | `src/qr/qrenc.c` | This project; the block interleave, codeword placement, light function modules and format bits are adapted from Nayuki's QR-Code-generator | MIT for the adapted parts; the notice is in the file |
| Sound engine (`gbr.c`, `kit.c`, tables) | `src/third_party/pocketsynth/`, compiled through `src/sound/sound.c` | Pocket Synth, a sound project by the same author. One dated change in `gbr.c`: the volume scale is `int32_t`, because SDCC's `int` is 16 bits. | GPL-3.0-or-later with an additional permission. The text is in that folder's `LICENSE` and `NOTICE`. |
| Jam and its sound layer | `src/app/jam.c`, `src/app/phrase.c`, `src/sound/` | This project | GPL-3.0-or-later |
| GBDK-2020 runtime library | linked from the toolchain | GBDK-2020 4.6.0 | GPLv2 with a linking exception: linking it does not make the ROM GPL |
| SDCC runtime support routines | linked from the toolchain | SDCC 4.6.2 | GPL with a linking exception (the "SDCC suite" licenses ship in `gbdk/licenses/`) |

**The whole is GPL-3.0-or-later.** The sound engine is, so a ROM that contains it must be too, with its complete source, which is this repository. The public-domain and MIT parts allow that and keep their own notices.

The tables in banks 2 to 42 are computed by this project's generators:

- products in `multab.py`
- base-point multiples in `basetab.py`, from the curve equation and checked against the RFC base point
- SHA constants in `sha_constants.py`

They are not copied from anywhere.

## Tools: build and test only, not shipped

| Tool | Version | Use | License |
|---|---|---|---|
| GBDK-2020 (lcc, SDCC, bankpack, romusage) | 4.6.0 / SDCC 4.6.2 | compiler and linker | GPLv2 (tools); see `gbdk/licenses/` |
| mGBA libretro core | buildbot "latest", sha256 54ae92e8… | primary emulator, fetched by `tools/emulator/fetch_core.sh` and not in git | MPL-2.0 |
| SameBoy libretro core | buildbot "latest", sha256 bd662729… | independent cross-check, `fetch_core.sh sameboy`, not in git | MIT |
| zxing-cpp | 3.2.2 (pip) | decodes QR codes from emulator frames | Apache-2.0 |
| Pillow | 12.3.0 (pip) | frame images | MIT-CMU |
| @stellar/stellar-sdk | 17.5.0 (npm) | independent verification: StrKey, `verifyMessage`, network ids | Apache-2.0 |
| Node.js `crypto` (OpenSSL) | Node 24.1.0, OpenSSL 3.6.1 | second, independent Ed25519 and SHA implementation | Apache-2.0 (OpenSSL 3) |
| Python `hashlib` | system Python | SHA known-answer values (`tests/vectors/gen_sha_kat.py`) | PSF |
| NIST SP800-90B_EntropyAssessment | commit 87c104d (2026-05-26), a separate clone (`NIST_90B`), not in git | `make check-90b` compares `tools/entropy/sp800_90b.py` with its reference results (`cpp/selftest/refdata`) on its sample files (`bin/`) | NIST: not subject to copyright in the United States; its README carries NIST's disclaimer |
| Nayuki QR-Code-generator (C) | commit 9a217d4, vendored unmodified in `src/third_party/qrcodegen/` | the reference the host test (`tests/host/test_qr.c`) compares the ROM's QR encoder with | MIT; the notice is in both files |

## Test data

- **RFC 8032 section 7.1 vectors.** `tests/vectors/rfc8032_ed25519.json` is extracted from the RFC text by `tests/vectors/extract_rfc8032.py`. The RFC's seeds are public test values, never secrets.
- **RFC 9285 Base45 examples.** These are used in the host tests and in the verifier's self-check.

## The web page

`site/gbc.js`, the page's emulator, is project code. The page loads two fonts from Google Fonts, Jersey 10 and Rubik, both under the SIL Open Font License 1.1.
