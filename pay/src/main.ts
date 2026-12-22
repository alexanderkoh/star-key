// The wallet behind the Star Key page. It adds nothing to the page: it reads
// the QR codes the ROM draws on the handheld's screen and acts when Start is
// pressed while a QR is up (the ROM ignores Start there). What comes of it is
// shown by the ROM, on the console's screen (lib/screen.ts); the caption under
// the handheld says the same and carries the link to the transaction.
//
//   Account QR  -> Start makes a passkey wallet on testnet, paired with the console.
//   Payment QR  -> Start pays it from that wallet, approved by the passkey.
import { Buffer } from "buffer";
import { Keypair } from "@stellar/stellar-sdk";
import deployment from "./deployment.json";
import { Chain } from "./lib/chain";
import { Gate } from "./lib/gate";
import { parseScan, xlm, type Intent, type Scan } from "./lib/intent";
import { createPasskey, createTestKey, credentialFromJson, credentialToJson, signerFor, type Credential } from "./lib/passkey";
import { base64url } from "./lib/p256";
import { readQr, showNote, showResult } from "./lib/screen";

// The Stellar SDK expects Node's Buffer.
(globalThis as { Buffer?: typeof Buffer }).Buffer ??= Buffer;

const XLM = 10_000_000n;
const EXPLORER = "https://stellar.expert/explorer/testnet";
// "?testkey" swaps the passkey for a plain browser key, to drive the page
// without an authenticator.
const useTestKey = new URLSearchParams(location.search).has("testkey");

interface Wallet { credential: Credential; address: string }

const store = {
  get<T>(key: string): T | null {
    try { return JSON.parse(localStorage.getItem(key) ?? "null"); } catch { return null; }
  },
  set(key: string, value: unknown) { localStorage.setItem(key, JSON.stringify(value)); },
};

/** The fee payer: a throwaway testnet account kept in this browser. */
function loadPayer(): Keypair {
  const saved = store.get<string>("skp.payer");
  if (saved) return Keypair.fromSecret(saved);
  const fresh = Keypair.random();
  store.set("skp.payer", fresh.secret());
  return fresh;
}

/** Wallets are kept per gate contract: a new deployment starts over. */
const WALLET_KEY = `skp.wallet.${deployment.gate}`;
function loadWallet(): Wallet | null {
  const w = store.get<{ credential: { kind: Credential["kind"]; id: string }; address: string }>(WALLET_KEY);
  return w ? { credential: credentialFromJson(w.credential), address: w.address } : null;
}

const same = (a: Uint8Array, b: Uint8Array) => a.length === b.length && a.every((x, i) => x === b[i]);

