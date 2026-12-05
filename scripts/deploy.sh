#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copy the build to a QNX target over SSH and (re)start the runtime there.
# Env: QNX_SSH (default "ssh -p 2222 root@127.0.0.1"), QNX_DIR (default /data/opl),
#      PY_LIB: path to the target's libpython3.13.so.1.0 if it is not on the image,
#      MODBUS_CONF: plugin config to install (default conf/modbus_tcp.conf).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/out/${ARCH:-aarch64le}"
SSH=${QNX_SSH:-"ssh -p 2222 root@127.0.0.1"}
DIR=${QNX_DIR:-/data/opl}
put() { $SSH "cat > '$DIR/$2'" < "$1"; }

$SSH "slay -f plc_main 2>/dev/null; sleep 2; mkdir -p $DIR/build/plugins $DIR/conf $DIR/lib"
put "$OUT/plc_main" plc_main
put "$OUT/plcctl" plcctl
put "$ROOT/tools/plc-load.sh" plc-load.sh
put "$OUT/build/plugins/libmodbus_tcp_plugin.so" build/plugins/libmodbus_tcp_plugin.so
[ -f "$OUT/build/libplc_program.so" ] && put "$OUT/build/libplc_program.so" build/libplc_program.so
[ -n "${PY_LIB:-}" ] && put "$PY_LIB" lib/libpython3.13.so.1.0
put "${MODBUS_CONF:-$ROOT/conf/modbus_tcp.conf}" conf/modbus_tcp.conf
put "$ROOT/conf/plugins.conf" plugins.conf
put "$ROOT/conf/plugins.conf" plugins_default.conf
$SSH "cd $DIR && chmod +x plc_main plcctl plc-load.sh && for f in build/libplc_*.so; do [ \"\$f\" = build/libplc_program.so ] || mv \"\$f\" /tmp/; done; \\
  (LD_LIBRARY_PATH=$DIR/lib nohup ./plc_main --print-logs > plc.log 2>&1 &); sleep 4; ./plcctl STATUS"
