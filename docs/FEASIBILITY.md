# Feasibility report: native Ed25519 on the Game Boy Color

Star Key 0.2.0, 2026-12-17. "v0.1.0" below is an earlier private build (2026-12-11), kept as the point of comparison. **Every result here comes from two emulators. Nothing has run on physical hardware yet**; `docs/HARDWARE_TEST.md` describes that test.

## Verdict

**Native Ed25519 signing works on the GBC CPU, at usable speed.**

- **What runs on the console.** A plain MBC5 cartridge derives a Stellar key and signs RFC 8032 messages and a SEP-53 payment intent entirely on the SM83. It then shows the result as a QR code. An independent verifier accepts every one of these signatures, using both OpenSSL and the Stellar SDK.
- **Speed.** In double speed a key takes **6.3 s** and a signature **7.5 s** (v0.1.0: 6.8 s and 9.0 s). The targets set beforehand were 30 s and 10 s.
- **What it costs.** About 570 KiB of precomputed tables in ROM.
- **QR.** The console encodes and draws its QR in 0.8 s, inside its 3 s target. v0.1.0 took about 4.8 s.
- **What is weak.** The entropy question is open, and button timing cannot be validated by its own measurements (Entropy experiment). The fast build leaks secret-dependent data on the cartridge bus and in its timing; a leak-free build exists and is 2.7 to 3.1 times slower (The leak-free build).

## How numbers were measured

- **Console time.** This is the cartridge's own timer: TIMA at CPU/256, with a 32-bit overflow count. One tick is 30.5 µs in double speed and 61 µs in normal speed. Each run converts ticks to seconds using the speed it ran at.
- **Timer check.** The timer is checked against the video frame on every run: 60 frames gave 16,459 ticks (normal) and 32,917 ticks (double) on both emulators, which is what those speeds should give.
- **Emulators.** mGBA (primary) and SameBoy (independent check), both run headless through libretro. Both report identical console times for every measured operation.
- **Emulator wall-clock time** says nothing about console speed, so it is not used anywhere.
- **Derived figures** are marked as derived. **Estimates** are marked as estimates.

## Results

| Operation | Double speed | Normal speed | Target |
|---|---|---|---|
| Public key from seed | 6.3 s | 13.7 s* | < 30 s: met |
| Sign, 0 to 2 byte message (RFC TEST 1 to 3) | 7.5 s | 18.2 s* | < 10 s: met in double speed |
| Sign, 64 bytes (TEST SHA(abc)) | 7.6 s | 19.5 s* | |
| Sign, 1023 bytes (TEST 1024) | 9.6 s | not run | |
| SHA-512, 1 KiB | 1.18 s | 11.35 s* | < 5 s for relevant payloads |
| SHA-256, 1 KiB | 3.27 s | 6.59 s | |
| Intent: network id and SEP-53 hash | 0.79 s | 1.59 s | |
| QR, 98-byte frame (v5-L): encode + draw | 0.54 + 0.27 s | 1.09 + 0.52 s | < 3 s: met |
| QR, signed intent (v6-L): encode + draw | 0.54 + 0.29 s | 1.10 + 0.58 s | < 3 s: met |
| QR, account address (v3-M): encode + draw | 0.30 + 0.23 s | 0.61 + 0.45 s | |
| Intent, from A press to QR on screen (sum of parts) | 9.1 s | 21.5 s* | |

Notes on the table:

- **\* Normal speed was not rerun** after SHA-512 moved to assembly : those figures are v0.1.0's C SHA-512. The double-speed figures are new, on both emulators.
- **v0.1.0 had another QR encoder.** It took 3.90 + 0.89 s (v5-L) and 3.8 + 1.0 s (v6-L) at double speed, so its intent took 14.6 s from A press to QR. Both encoders draw the same symbols, pixel for pixel.
- **Normal-speed coverage.** Those runs covered TEST 1, TEST SHA(abc), SHA-2, QR, account and intent. Normal speed costs 2.0x throughout.
- **Hash sizes are small in practice.** The relevant hash payloads are tiny: a signature hashes three SHA-512 blocks, and an intent hashes four SHA-256 blocks (one for the network id, three for the 151-byte SEP-53 message). The 1 KiB figures exist only to compare the two hash functions.

### Where the time goes

These are primitive costs in double speed, from the ROM's bench command (mGBA, 2026-12-13; repeated runs differ by a few timer ticks of 64 M-cycles, from where the frame interrupts fall; the multiply, square, add, sub and cmov figures are averages over 100 runs):

| Primitive | M-cycles | Double speed |
|---|---|---|
| Field multiply | 29,519 | 14.1 ms |
| Field square | 19,364 | 9.2 ms |
| Field add, sub, cmov | 550 to 670 | 0.3 ms |
| SHA-512, one 128-byte block | 281,088 | 134 ms (641 ms in C, v0.1.0) |
| Scalar reduction (64 to 32 bytes) | 664,448 | 317 ms |
| Field inversion | 5,240,896 | 2.50 s |

A signature of a short message is about:

- 3 SHA-512 blocks: 0.4 s
- the fixed-base scalar multiplication: 3.6 s
- one inversion: 2.5 s
- two reductions: 0.6 s

This split is derived from the primitive costs above and the keygen time; the parts were not timed separately. They add up to 7.1 s of the 7.5 s measured.

