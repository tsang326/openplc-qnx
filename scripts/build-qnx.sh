#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Cross-build everything for QNX 8.0 aarch64. Run inside a shell where the QNX
# SDP environment is sourced (qnxsdp-env.sh). Needs ./upstream (fetch-upstream.sh)
# and, for a PLC program, core/generated/ filled by tools/st2cpp.mjs.
#   build-qnx.sh            runtime + plugin + plcctl
#   build-qnx.sh program    also the PLC program .so from core/generated
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
: "${QNX_TARGET:?source qnxsdp-env.sh first}"
ARCH=${ARCH:-aarch64le}
CC="qcc -Vgcc_nto$ARCH -D_QNX_SOURCE"
CXX="q++ -Vgcc_nto$ARCH -D_QNX_SOURCE"
OUT="$ROOT/out/$ARCH"
mkdir -p "$OUT/obj" "$OUT/build/plugins"
cd "$ROOT/upstream"

# 1. plc_main: the source list comes from upstream's own CMakeLists.txt
PYINC=$QNX_TARGET/usr/include/python3.13
INC="-I core/src -I core/src/plc_app -I core/src/plc_app/include -I core/src/plc_app/utils -I core/src/lib -I core/src/drivers -I $PYINC"
SRCS=$(sed -n '/add_executable(plc_main/,/^)/p' core/src/CMakeLists.txt | grep -oE 'core/src/[^ ]+\.(c|cpp)')
for s in $SRCS; do
  o="$OUT/obj/$(basename "$s").o"
  case $s in
    *.cpp) $CXX -std=c++17 -c -O2 -fPIC -Wall $INC "$s" -o "$o" ;;
    *)     $CC  -std=gnu11 -c -O2 -fPIC -Wall $INC "$s" -o "$o" ;;
  esac
done
$CXX -o "$OUT/plc_main" "$OUT"/obj/*.o -Wl,-E -L"$QNX_TARGET/$ARCH/usr/lib" -lpython3.13 -lsocket -lslog2 -lm
echo "built $OUT/plc_main"

# 2. native Modbus-TCP plugin
P=core/src/drivers/plugins/native
$CC -std=gnu11 -O2 -fPIC -shared -Wall -Wextra -I core/src -I core/src/lib -I core/src/drivers \
  $P/modbus_tcp/modbus_tcp_plugin.c $P/plugin_logger.c -o "$OUT/build/plugins/libmodbus_tcp_plugin.so" -lsocket
echo "built $OUT/build/plugins/libmodbus_tcp_plugin.so"

# 3. plcctl
$CC -O2 -Wall "$ROOT/tools/plcctl.c" -o "$OUT/plcctl" -lsocket
echo "built $OUT/plcctl"

# 4. optional: the PLC program, with upstream's own Makefile
if [ "${1:-}" = program ]; then
  make -f scripts/Makefile.strucpp CXX="$CXX" CC="$CC" PLC_LDLIBS= PIPE_FLAG=
  cp build/new_libplc.so "$OUT/build/libplc_program.so"
  echo "built $OUT/build/libplc_program.so"
fi
