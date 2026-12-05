#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Download the third-party ST programs listed in programs/third-party.txt into
# programs/third-party/<name>.st, each at its pinned commit, and check that the
# file's git blob hash is the one listed. Nothing is edited.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEST="$ROOT/programs/third-party"
mkdir -p "$DEST"
grep -v '^#' "$ROOT/programs/third-party.txt" | while IFS='|' read -r name repo file commit blob lic; do
  [ -n "$name" ] || continue
  out="$DEST/$name.st"
  curl -fsSL -o "$out" "https://raw.githubusercontent.com/$repo/$commit/$file"
  got=$(git hash-object "$out")
  if [ "$got" != "$blob" ]; then echo "$name: blob $got, expected $blob" >&2; exit 1; fi
  echo "$name  $repo@${commit:0:7}  $lic"
done