How the speed was reached, each step measured:

| Step | Keygen | Sign |
|---|---|---|
| Portable C (AVRNaCl, radix 2^8) | 485 s | 488 s |
| ROM multiplication table and SM83 assembly multiplier | 38.1 s | 40.4 s |
| Radix-256 fixed-base table (field multiplies per scalar multiplication: 2,599 → 490) | 7.9 s | 10.2 s |
| Dedicated squaring | 6.8 s | 9.0 s |
| SHA-512 block function in SM83 assembly (641 → 134 ms a block) | 6.3 s | 7.5 s |

**SHA-512 in assembly.** `tools/gen/sha512_sm83.py` writes the block function. Each 64-bit word of the state sits twice in a 16-byte slot, so a rotation by 8k + b bits reads the word from byte k on and shifts it by b, and the working state lives in a 320-byte stack frame aligned so that no word crosses a page. The generator also runs the code in an SM83 model (`tools/gen/sm83model.py`) on 23 blocks against hashlib, cycle-counted: 267,369 M-cycles a block in the model, about 281,100 on the console with the C around it (`make test-host`; the console KATs and every vector pass on both emulators).

## The leak-free build

`make leakfree` builds a second ROM, `build/lf/star-key-leakfree.gbc`, whose field, scalar and base-point arithmetic has no secret-indexed table reads, no secret bank writes and no branches on secret data. It exists to measure what that costs; nothing else changes.

**What leaks in the fast build.** Tracing the whole keygen and signature (below) found four kinds of secret-dependent behaviour:

- **Bank writes.** Each field multiply looks its byte products up in a 128 KiB table, switching ROM banks by operand byte: secret bytes go out as values written to the MBC on the cartridge connector's data lines.
- **Table addresses.** Each fixed-base lookup reads the table entry a secret digit selects: secret digits go out on the address lines.
- **Instruction fetches.** The multiply's carry handling (`jr nc`) takes equal time either way but fetches different addresses, so even balanced branches show on the bus.
- **Timing.** SDCC's runtime byte multiply (`__muluchar`, reached from `bigint_mul` in the Barrett reduction of the key, the nonce r and h·a) adds per set bit, with a branch of 3 or 4 M-cycles. That is a timing leak, not only a bus one: two test seeds give runs 3,638 trace events apart. At the timer's resolution (30.5 µs) both still read 6.27 s and 7.64 s.

**How the leak-free build avoids them.**

- The 8 × 8 product is a shift and a masked add (`add hl,hl; sbc a,a; and b; ld e,a; add hl,de`), 7 M-cycles a bit with no branch and no table. Rows are unrolled; squares start each row one block later through a table of entry points indexed by the loop counter, which is public. The reduction's ×38 uses the same row.
- The fixed-base lookup reads all 129 entries of its column and keeps the wanted one by mask (in HRAM, 48 bytes at a time, interrupts off for about 560 M-cycles each half). The bank written is the column's, which is public.
- `bigint_mul` uses the same branch-free byte multiply (`mul8_ct`) in place of SDCC's.
- The generator (`tools/gen/fe_ct_sm83.py --check`, part of `make test-host`) runs every routine in an SM83 model on random and edge inputs: the results equal Python's, and the instruction trace and cycle count are identical for every input. Four planted leaks (a dropped add, a balanced branch, a secret-indexed read, a branch in the scan) all failed it.

**The trace check.** `tools/emulator/ct_trace.py` uses SameBoy's debugger hooks to record every instruction address, every memory read and write address, and every value written to a bank register (MBC and SVBK), while the ROM derives a key from a public RFC 8032 test seed and signs one message. It does this for two seeds and compares the two event streams.

| ROM | Seeds (message) | Result |
|---|---|---|
| fast (default) | 1 and 2 (TEST SHA(abc)) | differ at event 692,642 of 44.9 million, in `__muluchar` called from `bigint_mul` during the key's reduction; 3,638 events apart in total |
| leak-free | 1 and 2 (TEST SHA(abc)) | identical, 126,429,611 events each |
| leak-free | 0 and 3 (TEST 2) | identical, 126,026,616 events each (an earlier build of the same code) |

**The cost** (double speed, console timer, mGBA; both emulators agree wherever both ran):

| | Fast | Leak-free | Factor |
|---|---|---|---|
| Field multiply | 29,519 M-cycles, 14.1 ms | 91,320, 43.5 ms | 3.1 |
| Field square | 19,363, 9.2 ms | 51,475, 24.5 ms | 2.7 |
| Field inversion | 2.50 s | 6.70 s | 2.7 |
| Scalar reduction (64 to 32 bytes) | 317 ms | 320.5 ms | 1.0 |
| Public key | 6.3 s | 19.4 s | 3.1 |
| Sign, TEST 1 | 7.5 s | 20.7 s | 2.8 |
| Sign, TEST 1024 | 9.6 s | 22.8 s | 2.4 |

The key stays inside the 30 s target; the signature misses the 10 s target by 10.7 s. Bank 0 grows by 472 B (the scan), bank 1's crypto code to 14,112 B. The 128 KiB multiplication table is no longer used by this build but is still in its ROM.

**What the check does not cover.**

