# Architecture

## Ground rules

- Every cryptographic result shown or exported is computed by the console's CPU. Expected values are embedded only to compare against.
- A plain Game Boy Color cartridge: MBC5, RAM, battery. No cartridge electronics and nothing that works only in an emulator.
- Public RFC 8032 test seeds only. No real secrets, no real funds, no mainnet.
- Every time says which clock it comes from: the console's timer, emulated frames, or real hardware. Emulator results never stand in for hardware results.
- The timing of button presses is not proven entropy, and no figure is presented as if it were.

## Layout

| Folder | What is in it |
|---|---|
| `src/crypto/` | Ed25519 (from AVRNaCl, radix 2^8, with SM83 assembly for multiply and square in `fe_sm83.s`), SHA-512, SHA-256, and key-stretching candidates that are measured but not used. Builds on the host and on the console. |
| `src/wallet/` | Stellar addresses (StrKey) and the payment intent |
| `src/qr/` | Base45, the QR encoder, and drawing it |
| `src/app/` | The screens: splash, title and menus, the account and its character, the Send keyboard and review, QR export, entropy lab, and the two games (`jam.c`, `cart.c`) |
| `src/sound/` | Jam's sound layer over Pocket Synth's engine |
| `src/ui/` | The frame every screen outside the games uses: theme, fades, footers, sounds, menus |
| `src/platform/` | Speed switching, timer, cartridge RAM, banked work RAM, the line interrupt, and the test mailbox |
| `src/third_party/` | Pocket Synth's engine, and Nayuki's QR encoder, which is the host test's reference and not in the ROM |
| `tests/` | Host tests and test vectors |
| `tools/gen/` | Generators for the tables, the assembly and the art. They check their own output. |
| `tools/emulator/` | A headless harness that drives the ROM by buttons and reads its screen |
| `tools/verify/` | The independent verifier |
| `tools/entropy/` | NIST SP 800-90B estimators for button timings |
| `site/` | The web page, its emulator and a built ROM. The live copy is the `gh-pages` branch: `git subtree push --prefix=site origin gh-pages` updates it. |

## ROM banks

- **Bank 0:** runtime, interrupts, UI, platform, `main.c` and the field assembly.
- **Bank 1:** the C crypto core (`#pragma bank 1`).
- **Banks 2 to 42:** tables the assembly expects at 0x4000: multiplication 2 to 9, base-point multiples 10 to 41, squares 42.
- **Bank 43 up:** modules placed by the linker (`#pragma bank 255`, `BANKED` functions).

Rules that cost time to learn:

- A pointer passed to a banked function must point to work RAM, HRAM or bank 0. Copy banked constants to work RAM first.
- `int` is 16 bits in SDCC. Code written for a 32-bit `int` can overflow silently; the tests compare hashes between the console and the host for that reason.
- SDCC for this CPU has no 64-bit division, and GBDK's `string.h` has no `strchr`.
- bankpack writes `.rel` copies of the objects. After changing bank flags, delete `build/obj`.
- `tools/romsize.py` runs after every link. It fails the build if a table moves off 0x4000, if bank 0, bank 1 or static work RAM overflows, or if the default ROM contains the raw entropy export.

Work RAM has its own layout and its own calling rule, described in `src/platform/wram.h`.

## Cartridge RAM

Three records, none of them secret: the payment counter at 0xA000, the games' record at 0xA100, and the account (a character and a public key) at 0xA200. The tests compare all of cartridge RAM before and after each game and fail on any change outside the games' own record.

## Screens

- Screens start with `ui_frame(title, badge)` and draw while faded out. They fade in at the next key wait, progress bar or `ui_show()`.
- Text starts at column 1 and holds at most 19 characters. Row 17 scrolls.
- A game takes the palettes with `ui_clear()`.
- Palette RAM ignores writes while a line is drawn, so fades are computed first and written right after VBlank begins.

## The games

- They record the timing of button presses and nothing they record feeds a key.
- No flashing above three times a second, no saturated red, fades only, a warning before each run, and a calm mode.
- Their words and effects never reach a wallet screen.

## Changing things

- Crypto: run `make test-host` first (seconds), then `make test-rom` and `make verify`.
- The QR encoder: `tests/host/test_qr.c` must still match the reference encoder module for module.
- A screen: `tools/emulator/screens.py` draws every wallet screen into one sheet, [expected_screens.png](hardware/expected_screens.png).
- A release: also `make test-sameboy`, `make test-leakfree`, then `tools/emulator/site_shots.py` to refresh the page's pictures and ROM.
