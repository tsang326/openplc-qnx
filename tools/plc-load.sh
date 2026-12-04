#!/bin/sh
# Swap the running PLC program without restarting the runtime process.
# Runs ON THE TARGET, from the runtime directory. Same sequence the upstream
# webserver uses (STOP, wait until stopped, replace build/libplc_*.so, START),
# without needing the Python webserver.
# Usage: plc-load.sh <new-program.so>
set -e
NEW=$1
[ -f "$NEW" ] || { echo "usage: $0 <new-program.so>"; exit 2; }
cd "$(dirname "$0")"

wait_for() { # wait_for STATE max_tenths
    i=0
    while [ $i -lt "$2" ]; do
        s=$(./plcctl STATUS)
        [ "$s" = "STATUS:$1" ] && return 0
        sleep 0.1; i=$((i + 1))
    done
    echo "timeout waiting for $1 (last: $s)"; return 1
}

t0=$(date +%s)
./plcctl STOP
wait_for STOPPED 300
mkdir -p old
for f in build/libplc_*.so; do [ -f "$f" ] && mv "$f" old/; done
mv "$NEW" "build/libplc_$(date +%s).so"
./plcctl START
wait_for RUNNING 300
echo "program swapped in $(( $(date +%s) - t0 )) s; md5: $(./plcctl 'DEBUG:45 00 00')"
