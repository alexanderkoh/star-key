//! Star Key gate: pays out of a passkey wallet only when a Game Boy agreed.
//!
//! A Star Key cartridge signs a "payment intent" (docs/INTENT_FORMAT.md in
//! alexanderkoh/star-key) and shows it as a QR code. This contract checks that
//! signature on chain, resolves the recipient's name, and moves the XLM out of
//! the owner's wallet. Two things are needed for every payment: the owner's
//! authorization (their passkey) and an intent signed by the paired console.
//!
//! It also deploys the passkey wallets, so a wallet's address depends only on
//! this contract and the passkey's credential id.
#![no_std]

use soroban_sdk::{
    contract, contracterror, contractevent, contractimpl, contracttype, token, Address, Bytes,
    BytesN, Env, String,
};

const INTENT_DOMAIN: &[u8] = b"star-key:payment-intent:v1\0";
const SEP53_PREFIX: &[u8] = b"Stellar Signed Message:\n";
const NAME_MAX: usize = 32;
const INTENT_MIN: u32 = 54;
const INTENT_MAX: u32 = 53 + NAME_MAX as u32;

// About 30 days of ledgers, renewed when less than a week is left.
const TTL_EXTEND: u32 = 518_400;
const TTL_THRESHOLD: u32 = TTL_EXTEND - 120_960;

#[contracterror]
#[derive(Copy, Clone, Debug, Eq, PartialEq)]
#[repr(u32)]
pub enum Error {
    BadIntent = 1,
    WrongNetwork = 2,
    UnsupportedAction = 3,
    UnsupportedAsset = 4,
    ZeroAmount = 5,
    NotPaired = 6,
    WrongKey = 7,
    NonceUsed = 8,
    Expired = 9,
    UnknownRecipient = 10,
    BadName = 11,
    NameTaken = 12,
}

#[contracttype]
#[derive(Clone)]
enum DataKey {
    WalletWasm,
    Native,
    Pairing(Address),
    Contact(Address, String),
    Name(String),
}

/// The console an owner trusts, and the last intent nonce it spent.
#[contracttype]
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Pairing {
    pub key: BytesN<32>,
    pub nonce: u32,
}

#[contractevent]
pub struct Paid {
    #[topic]
    pub owner: Address,
    #[topic]
    pub to: Address,
    pub name: String,
    pub amount: i128,
    pub nonce: u32,
}

struct Intent {
    key: [u8; 32],
    name: [u8; NAME_MAX],
    name_len: usize,
    amount: u64,
    nonce: u32,
    expires: u32,
}

fn parse(intent: &Bytes) -> Result<Intent, Error> {
    let len = intent.len();
    if !(INTENT_MIN..=INTENT_MAX).contains(&len) {
        return Err(Error::BadIntent);
    }
    let mut buf = [0u8; INTENT_MAX as usize];
    let b = &mut buf[..len as usize];
    intent.copy_into_slice(b);

    if b[0] != 1 {
        return Err(Error::BadIntent);
    }
    if b[1] != 1 {
        return Err(Error::WrongNetwork);
    }
    if b[2] != 1 {
        return Err(Error::UnsupportedAction);
    }
    let n = b[35] as usize;
    if n < 1 || n > NAME_MAX || 53 + n != b.len() {
        return Err(Error::BadIntent);
    }
    if !b[36..36 + n].iter().all(|&c| name_char(c)) {
        return Err(Error::BadIntent);
    }
    if b[36 + n] != 0 {
        return Err(Error::UnsupportedAsset);
    }
    let mut it = Intent {
        key: [0; 32],
        name: [0; NAME_MAX],
        name_len: n,
        amount: u64::from_be_bytes(b[37 + n..45 + n].try_into().unwrap()),
        nonce: u32::from_be_bytes(b[45 + n..49 + n].try_into().unwrap()),
        expires: u32::from_be_bytes(b[49 + n..53 + n].try_into().unwrap()),
    };
    it.key.copy_from_slice(&b[3..35]);
    it.name[..n].copy_from_slice(&b[36..36 + n]);
    if it.amount == 0 {
        return Err(Error::ZeroAmount);
    }
    Ok(it)
}

fn name_char(c: u8) -> bool {
    c.is_ascii_lowercase() || c.is_ascii_digit() || c == b'.' || c == b'-' || c == b'_'
}

/// A well-formed name with the given ending (".my" or ".id").
fn check_name(name: &String, ending: &[u8]) -> Result<(), Error> {
    let len = name.len() as usize;
    if len <= ending.len() || len > NAME_MAX {
        return Err(Error::BadName);
    }
    let mut buf = [0u8; NAME_MAX];
    name.copy_into_slice(&mut buf[..len]);
    if !buf[..len].iter().all(|&c| name_char(c)) || !buf[..len].ends_with(ending) {
        return Err(Error::BadName);
    }
    Ok(())
}

fn keep(env: &Env, key: &DataKey) {
    env.storage()
        .persistent()
        .extend_ttl(key, TTL_THRESHOLD, TTL_EXTEND);
}

fn lookup(env: &Env, owner: &Address, name: &String) -> Option<Address> {
    let contact = DataKey::Contact(owner.clone(), name.clone());
    let store = env.storage().persistent();
    store
        .get(&contact)
        .or_else(|| store.get(&DataKey::Name(name.clone())))
}

#[contract]
pub struct Gate;

#[contractimpl]
impl Gate {
    /// `wallet_wasm` is the uploaded passkey wallet; `native` is the XLM token
    /// contract of this network.
    pub fn __constructor(env: Env, wallet_wasm: BytesN<32>, native: Address) {
        env.storage().instance().set(&DataKey::WalletWasm, &wallet_wasm);
        env.storage().instance().set(&DataKey::Native, &native);
    }

