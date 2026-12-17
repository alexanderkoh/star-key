#!/usr/bin/env bash
# Downloads a libretro core for headless emulation (Apple Silicon).
#   tools/emulator/fetch_core.sh            # mGBA, the primary emulator
#   tools/emulator/fetch_core.sh sameboy    # SameBoy, the independent cross-check
# The buildbot serves only "latest", so the hash is reported, not enforced.
set -euo pipefail
name="${1:-mgba}"
case "$name" in
  mgba)    known="54ae92e80b012013f6d777fb3158b9f925be22c97896049b8549614d7514f505" ;;
  sameboy) known="" ;;
  *) echo "usage: $0 [mgba|sameboy]" >&2; exit 2 ;;
esac
dest="$(cd "$(dirname "$0")" && pwd)/cores"
mkdir -p "$dest"
tmp="$(mktemp -d)"
curl -fsSL -o "$tmp/core.zip" "https://buildbot.libretro.com/nightly/apple/osx/arm64/latest/${name}_libretro.dylib.zip"
unzip -o -q "$tmp/core.zip" -d "$tmp"
mv "$tmp/${name}_libretro.dylib" "$dest/"
rm -rf "$tmp"
got="$(shasum -a 256 "$dest/${name}_libretro.dylib" | cut -d' ' -f1)"
echo "installed $dest/${name}_libretro.dylib (sha256 $got)"
[ -z "$known" ] || [ "$got" = "$known" ] || echo "note: hash differs from the one last verified ($known)"