function start(cap: HTMLElement, gb: HTMLElement, lcd: HTMLCanvasElement) {
  const gate = new Gate(new Chain(deployment, loadPayer()));
  let wallet = loadWallet();
  let current: Scan | null = null; // what the screen shows now
  let pending: (() => Promise<void>) | null = null; // what Start will do
  let busy = false;
  let turn = 0; // drops answers that arrive after the screen changed
  const paid = new Map<string, string>(); // signature -> what was said about it

  const say = (text: string, tx?: string) => {
    cap.textContent = text;
    if (tx) {
      const a = document.createElement("a");
      a.href = `${EXPLORER}/tx/${tx}`;
      a.target = "_blank";
      a.rel = "noreferrer";
      a.textContent = "See it on chain";
      cap.append(" ", a);
    }
  };
  const offer = (text: string, action: () => Promise<void>) => { pending = action; say(text); };
  const key = () => (useTestKey ? "test key" : "passkey");

  async function makeWallet(console: Uint8Array) {
    say(`Making your wallet: follow the ${key()} prompt…`);
    showNote(useTestKey ? "Making wallet..." : "Use your passkey");
    const cred = useTestKey ? await createTestKey() : await createPasskey("Star Key wallet");
    say("Making your wallet on testnet…");
    showNote("Making wallet...");
    await gate.chain.fundPayer();
    const made = await gate.createWallet(cred.id, cred.publicKey, console);
    await gate.fund(made.value, 100n * XLM);
    wallet = { credential: cred, address: made.value };
    store.set(WALLET_KEY, { credential: credentialToJson(cred), address: made.value });
    say("Wallet ready: 100 test XLM, paired with this Game Boy. Press B, then choose Send.", made.hash);
    showResult("Wallet ready", "Opened by your " + key() + ".\n\nBalance\n100 XLM\n\nPaired with this Game Boy.");
  }

  async function pair(w: Wallet, console: Uint8Array) {
    say(`Pairing: follow the ${key()} prompt…`);
    showNote(useTestKey ? "Pairing..." : "Use your passkey");
    const r = await gate.pair(w.address, console, signerFor(w.credential));
    say("Paired with this Game Boy.", r.hash);
    showNote("Paired");
  }

  async function pay(w: Wallet, it: Intent, isNew: boolean) {
    let contact: string | undefined;
    if (isNew) {
      say(`Making a test account for ${it.recipient}…`);
      showNote("New contact...");
      const kp = Keypair.random();
      await gate.chain.server.requestAirdrop(kp.publicKey());
      contact = kp.publicKey();
    }
    say(`Paying: follow the ${key()} prompt…`);
    showNote(useTestKey ? "Paying..." : "Use your passkey");
    const r = await gate.execute(w.address, it, signerFor(w.credential), contact);
    const left = await gate.balance(w.address);
    const text = `Paid ${xlm(it.stroops)} XLM to ${it.recipient}. ${xlm(left)} XLM left.`;
    paid.set(base64url(it.signature), `${text}\n${r.hash}`);
    say(text, r.hash);
    showResult("Paid", `To\n${it.recipient}\n\nAmount\n${xlm(it.stroops)} XLM\n\nLeft in wallet\n${xlm(left)} XLM\n\nNo. ${it.nonce}, on testnet.`);
  }

  /** Looks at what is on screen and says what Start would do. */
  async function decide(scan: Scan) {
    const mine = ++turn;
    pending = null;
    const w = wallet;
    const console = scan.kind === "address" ? scan.key : scan.intent.key;

    if (!w) {
      if (scan.kind === "address") offer(`Press Start to make a testnet wallet for this Game Boy, with a ${key()}.`, () => makeWallet(console));
      else { say("No wallet yet. Open My account, press A for its QR, then Start."); showNote("No wallet yet"); }
      return;
    }
    if (scan.kind === "intent") {
      const done = paid.get(base64url(scan.intent.signature));
      if (done) { const [text, tx] = done.split("\n"); say(text, tx); return; }
    }

    const [pairing, balance] = await Promise.all([gate.pairing(w.address), gate.balance(w.address)]);
    if (mine !== turn) return;
    if (!pairing || !same(pairing.key, console)) {
      offer("Press Start to pair this Game Boy with your wallet.", () => pair(w, console));
      showNote("START pair");
      return;
    }
    if (scan.kind === "address") {
      say(`Your wallet holds ${xlm(balance)} XLM. Press B, then choose Send to pay with it.`);
      showNote(`Wallet ${xlm(balance)} XLM`);
      return;
    }

    const it = scan.intent;
    if (it.nonce <= pairing.nonce) {
      offer(`Payment no. ${it.nonce} was already used: the cartridge's counter restarted. Press Start to pair it again.`, () => pair(w, console));
      showNote("START pair again");
      return;
    }
    if (it.expires * 1000 <= Date.now()) { say("This payment has expired."); showNote("Expired"); return; }
    if (it.stroops > balance) { say(`Your wallet holds only ${xlm(balance)} XLM.`); showNote(`Only ${xlm(balance)} XLM`); return; }
    const known = await gate.resolve(w.address, it.recipient);
    if (mine !== turn) return;
    if (!known && !it.recipient.endsWith(".my")) { say(`Nobody holds the name ${it.recipient} yet.`); showNote("Unknown name"); return; }
    offer(
      known
        ? `Press Start to pay ${xlm(it.stroops)} XLM to ${it.recipient} with your ${key()}.`
        : `${it.recipient} is new: it gets a fresh test account. Press Start to pay it ${xlm(it.stroops)} XLM with your ${key()}.`,
      () => pay(w, it, !known),
    );
    showNote("START pay");
  }

  const fail = (e: unknown) => {
    const m = e instanceof Error ? e.message : String(e);
    say(/NotAllowedError|not allowed|timed out|abort/i.test(m) ? `The ${key()} prompt was dismissed. Press Start to try again.` : m);
  };

  async function act() {
    const action = pending;
    if (!action || busy) return;
    busy = true;
    pending = null;
    const scan = current;
    try {
      await action();
      // A pairing leads on to the payment that asked for it.
      if (current === scan && scan?.kind === "intent" && !paid.has(base64url(scan.intent.signature))) await decide(scan);
    } catch (e) {
      fail(e);
      showNote("Failed. Try START");
      pending = action;
    } finally {
      busy = false;
    }
  }

  // Start: the key, or the button under the screen.
  gb.addEventListener("keydown", (e) => { if (e.code === "Enter" && !e.repeat) void act(); });
  document.querySelector("#kp")?.addEventListener("pointerdown", () => void act());

  // With no wallet yet, say how to get one as soon as the ROM is running.
  const HINT = `To make your wallet: open My account, press A for its QR, then press Start.`;
  let hinted = false;

  let last = "";
  window.setInterval(() => {
    if (!gb.classList.contains("on") || document.hidden || busy) return;
    if (!hinted && !wallet) { hinted = true; say(HINT); }
    const text = readQr(lcd) ?? "";
    if (text === last) return;
    last = text;
    if (!text) {
      // The QR is gone: nothing is offered any more.
      turn++;
      current = null;
      if (pending) { pending = null; say(wallet ? "" : HINT); }
      return;
    }
    try {
      current = parseScan(text);
    } catch {
      current = null; // some other QR, such as the hardware checks'
      return;
    }
    decide(current).catch(fail);
  }, 350);
}

const cap = document.querySelector<HTMLElement>("#cap");
const gb = document.querySelector<HTMLElement>("#gb");
const lcd = document.querySelector<HTMLCanvasElement>("#lcd");
if (cap && gb && lcd) start(cap, gb, lcd);