- **Values.** The trace compares addresses and bank numbers, not the data in work RAM and HRAM, which is secret in both builds. Whether CGB work RAM traffic reaches the cartridge connector is not established: on the CGB, work RAM is inside the console, but this was not verified (no datasheet was found). If it does, the leak-free build leaks values there too.
- **Power and radio.** Values in registers and on internal buses change the console's power draw and emissions. Nothing here measures that.
- **Coverage.** Two seed pairs, two messages, keygen and signing only. The wallet's own key handling around them (the account, intents) was not traced.
- **Hardware.** SameBoy only.

**A wallet would have to choose:** the fast build (6.3 s and 7.5 s, readable by anyone who can clip a logic analyser to the cartridge connector during a signature) or the leak-free build (19.4 s and 20.7 s).

## Memory

- **ROM.** The image is 1 MiB, MBC5, 64 banks; 46 banks are used, holding 583,037 bytes. 91% of that is tables:
  - multiplication table 128 KiB (banks 2 to 9)
  - fixed-base table 396 KiB (32 × 12,384 B, banks 10 to 41)
  - squares 512 B
- **Code.**
  - Bank 0 (runtime, screens, platform, line interrupt, field assembly) ends at 0x3DC5, 570 B free. The line interrupt is 521 B, and the prism's colour tables and pointer code 631 B.
  - Bank 1 (the crypto core and the SHA-512 assembly) holds 11,611 B, 4,773 B free.
  - Banked modules start at bank 43 and reach into bank 48. The largest: Pocket Synth's sound engine with its layer 14.4 KB, the cartridge 14.5 KB when first measured (it has grown since), Jam 7.5 KB, the splash 6.9 KB, the character 6.2 KB, QR 5.9 KB, SHA-256 4.2 KB, the account screens 2.1 KB.
  - Bare legs need a fourth colour in the legs band, which has three. The small character draws the skin with two more sprites in the head's palette (10 sprites, at most 4 on a line). The big one gives the legs' middle tile row background palette 5, the head's: at three times the size that tile row holds source rows 3 and 4 whole and a third of rows 2 and 5, so `look_art.py` keeps skin to rows 3 and 4 and only outline in rows 2 and 5, and fails the build otherwise.
- **Size floor.** Without the fixed-base table the ROM would fit in 256 KiB, but signing was 40.4 s before that table (measured before the squaring work).
- **Work RAM** (`src/platform/wram.h`). The CGB shows one of seven 4 KiB banks at 0xD000 to 0xDFFF.
  - Every static now sits in 0xC000 to 0xCFFF, where all code sees it whatever bank is in the window: ending at 0xCEBD (0xCF39 in the experimental ROM), so 323 B (199 B) are free. `romsize.py` fails the link if a static passes 0xD000.
  - Bank 1 holds the stack and nothing else. Bank 2 holds the QR encoder's, the QR drawing's and the export text's buffers (0xD000 to 0xD840); bank 3 the self-test's buffers (to 0xD500); banks 4 to 7 the scrypt bench's 16 KiB table.
  - Code that uses bank n runs through `plat_wram_call(n, fn)`, which selects the bank and gives fn a stack at the top of that bank, so the caller's stack is never out of sight while it is in use. It switches bank before stack on the way in and stack before bank on the way out, with interrupts on throughout (an interrupt then pushes on whichever stack is live, in the bank that is mapped).
  - **How a bank's buffers are declared changes the code SDCC makes.** The QR encoder's first banked build reached its buffers through a cast pointer to one struct at a fixed address, and a 37x37 symbol took 674 ms to encode instead of 541 ms: the encoder ran about 100k more instructions (611k against 512k, counted per function on SameBoy), because SDCC kept loop variables on the stack. Placing the struct with `__at` was worse (742 ms). Separate `extern` variables whose addresses are set in another module (`src/qr/qrenc_wram.c`) give the encoder exactly its old code, function by function, and 541 ms. The drawing (262 ms) and the self-test were not slowed.
  - **Stack depths** (fill pattern, mGBA; every self-test command, the account, the intent, the QR, the bench and the KDF jobs): bank 1 down to 0xDB5A (1,190 B); bank 2 to 0xDF47 (185 B, the QR); bank 3 to 0xDAFA (1,286 B, the KDF bench; signing alone 1,206 B). Bank data ends at 0xD900, so banks 2 and 3 keep 1,792 B for their stacks. The leak-free ROM gives the same depths.
  - Jam (the game, three seeds) and the sound scenarios never wrote below 0xDF00 (fill pattern): under about 256 B of stack.
  - By button presses on mGBA, with the same fill pattern: creating an account at first power-on (the creator, the key screen, the derive) wrote down to 0xDC51 (943 B); creating one from Home, then Send and signing, to 0xDB58 (1,192 B). The crypto still sets the mark.
  - The cartridge's first build ended static data past the crypto's deepest stack write: signing would have overwritten the games' variables, and no test failed. The link check exists because of it.
  - The games' own stack use was not measured again with the fill pattern after the cartridge. Jam's was under 256 B; the cartridge's fades and Jam's takeover keep 128 to 168 B of buffers on the stack, far from the static data.
