// Independent verification of Ed25519 signatures computed on the Game Boy Color.
//
//   node tools/verify/verify.mjs build/rom_outputs.json
//   node tools/verify/verify.mjs --pk HEX --msg HEX --sig HEX
//   node tools/verify/verify.mjs --qr 'SKEY:...'      # text scanned from the screen
//
// Two implementations that share no code with the ROM or with each other:
//   1. Node's built-in Ed25519 (OpenSSL)
//   2. The official Stellar JavaScript SDK, Keypair.verify (@noble/ed25519)
// Every signature is also tampered with three ways (message, signature, key)
// and must then be rejected by both.
import { readFileSync } from "node:fs";
import { createHash, createPublicKey, verify as nodeVerify } from "node:crypto";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import { Keypair, Networks, StrKey } from "@stellar/stellar-sdk";

const here = dirname(fileURLToPath(import.meta.url));
const SPKI_PREFIX = Buffer.from("302a300506032b6570032100", "hex");

export function verifyNode(pk, msg, sig) {
  const key = createPublicKey({ key: Buffer.concat([SPKI_PREFIX, pk]), format: "der", type: "spki" });
  return nodeVerify(null, msg, key, sig);
}

export function verifyStellar(pk, msg, sig) {
  try {
    return Keypair.fromPublicKey(StrKey.encodeEd25519PublicKey(pk)).verify(msg, sig);
  } catch {
    return false;
  }
}

export function both(pk, msg, sig) {
  return { node: verifyNode(pk, msg, sig), stellar: verifyStellar(pk, msg, sig) };
}

function flip(buf, i) {
  const b = Buffer.from(buf);
  b[i % b.length] ^= 0x01;
  return b;
}

// Checks one (pk, msg, sig) triple; returns a list of failures.
export function check(pkHex, msgHex, sigHex, label, expected) {
  const pk = Buffer.from(pkHex, "hex");
  const msg = Buffer.from(msgHex, "hex");
  const sig = Buffer.from(sigHex, "hex");
  const fails = [];
  const ok = both(pk, msg, sig);
  if (!ok.node) fails.push("node rejected the signature");
  if (!ok.stellar) fails.push("Stellar SDK rejected the signature");
  const tampered = [
    ["modified message", pk, msg.length ? flip(msg, 0) : Buffer.from([0]), sig],
    ["modified signature R", pk, msg, flip(sig, 3)],
    ["modified signature S", pk, msg, flip(sig, 40)],
    ["other public key", flip(pk, 0), msg, sig],
  ];
  for (const [what, p, m, s] of tampered) {
    let r;
    try { r = both(p, m, s); } catch { r = { node: false, stellar: false }; }
    if (r.node || r.stellar) fails.push(`${what} was accepted`);
  }
  if (expected) {
    if (expected.pk !== pkHex) fails.push("public key differs from the RFC 8032 value");
    if (expected.sig !== sigHex) fails.push("signature differs from the RFC 8032 value");
  }
  const addr = StrKey.encodeEd25519PublicKey(pk);
  console.log(`${fails.length ? "FAIL" : "PASS"} ${label}: ${addr.slice(0, 8)}...${addr.slice(-4)} ` +
    `node=${ok.node} stellar-sdk=${ok.stellar}, 4 tamperings rejected=${!fails.some((f) => f.includes("accepted"))}` +
    (expected ? `, matches RFC=${expected.pk === pkHex && expected.sig === sigHex}` : ""));
  for (const f of fails) console.log(`     ${f}`);
  return fails;
}

// Base45 (RFC 9285), written here from the RFC, not shared with the ROM.
const B45 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";
export function base45Decode(text) {
  const out = [];
  const val = (c) => {
    const k = B45.indexOf(c);
    if (k < 0) throw new Error(`not a Base45 character: ${JSON.stringify(c)}`);
    return k;
  };
  for (let i = 0; i < text.length; i += 3) {
    const v = [...text.slice(i, i + 3)].map(val);
    if (v.length === 3) {
      const n = v[0] + v[1] * 45 + v[2] * 2025;
      if (n > 0xffff) throw new Error("Base45 triple out of range");
      out.push(n >> 8, n & 0xff);
    } else if (v.length === 2) {
      const n = v[0] + v[1] * 45;
      if (n > 0xff) throw new Error("Base45 pair out of range");
      out.push(n);
    } else throw new Error("dangling Base45 character");
  }
  return Buffer.from(out);
}

for (const [plain, enc] of [["AB", "BB8"], ["Hello!!", "%69 VD92EX0"], ["base-45", "UJCLQE7W581"], ["ietf!", "QED8WEX0"]]) {
  if (base45Decode(enc).toString() !== plain) throw new Error(`Base45 decoder fails RFC 9285 example ${enc}`);
}

export const FRAME_RFC_SIG = 0x01;
export const FRAME_INTENT = 0x02;

