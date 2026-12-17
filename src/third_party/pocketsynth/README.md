# Pocket Synth sound engine (vendored)

- Source: Pocket Synth, a sound project by the same author, directory `shared/`, as of 2026-12-07.
- Files: `gbr.c`, `gbr.h`, `gbr_tables.h`, `kit.c` and `kit.h`.
- Changes: one, in `gbr.c`, dated in its header. The volume scale is `int32_t`, because it reaches 128 × 32768, which overflows SDCC's 16-bit `int`.
  - The console test found it: Pocket Synth's own scenario gave a different hash on the console until this change.
  - Where `int` is 32 bits, the results are the same.
- License: GPL-3.0-or-later, with the additional permission that each file header names.
  - `LICENSE` holds the GPL-3.0 text.
  - `NOTICE` holds the copyright line and the additional permission. The headers call these two files `upstream/LICENSE` and `upstream/NOTICE`, their paths in Pocket Synth.
  - It is why Star Key as a whole is under the GPL.
- Comments that cite `research/`, a `D-` number or a "spec" section mean Pocket Synth's own documents, which are not included here.
- Use: `src/sound/sound.c` compiles these files into the ROM in one bank, as the sound for Jam.
- Checking:
  - `tests/host/test_sound.c` runs Pocket Synth's own fixed note scenario and checks its golden hash, 0x35308923.
  - The ROM test runs the same scenarios on the console and compares the hashes, so the SM83 build must make the same register writes byte for byte.

`gbr.c` turns note events and an instrument kit into Game Boy sound register writes, one frame at a time. On the console the writes go straight to the sound chip.