- **Cartridge RAM.** 8 KiB is declared and 76 bytes are used: the intent nonce counter (9 bytes at 0xA000), the games' record (17 bytes at 0xA100, Fletcher-16) and the account (50 bytes at 0xA200: the look, flags and the public key, Fletcher-16; no secret). The ROM test compares all of cartridge RAM before and after the games and fails on any change outside the record; moving the record to 0xA004 made it fail.
- **Toolchain.** GBDK-2020 4.6.0, SDCC 4.6.2, `--opt-code-speed`. Field arithmetic is hand-written SM83 assembly. SDCC lacks 64-bit division on this target, so amounts are formatted with byte-wise division.

## QR export

- **What is shown.** The console encodes the QR itself (alphanumeric mode, Base45 payload) and draws it at the largest whole-pixel module size, with a quiet zone:
  - a signature: v5-L, 37 modules at 3 px
  - the signed intent: v6-L, 41 modules at 3 px
  - the account address: v3-M at 4 px
- **The encoder.** Our own subset: versions 1 to 10, mask 0, error correction raised while it fits. It is fast on the SM83 because rows are byte-aligned (no multiply to find a module), Reed-Solomon uses exp/log tables, and the mask is applied a byte at a time. Nayuki's general encoder, used up to v0.1.0, spent 59% of its 3.9 s in bit-by-bit field multiplication (profiled on the console timer).
- **How it is checked.** The host test compares it module for module with Nayuki's encoder on 8,521 texts: every length in both modes, every starting level, all 40 version and level pairs. Two deliberately planted bugs (one wrong table entry, a flipped mask phase) both failed it. On the console, every QR the ROM draws is pixel-identical to v0.1.0's.
- **What has decoded it.** zxing-cpp decodes every screen QR from both emulators at the native 160x144, with no upscaling.
- **Untested:** a phone camera reading a real backlit screen.

## Payment intent

- **What the console does.** It builds a versioned binary intent, shows every field, and signs it only after A. The intent carries:
  - testnet, payment
  - signer key
  - `demo.id`
  - native XLM
  - 250,000,000 stroops
  - a battery-RAM nonce
  - an expiry
- **What is signed.** The message is SEP-53: `SHA-256("Stellar Signed Message:\n" || M)`, where M binds a domain tag, the network id (computed on the console from the passphrase) and the encoding.
- **What the verifier checks.** It rebuilds M from the scanned bytes alone, and checks the signature with the SDK's `verifyMessage` and with OpenSSL.
  - It rejects six tamperings: amount, recipient, nonce, expiry, network passphrase and domain.
  - The signature also matches what the SDK's own `signMessage` produces.
- The format is in `docs/INTENT_FORMAT.md`.
- **Typed in.** Send takes the name and amount on an on-screen keyboard; the harness also signs a fixed demo intent. The ROM test types `alice.my` and 20.5 XLM (57 presses) and checks the intent read back from the screen's QR; mGBA and SameBoy agree and the verifier passes it.
  - The QR grows with the name: up to 8 characters in all it is version 6 at 3 pixels a module; 9 or more make it version 7 at 2. The emulator frame decodes both; a phone reading a real screen is not measured.
  - **A compiler fault met here.** SDCC 4.6.2 for the SM83 miscompiled the first cursor function: the result of `r == 4`, reused in several branches, was kept in register L and overwritten by a later `ldhl sp`, so the test read a stack address as true. Rewritten as small functions and checked in the generated assembly. Other code may hold the same fault where no test reaches it.

## Encryption and key stretching (measured, not used)

Encryption and key-derivation options, measured before any key storage exists. Nothing here is used by the wallet; nothing is stored.

**What was built** (`src/crypto/kdf.c`, portable C, the same file on the host and the console): HMAC-SHA-512 and PBKDF2-HMAC-SHA-512 on the assembly SHA-512; keyed BLAKE2s-256, a 32-bit add-rotate-xor design of the same kind as the ChaCha20 cipher; and scrypt with r = 1 and p = 1, its table of N 128-byte blocks in work RAM banks 4 to 7 (N up to 128, 16 KiB). The host test compares 90 cases with Python's hashlib; on the console `make test-kdf` runs nine jobs, compares each output with hashlib and times it.

| Job (double speed, mGBA, console timer) | Time | M-cycles |
|---|---|---|
| HMAC-SHA-512, 32 B key, 16 B message | 536 ms | 1,123,904 |
| PBKDF2-HMAC-SHA-512, 1 / 10 / 50 iterations | 0.54 / 2.99 / 13.87 s | |
| each further PBKDF2 iteration (two SHA-512 blocks) | 272 ms | 570,403 |
| BLAKE2s-256 keyed, 64 B / 1 KiB | 215 ms / 1.81 s | |
| each further 64-byte BLAKE2s block | 106 ms | 222,694 |
| scrypt N = 16 / 64 / 128 (2 / 8 / 16 KiB) | 7.17 / 19.20 / 35.24 s | |
| each further scrypt block (four Salsa20/8 cores, two table moves) | 251 ms | 525,498 |

The per-step figures are the slopes between runs, so they leave out the fixed setup.

**What it means** (derived from the table):

