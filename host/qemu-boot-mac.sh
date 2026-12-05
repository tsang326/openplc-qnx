#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Boot a QNX 8.0 aarch64le image made by `mkqnximage --type=qemu --arch=aarch64le`
# on a Mac with QEMU (TCG: software emulation). Usage: qemu-boot-mac.sh <image-dir>
# Forwards: host 2222 -> ssh, host 5020 -> Modbus 502.
set -euo pipefail
cd "${1:?image directory (the one mkqnximage ran in)}"
pkill -f "qemu-system-aarch64 -name qnx-openplc" 2>/dev/null || true
qemu-system-aarch64 -name qnx-openplc -machine virt -accel tcg,thread=multi -cpu cortex-a57 -smp 2 -m 1G \
  -drive file=output/disk-qemu.vmdk,if=none,id=drv0 -device virtio-blk-device,drive=drv0 \
  -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22,hostfwd=tcp:127.0.0.1:5020-:502 \
  -device virtio-net-device,netdev=net0 \
  -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-device,rng=rng0 \
  -kernel output/ifs.bin -display none -serial file:output/qemu.out -monitor none >output/qemu.err 2>&1 &
for i in $(seq 1 120); do
  grep -q "Startup complete" output/qemu.out 2>/dev/null && { echo "booted"; exit 0; }
  sleep 1
done
echo "boot timeout"; tail -5 output/qemu.out; exit 1
