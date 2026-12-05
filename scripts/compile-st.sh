#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Compile an IEC 61131-3 ST file into upstream/core/generated with the STruC++
# JS API (tools/st2cpp.mjs). Runs on the build host; needs node >= 20.
# Usage: compile-st.sh examples/blink/blink.st
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VER=0.8.1
SHA=dc964997e2b4c65f00ec0a11f079f073d52099731042646c8730815f0dc98aaf
PKG="$ROOT/.cache/strucpp-$VER"
if [ ! -f "$PKG/package/dist/node/index.js" ]; then
  mkdir -p "$PKG"
  TGZ="$PKG/strucpp-$VER.tgz"
  gh release download "v$VER" -R Autonomy-Logic/STruCpp -p "strucpp-$VER.tgz" -O "$TGZ" --clobber 2>/dev/null \
    || curl -fsSL -o "$TGZ" "https://github.com/Autonomy-Logic/STruCpp/releases/download/v$VER/strucpp-$VER.tgz"
  echo "$SHA  $TGZ" | shasum -a 256 -c -
  tar -xzf "$TGZ" -C "$PKG"
  (cd "$PKG/package" && npm install --omit=dev --ignore-scripts --no-audit --no-fund >/dev/null)
fi
node "$ROOT/tools/st2cpp.mjs" "$PKG/package" "$1" "$ROOT/upstream/core/generated"