- **Stretching buys almost nothing.** Ten seconds of waiting pays for about 36 PBKDF2-HMAC-SHA-512 iterations, about 5 bits of work for an attacker who copies the save: thousands of times fewer than the iteration counts used for passwords on servers. scrypt's table, at the 16 KiB the console can spare, is far too small to slow an attacker's hardware, and costs 35 s.
- Assembly would help some (SHA-512 went from 641 ms to 134 ms a block), but even ten times faster is about 360 iterations, under 9 bits.
- **So a secret encrypted in cartridge RAM would be exactly as strong as the code that unlocks it.** A short PIN would fall at once to an offline attack on a copied save. A long random code (for example 26 base-32 characters, 130 bits) needs no stretching at all. Or no secret is stored, and the key is derived from a code typed at each use.
- **Encryption itself is cheap.** A 32-byte seed is one cipher block and one MAC. A Salsa20/8 core costs at most 63 ms here (a quarter of the scrypt block, which also moves data); ChaCha20 does 20 rounds to its 8, so about 160 ms a block is an estimate, not a measurement (it is not built). With a keyed BLAKE2s MAC at 106 ms a block, encrypting and authenticating a seed would take well under a second.

**A bug the console found.** PBKDF2 passed on the host and failed on the console. A `static const` array in `kdf.c` lives in that file's ROM bank; its address was passed to the banked SHA-512, which maps its own bank, and read whatever that bank held. Any constant passed to a banked function must live in fixed memory or on the stack.

## Entropy experiment

- **What the screen records.** ENTROPY LAB polls the joypad in a busy loop, not once per frame. It timestamps each state change in 30.5 µs ticks and shows raw statistics only.
- **Export is build-gated.** Raw samples leave the console only from the separate experimental ROM, as QR pages. The build fails if the default ROM contains the export.
- **Emulator samples are useless here.** Both emulators deliver input once per frame. `tools/entropy/analyze.py` reports their samples as locked to the frame (Rayleigh R = 0.999), and reports a synthetic random control as unlocked (R = 0.04). Emulator timing is therefore a negative control, not a measurement.
- **The measurement method (built before any hardware sample).** `tools/entropy/sp800_90b.py` implements the ten min-entropy estimators of NIST SP 800-90B section 6.3, the non-IID track, which assumes no independence. `analyze.py` runs it on the low byte of each delta and on the delta's phase in the frame.
  - **Checked against NIST's own tool.** NIST ships reference outputs of its tool. On seven of its sample files (three of 10,000 samples at 1, 4 and 8 bits, and four of about a million bits), every value it prints matches ours, intermediate values included. NIST's own self-test allows 1e-10 relative between builds of its tool. All values are within that except two P_local figures, which both tools find by binary search, and the estimates computed from them: up to 5.3e-10, where the two searches stop. The counts they start from are identical. Matching needs NIST's exact 99% quantile (2.5758293), where the standard's text rounds to 2.576.
  - **Checked against known sources** (`make test-entropy`). No estimate exceeded the true min-entropy. They run low by design: half the truth for a biased source here, and NIST's tool gives 61% on its own biased file.
  - **Why the full set.** A sticky source (each bit repeats with probability 0.9) has 0.15 bits a bit; MCV alone says 0.95 and the full set says 0.07. A cycle of seven symbols has none; MCV alone says 2.7 bits and the full set says 0.
  - **Emulator samples, for the record:** frame-locked, and the full set still finds 2.4 bits a sample in the low byte. Those bits are whole-frame counts that the person sets, so the reading calls them unusable. The figure is not entropy.
  - Real button samples will number in the hundreds, not the standard's million; some estimators then report as skipped, and every figure is an indication, not an assessment.
