#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Clone the upstream OpenPLC runtime at the pinned commit, apply the QNX patch
# and drop in this repo's native plugins. Result: ./upstream (git-ignored).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
UPSTREAM_URL=https://github.com/Autonomy-Logic/openplc-runtime.git
UPSTREAM_REF=4bae93003c001e04c1116d1149bdfac87add184a # v4.4.0

cd "$ROOT"
if [ ! -d upstream/.git ]; then
  git clone --filter=blob:none "$UPSTREAM_URL" upstream
fi
cd upstream
git checkout -q "$UPSTREAM_REF"
if git apply --check "$ROOT"/patches/*.patch 2>/dev/null; then
  git apply "$ROOT"/patches/*.patch
  echo "patch applied"
else
  git apply --reverse --check "$ROOT"/patches/*.patch && echo "patch already applied"
fi
mkdir -p core/src/drivers/plugins/native/modbus_tcp
cp "$ROOT"/plugins/modbus_tcp/*.c core/src/drivers/plugins/native/modbus_tcp/
echo "upstream ready at $ROOT/upstream"