    /// Deploys a passkey wallet. Anyone may pay for this: the address depends
    /// only on `salt` (the hash of the credential id), and the wallet obeys
    /// only `public_key`. `console`, if given, is paired from the start; the
    /// owner can pair another later.
    pub fn create_wallet(
        env: Env,
        salt: BytesN<32>,
        public_key: BytesN<65>,
        console: Option<BytesN<32>>,
    ) -> Address {
        let wasm: BytesN<32> = env.storage().instance().get(&DataKey::WalletWasm).unwrap();
        env.storage()
            .instance()
            .extend_ttl(TTL_THRESHOLD, TTL_EXTEND);
        let wallet = env
            .deployer()
            .with_current_contract(salt)
            .deploy_contract(soroban_sdk::ContractExecutable::Wasm(wasm), (public_key,));
        if let Some(key) = console {
            let slot = DataKey::Pairing(wallet.clone());
            env.storage().persistent().set(&slot, &Pairing { key, nonce: 0 });
            keep(&env, &slot);
        }
        wallet
    }

    /// Where `create_wallet` puts (or has put) the wallet for `salt`.
    pub fn wallet_address(env: Env, salt: BytesN<32>) -> Address {
        env.deployer().with_current_contract(salt).deployed_address()
    }

    /// Trusts the console with this Ed25519 key. Pairing again, even with the
    /// same key, starts the nonce over: do it when the cartridge's battery RAM
    /// was wiped and its counter is back at 1.
    pub fn pair(env: Env, owner: Address, key: BytesN<32>) {
        owner.require_auth();
        let slot = DataKey::Pairing(owner);
        env.storage().persistent().set(&slot, &Pairing { key, nonce: 0 });
        keep(&env, &slot);
    }

    pub fn pairing(env: Env, owner: Address) -> Option<Pairing> {
        env.storage().persistent().get(&DataKey::Pairing(owner))
    }

    /// The owner's own contact: a name ending in ".my".
    pub fn set_contact(env: Env, owner: Address, name: String, to: Address) -> Result<(), Error> {
        owner.require_auth();
        check_name(&name, b".my")?;
        let slot = DataKey::Contact(owner, name);
        env.storage().persistent().set(&slot, &to);
        keep(&env, &slot);
        Ok(())
    }

    /// A public name ending in ".id", for whoever asks first.
    pub fn claim_name(env: Env, name: String, to: Address) -> Result<(), Error> {
        to.require_auth();
        check_name(&name, b".id")?;
        let slot = DataKey::Name(name);
        if env.storage().persistent().has(&slot) {
            return Err(Error::NameTaken);
        }
        env.storage().persistent().set(&slot, &to);
        keep(&env, &slot);
        Ok(())
    }

    /// The owner's contact of that name, else the public name.
    pub fn resolve(env: Env, owner: Address, name: String) -> Option<Address> {
        lookup(&env, &owner, &name)
    }

    /// Pays what the intent says, from `owner` to the named recipient.
    /// `intent` is the encoding and `signature` the console's 64 bytes: the
    /// QR frame without its first byte, split 64 bytes from the end.
    /// `new_contact`, if given, is first saved as the owner's contact under
    /// the intent's name (which must end in ".my"), so a first payment to a
    /// new contact takes one authorization.
    pub fn execute(
        env: Env,
        owner: Address,
        intent: Bytes,
        signature: BytesN<64>,
        new_contact: Option<Address>,
    ) -> Result<Address, Error> {
        owner.require_auth();
        let it = parse(&intent)?;

        let slot = DataKey::Pairing(owner.clone());
        let mut pairing: Pairing = env
            .storage()
            .persistent()
            .get(&slot)
            .ok_or(Error::NotPaired)?;
        if pairing.key.to_array() != it.key {
            return Err(Error::WrongKey);
        }
        if it.nonce <= pairing.nonce {
            return Err(Error::NonceUsed);
        }
        if it.expires as u64 <= env.ledger().timestamp() {
            return Err(Error::Expired);
        }

        // SEP-53 over M = domain || network id || encoding. The network id is
        // this ledger's, so an intent for another network cannot verify here.
        let mut message = Bytes::from_slice(&env, SEP53_PREFIX);
        message.extend_from_slice(INTENT_DOMAIN);
        message.extend_from_array(&env.ledger().network_id().to_array());
        message.append(&intent);
        let digest: Bytes = env.crypto().sha256(&message).to_bytes().into();
        // Panics on a bad signature, which fails the whole call.
        env.crypto()
            .ed25519_verify(&pairing.key, &digest, &signature);

        let name = String::from_bytes(&env, &it.name[..it.name_len]);
        if let Some(to) = new_contact {
            check_name(&name, b".my")?;
            let contact = DataKey::Contact(owner.clone(), name.clone());
            env.storage().persistent().set(&contact, &to);
            keep(&env, &contact);
        }
        let to = lookup(&env, &owner, &name).ok_or(Error::UnknownRecipient)?;

        pairing.nonce = it.nonce;
        env.storage().persistent().set(&slot, &pairing);
        keep(&env, &slot);

        let native: Address = env.storage().instance().get(&DataKey::Native).unwrap();
        let amount = it.amount as i128;
        token::TokenClient::new(&env, &native).transfer(&owner, &to, &amount);

        Paid {
            owner,
            to: to.clone(),
            name,
            amount,
            nonce: it.nonce,
        }
        .publish(&env);
        Ok(to)
    }
}

#[cfg(test)]
mod test;
