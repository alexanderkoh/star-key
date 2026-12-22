// The wallet's key: a passkey (WebAuthn), or in development a plain browser
// key so the app can be driven without an authenticator.
import { base64url, derToCompact, fromBase64url, lowS, spkiToPoint, type Signer } from "./p256";

export interface Credential {
  /** "passkey", or "testkey" for the development stand-in. */
  kind: "passkey" | "testkey";
  id: Uint8Array;
}

export interface NewCredential extends Credential {
  /** Uncompressed P-256 point, 65 bytes. */
  publicKey: Uint8Array;
}

const random = (n: number) => crypto.getRandomValues(new Uint8Array(n));
const bytes = (b: ArrayBuffer) => new Uint8Array(b);

export const passkeysAvailable = () => typeof PublicKeyCredential !== "undefined" && !!navigator.credentials;

export async function createPasskey(label: string): Promise<NewCredential> {
  const cred = (await navigator.credentials.create({
    publicKey: {
      challenge: random(32),
      rp: { name: "Star Key Pay" },
      user: { id: random(16), name: label, displayName: label },
      pubKeyCredParams: [{ type: "public-key", alg: -7 }],
      authenticatorSelection: { residentKey: "preferred", userVerification: "preferred" },
    },
  })) as PublicKeyCredential | null;
  if (!cred) throw new Error("No passkey was created.");
  const spki = (cred.response as AuthenticatorAttestationResponse).getPublicKey();
  if (!spki) throw new Error("This authenticator did not return a P-256 public key.");
  return { kind: "passkey", id: bytes(cred.rawId), publicKey: spkiToPoint(bytes(spki)) };
}

function passkeySigner(id: Uint8Array): Signer {
  return async (payload) => {
    const cred = (await navigator.credentials.get({
      publicKey: {
        challenge: payload as BufferSource,
        allowCredentials: [{ type: "public-key", id: id as BufferSource }],
        userVerification: "preferred",
      },
    })) as PublicKeyCredential | null;
    if (!cred) throw new Error("The passkey did not sign.");
    const r = cred.response as AuthenticatorAssertionResponse;
    return {
      authenticatorData: bytes(r.authenticatorData),
      clientDataJSON: bytes(r.clientDataJSON),
      signature: derToCompact(bytes(r.signature)),
    };
  };
}

// ---- development stand-in: a P-256 key kept in localStorage ----

const TESTKEY = "skp.testkey";
const EC = { name: "ECDSA", namedCurve: "P-256" } as const;

export async function createTestKey(): Promise<NewCredential> {
  const pair = await crypto.subtle.generateKey(EC, true, ["sign"]);
  const id = random(20);
  localStorage.setItem(
    TESTKEY + "." + base64url(id),
    JSON.stringify(await crypto.subtle.exportKey("jwk", pair.privateKey)),
  );
  return { kind: "testkey", id, publicKey: bytes(await crypto.subtle.exportKey("raw", pair.publicKey)) };
}

function testKeySigner(id: Uint8Array): Signer {
  return async (payload) => {
    const jwk = localStorage.getItem(TESTKEY + "." + base64url(id));
    if (!jwk) throw new Error("This browser no longer has the test key.");
    const key = await crypto.subtle.importKey("jwk", JSON.parse(jwk), EC, false, ["sign"]);
    const sha = async (b: Uint8Array) => bytes(await crypto.subtle.digest("SHA-256", b as BufferSource));
    const clientDataJSON = new TextEncoder().encode(
      JSON.stringify({ type: "webauthn.get", challenge: base64url(payload), origin: location.origin, crossOrigin: false }),
    );
    const authenticatorData = new Uint8Array([...(await sha(new TextEncoder().encode(location.hostname))), 0x05, 0, 0, 0, 1]);
    const signed = new Uint8Array([...authenticatorData, ...(await sha(clientDataJSON))]);
    const signature = lowS(bytes(await crypto.subtle.sign({ name: "ECDSA", hash: "SHA-256" }, key, signed)));
    return { authenticatorData, clientDataJSON, signature };
  };
}

export const signerFor = (c: Credential): Signer => (c.kind === "passkey" ? passkeySigner(c.id) : testKeySigner(c.id));

export const credentialToJson = (c: Credential) => ({ kind: c.kind, id: base64url(c.id) });
export const credentialFromJson = (j: { kind: Credential["kind"]; id: string }): Credential => ({
  kind: j.kind,
  id: fromBase64url(j.id),
});
