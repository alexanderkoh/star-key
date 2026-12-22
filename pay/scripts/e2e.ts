// End to end on testnet, with no browser and no cartridge:
//   - a software authenticator stands in for the passkey (same bytes a browser
//     produces: authenticator data, client data JSON, P-256 signature);
//   - the published RFC 8032 TEST 1 key stands in for the Game Boy, signing the
//     same payment intent the ROM signs.
// Everything else is the app's own code and the deployed contracts.
//
//   npm run e2e
import { createHash, generateKeyPairSync, randomBytes, sign as nodeSign } from "node:crypto";
import { Keypair } from "@stellar/stellar-sdk";
import deployment from "../src/deployment.json" with { type: "json" };
import { Chain } from "../src/lib/chain";
import { Gate } from "../src/lib/gate";
import { parseIntent, xlm, type Intent } from "../src/lib/intent";
import { base64url, lowS, spkiToPoint, type Signer } from "../src/lib/p256";

const sha256 = (...parts: (Uint8Array | string)[]) => {
  const h = createHash("sha256");
  for (const p of parts) h.update(p);
  return new Uint8Array(h.digest());
};

function softwarePasskey() {
  const { publicKey, privateKey } = generateKeyPairSync("ec", { namedCurve: "P-256" });
  const point = spkiToPoint(new Uint8Array(publicKey.export({ type: "spki", format: "der" })));
  const signer: Signer = async (payload) => {
    const clientDataJSON = new TextEncoder().encode(
      JSON.stringify({ type: "webauthn.get", challenge: base64url(payload), origin: "http://localhost:5173", crossOrigin: false }),
    );
    const authenticatorData = new Uint8Array([...sha256("localhost"), 0x05, 0, 0, 0, 1]);
    const signed = Buffer.concat([authenticatorData, sha256(clientDataJSON)]);
    const signature = lowS(new Uint8Array(nodeSign("sha256", signed, { key: privateKey, dsaEncoding: "ieee-p1363" })));
    return { authenticatorData, clientDataJSON, signature };
  };
  return { credentialId: new Uint8Array(randomBytes(20)), point, signer };
}

/** The console: RFC 8032 TEST 1, signing as src/wallet/intent.c does. */
const CONSOLE = Keypair.fromRawEd25519Seed(
  Buffer.from("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", "hex"),
);
function consoleSigns(name: string, stroops: bigint, nonce: number, key = CONSOLE): Intent {
  const enc = Buffer.alloc(53 + name.length);
  enc.set([1, 1, 1]);
  enc.set(key.rawPublicKey(), 3);
  enc[35] = name.length;
  enc.write(name, 36, "latin1");
  enc[36 + name.length] = 0;
  enc.writeBigUInt64BE(stroops, 37 + name.length);
  enc.writeUInt32BE(nonce, 45 + name.length);
  enc.writeUInt32BE(1830297600, 49 + name.length); // 2028-01-01, as the ROM
  const digest = sha256(
    "Stellar Signed Message:\n",
    "star-key:payment-intent:v1\0",
    sha256(deployment.networkPassphrase),
    enc,
  );
  return parseIntent(new Uint8Array(enc), new Uint8Array(key.sign(Buffer.from(digest))));
}

let failed = 0;
const ok = (what: string, pass: boolean, detail = "") => {
  if (!pass) failed++;
  console.log(`${pass ? "PASS" : "FAIL"} ${what}${detail ? `: ${detail}` : ""}`);
};
async function refused(what: string, run: () => Promise<unknown>) {
  try {
    await run();
    ok(what, false, "was accepted");
  } catch (e) {
    ok(what, true, (e as Error).message);
  }
}

const chain = new Chain(deployment, Keypair.random());
const gate = new Gate(chain);
console.log(`gate ${deployment.gate}\nfee payer ${chain.payer.publicKey()}`);
await chain.fundPayer();

const passkey = softwarePasskey();
const predicted = await gate.walletAddress(passkey.credentialId);
// A second wallet, made already paired, as the page does it.
const quick = softwarePasskey();
const quickWallet = (await gate.createWallet(quick.credentialId, quick.point, CONSOLE.rawPublicKey())).value;
ok("a wallet can be made already paired", (await gate.pairing(quickWallet))?.nonce === 0);
await gate.fund(quickWallet, 50_0000000n);
const bob = Keypair.random();
await chain.server.requestAirdrop(bob.publicKey());
const bobBefore = await gate.balance(bob.publicKey());
await gate.execute(quickWallet, consoleSigns("bob.my", 30_000_000n, 1), quick.signer, bob.publicKey());
ok("a first payment saves the new contact",
  (await gate.balance(bob.publicKey())) - bobBefore === 30_000_000n && (await gate.resolve(quickWallet, "bob.my")) === bob.publicKey());

const created = await gate.createWallet(passkey.credentialId, passkey.point);
ok("wallet deployed at the predicted address", created.value === predicted, predicted);
const wallet = created.value;

await gate.fund(wallet, 500_0000000n);
ok("wallet funded", (await gate.balance(wallet)) === 500_0000000n, `${xlm(await gate.balance(wallet))} XLM`);

const alice = Keypair.random();
await chain.server.requestAirdrop(alice.publicKey());
const before = await gate.balance(alice.publicKey());

await refused("payment before pairing", () => gate.execute(wallet, consoleSigns("alice.my", 1n, 1), passkey.signer));

const paired = await gate.pair(wallet, CONSOLE.rawPublicKey(), passkey.signer);
const pairing = await gate.pairing(wallet);
ok("console paired with a passkey signature", pairing?.nonce === 0 && Buffer.from(pairing.key).equals(CONSOLE.rawPublicKey()), paired.hash);

await refused("payment to an unknown name", () => gate.execute(wallet, consoleSigns("alice.my", 1n, 1), passkey.signer));
await gate.setContact(wallet, "alice.my", alice.publicKey(), passkey.signer);
ok("contact saved", (await gate.resolve(wallet, "alice.my")) === alice.publicKey());

const intent = consoleSigns("alice.my", 205_000_000n, 1);
const paid = await gate.execute(wallet, intent, passkey.signer);
const got = (await gate.balance(alice.publicKey())) - before;
ok("20.5 XLM paid to alice.my", paid.value === alice.publicKey() && got === 205_000_000n, paid.hash);
ok("nonce recorded", (await gate.pairing(wallet))?.nonce === 1);

await refused("the same payment again", () => gate.execute(wallet, intent, passkey.signer));
const forged = consoleSigns("alice.my", 10_000_000n, 2);
forged.encoding[forged.encoding.length - 9] ^= 1; // a different amount than was signed
await refused("a changed amount", () => gate.execute(wallet, forged, passkey.signer));
await refused("another console's intent", () =>
  gate.execute(wallet, consoleSigns("alice.my", 10_000_000n, 2, Keypair.random()), passkey.signer));
await refused("a stranger's passkey", () =>
  gate.execute(wallet, consoleSigns("alice.my", 10_000_000n, 2), softwarePasskey().signer));
ok("nothing else left the wallet", (await gate.balance(wallet)) === 500_0000000n - 205_000_000n);

console.log(failed ? `E2E FAILED (${failed})` : "E2E PASSED");
process.exit(failed ? 1 : 0);
