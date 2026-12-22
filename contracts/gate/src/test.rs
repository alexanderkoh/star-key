extern crate std;

use ed25519_dalek::{Signer, SigningKey};
use sha2::{Digest, Sha256};
use soroban_sdk::{
    testutils::{Address as _, Ledger},
    token, Address, Bytes, BytesN, Env, String,
};
use std::vec::Vec;

use crate::{Error, Gate, GateClient, Pairing};

/// RFC 8032 TEST 1: the published key inside the Star Key ROM.
const SEED: [u8; 32] = [
    0x9d, 0x61, 0xb1, 0x9d, 0xef, 0xfd, 0x5a, 0x60, 0xba, 0x84, 0x4a, 0xf4, 0x92, 0xec, 0x2c, 0xc4,
    0x44, 0x49, 0xc5, 0x69, 0x7b, 0x32, 0x69, 0x19, 0x70, 0x3b, 0xac, 0x03, 0x1c, 0xae, 0x7f, 0x60,
];
const TESTNET: &str = "Test SDF Network ; September 2015";
const XLM: u64 = 10_000_000;
const XLM_I: i128 = XLM as i128;
const EXPIRY: u32 = 1_830_297_600; // 2028-01-01, as in the ROM
const NOW: u64 = 1_797_000_000;

struct World {
    env: Env,
    gate: GateClient<'static>,
    xlm: token::TokenClient<'static>,
    owner: Address,
    alice: Address,
    console: SigningKey,
}

fn world() -> World {
    let env = Env::default();
    env.mock_all_auths();
    env.ledger().with_mut(|l| {
        l.network_id = Sha256::digest(TESTNET).into();
        l.timestamp = NOW;
    });
    let admin = Address::generate(&env);
    let sac = env.register_stellar_asset_contract_v2(admin);
    let gate = env.register(Gate, (BytesN::from_array(&env, &[0; 32]), sac.address()));
    let owner = Address::generate(&env);
    token::StellarAssetClient::new(&env, &sac.address()).mint(&owner, &(100 * XLM_I));
    World {
        gate: GateClient::new(&env, &gate),
        xlm: token::TokenClient::new(&env, &sac.address()),
        owner,
        alice: Address::generate(&env),
        console: SigningKey::from_bytes(&SEED),
        env,
    }
}

fn encode(key: &SigningKey, name: &str, stroops: u64, nonce: u32, expires: u32) -> Vec<u8> {
    let mut e = Vec::from([1u8, 1, 1]);
    e.extend_from_slice(key.verifying_key().as_bytes());
    e.push(name.len() as u8);
    e.extend_from_slice(name.as_bytes());
    e.push(0);
    e.extend_from_slice(&stroops.to_be_bytes());
    e.extend_from_slice(&nonce.to_be_bytes());
    e.extend_from_slice(&expires.to_be_bytes());
    e
}

/// The console's signature: SEP-53 over domain || network id || encoding.
fn sign(env: &Env, key: &SigningKey, enc: &[u8], passphrase: &str) -> (Bytes, BytesN<64>) {
    let mut m = Vec::from(*b"Stellar Signed Message:\nstar-key:payment-intent:v1\0");
    m.extend_from_slice(&Sha256::digest(passphrase));
    m.extend_from_slice(enc);
    let sig = key.sign(&Sha256::digest(&m));
    (
        Bytes::from_slice(env, enc),
        BytesN::from_array(env, &sig.to_bytes()),
    )
}

fn intent(w: &World, name: &str, stroops: u64, nonce: u32) -> (Bytes, BytesN<64>) {
    let enc = encode(&w.console, name, stroops, nonce, EXPIRY);
    sign(&w.env, &w.console, &enc, TESTNET)
}

fn paired(w: &World) {
    let key = BytesN::from_array(&w.env, w.console.verifying_key().as_bytes());
    w.gate.pair(&w.owner, &key);
    w.gate
        .set_contact(&w.owner, &String::from_str(&w.env, "alice.my"), &w.alice);
}