- **The IID track.** `tools/entropy/sp800_90b_iid.py` runs section 5: 19 statistics of the data against up to 10,000 shuffles of it (with NIST's early stop), the chi-square tests of independence and goodness of fit, and the longest-repeated-substring test. Only if all pass does the data count as IID, and then its estimate is the most-common-value estimator alone. `analyze.py` prints it after the non-IID figures; the non-IID figure stays the one that counts when it is lower.
  - **Checked against NIST's own code.** NIST ships no reference outputs for its IID tool, so `check_90b_iid.py` copies NIST's statistic and chi-square functions out of its clone, compiles them against the system's libbz2, and compares: on six of NIST's sample files, all 150 values (the 19 statistics on the unshuffled data, both chi-square scores, degrees of freedom and p-values) are equal. Two planted bugs (covariance on the wrong samples, a wrong chi-square expectation) both failed the check. The shuffle counts are not compared, because the generators differ; the longest-repeat test's formula is not covered by it, but a planted 40-symbol repeat fails it in `make test-entropy`.
  - **Known sources:** independent 4-bit and binary data pass (3.61 and 0.95 bits a symbol); sticky bits, a cycle of seven and a planted repeat are all rejected.
  - **At 8 bits the independence test is unusable on short data.** NIST's code (whose values ours match) bins pairs of symbols until each bin expects at least 5, then takes the degrees of freedom as bins minus the alphabet size. On fresh random bytes from the operating system: at 10,000 samples it rejected 20 runs of 20, at 100,000 none of 4, and at 1,000 or fewer the degrees of freedom are negative, so it passes whatever the data. At 4 bits and 1 bit it behaved (0 or 1 of 20). With the hundreds of presses a person makes, read an 8-bit pass as empty; `analyze.py` says so when it happens.
  - **Passing is not entropy.** In the emulator's 120 samples every frame phase falls in two of the 16 bins, 15 and 0, either side of the frame's start. One earlier set of them passed every IID test; the current one fails two permutation statistics. These tests ask whether samples depend on each other, not whether they vary, which is why the frame-lock check and the non-IID figure come first.
- **Restart tests (section 3.1.4): the plan, and why it does not work for buttons.** The standard asks for 1,000 restarts of the noise source with 1,000 samples after each, a 1,000 × 1,000 matrix. Each row and column must pass a sanity check (its most common value may not occur more often than a cutoff simulated from the initial estimate H_I), then the rows and the columns are each assessed as 1,000,000 samples, and validation fails if either estimate is below H_I / 2. The result is the smallest of the three (NIST's `ea_restart`, read in its clone, not run).
  - For button timing a restart is a power cycle followed by 1,000 presses: a million presses in all. No person will do that, so **button timing cannot be validated to SP 800-90B by its own measurements.**
  - A reduced run can still look for the failure restart tests exist to catch, a source that starts the same way after every power-on: for example 20 power cycles of 100 presses each, comparing the first presses after power-on with later ones. That is an indication, not the standard's test, and it needs hardware (emulators are frame-locked).
- **What this means for a real key.** A typed random code can carry the claim, because its entropy is known from how it was made: 26 characters from a base-32 generator give 130 bits, 50 dice rolls 129 bits. Play timing can be mixed in by a hash and credited with nothing. If the seed depends on the play, the typed code alone cannot bring it back, so the backup has to be the finished seed. None of this is built.
- **Not measured:** timing on real buttons, switch bounce, and the polling loop's own period.
- **Not done:** a game as an entropy source, and the conditioning function.
- **No key is derived from input.** No entropy figure is shown anywhere.

## Jam (prototype)

A music toy: five notes on five buttons over a backing beat, and a point a note for each phrase not played before. The numbers below are double speed, mGBA, console timer.

- **Sound.** The engine is Pocket Synth's controller, compiled unchanged except for one fix (below).
  - Six scenarios replayed on the console give the same register writes as the host build, write for write (FNV-1a over every write). Scenario 5 is Jam's drums and bass.
  - Scenario 0 is Pocket Synth's own golden scenario, and it matches that project's hash.
  - The first Jam's recorded notes sat a median 4 cents from equal temperament. In a recording of the new backing, the bass roots of the first three bars measure MIDI 36.03, 44.99 and 40.97 (C, A and F are 36, 45 and 41).
  - The drums land on the eighth grid: in that recording the high-band energy just after each eighth is a median 10 times what came just before it, against 0.66 half an eighth off the grid.
- **The fix.** The engine's volume scale reaches 128 × 32768. That overflows SDCC's 16-bit `int`, and only the hash comparison showed it.
- **Cost per frame.**
  - Scripted game (one phrase played twice, then random play, 600 frames): the engine takes 4.0 ms a frame on average and 11.2 ms at most. The worst whole frame is 13.4 ms of 16.74.
  - Button mashing (five seeds; 1 to 3 notes on 70% of frames, B on a third of them, START every 40 frames): the worst whole frame is 14.9 ms. Before the limits below it reached 20.6 ms, which drops frames.
  - A note start is the engine's dearest work, about 3.5 ms. The limits:
    - At most two notes start in a frame, as there are two voices. A third press at the same moment is not played and does not score.
    - A drum or bass step waits a frame when the player starts or ends a note. If it has already waited, it sounds, only one note starts, and the other waits a frame.
    - A style change is built (about 3 ms) and handed over (about 5.7 ms, a byte-by-byte copy of the sound) on quiet frames. The frame that reloads the bass wave starts and ends no note. Even under mashing the new sound was playing 1 to 11 frames after START.
    - Window updates wait for a frame with time left.
  - At normal speed every cost doubles, so Jam switches to double speed and gives the speed back afterwards.
- **Timing capture.** Jam polls the joypad between frames, like the lab. While a frame's work runs (about 4 ms on average, 14.9 ms at most), it does not poll, so a press in that time is stamped late.
  - A timer-interrupt poll would remove that blind time. It would be the next step.
- **Not measured:** anything on hardware, how people actually play, whether it is fun, and whether a jam's timing differs from the lab's.
- **Haunted Jam.** The whispers are sprites. Looking up each letter's tile with a search took a haunted mashing run to 17.1 ms, which drops a frame; the tile is now computed. Six mashing runs since, haunted and not: 14.6 to 14.9 ms.

## The cartridge (prototype)

The second game, a shooter in a rippling tunnel. Double speed, console timer; the ROM test runs it on both emulators.

- **The ripple.** A line interrupt sets the horizontal scroll per band of lines. Its share of the CPU, measured by `cart_probe`:

  | Band | mGBA | SameBoy |
  |---|---|---|
  | every 8 lines | 6.9 to 7.0% | 6.9% |
  | every 4 lines | 13.6 to 13.7% | 13.6 to 13.7% |
  | every 2 lines | 26.9 to 27.0% | 27.2 to 27.3% |
  | every line | 74.2 to 76.2% | 76.3% |

  Each interrupt cost about 150 M-cycles. The game uses 4-line bands over the top 128 lines.

  Since 2026-12-13 the game's handler also sets the vertical scroll per band (its camera, for FLY): every 8 lines 7.1 to 7.3%, every 4 lines 14.1 to 14.2%, every 2 lines 28.1 to 28.2%, every line 77.0 to 77.6% (mGBA and SameBoy). The star rows' tiles keep their bottom line blank, as a band's scroll changes in mid-line there; during a pan one line at the boundary can show a sliver of the wrong row, for half a second.

  Since 2026-12-14 (the prism) the handler runs straight from the STAT vector, without GBDK's dispatcher: every 8 lines 6.7%, every 4 lines 12.9%, every 2 lines 25.5%, every line 50.6 to 50.7% (mGBA and SameBoy alike). Through the dispatcher the same handler took 15.4% at 4 lines, so the dispatcher was about 27 M-cycles a band (derived from the shares).
- **Sound.** The first build drove Pocket Synth's engine. Its frame step took about 6 ms on average and 9.4 ms at most inside the cartridge's frame, and the worst whole frame reached 16.9 ms, over the 16.74 ms frame. The game writes the sound chip itself.
  - First a drone, pulse notes and a noise whisper: 0.4 to 0.5 ms a frame. It was eerie, but not musical.
  - Now a small sequencer: eight chords a mood, a bass line on the wave channel and a melody on pulse 1, with the game's sounds pitched to the current chord. At most 1.0 to 1.25 ms a frame; most of it is the per-frame wobble's 16-bit arithmetic.
  - Checked by recording: in all three moods, the bass at the start of each of the eight bars is the chord's root, the right note in every case (an FFT of the emulator's sound, mGBA).
- **Frame cost.** Scripted bot, 1,200 frames: worst frame 8.4 to 9.9 ms; a player pressing nothing (every shape hits, 23 or 24 hits) 10.2 to 10.5 ms; calm mode 5.6 to 6.0 ms. The test fails above 14 ms.
  - The more dynamic version (2026-12-13: waves, tricks, overdrive, FLY): worst frame 10.4 to 10.7 ms with the bot, 10.9 to 11.0 ms with a forced flight, 10.6 to 11.75 ms for a player pressing nothing, 8.0 to 9.1 ms in calm mode (mGBA and SameBoy). Twelve more runs with other bot seeds (normal, flight, idle; mGBA): at most 11.75 ms.
  - Its first build went over 14 ms (14.2 to 14.6 ms). Two causes, both fixed: the frame-part timing read a 32-bit timer twenty times a frame, over a millisecond (now `plat_ticks16`); and a spawn, a pan, a glitch and a word could land on one frame (now one of them a frame, the rest wait). The harness now reports the worst frame's own parts.
  - With the same bot, button changes in 20 s went from 192 and 203 (two builds before) to 197 to 280. The bot is frame-locked and not a person, so this says nothing about people's timing or about entropy; nothing here feeds a key.
  - With the prism (2026-12-14): worst frame 10.6 to 11.5 ms with the bot, 11.3 to 11.9 ms with a forced flight, 12.3 to 12.7 ms for a player pressing nothing, 7.8 to 9.7 ms in calm mode, which has no prism (mGBA and SameBoy). Eighteen more runs with other bot seeds (normal, flight, idle; mGBA): at most 12.54 ms.
- **Hits and entropy.** A run cannot be lost. Each hit's moment is folded into the run's mix, but a hit follows from the presses already captured (where you aimed, frame by frame, and the shapes hashed from your presses), and the console's timer runs from the same clock as the frame. So a hit adds no unpredictability, and the statistics leave it out.
- **Palette timing.** Palette RAM ignores writes while a line is drawn (mode 3). A fade's palettes take milliseconds to compute, so they are computed first and written right after VBlank begins. Both emulators enforce the rule: with the prism's wait for the line's end taken out, 75 of 433 screens showed wrong colours on mGBA (the first, 4-line prism failed every screen on both). The fades' own writes are not checked line by line.
- **The prism** (2026-12-14). Palette 1, the tunnel's, is rewritten every 8 lines by the line interrupt: it waits for the end of the line (mode 0), then writes four colours, 51 M-cycles plus the wait, inside the at least 83 M-cycles before the next line is drawn. Colour band 0 is written at VBlank. The colours come from `tools/gen/cart_prism.py`.
  - Cost: the line interrupt with the colours takes 18.3 to 18.4% of the CPU at 4-line bands (the probe draws no sprites, so its lines are the shortest and the wait the longest). Colour every 4 lines took 23.0% and a worst frame of 14.07 ms in one of 18 runs, so it was dropped.
  - Checked: every 7th frame of every scripted run, line by line, against the generator's tables: 374 screens on mGBA and 376 on SameBoy, none wrong. A band's first line sometimes shows the band before it (46 and 44 times), when another interrupt delays the handler past that line; the test allows at most one a screen on average. No prism colour in flight or calm mode.
  - Light: ring colours at relative luminance 0.069 to 0.081, the dark 0.0105 to 0.0138, so the largest difference between any two colours the tunnel can show is 0.081, under the 0.1 that counts toward a flash; the reddest is 0.62 red (the rule is under 0.8). The shapes keep 3.1:1 (magenta) and 5.4:1 (cyan) on the brightest ring. These are the emulators' colours, not a measurement of any screen.
  - Area changing between frames: the share of the play area (top 128 lines) whose relative luminance changes by 0.1 or more between frames two apart, in one recorded 20 s run each (mGBA, the same bot seed). In the tunnel: median 0.41%, at most 3.2% with the prism; median 0.46%, at most 1.3% before it. In flight: median 1.46%, at most 2.6%; before, 1.39% and 3.7%. The rings' colour changes add almost no change in brightness, which is what the equal-luminance rings are for.
  - Size: the line interrupt is 521 B and the prism's tables and pointer code 631 B, both in bank 0, which now ends at 0x3DC5 (570 B free).
- **Words.** A word shows in the window for exactly two frames (checked per frame in the test), at most one every 2 s; calm mode shows none.
- **Not measured:** anything on hardware, how the ripple, drift, prism, shake, pans and two-frame words feel on a real screen (light sensitivity included), how the prism's colours look on the Pocket's or a GBC's screen, and whether it is fun.

## Compatibility

| Platform | Status |
|---|---|
| mGBA (libretro) | Every test passes: 5 RFC vectors, SHA-2, QR decode, account, intent, entropy, both speeds |
| SameBoy (libretro) | The same results and the same console times, in double speed (calibration at both speeds). It flagged a speed switch with the LCD on (an "odd mode" it does not emulate); the ROM now switches with the LCD off. |
| Analogue Pocket | **Not tested** |
| Original Game Boy Color | **Not tested** |

## Security limitations

- **The test key is public.** The only key is RFC 8032 TEST 1. Nothing generates, stores or protects a secret. There is no PIN, no seed backup and no on-device entropy.
- **The fast build leaks secret-derived data on the cartridge bus and in its timing.** Every field multiply writes operand bytes to the MBC bank register, every fixed-base lookup puts a secret digit on the address lines, branches fetch from secret-dependent addresses, and SDCC's byte multiply takes secret-dependent time in the scalar reductions. A trace of two test seeds shows the first difference early in key derivation (The leak-free build). The leak-free build removes all of these as far as SameBoy's trace of two seed pairs can see; it does not address values in work RAM, power or radio emissions.
- **Not audited** for wiping secrets from WRAM after use.
- **Save states and RAM.** Save states (on the Pocket or any emulator) capture all of WRAM, including any seed. Cartridge RAM is plaintext and readable by any cartridge reader. No application-level setting can prevent either.
- **The console cannot check expiry.** It has no clock (MBC5 has no RTC). The nonce counter resets when cartridge RAM is blank, so replay protection must live with the verifier.
- **Anyone who can see the screen can read the QR.**
- This is research software, not a wallet.

## Recommended optimizations

Done after v0.1.0: **QR encoding**, from 3.9 s to 0.54 s (see QR export); **SHA-512 in SM83 assembly**, from 641 ms to 134 ms a block, which took the signature from 9.0 s to 7.5 s; **banked work RAM**, which freed about 3 KB of fixed work RAM.

These are estimates, none of them tried:

1. **Squaring.** The inversion is 254 squarings, so a faster squaring shortens both keygen and sign. In the leak-free build the inversion is 6.7 s of the 20.7 s signature.
2. **The leak-free build's ROM.** It no longer uses the 128 KiB multiplication table, which could leave its ROM; that saves space, not time.
3. **Drop the harness mailbox and the self-test** from a product build: 0.55 KB of fixed work RAM and bank 3.
4. **Making the leak-free build faster.** Its signature is about 6.7 s of inversion, 12.9 s of scalar multiplication (derived: the rest after the measured inversion, two SHA-512 calls and two reductions) and 1.1 s of hashing and reduction. Three ideas, none built:
   - **Blinded inversion.** Invert z·m with the fast build's inversion (2.50 s), where m is secret and new each time, then multiply by m. The fast path's bus leaks then show z·m, which says nothing about z without m; only the two multiplies by m need the leak-free code. It would save about 4.1 s on the key and on each signature (arithmetic from the measured figures). The console has no random source, so m would come from hashing the seed and the message. It needs a careful review: showing the result's projective Z is known to leak scalar bits, which is what m hides.
   - **Nibble tables in HRAM.** For each byte of one operand, build its 16 multiples (32 bytes) in HRAM and look up the other operand's two nibbles there. HRAM is inside the CPU, off the cartridge connector, and its access time does not depend on the address. The trace check would then have to ignore HRAM read addresses, a narrower claim than today's. It replaces 56 M-cycles of shift-and-add a byte product; the gain is unmeasured.
   - **Karatsuba** on the 32-byte multiply: fewer byte products, which cost more in this build than in the fast one.
   A guess, not a measurement: together they might bring the leak-free signature from 20.7 s to around 11 to 13 s.

## What a wallet would still need

The core claim holds in emulation. What comes next depends on hardware and design, not on more emulator work:

1. **A run on hardware.** Do the times, the results and the QR scan reproduce on a real device?
2. **An entropy source.** Button timing cannot be validated by restart tests a person can run, so a key needs randomness whose strength is known from how it was made.
3. **A physical threat model.** The leak-free build costs 3.1 times on the key (19.4 s) and 2.8 times on the signature (20.7 s).
4. **Secret storage, or none.** Key stretching on the console buys about 5 bits in 10 s, so a stored secret would be exactly as strong as the code that unlocks it. The alternative is to store nothing and enter the secret at every use.
5. **A review** by people who do this for a living.
