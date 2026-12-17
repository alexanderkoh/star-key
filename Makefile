# Star Key. `make help` lists the targets. GBDK_HOME is the GBDK-2020 4.6.0 folder.
GBDK_HOME ?= /opt/gbdk
export GBDK_HOME
LCC       := $(GBDK_HOME)/bin/lcc
PY        ?= python3
# Harness Python with the QR decoder (zxing-cpp): make venv.
VPY       := tools/.venv/bin/python
VERSION   ?= $(shell cat VERSION 2>/dev/null || echo 0.0.0)
# B and ROMNAME let `make experimental` build a second ROM beside the default.
B         ?= build
ROMNAME   ?= star-key
TITLE     ?= STARKEY
ROM       := $(B)/$(ROMNAME).gbc

# CGB only, MBC5 + RAM + battery, 1 RAM bank, automatic ROM bank count.
# Banks 2-42 hold the multiplication, base-point and squares tables, which
# the assembly expects at 0x4000: linker-placed code starts at bank 43.
# bankpack writes its bank choices to .rel copies, so objects stay reusable.
ROMFLAGS  := -Wm-yC -Wm-yn"$(TITLE)" -Wl-yt0x1B -Wl-ya1 -Wm-yoA -autobank -Wb-min=43 -Wb-ext=.rel
CFLAGS    := -Isrc -Wf--opt-code-speed $(EXTRA_CFLAGS)

# third_party sources are compiled through the module that includes them.
SRC_C   := $(shell find src -name '*.c' -not -path 'src/third_party/*')
SRC_S   := $(shell find src -name '*.s')
# fe_sm83 must link first: it runs while a table bank hides 0x4000-0x7FFF.
FIRST   := $(B)/obj/crypto/fe_sm83.o
OBJ     := $(FIRST) $(filter-out $(FIRST),$(patsubst src/%.c,$(B)/obj/%.o,$(SRC_C)) $(patsubst src/%.s,$(B)/obj/%.o,$(SRC_S))) $(B)/obj/gen/multab.o $(B)/obj/gen/basetab.o $(B)/obj/gen/sha512_sm83.o
ifeq ($(LEAKFREE),1)
OBJ     += $(B)/obj/gen/fe_ct_sm83.o
endif

.PHONY: build run test test-host test-rom test-exp test-entropy test-kdf test-leakfree check-90b test-sameboy verify release clean help bench venv experimental leakfree

build: $(ROM)

$(B)/obj/%.o: src/%.c $(shell find src -name '*.h')
	@mkdir -p $(dir $@)
	$(LCC) $(CFLAGS) -c -o $@ $<