#[test]
fn pays_a_signed_intent() {
    let w = world();
    paired(&w);
    let (enc, sig) = intent(&w, "alice.my", 205_000_000, 1);
    assert_eq!(w.gate.execute(&w.owner, &enc, &sig, &None), w.alice);
    assert_eq!(w.xlm.balance(&w.alice), 205_000_000);
    assert_eq!(w.xlm.balance(&w.owner), 100 * XLM_I - 205_000_000);
    assert_eq!(w.gate.pairing(&w.owner).unwrap().nonce, 1);
}

#[test]
fn needs_the_owner() {
    let w = world();
    paired(&w);
    let (enc, sig) = intent(&w, "alice.my", XLM, 1);
    w.env.set_auths(&[]);
    assert!(w.gate.try_execute(&w.owner, &enc, &sig, &None).is_err());
    assert_eq!(w.xlm.balance(&w.alice), 0);
}

#[test]
fn refuses_a_replay_and_an_older_nonce() {
    let w = world();
    paired(&w);
    let (enc, sig) = intent(&w, "alice.my", XLM, 5);
    w.gate.execute(&w.owner, &enc, &sig, &None);
    assert_eq!(
        w.gate.try_execute(&w.owner, &enc, &sig, &None),
        Err(Ok(Error::NonceUsed))
    );
    let (enc, sig) = intent(&w, "alice.my", XLM, 4);
    assert_eq!(
        w.gate.try_execute(&w.owner, &enc, &sig, &None),
        Err(Ok(Error::NonceUsed))
    );
    assert_eq!(w.xlm.balance(&w.alice), XLM_I);
}

#[test]
fn pairing_again_restarts_the_nonce() {
    let w = world();
    paired(&w);
    let (enc, sig) = intent(&w, "alice.my", XLM, 1);
    w.gate.execute(&w.owner, &enc, &sig, &None);
    paired(&w);
    assert_eq!(
        w.gate.pairing(&w.owner),
        Some(Pairing {
            key: BytesN::from_array(&w.env, w.console.verifying_key().as_bytes()),
            nonce: 0
        })
    );
    w.gate.execute(&w.owner, &enc, &sig, &None);
    assert_eq!(w.xlm.balance(&w.alice), 2 * XLM_I);
}

#[test]
fn refuses_a_changed_field() {
    let w = world();
    paired(&w);
    let (_, sig) = intent(&w, "alice.my", XLM, 1);
    for other in [
        encode(&w.console, "alice.my", XLM + 1, 1, EXPIRY),
        encode(&w.console, "alice.my", XLM, 2, EXPIRY),
        encode(&w.console, "alice.my", XLM, 1, EXPIRY + 1),
        encode(&w.console, "alicf.my", XLM, 1, EXPIRY),
    ] {
        let enc = Bytes::from_slice(&w.env, &other);
        assert!(w.gate.try_execute(&w.owner, &enc, &sig, &None).is_err());
    }
    assert_eq!(w.xlm.balance(&w.alice), 0);
}

#[test]
fn refuses_an_intent_for_another_network() {
    let w = world();
    paired(&w);
    let enc = encode(&w.console, "alice.my", XLM, 1, EXPIRY);
    let (enc, sig) = sign(
        &w.env,
        &w.console,
        &enc,
        "Public Global Stellar Network ; September 2015",
    );
    assert!(w.gate.try_execute(&w.owner, &enc, &sig, &None).is_err());
}

#[test]
fn refuses_another_console() {
    let w = world();
    paired(&w);
    let stranger = SigningKey::from_bytes(&[9; 32]);
    let enc = encode(&stranger, "alice.my", XLM, 1, EXPIRY);
    let (enc, sig) = sign(&w.env, &stranger, &enc, TESTNET);
    assert_eq!(
        w.gate.try_execute(&w.owner, &enc, &sig, &None),
        Err(Ok(Error::WrongKey))
    );
}

#[test]
fn refuses_before_pairing() {
    let w = world();
    let (enc, sig) = intent(&w, "alice.my", XLM, 1);
    assert_eq!(
        w.gate.try_execute(&w.owner, &enc, &sig, &None),
        Err(Ok(Error::NotPaired))
    );
}

