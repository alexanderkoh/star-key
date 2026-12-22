# Star Key

A Game Boy Color ROM that signs a Stellar payment on the console itself. You type a name and an amount with the D-pad, check it, press A, and the 8-bit CPU works out an Ed25519 signature and shows it as a QR code. No phone, no helper chip: a plain MBC5 cartridge.

<p>
<img src="site/img/keyboard.png" width="200" alt="Send screen: alice.my typed on an on-screen keyboard">
<img src="site/img/review.png" width="200" alt="Review screen: 20.5 XLM to alice.my">
<img src="site/img/qr.png" width="200" alt="The signed payment as a QR code">
<img src="site/img/cartridge.png" width="200" alt="One of the two games: a rippling tunnel of coloured rings">
</p>

> **This is research software, not a wallet.**
> The only key inside is a published test key (RFC 8032, TEST 1), so anyone can sign with it. Never send money to its address. It works on Stellar's test network only, has not been audited, and has not run on a real console yet: every result so far comes from two emulators.

## Try it

**[Play it in your browser](https://alexanderkoh.github.io/star-key/).** The page runs the real ROM in its own emulator (`site/gbc.js`).

[`site/star-key.gbc`](site/star-key.gbc) is the ROM. Open it in an emulator that plays Game Boy Color games; it was tested in mGBA and SameBoy.

To run the page yourself, any web server will do:

```bash
python3 -m http.server -d site
```

Then open http://localhost:8000.

## How fast

| | Double speed |
|---|---|
| Public key from the secret | 6.3 s |
| Signature | 7.5 s |
| QR on screen, after signing | 0.8 s |
| Payment, from pressing A to the QR | 9.1 s |

Times come from the ROM's own timer, in emulation; both emulators agree. The plain C version took 488 s a signature. Most of the gain is in tables worked out in advance, about 570 KB of the cartridge.

That speed has a price: the fast build puts secret-dependent data on the cartridge bus. `make leakfree` builds a version that doesn't, as far as a full trace of two seed pairs can see, and takes 20.7 s a signature. [The report](docs/FEASIBILITY.md) has every measurement, how it was made, and what it doesn't cover.

## Pay with it

On the page, the signed payment can also be paid on Stellar's test network. With a QR on the handheld's screen, press Start: the account QR makes a wallet that opens with a passkey, and a signed payment is paid from it once a contract has checked the console's signature on chain. [Paying with a signed intent](docs/PAY.md) explains it; the code is in `contracts/` and `pay/`.

## Also on the cartridge

- **Jam**, a music toy: one note a button over a backing beat.
- **The cartridge**, a shooter in a rippling tunnel. It asks first about moving colours and has a calm mode.
- **An entropy lab** that times your button presses. The question behind it, and behind the games, is whether play could ever make a key nobody can guess. They only measure: no key is made from your presses.

## Build

You need [GBDK-2020 4.6.0](https://github.com/gbdk-2020/gbdk-2020/releases/tag/4.6.0), Python 3.10 or later and make. Building and testing were done on macOS with Apple Silicon.

```bash
export GBDK_HOME=/path/to/gbdk
make build
```

The ROM lands in `build/star-key.gbc`.

## Test

The tests also need Node 24 and the emulator cores. `fetch_core.sh` downloads the cores for Apple Silicon; on another system, put your own libretro core's path in `GBC_LIBRETRO_CORE`.

```bash
make venv
tools/emulator/fetch_core.sh
tools/emulator/fetch_core.sh sameboy
npm ci --prefix tools/verify
make test
make verify
make test-sameboy
```

`make verify` is the one that matters: it reads the signatures off the ROM's screen and checks them with OpenSSL and the Stellar SDK. To check a QR you scanned yourself:

```bash
node tools/verify/verify.mjs --qr 'SKEY:...'
```

`make help` lists the rest.

## Documents

- [Feasibility report](docs/FEASIBILITY.md): what was measured, how, and the limits
- [Architecture](docs/ARCHITECTURE.md): code layout, ROM banks, and the rules that keep it working
- [Payment format](docs/INTENT_FORMAT.md): the bytes the console signs
- [Paying with a signed intent](docs/PAY.md): the contracts and the wallet behind the page
- [Hardware test](docs/HARDWARE_TEST.md): how to check it on a real console
- [Dependencies](docs/DEPENDENCIES.md): where everything comes from, and its license

## License

[GPL-3.0-or-later](LICENSE). Copyright (C) 2026 Bastian Alexander Koh. Some parts come from others under licenses that allow this; see [Dependencies](docs/DEPENDENCIES.md).

An independent project, not connected to Nintendo or the Stellar Development Foundation. Game Boy Color is a trademark of Nintendo.
