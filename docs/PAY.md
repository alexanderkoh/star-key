# Paying with a signed intent

The cartridge signs a [payment intent](INTENT_FORMAT.md) and shows it as a QR code. This part takes that signature to Stellar's test network: a contract checks it on chain, and a wallet opened by a passkey pays it.

The page in `site/` looks and works as before. A script reads the QR codes the ROM draws on the handheld's screen, speaks through the caption under the handheld, and acts when **Start** is pressed while a QR is up (the ROM ignores Start there).

Every payment needs both: the passkey (the wallet authorizes the call) and the console (the contract verifies its signature over the recipient, amount, number and expiry).

> Testnet only. The ROM's only key is a published test key (RFC 8032, TEST 1): anyone can sign with it. The contracts have not been audited.

## What is where

| Path | What |
|---|---|
| `contracts/gate` | The gate: verifies an intent (SEP-53 over `star-key:payment-intent:v1`), refuses replays, resolves the name, moves the XLM. Also deploys the wallets. |
| `contracts/wallet` | The smart wallet: a custom account whose signer is a passkey (secp256r1, WebAuthn). |
| `contracts/deploy.sh` | Builds both, deploys to testnet, writes `pay/src/deployment.json`. |
| `pay/` | Source of the script (TypeScript, the Stellar SDK). |
| `site/pay/` | The built script, committed, so the site still needs no build step to be served. |

The only changes to `site/index.html` are the line that loads `pay/pay.js` and the ROM's SHA-256.

The ROM changed in two ways, both on its QR screens (`src/app/export.c`, `src/app/wallet.c`, `src/platform/gbc.c`):

- The footer says what Start does: `START wallet` under the account QR, `START pay` under a signed payment. The console itself still does nothing on Start there.
- While a QR is up, the ROM looks for a note in cartridge RAM at `0xA300` and shows it: one line in the footer ("Use your passkey", "Paying..."), or a screen of its own for the result ("Wallet ready", "Paid", with the recipient, the amount and what is left). The note is text only; the ROM shows it and acts on nothing in it.

The page's emulator writes that note (`site/gbc.js` exposes the cartridge RAM for it, one line). A real cartridge has nobody to write it, so there the screen stays on the QR. The caption under the handheld says the same as the console and carries the link to the transaction.

## Use it

```bash
npm install --prefix pay
npm run serve --prefix pay
```

Open http://localhost:8000 and play the ROM on the handheld:

1. Finish the short setup, open **My account** and press A for its QR. The caption offers a wallet: press **Start** and follow the passkey prompt. The wallet is deployed, paired with the console and given 100 test XLM.
2. Press B, choose **Send**, type a name ending in `.my` and an amount, check it and sign.
3. When the signed QR is up, press **Start** and approve with the passkey. The console shows the payment as paid; the caption links the transaction.

A name the wallet has not paid before gets a fresh test account, saved as that contact in the same transaction. Later payments to that name go to the same account.

The emulated cartridge forgets its payment counter when the page reloads and starts again at 1. The caption then offers to pair again, which restarts the count on chain.

Adding `?testkey` to the address uses a plain browser key in place of the passkey, to drive the page without an authenticator.

## Change it

```bash
npm run build --prefix pay      # type-checks, then rebuilds site/pay/
```

Commit `site/pay/` with the source change.

## Test it

```bash
(cd contracts && cargo test)    # 19 unit tests
npm run e2e --prefix pay        # the whole flow on testnet, no browser
```

`npm run e2e` uses a software authenticator in place of the passkey and the published test key in place of the console. The rest is the script's own code against the deployed contracts.

## Deploy your own contracts

Needs the [Stellar CLI](https://developers.stellar.org/docs/tools/cli) and the `wasm32v1-none` Rust target.

```bash
contracts/deploy.sh
npm run build --prefix pay
```

## How a payment is checked

`execute(owner, intent, signature, new_contact)` in `contracts/gate/src/lib.rs`:

1. `owner.require_auth()`: the wallet's `__check_auth` verifies the passkey assertion over this exact call.
2. The intent parses, is for testnet, a payment, in XLM, not zero.
3. Its key is the one the owner paired, its number is higher than the last one spent, and it has not expired.
4. `ed25519_verify(key, SHA-256("Stellar Signed Message:\n" || domain || network id || intent), signature)`. The network id is the ledger's own.
5. The name resolves: the owner's `.my` contact (saved first, if `new_contact` is given), else a public `.id` name.
6. The XLM moves from the wallet to that address.

## Limits

- The wallet has one passkey and no recovery. Lose the passkey, lose the wallet.
- Fees are paid by a throwaway testnet account kept in the browser's local storage.
- `.id` names go to whoever claims them first and cannot be moved.
- The wallet is remembered in the browser's local storage, per gate contract. Clear it and the page offers a new wallet.
- A new contact is always a fresh test account: the page has no way to enter an address for a name.
- Start begins the passkey prompt after a network round trip, which Safari may refuse; this was run in Chromium only.
- The passkey path was exercised with a software authenticator and a browser test key, not yet with a hardware or platform authenticator.
