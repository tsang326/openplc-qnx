#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Build several ST programs into out/aarch64le/programs/<name>.so.
# Usage: build-programs.sh name=file.st [name=file.st ...]
# ST -> C++ runs on the host (node); the C++ build runs in the container that
# has the QNX SDP (QNX_CONTAINER, default qnx-build, ~/qnx mounted at /home/dev).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CT=${QNX_CONTAINER:-qnx-build}
CROOT=${QNX_CONTAINER_ROOT:-/home/dev/work/openplc-qnx}
mkdir -p "$ROOT/out/aarch64le/programs"
for pair in "$@"; do
  name=${pair%%=*}; st=${pair#*=}
  "$ROOT/scripts/compile-st.sh" "$st" >/dev/null
  docker exec "$CT" bash -lc "source ~/qnx800/qnxsdp-env.sh >/dev/null && cd $CROOT/upstream && \
    make -s -f scripts/Makefile.strucpp CXX='q++ -Vgcc_ntoaarch64le -D_QNX_SOURCE' CC='qcc -Vgcc_ntoaarch64le -D_QNX_SOURCE' PLC_LDLIBS= PIPE_FLAG= >/dev/null && \
    cp build/new_libplc.so $CROOT/out/aarch64le/programs/$name.so"
  echo "$name: $(grep -o '"[0-9a-f]\{32\}"' "$ROOT/upstream/core/generated/defines.h" | tr -d '"')"
done
