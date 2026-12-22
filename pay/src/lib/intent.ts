// What a Star Key screen can show as a QR: the console's address, or a signed
// payment intent ("SKEY:" + Base45). Format: docs/INTENT_FORMAT.md in
// alexanderkoh/star-key.
import { StrKey } from "@stellar/stellar-sdk";

const B45 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";
const FRAME_INTENT = 0x02;

export interface Intent {
  /** The bytes the console signed over, as the contract wants them. */
  encoding: Uint8Array;
  signature: Uint8Array;
  key: Uint8Array;
  recipient: string;
  stroops: bigint;
  nonce: number;
  /** Unix seconds. */
  expires: number;
}

export type Scan =
  | { kind: "address"; key: Uint8Array; address: string }
  | { kind: "intent"; intent: Intent };

export function base45Decode(text: string): Uint8Array {
  const out: number[] = [];
  for (let i = 0; i < text.length; i += 3) {
    const v = [...text.slice(i, i + 3)].map((c) => {
      const k = B45.indexOf(c);
      if (k < 0) throw new Error(`Not a Base45 character: ${JSON.stringify(c)}`);
      return k;
    });
    if (v.length === 3) {
      const n = v[0] + v[1] * 45 + v[2] * 2025;
      if (n > 0xffff) throw new Error("Base45 triple out of range");
      out.push(n >> 8, n & 0xff);
    } else if (v.length === 2) {
      const n = v[0] + v[1] * 45;
      if (n > 0xff) throw new Error("Base45 pair out of range");
      out.push(n);
    } else throw new Error("Dangling Base45 character");
  }
  return Uint8Array.from(out);
}

export function parseIntent(encoding: Uint8Array, signature: Uint8Array): Intent {
  const b = encoding;
  if (b.length < 54 || b.length > 85) throw new Error(`An intent is 54 to 85 bytes, not ${b.length}`);
  if (b[0] !== 1) throw new Error(`Intent version ${b[0]}, expected 1`);
  if (b[1] !== 1) throw new Error("This intent is not for Stellar testnet");
  if (b[2] !== 1) throw new Error("This intent is not a payment");
  const n = b[35];
  if (n < 1 || n > 32 || 53 + n !== b.length) throw new Error("Bad recipient length");
  const recipient = String.fromCharCode(...b.subarray(36, 36 + n));
  if (!/^[a-z0-9._-]+$/.test(recipient)) throw new Error("Recipient has characters outside a-z 0-9 . - _");
  if (b[36 + n] !== 0) throw new Error("Only XLM payments are supported");
  const view = new DataView(b.buffer, b.byteOffset, b.byteLength);
  return {
    encoding,
    signature,
    key: b.slice(3, 35),
    recipient,
    stroops: view.getBigUint64(37 + n),
    nonce: view.getUint32(45 + n),
    expires: view.getUint32(49 + n),
  };
}

/** Reads the text of a Star Key QR. Throws when it is neither kind. */
export function parseScan(text: string): Scan {
  const t = text.trim();
  if (StrKey.isValidEd25519PublicKey(t)) {
    return { kind: "address", key: new Uint8Array(StrKey.decodeEd25519PublicKey(t)), address: t };
  }
  if (!t.startsWith("SKEY:")) throw new Error("Not a Star Key QR (no SKEY: prefix)");
  const frame = base45Decode(t.slice(5));
  if (frame[0] !== FRAME_INTENT) throw new Error("This Star Key QR is not a payment");
  if (frame.length < 1 + 54 + 64) throw new Error("Payment frame too short");
  return {
    kind: "intent",
    intent: parseIntent(frame.slice(1, frame.length - 64), frame.slice(frame.length - 64)),
  };
}

export function xlm(stroops: bigint): string {
  const whole = stroops / 10_000_000n;
  const frac = (stroops % 10_000_000n).toString().padStart(7, "0").replace(/0+$/, "");
  return frac ? `${whole}.${frac}` : `${whole}`;
}
