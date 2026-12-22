// P-256 helpers shared by the browser passkey code and the test authenticator.

/** What an authenticator returns, with the signature already compact. */
export interface Assertion {
  authenticatorData: Uint8Array;
  clientDataJSON: Uint8Array;
  /** r || s, 64 bytes, low S. */
  signature: Uint8Array;
}

/** Signs a 32-byte Soroban authorization payload as the WebAuthn challenge. */
export type Signer = (payload: Uint8Array) => Promise<Assertion>;

const ORDER = 0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551n;

const toBig = (b: Uint8Array) => b.reduce((n, x) => (n << 8n) | BigInt(x), 0n);
const toBytes32 = (n: bigint) =>
  Uint8Array.from(n.toString(16).padStart(64, "0").match(/../g)!.map((h) => parseInt(h, 16)));

/** Soroban only accepts the lower of the two valid S values. */
export function lowS(compact: Uint8Array): Uint8Array {
  let s = toBig(compact.subarray(32, 64));
  if (s > ORDER / 2n) s = ORDER - s;
  const out = new Uint8Array(64);
  out.set(compact.subarray(0, 32));
  out.set(toBytes32(s), 32);
  return out;
}

/** ASN.1 DER ECDSA signature (what WebAuthn returns) to compact low-S. */
export function derToCompact(der: Uint8Array): Uint8Array {
  let o = 0;
  const expect = (tag: number) => {
    if (der[o++] !== tag) throw new Error("Malformed ECDSA signature");
    let len = der[o++];
    if (len & 0x80) {
      const n = len & 0x7f;
      len = 0;
      for (let i = 0; i < n; i++) len = (len << 8) | der[o++];
    }
    return len;
  };
  expect(0x30);
  const int = () => {
    const len = expect(0x02);
    const v = toBig(der.subarray(o, o + len));
    o += len;
    return toBytes32(v);
  };
  const out = new Uint8Array(64);
  out.set(int());
  out.set(int(), 32);
  return lowS(out);
}

/** The uncompressed point (0x04 || x || y) at the end of a P-256 SPKI. */
export function spkiToPoint(spki: Uint8Array): Uint8Array {
  const point = spki.slice(spki.length - 65);
  if (spki.length < 65 || point[0] !== 0x04) throw new Error("Not an uncompressed P-256 public key");
  return point;
}

export function base64url(bytes: Uint8Array): string {
  let s = "";
  for (const b of bytes) s += String.fromCharCode(b);
  return btoa(s).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
}

export function fromBase64url(text: string): Uint8Array {
  const s = atob(text.replace(/-/g, "+").replace(/_/g, "/"));
  return Uint8Array.from(s, (c) => c.charCodeAt(0));
}
