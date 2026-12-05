#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Swap the PLC program on a running target: upload a program .so and run
# tools/plc-load.sh there (STOP, replace, START; the runtime process stays up).
# Usage: load-program.sh out/aarch64le/build/libplc_program.so
set -euo pipefail
SSH=${QNX_SSH:-"ssh -p 2222 root@127.0.0.1"}
DIR=${QNX_DIR:-/data/opl}
$SSH "cat > /tmp/new_program.so" < "$1"
$SSH "cd $DIR && ./plc-load.sh /tmp/new_program.so"
