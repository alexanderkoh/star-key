#!/usr/bin/env bash
# Builds both contracts, deploys the gate to testnet and writes its id where
# the wallet script reads it (pay/src/deployment.json). Rebuild the script after:
#   npm run build --prefix pay Uses (and creates, if missing) the stellar CLI identity
# "starkey-deployer", funded by friendbot.
set -euo pipefail
cd "$(dirname "$0")/.."  # the repository root

stellar keys address starkey-deployer >/dev/null 2>&1 ||
  stellar keys generate starkey-deployer --network testnet --fund

(cd contracts && stellar contract build)
out=contracts/target/wasm32v1-none/release

wallet_wasm=$(stellar contract upload --network testnet --source-account starkey-deployer --wasm $out/passkey_wallet.wasm)
native=$(stellar contract id asset --network testnet --asset native)
gate=$(stellar contract deploy --network testnet --source-account starkey-deployer \
  --wasm $out/star_key_gate.wasm -- --wallet_wasm "$wallet_wasm" --native "$native")

cat > pay/src/deployment.json <<JSON
{
  "network": "testnet",
  "rpcUrl": "https://soroban-testnet.stellar.org",
  "networkPassphrase": "Test SDF Network ; September 2015",
  "gate": "$gate",
  "native": "$native",
  "walletWasm": "$wallet_wasm"
}
JSON
echo "gate: $gate"