// "SKEY:" + Base45(frame) -> frame bytes.
export function decodeFrame(text) {
  const t = text.trim();
  if (!t.startsWith("SKEY:")) throw new Error("not a SKEY QR text (no SKEY: prefix)");
  const frame = base45Decode(t.slice(5));
  if (!frame.length) throw new Error("empty frame");
  return frame;
}

// Frame 0x01: vector index, public key, signature of that RFC 8032 vector.
function checkRfcFrame(frame, rfc, label) {
  if (frame.length !== 98) return [`RFC frame is ${frame.length} bytes, expected 98`];
  const v = rfc[frame[1]];
  if (!v) return [`unknown RFC vector index ${frame[1]}`];
  const pk = frame.subarray(2, 34).toString("hex");
  const sig = frame.subarray(34, 98).toString("hex");
  return check(pk, v.msg, sig, `${label}, RFC 8032 TEST ${v.name}`, v);
}

// Payment intent v1 (src/wallet/intent.h, docs/INTENT_FORMAT.md), parsed here
// from the bytes alone.
const INTENT_DOMAIN = Buffer.from("star-key:payment-intent:v1\0");
const SEP53_PREFIX = Buffer.from("Stellar Signed Message:\n");
const NETWORKS = { 1: ["Stellar testnet", Networks.TESTNET] };

export function parseIntent(b) {
  if (b.length < 54) throw new Error(`intent is ${b.length} bytes, at least 54 expected`);
  let o = 0;
  const it = { version: b[o++], network: b[o++], action: b[o++] };
  if (it.version !== 1) throw new Error(`intent version ${it.version}, expected 1`);
  it.pk = Buffer.from(b.subarray(o, o + 32)); o += 32;
  const n = b[o++];
  if (n < 1 || n > 32 || o + n + 17 !== b.length) throw new Error(`bad recipient length ${n} for ${b.length} bytes`);
  it.recipient = b.subarray(o, o + n).toString("latin1"); o += n;
  if (!/^[a-z0-9._-]+$/.test(it.recipient)) throw new Error(`recipient has characters outside a-z 0-9 . - _`);
  it.asset = b[o++];
  it.amount = b.readBigUInt64BE(o); o += 8;
  it.nonce = b.readUInt32BE(o); o += 4;
  it.expires = b.readUInt32BE(o); o += 4;
  return it;
}

export function intentMessage(enc, passphrase) {
  const netid = createHash("sha256").update(passphrase).digest();
  return Buffer.concat([INTENT_DOMAIN, netid, enc]);
}

const stroopsToXlm = (v) => `${v / 10000000n}.${(v % 10000000n).toString().padStart(7, "0")}`;

// Both routes: the SDK's SEP-53 verifyMessage, and OpenSSL over our own
// SHA-256 of the SEP-53 preimage.
function intentSigOk(pk, M, sig) {
  let sdk = false;
  try { sdk = Keypair.fromPublicKey(StrKey.encodeEd25519PublicKey(pk)).verifyMessage(M, sig); } catch { sdk = false; }
  const h = createHash("sha256").update(Buffer.concat([SEP53_PREFIX, M])).digest();
  let node = false;
  try { node = verifyNode(pk, h, sig); } catch { node = false; }
  return { sdk, node };
}

