# Host build of the portable crypto sources (clang), with sanitizers.
ROOT := ../..
CC ?= cc
SRC := $(ROOT)/src/crypto/sha512.c $(ROOT)/src/crypto/bigint.c $(ROOT)/src/crypto/fe25519.c \
       $(ROOT)/src/crypto/sc25519.c $(ROOT)/src/crypto/ge25519.c $(ROOT)/src/crypto/ed25519.c \
       $(ROOT)/src/qr/base45.c $(ROOT)/src/crypto/sha256.c $(ROOT)/src/wallet/strkey.c $(ROOT)/src/wallet/intent.c
CFLAGS := -std=c99 -O1 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -I$(ROOT)/src -I$(ROOT)/build/gen

BIN := $(ROOT)/build/host/test_crypto
QRBIN := $(ROOT)/build/host/test_qr
SNDBIN := $(ROOT)/build/host/test_sound
PHBIN := $(ROOT)/build/host/test_phrase
KDFBIN := $(ROOT)/build/host/test_kdf

run: $(BIN) $(QRBIN) $(SNDBIN) $(PHBIN) $(KDFBIN)
	@$(BIN)
	@$(QRBIN)
	@$(SNDBIN)
	@$(PHBIN)

$(ROOT)/build/gen/basetab.h: $(ROOT)/tools/gen/basetab.py
	@mkdir -p $(dir $@)
	python3 $< --c $@

$(BIN): test_crypto.c $(SRC) $(wildcard $(ROOT)/src/crypto/*.h $(ROOT)/src/qr/*.h $(ROOT)/src/wallet/*.h) $(ROOT)/build/gen/basetab.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ test_crypto.c $(SRC)

# The KDF candidates; check_kdf.py compares the output with hashlib.
$(KDFBIN): test_kdf.c $(ROOT)/src/crypto/kdf.c $(ROOT)/src/crypto/kdf.h $(ROOT)/src/crypto/sha512.c $(ROOT)/src/crypto/sha256.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ test_kdf.c $(ROOT)/src/crypto/kdf.c $(ROOT)/src/crypto/sha512.c $(ROOT)/src/crypto/sha256.c

# The ROM's QR encoder against the vendored reference encoder (the oracle).
$(QRBIN): test_qr.c $(ROOT)/src/qr/qrenc.c $(ROOT)/src/qr/qrenc.h $(ROOT)/src/qr/gf256.h $(ROOT)/src/third_party/qrcodegen/qrcodegen.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ test_qr.c $(ROOT)/src/qr/qrenc.c $(ROOT)/src/third_party/qrcodegen/qrcodegen.c

# Jam's sound layer with Pocket Synth's engine, against that engine's golden hash.
$(SNDBIN): test_sound.c $(ROOT)/src/sound/sound.c $(ROOT)/src/sound/sound.h $(wildcard $(ROOT)/src/third_party/pocketsynth/*)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ test_sound.c $(ROOT)/src/sound/sound.c

# Jam's phrase logic: rests, rhythm, the cap, the store.
$(PHBIN): test_phrase.c $(ROOT)/src/app/phrase.c $(ROOT)/src/app/phrase.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ test_phrase.c $(ROOT)/src/app/phrase.c
