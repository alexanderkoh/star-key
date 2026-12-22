//! A smart wallet whose only signer is a passkey (WebAuthn, secp256r1).
//!
//! The account's signature is the WebAuthn assertion: the authenticator data,
//! the client data JSON and the compact (r || s, low-S) signature. The
//! challenge inside the client data must be the Soroban authorization payload.
#![no_std]

use soroban_sdk::{
    auth::{Context, CustomAccountInterface},
    contract, contracterror, contractimpl, contracttype,
    crypto::Hash,
    symbol_short, Bytes, BytesN, Env, Symbol, Vec,
};

const KEY: Symbol = symbol_short!("pk");

/// What a browser puts before the challenge. The order of these fields is
/// fixed by the WebAuthn spec (5.8.1.1, serialization of client data).
const CLIENT_DATA_PREFIX: &[u8] = b"{\"type\":\"webauthn.get\",\"challenge\":\"";
const B64URL: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

#[contracterror]
#[derive(Copy, Clone, Debug, Eq, PartialEq)]
#[repr(u32)]
pub enum Error {
    NotInitialized = 1,
    ClientDataMismatch = 2,
    AuthenticatorData = 3,
}

#[contracttype]
#[derive(Clone)]
pub struct Signature {
    pub authenticator_data: Bytes,
    pub client_data_json: Bytes,
    pub signature: BytesN<64>,
}

#[contract]
pub struct Wallet;

#[contractimpl]
impl Wallet {
    /// `public_key` is the passkey's uncompressed P-256 point (0x04 || x || y).
    pub fn __constructor(env: Env, public_key: BytesN<65>) {
        env.storage().instance().set(&KEY, &public_key);
    }

    pub fn public_key(env: Env) -> Option<BytesN<65>> {
        env.storage().instance().get(&KEY)
    }
}

/// base64url without padding of 32 bytes: always 43 characters.
fn b64url_32(input: &[u8; 32]) -> [u8; 43] {
    let mut out = [0u8; 43];
    let mut o = 0;
    let mut i = 0;
    while i < 30 {
        let n = (input[i] as u32) << 16 | (input[i + 1] as u32) << 8 | input[i + 2] as u32;
        out[o] = B64URL[(n >> 18 & 63) as usize];
        out[o + 1] = B64URL[(n >> 12 & 63) as usize];
        out[o + 2] = B64URL[(n >> 6 & 63) as usize];
        out[o + 3] = B64URL[(n & 63) as usize];
        i += 3;
        o += 4;
    }
    let n = (input[30] as u32) << 16 | (input[31] as u32) << 8;
    out[40] = B64URL[(n >> 18 & 63) as usize];
    out[41] = B64URL[(n >> 12 & 63) as usize];
    out[42] = B64URL[(n >> 6 & 63) as usize];
    out
}

#[contractimpl]
impl CustomAccountInterface for Wallet {
    type Signature = Signature;
    type Error = Error;

    #[allow(non_snake_case)]
    fn __check_auth(
        env: Env,
        signature_payload: Hash<32>,
        signature: Signature,
        _auth_contexts: Vec<Context>,
    ) -> Result<(), Error> {
        let public_key: BytesN<65> = env
            .storage()
            .instance()
            .get(&KEY)
            .ok_or(Error::NotInitialized)?;

        // The client data must open with the assertion type and this payload
        // as the challenge, closed by its quote.
        let mut expected = [0u8; CLIENT_DATA_PREFIX.len() + 44];
        expected[..CLIENT_DATA_PREFIX.len()].copy_from_slice(CLIENT_DATA_PREFIX);
        expected[CLIENT_DATA_PREFIX.len()..CLIENT_DATA_PREFIX.len() + 43]
            .copy_from_slice(&b64url_32(&signature_payload.to_array()));
        expected[CLIENT_DATA_PREFIX.len() + 43] = b'"';
        let json = &signature.client_data_json;
        if json.len() < expected.len() as u32
            || json.slice(..expected.len() as u32) != Bytes::from_slice(&env, &expected)
        {
            return Err(Error::ClientDataMismatch);
        }

        // rpIdHash (32) || flags (1) || counter (4); the user must be present.
        let auth_data = &signature.authenticator_data;
        if auth_data.len() < 37 || auth_data.get_unchecked(32) & 0x01 == 0 {
            return Err(Error::AuthenticatorData);
        }

        let mut signed = auth_data.clone();
        signed.extend_from_array(&env.crypto().sha256(json).to_array());
        let digest = env.crypto().sha256(&signed);
        // Panics (and so fails the authorization) on a bad signature.
        env.crypto()
            .secp256r1_verify(&public_key, &digest, &signature.signature);
        Ok(())
    }
}

#[cfg(test)]
mod test;