function checkIntentFrame(frame, rfc, label, now = Date.now() / 1000) {
  const fails = [];
  if (frame.length < 1 + 54 + 64) return [`intent frame too short (${frame.length} bytes)`];
  const enc = frame.subarray(1, frame.length - 64);
  const sig = frame.subarray(frame.length - 64);
  let it;
  try { it = parseIntent(enc); } catch (e) { console.log(`FAIL ${label}: ${e.message}`); return [e.message]; }
  const net = NETWORKS[it.network];
  if (!net) { console.log(`FAIL ${label}: unknown network ${it.network}`); return ["unknown network"]; }
  const M = intentMessage(enc, net[1]);
  const ok = intentSigOk(it.pk, M, sig);
  if (!ok.sdk) fails.push("Stellar SDK verifyMessage (SEP-53) rejected the signature");
  if (!ok.node) fails.push("OpenSSL rejected the signature over the SEP-53 hash");
  // Every field is bound: change one, the signature must fail.
  const field = (off, fn) => { const e = Buffer.from(enc); fn(e, off); return e; };
  const n = it.recipient.length;
  const tampered = [
    ["amount + 1 stroop", intentMessage(field(37 + n, (e, o) => e.writeBigUInt64BE(it.amount + 1n, o)), net[1])],
    ["other recipient", intentMessage(field(36, (e, o) => { e[o] ^= 0x01; }), net[1])],
    ["other nonce", intentMessage(field(45 + n, (e, o) => e.writeUInt32BE((it.nonce + 1) >>> 0, o)), net[1])],
    ["later expiry", intentMessage(field(49 + n, (e, o) => e.writeUInt32BE((it.expires + 1) >>> 0, o)), net[1])],
    ["other network passphrase", intentMessage(enc, Networks.PUBLIC)],
    ["other domain tag", Buffer.concat([Buffer.from("star-key:payment-intent:v2\0"), M.subarray(INTENT_DOMAIN.length)])],
  ];
  for (const [what, m2] of tampered) {
    const r = intentSigOk(it.pk, m2, sig);
    if (r.sdk || r.node) fails.push(`${what} was accepted`);
  }
  const policy = [];
  if (it.action !== 1) policy.push(`action ${it.action} is not payment`);
  if (it.asset !== 0) policy.push(`asset ${it.asset} is not native XLM`);
  if (it.amount === 0n) policy.push("amount is zero");
  if (it.expires <= now) policy.push(`expired at ${new Date(it.expires * 1000).toISOString()}`);
  fails.push(...policy);
  // Ed25519 is deterministic: the public test key must give the SDK's own signature.
  const v1 = rfc[0];
  let same = null;
  if (it.pk.toString("hex") === v1.pk) {
    same = Buffer.from(Keypair.fromRawEd25519Seed(Buffer.from(v1.sk, "hex")).signMessage(M)).equals(sig);
    if (!same) fails.push("differs from the SDK's own SEP-53 signature with the same public test key");
  }
  const addr = StrKey.encodeEd25519PublicKey(it.pk);
  console.log(`${fails.length ? "FAIL" : "PASS"} ${label}: payment intent v${it.version}`);
  console.log(`     network   ${net[0]} ("${net[1]}")`);
  console.log(`     from      ${addr}${same !== null ? " (public RFC 8032 TEST 1 key: demo only)" : ""}`);
  console.log(`     to        ${it.recipient}`);
  console.log(`     amount    ${stroopsToXlm(it.amount)} XLM (${it.amount} stroops, native)`);
  console.log(`     nonce     ${it.nonce}`);
  console.log(`     expires   ${new Date(it.expires * 1000).toISOString()}${it.expires <= now ? " EXPIRED" : ""}`);
  console.log(`     signature SEP-53: stellar-sdk verifyMessage=${ok.sdk} openssl=${ok.node}, ` +
    `${tampered.length} tamperings rejected=${!fails.some((f) => f.includes("accepted"))}` +
    (same !== null ? `, equals SDK signMessage=${same}` : ""));
  for (const f of fails) console.log(`     ${f}`);
  return fails;
}

export function checkAddressText(text, expectPkHex, label) {
  const fails = [];
  const t = text.trim();
  if (!StrKey.isValidEd25519PublicKey(t)) fails.push("not a valid Stellar account address (StrKey)");
  else if (expectPkHex && Buffer.from(StrKey.decodeEd25519PublicKey(t)).toString("hex") !== expectPkHex)
    fails.push("address is not the expected public key");
  console.log(`${fails.length ? "FAIL" : "PASS"} ${label}: ${t} (StrKey checksum and key)`);
  for (const f of fails) console.log(`     ${f}`);
  return fails;
}

export function checkQrText(text, rfc, label) {
  if (/^G[A-Z2-7]{55}$/.test(text.trim())) return checkAddressText(text, rfc[0].pk, label);
  let frame;
  try { frame = decodeFrame(text); } catch (e) { console.log(`FAIL ${label}: ${e.message}`); return [e.message]; }
  if (frame[0] === FRAME_RFC_SIG) return checkRfcFrame(frame, rfc, label);
  if (frame[0] === FRAME_INTENT) return checkIntentFrame(frame, rfc, label);
  console.log(`FAIL ${label}: unknown frame kind ${frame[0]}`);
  return [`unknown frame kind ${frame[0]}`];
}

function main() {
  const args = process.argv.slice(2);
  const rfc = JSON.parse(readFileSync(join(here, "../../tests/vectors/rfc8032_ed25519.json"), "utf8")).vectors;
  let fails = 0;
  if (args[0] === "--qr") {
    fails += checkQrText(args[1] || "", rfc, "QR text").length;
  } else if (args[0] === "--pk") {
    const get = (k) => args[args.indexOf(k) + 1];
    fails += check(get("--pk"), get("--msg") || "", get("--sig"), "given triple").length;
  } else {
    const data = JSON.parse(readFileSync(args[0], "utf8"));
    for (const r of data.results) {
      const expected = rfc.find((v) => v.name === r.vector);
      fails += check(r.pk, r.msg, r.sig, `ROM output, RFC 8032 TEST ${r.vector}`, expected).length;
      if (r.qr_text !== undefined) {
        // The QR route: only the text decoded from the screen capture.
        fails += checkQrText(r.qr_text || "", rfc, "QR decoded from the screen").length;
      }
    }
    if (data.account) fails += checkAddressText(data.account.qr_text || "", data.account.pk, "Account QR from the screen").length;
    if (data.intent) fails += checkQrText(data.intent.qr_text || "", rfc, "Intent QR from the screen").length;
    if (data.intent_pressed) fails += checkQrText(data.intent_pressed.qr_text || "", rfc, "Typed intent QR from the screen").length;
  }
  console.log(fails ? `VERIFY FAILED (${fails})` : "VERIFY PASSED");
  process.exit(fails ? 1 : 0);
}

if (process.argv[1] === fileURLToPath(import.meta.url)) main();