#[test]
fn refuses_an_expired_intent() {
    let w = world();
    paired(&w);
    let enc = encode(&w.console, "alice.my", XLM, 1, NOW as u32);
    let (enc, sig) = sign(&w.env, &w.console, &enc, TESTNET);
    assert_eq!(
        w.gate.try_execute(&w.owner, &enc, &sig, &None),
        Err(Ok(Error::Expired))
    );
}

#[test]
fn refuses_an_unknown_name_and_bad_encodings() {
    let w = world();
    paired(&w);
    let (enc, sig) = intent(&w, "bob.my", XLM, 1);
    assert_eq!(
        w.gate.try_execute(&w.owner, &enc, &sig, &None),
        Err(Ok(Error::UnknownRecipient))
    );
    let (enc, sig) = intent(&w, "alice.my", 0, 1);
    assert_eq!(
        w.gate.try_execute(&w.owner, &enc, &sig, &None),
        Err(Ok(Error::ZeroAmount))
    );
    let mut raw = encode(&w.console, "alice.my", XLM, 1, EXPIRY);
    raw[1] = 2;
    let (enc, sig) = sign(&w.env, &w.console, &raw, TESTNET);
    assert_eq!(
        w.gate.try_execute(&w.owner, &enc, &sig, &None),
        Err(Ok(Error::WrongNetwork))
    );
    raw[1] = 1;
    raw.pop();
    let (enc, sig) = sign(&w.env, &w.console, &raw, TESTNET);
    assert_eq!(
        w.gate.try_execute(&w.owner, &enc, &sig, &None),
        Err(Ok(Error::BadIntent))
    );
}

#[test]
fn public_names_go_to_the_first_claim() {
    let w = world();
    paired(&w);
    let shop = Address::generate(&w.env);
    let name = String::from_str(&w.env, "shop.id");
    w.gate.claim_name(&name, &shop);
    assert_eq!(
        w.gate.try_claim_name(&name, &w.alice),
        Err(Ok(Error::NameTaken))
    );
    assert_eq!(w.gate.resolve(&w.owner, &name), Some(shop.clone()));
    let (enc, sig) = intent(&w, "shop.id", XLM, 1);
    assert_eq!(w.gate.execute(&w.owner, &enc, &sig, &None), shop);
}

#[test]
fn names_must_be_well_formed() {
    let w = world();
    let s = |t: &str| String::from_str(&w.env, t);
    for bad in ["alice.id", ".my", "Alice.my", "al ice.my", "alice"] {
        assert_eq!(
            w.gate.try_set_contact(&w.owner, &s(bad), &w.alice),
            Err(Ok(Error::BadName))
        );
    }
    assert_eq!(
        w.gate.try_claim_name(&s("alice.my"), &w.alice),
        Err(Ok(Error::BadName))
    );
    let long = std::format!("{}.my", "a".repeat(30));
    assert_eq!(
        w.gate.try_set_contact(&w.owner, &s(&long), &w.alice),
        Err(Ok(Error::BadName))
    );
}

#[test]
fn a_first_payment_can_save_the_contact() {
    let w = world();
    let key = BytesN::from_array(&w.env, w.console.verifying_key().as_bytes());
    w.gate.pair(&w.owner, &key);
    let bob = Address::generate(&w.env);
    let (enc, sig) = intent(&w, "bob.my", XLM, 1);
    assert_eq!(w.gate.execute(&w.owner, &enc, &sig, &Some(bob.clone())), bob);
    assert_eq!(w.xlm.balance(&bob), XLM_I);
    assert_eq!(
        w.gate.resolve(&w.owner, &String::from_str(&w.env, "bob.my")),
        Some(bob.clone())
    );
    // A public name cannot be redirected this way.
    let (enc, sig) = intent(&w, "shop.id", XLM, 2);
    assert_eq!(
        w.gate.try_execute(&w.owner, &enc, &sig, &Some(bob)),
        Err(Ok(Error::BadName))
    );
}
