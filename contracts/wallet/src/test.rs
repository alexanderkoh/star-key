extern crate std;

use p256::ecdsa::{signature::hazmat::PrehashSigner, Signature as P256Sig, SigningKey};
use sha2::{Digest, Sha256};
use soroban_sdk::{testutils::BytesN as _, vec, Bytes, BytesN, Env, IntoVal};
use std::{format, string::String, vec::Vec};

use crate::{b64url_32, Error, Signature, Wallet};

fn b64(payload: &[u8; 32]) -> String {
    String::from_utf8(b64url_32(payload).to_vec()).unwrap()
}

/// What an authenticator returns for `challenge`, signed by `key`.
fn assertion(env: &Env, key: &SigningKey, client_data: &str, flags: u8) -> Signature {
    let mut auth_data = Vec::from([7u8; 32]);
    auth_data.push(flags);
    auth_data.extend_from_slice(&[0, 0, 0, 1]);
    let mut signed = auth_data.clone();
    signed.extend_from_slice(&Sha256::digest(client_data.as_bytes()));
    let sig: P256Sig = key.sign_prehash(&Sha256::digest(&signed)).unwrap();
    let sig = sig.normalize_s().unwrap_or(sig);
    Signature {
        authenticator_data: Bytes::from_slice(env, &auth_data),
        client_data_json: Bytes::from_slice(env, client_data.as_bytes()),
        signature: BytesN::from_array(env, &sig.to_bytes().into()),
    }
}

fn client_data(payload: &[u8; 32]) -> String {
    format!(
        "{{\"type\":\"webauthn.get\",\"challenge\":\"{}\",\"origin\":\"http://localhost:5173\",\"crossOrigin\":false}}",
        b64(payload)
    )
}

fn setup() -> (Env, soroban_sdk::Address, SigningKey) {
    let env = Env::default();
    let key = SigningKey::from_slice(&[0x42; 32]).unwrap();
    let point = key.verifying_key().to_encoded_point(false);
    let pk = BytesN::<65>::from_array(&env, point.as_bytes().try_into().unwrap());
    let wallet = env.register(Wallet, (pk,));
    (env, wallet, key)
}

fn check(
    env: &Env,
    wallet: &soroban_sdk::Address,
    payload: &BytesN<32>,
    sig: Signature,
) -> Result<(), Result<Error, soroban_sdk::InvokeError>> {
    env.try_invoke_contract_check_auth::<Error>(wallet, payload, sig.into_val(env), &vec![env])
}

#[test]
fn base64url_matches_known_values() {
    assert_eq!(b64(&[0u8; 32]), "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA");
    assert_eq!(b64(&[0xff; 32]), "__________________________________________8");
    let mut seq = [0u8; 32];
    for (i, b) in seq.iter_mut().enumerate() {
        *b = i as u8;
    }
    assert_eq!(b64(&seq), "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8");
}

#[test]
fn accepts_a_valid_assertion() {
    let (env, wallet, key) = setup();
    let payload = BytesN::<32>::random(&env);
    let sig = assertion(&env, &key, &client_data(&payload.to_array()), 0x05);
    assert_eq!(check(&env, &wallet, &payload, sig), Ok(()));
}

#[test]
fn rejects_another_challenge() {
    let (env, wallet, key) = setup();
    let payload = BytesN::<32>::random(&env);
    let other = BytesN::<32>::random(&env);
    let sig = assertion(&env, &key, &client_data(&other.to_array()), 0x05);
    assert_eq!(
        check(&env, &wallet, &payload, sig),
        Err(Ok(Error::ClientDataMismatch))
    );
}

#[test]
fn rejects_a_registration_ceremony() {
    let (env, wallet, key) = setup();
    let payload = BytesN::<32>::random(&env);
    let json = client_data(&payload.to_array()).replace("webauthn.get", "webauthn.create");
    let sig = assertion(&env, &key, &json, 0x05);
    assert_eq!(
        check(&env, &wallet, &payload, sig),
        Err(Ok(Error::ClientDataMismatch))
    );
}

#[test]
fn rejects_without_user_presence() {
    let (env, wallet, key) = setup();
    let payload = BytesN::<32>::random(&env);
    let sig = assertion(&env, &key, &client_data(&payload.to_array()), 0x00);
    assert_eq!(
        check(&env, &wallet, &payload, sig),
        Err(Ok(Error::AuthenticatorData))
    );
}

#[test]
fn rejects_another_key() {
    let (env, wallet, _) = setup();
    let stranger = SigningKey::from_slice(&[0x43; 32]).unwrap();
    let payload = BytesN::<32>::random(&env);
    let sig = assertion(&env, &stranger, &client_data(&payload.to_array()), 0x05);
    assert!(check(&env, &wallet, &payload, sig).is_err());
}
