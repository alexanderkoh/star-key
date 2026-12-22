// Talks to Soroban: reads by simulation, writes with a fee payer, and signs a
// smart wallet's authorization entries with whatever Signer it is given (a
// passkey in the browser, a software authenticator in the tests).
import { Buffer } from "buffer";
import {
  Account,
  Address,
  BASE_FEE,
  Contract,
  Keypair,
  Operation,
  TransactionBuilder,
  authorizeEntry,
  nativeToScVal,
  rpc,
  scValToNative,
  xdr,
} from "@stellar/stellar-sdk";
import type { Assertion, Signer } from "./p256";

export interface Deployment {
  rpcUrl: string;
  networkPassphrase: string;
  gate: string;
  native: string;
}

/** Contract error codes of the gate, in words. */
const GATE_ERRORS: Record<number, string> = {
  1: "The payment's bytes are malformed.",
  2: "This payment was signed for another network.",
  3: "This is not a payment.",
  4: "Only XLM payments are supported.",
  5: "The amount is zero.",
  6: "No Game Boy is paired with this wallet yet.",
  7: "This payment was signed by a different Game Boy than the paired one.",
  8: "This payment's number was already used. If the cartridge restarted its counter, pair it again.",
  9: "This payment has expired.",
  10: "Nobody is saved under that name yet. Add the contact first.",
  11: "That name is not valid. Use a-z, 0-9, '.', '-' or '_', ending in .my (contact) or .id (public).",
  12: "That public name is already taken.",
};

export class ChainError extends Error {}

function explain(raw: string): string {
  const code = raw.match(/Error\(Contract, #(\d+)\)/);
  if (code && GATE_ERRORS[+code[1]]) return GATE_ERRORS[+code[1]];
  if (/failed secp256r1 verification|failed ED25519 verification|Crypto, InvalidInput/i.test(raw))
    return "A signature did not verify on chain.";
  if (/Error\(Auth, InvalidAction\)/.test(raw)) return "The wallet refused that signature: it is not from its passkey.";
  if (/resulting balance is not within the allowed range|balance is not sufficient/i.test(raw))
    return "The wallet does not hold enough XLM.";
  const first = raw.split("\n").find((l) => l.trim()) ?? raw;
  return first.length > 300 ? first.slice(0, 300) + "…" : first;
}

export class Chain {
  readonly server: rpc.Server;

  constructor(
    readonly net: Deployment,
    readonly payer: Keypair,
  ) {
    this.server = new rpc.Server(net.rpcUrl);
  }

  /** Makes sure the fee payer exists, asking friendbot if it doesn't. */
  async fundPayer(): Promise<void> {
    try {
      await this.server.getAccount(this.payer.publicKey());
    } catch {
      await this.server.requestAirdrop(this.payer.publicKey());
    }
  }

  private build(source: Account, op: xdr.Operation) {
    return new TransactionBuilder(source, { fee: BASE_FEE, networkPassphrase: this.net.networkPassphrase })
      .addOperation(op)
      .setTimeout(120)
      .build();
  }

  /** Calls a read-only function and returns its value. */
  async read<T>(contractId: string, method: string, ...args: xdr.ScVal[]): Promise<T> {
    // Any account will do for a simulation; this one need not exist.
    const source = new Account(this.payer.publicKey(), "0");
    const sim = await this.server.simulateTransaction(
      this.build(source, new Contract(contractId).call(method, ...args)),
    );
    if (rpc.Api.isSimulationError(sim)) throw new ChainError(explain(sim.error));
    return scValToNative(sim.result!.retval) as T;
  }

  /**
   * Submits a contract call paid by the fee payer. Authorization entries for
   * other addresses (the smart wallet) are signed with `signer`.
   */
  async invoke<T>(
    contractId: string,
    method: string,
    args: xdr.ScVal[],
    signer?: Signer,
  ): Promise<{ hash: string; value: T }> {
    const account = await this.server.getAccount(this.payer.publicKey());
    const sequence = account.sequenceNumber();
    let tx = this.build(account, new Contract(contractId).call(method, ...args));
    let sim = await this.server.simulateTransaction(tx);
    if (rpc.Api.isSimulationError(sim)) throw new ChainError(explain(sim.error));

    const entries = sim.result?.auth ?? [];
    if (entries.some((e) => e.credentials.type !== "sorobanCredentialsSourceAccount")) {
      if (!signer) throw new ChainError("This call needs the wallet's passkey.");
      const expiration = sim.latestLedger + 100;
      const auth = [];
      for (const entry of entries) {
        auth.push(
          entry.credentials.type === "sorobanCredentialsSourceAccount"
            ? entry
            : await authorizeEntry(
                entry,
                async (_preimage, payload) => ({ signatureScVal: walletSignature(await signer(payload)) }),
                expiration,
                this.net.networkPassphrase,
              ),
        );
      }
      // Simulate again with the signatures in place, so the cost of checking
      // them (the wallet's __check_auth) is in the footprint and the fee.
      const invoke = tx.operations[0];
      if (invoke.type !== "invokeHostFunction") throw new ChainError("Not a contract call.");
      tx = this.build(
        new Account(this.payer.publicKey(), sequence),
        Operation.invokeHostFunction({ func: invoke.func, auth }),
      );
      sim = await this.server.simulateTransaction(tx);
      if (rpc.Api.isSimulationError(sim)) throw new ChainError(explain(sim.error));
    }

    const ready = rpc.assembleTransaction(tx, sim).build();
    ready.sign(this.payer);
    const sent = await this.server.sendTransaction(ready);
    if (sent.status === "ERROR") {
      throw new ChainError(`The network refused the transaction (${sent.errorResult?.result.type ?? "error"}).`);
    }
    const done = await this.server.pollTransaction(sent.hash, { attempts: 40 });
    if (done.status !== rpc.Api.GetTransactionStatus.SUCCESS) {
      throw new ChainError(`The transaction did not succeed (${done.status}).`);
    }
    return { hash: sent.hash, value: (done.returnValue ? scValToNative(done.returnValue) : undefined) as T };
  }
}

/** The wallet contract's Signature struct: a map with its keys in order. */
function walletSignature(a: Assertion): xdr.ScVal {
  const field = (name: string, bytes: Uint8Array) =>
    new xdr.ScMapEntry({ key: xdr.ScVal.scvSymbol(name), val: xdr.ScVal.scvBytes(Buffer.from(bytes)) });
  return xdr.ScVal.scvMap([
    field("authenticator_data", a.authenticatorData),
    field("client_data_json", a.clientDataJSON),
    field("signature", a.signature),
  ]);
}

export const sc = {
  address: (a: string) => new Address(a).toScVal(),
  bytes: (b: Uint8Array) => xdr.ScVal.scvBytes(Buffer.from(b)),
  string: (s: string) => xdr.ScVal.scvString(s),
  none: () => xdr.ScVal.scvVoid(),
  i128: (n: bigint) => nativeToScVal(n, { type: "i128" }),
};