# sound.c compiles the vendored engine's .c files into itself. It runs every
# frame of Jam, so it gets SDCC's slower, better register allocation.
$(B)/obj/sound/sound.o: $(wildcard src/third_party/pocketsynth/*.c src/third_party/pocketsynth/*.h)
$(B)/obj/sound/sound.o: CFLAGS += -Wf--max-allocs-per-node50000

$(B)/obj/%.o: src/%.s
	@mkdir -p $(dir $@)
	$(LCC) $(CFLAGS) -c -o $@ $<

build/gen/multab.s: tools/gen/multab.py
	@mkdir -p $(dir $@)
	$(PY) $< $@

$(B)/obj/gen/multab.o: build/gen/multab.s
	@mkdir -p $(dir $@)
	$(LCC) -c -o $@ $<

build/gen/sha512_sm83.s: tools/gen/sha512_sm83.py tools/gen/sm83model.py
	@mkdir -p $(dir $@)
	$(PY) $< $@

$(B)/obj/gen/sha512_sm83.o: build/gen/sha512_sm83.s
	@mkdir -p $(dir $@)
	$(LCC) -c -o $@ $<

# The leak-free ROM's multiplier (make leakfree)
build/gen/fe_ct_sm83.s: tools/gen/fe_ct_sm83.py tools/gen/sm83model.py
	@mkdir -p $(dir $@)
	$(PY) $< $@

$(B)/obj/gen/fe_ct_sm83.o: build/gen/fe_ct_sm83.s
	@mkdir -p $(dir $@)
	$(LCC) -c -o $@ $<

build/gen/basetab.s: tools/gen/basetab.py
	@mkdir -p $(dir $@)
	$(PY) $< --asm $@

$(B)/obj/gen/basetab.o: build/gen/basetab.s
	@mkdir -p $(dir $@)
	$(LCC) -c -o $@ $<

$(ROM): $(OBJ) Makefile tools/romsize.py
	@mkdir -p $(B)
	$(LCC) $(ROMFLAGS) -Wl-m -Wl-j -o $@ $(OBJ)
	@$(PY) tools/romsize.py $@

# The experimental ROM adds raw entropy-sample export (src/app/entropy.c).
# The default ROM must never carry it; romsize.py checks.
experimental:
	@$(MAKE) --no-print-directory B=build/exp ROMNAME=star-key-experimental TITLE=STARKEYX \
		EXTRA_CFLAGS=-DEXPERIMENTAL_EXPORT build

# The leak-free ROM: field, scalar and base-point arithmetic without
# secret-indexed tables, secret bank numbers or branches on secret data
# (tools/gen/fe_ct_sm83.py). Slower; built to measure that cost.
leakfree:
	@$(MAKE) --no-print-directory B=build/lf ROMNAME=star-key-leakfree TITLE=STARKEYL \
		LEAKFREE=1 EXTRA_CFLAGS=-DFE_LEAKFREE build

# Headless run: boots the ROM, saves a screenshot to build/screen.png.
run: $(ROM)
	$(PY) tools/emulator/run_rom.py $(ROM) --frames 120 --shot build/screen.png

test-host:
	@$(MAKE) -s -C tests/host run
	@$(PY) tools/gen/sha512_sm83.py --check
	@$(PY) tools/gen/fe_ct_sm83.py --check
	@$(PY) tests/host/check_kdf.py build/host/test_kdf

# The sound scenarios compare against the host build of the same code.
SNDHOST := build/host/test_sound
$(SNDHOST): tests/host/test_sound.c src/sound/sound.c src/sound/sound.h $(wildcard src/third_party/pocketsynth/*)
	@$(MAKE) -s -C tests/host ../../$(SNDHOST)

test-rom: $(ROM) $(VPY) $(SNDHOST)
	$(VPY) tools/emulator/rom_test.py $(ROM) --qr --account --wallet --entropy --sound --jam --cart

# The experimental ROM: raw entropy samples through the mailbox and a QR page.
test-exp: experimental $(VPY)
	$(VPY) tools/emulator/rom_test.py build/exp/star-key-experimental.gbc --no-sha --entropy --export build/exp/outputs.json
	$(PY) tools/entropy/analyze.py build/exp/outputs.json

# Key-stretching and MAC candidates on the console against hashlib, timed:
# measured, not used by the wallet.
test-kdf: $(ROM) $(VPY)
	$(VPY) tools/emulator/rom_test.py $(ROM) --kdf --export build/kdf_outputs.json

# The table-free build: every RFC vector, then one signature under two public
# test seeds traced event by event on SameBoy, which must be identical.
test-leakfree: leakfree $(VPY)
	$(VPY) tools/emulator/rom_test.py build/lf/star-key-leakfree.gbc --vectors all
	$(VPY) tools/emulator/ct_trace.py build/lf/star-key-leakfree.gbc

# SP 800-90B's estimators (both tracks) against sources of known min-entropy.
test-entropy:
	$(PY) tools/entropy/test_90b.py

# The same estimators against NIST's own reference results. Needs a clone of
# github.com/usnistgov/SP800-90B_EntropyAssessment (not vendored): NIST_90B.
NIST_90B ?= ../SP800-90B_EntropyAssessment
check-90b:
	@test -d "$(NIST_90B)/cpp/selftest/refdata" || { echo "no NIST clone at $(NIST_90B)"; exit 1; }
	$(PY) tools/entropy/check_90b.py "$(NIST_90B)"
	$(PY) tools/entropy/check_90b_iid.py "$(NIST_90B)"

test: test-host test-rom test-exp test-entropy test-kdf

verify: $(ROM) $(VPY)
	$(VPY) tools/emulator/rom_test.py $(ROM) --vectors all --qr --wallet --export build/rom_outputs.json
	node tools/verify/verify.mjs build/rom_outputs.json

bench: $(ROM)
	$(PY) tools/emulator/rom_test.py $(ROM) --bench

# Both ROMs, tested, with a manifest each (commit, sha256, size, header).
# The ROMs stay out of git; the manifests are committed.
release: test verify
	@mkdir -p release
	cp $(ROM) release/star-key-v$(VERSION).gbc
	$(PY) tools/romsize.py release/star-key-v$(VERSION).gbc --manifest
	cp build/exp/star-key-experimental.gbc release/star-key-v$(VERSION)-experimental.gbc
	$(PY) tools/romsize.py release/star-key-v$(VERSION)-experimental.gbc --manifest

# The same suite on SameBoy, the independent cross-check (fetch_core.sh sameboy).
test-sameboy: $(ROM) $(VPY) $(SNDHOST)
	GBC_LIBRETRO_CORE=tools/emulator/cores/sameboy_libretro.dylib $(VPY) tools/emulator/rom_test.py $(ROM) \
		--vectors all --qr --account --wallet --entropy --sound --jam --cart --export build/sameboy_outputs.json
	node tools/verify/verify.mjs build/sameboy_outputs.json

venv: $(VPY)

$(VPY): tools/requirements.txt
	$(PY) -m venv tools/.venv
	$(VPY) -m pip install -q --disable-pip-version-check -r tools/requirements.txt
	@touch $(VPY)

clean:
	rm -rf build

help:
	@echo "make build      compile the ROM to $(ROM)"
	@echo "make run        boot it headless, screenshot to build/screen.png"
	@echo "make test-host  host-side C tests against RFC 8032 vectors"
	@echo "make test-rom   run the ROM's native self-tests headless, QR decoded from the screen,"
	@echo "                sound scenarios against the host build, and a scripted Jam"
	@echo "make test-exp   the experimental ROM: raw entropy samples, analysed"
	@echo "make test-entropy  SP 800-90B estimators against sources of known entropy"
	@echo "make test-kdf      key-stretching and MAC candidates on the ROM vs hashlib, timed"
	@echo "make test-leakfree the table-free build: vectors, then a two-seed trace on SameBoy"
	@echo "make test       all five"
	@echo "make check-90b  the estimators against NIST's reference results (NIST_90B=clone)"
	@echo "make verify     export native outputs and verify them independently"
	@echo "make bench      emulated-time benchmarks"
	@echo "make test-sameboy  the full suite and verifier on SameBoy"
	@echo "make release    both ROMs, tested and verified, into release/ with manifests"
	@echo "make experimental  build/exp/star-key-experimental.gbc (raw entropy export)"
	@echo "make venv       harness Python with the QR decoder (tools/requirements.txt)"
