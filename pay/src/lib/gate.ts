// The app's actions, one function per thing a person does.
import { Buffer } from "buffer";
import { hash } from "@stellar/stellar-sdk";
import { Chain, sc } from "./chain";
import type { Intent } from "./intent";
import type { Signer } from "./p256";

export interface Pairing {
  key: Uint8Array;
  nonce: number;
}

/** The wallet's address depends only on the gate and the credential id. */
export const saltOf = (credentialId: Uint8Array) => new Uint8Array(hash(Buffer.from(credentialId)));

export class Gate {
  constructor(readonly chain: Chain) {}

  private get id() {
    return this.chain.net.gate;
  }

  walletAddress(credentialId: Uint8Array): Promise<string> {
    return this.chain.read(this.id, "wallet_address", sc.bytes(saltOf(credentialId)));
  }

  /** True once the wallet contract is on chain. */
  async walletExists(wallet: string): Promise<boolean> {
    try {
      await this.chain.read(wallet, "public_key");
      return true;
    } catch {
      return false;
    }
  }

  /** Deploys the wallet, already paired with `console` if one is given. */
  async createWallet(credentialId: Uint8Array, publicKey: Uint8Array, console?: Uint8Array) {
    return this.chain.invoke<string>(this.id, "create_wallet", [
      sc.bytes(saltOf(credentialId)),
      sc.bytes(publicKey),
      console ? sc.bytes(console) : sc.none(),
    ]);
  }

  /** Sends testnet XLM from the fee payer to the wallet. */
  fund(wallet: string, stroops: bigint) {
    return this.chain.invoke<void>(this.chain.net.native, "transfer", [
      sc.address(this.chain.payer.publicKey()),
      sc.address(wallet),
      sc.i128(stroops),
    ]);
  }

  balance(address: string): Promise<bigint> {
    return this.chain.read(this.chain.net.native, "balance", sc.address(address));
  }

  async pairing(wallet: string): Promise<Pairing | null> {
    const p = await this.chain.read<{ key: Uint8Array; nonce: number } | null>(this.id, "pairing", sc.address(wallet));
    return p ? { key: new Uint8Array(p.key), nonce: p.nonce } : null;
  }

  pair(wallet: string, key: Uint8Array, signer: Signer) {
    return this.chain.invoke<void>(this.id, "pair", [sc.address(wallet), sc.bytes(key)], signer);
  }

  setContact(wallet: string, name: string, to: string, signer: Signer) {
    return this.chain.invoke<void>(this.id, "set_contact", [sc.address(wallet), sc.string(name), sc.address(to)], signer);
  }

  resolve(wallet: string, name: string): Promise<string | null> {
    return this.chain.read(this.id, "resolve", sc.address(wallet), sc.string(name));
  }

  /**
   * Pays a signed intent out of the wallet. `newContact` first saves that
   * address under the intent's name. Returns the recipient.
   */
  execute(wallet: string, intent: Intent, signer: Signer, newContact?: string) {
    return this.chain.invoke<string>(
      this.id,
      "execute",
      [
        sc.address(wallet),
        sc.bytes(intent.encoding),
        sc.bytes(intent.signature),
        newContact ? sc.address(newContact) : sc.none(),
      ],
      signer,
    );
  }
}
