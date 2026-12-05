# Running it on QNX 8.0 in QEMU

Everything in this repository was built and tested this way: QNX 8.0, aarch64le, the QEMU `virt`
machine, on a Mac. No QNX files are included here; you need your own QNX SDP 8.0 (the free
non-commercial licence from myQNX works).

## 1. A Linux host for the SDP

The SDP's tools run on x86_64 Linux. On a Mac, `host/docker/` builds a small Ubuntu container
for them, sharing one folder (`~/qnx`, mounted at `/home/dev`):

```sh
host/docker/run.sh                     # builds the image once, starts container qnx-build
docker exec -it qnx-build bash -l
# inside: install the SDP 8.0 with the QNX Software Center into ~/qnx800, then
source ~/qnx800/qnxsdp-env.sh
```

On a Linux machine, install the SDP directly and skip the container.

## 2. A target image

`mkqnximage` comes with the SDP. In an empty folder (inside `~/qnx` if you use the container):

```sh
ssh-keygen -t ed25519 -f ~/.ssh/qnxvm -N ''
mkqnximage --type=qemu --arch=aarch64le --hostname=qnxplc --ssh-ident=$HOME/.ssh/qnxvm.pub
```

This writes `output/ifs.bin` (the boot image) and `output/disk-qemu.vmdk` (the disk, with a
writable `/data`).

## 3. Boot it

On Linux, `mkqnximage --run` boots it. On a Mac, run QEMU on the Mac itself (Homebrew `qemu`):

```sh
host/qemu-boot-mac.sh <image folder>
```

It uses TCG, QEMU's software emulation, and forwards host port 2222 to the target's SSH and host
port 5020 to the target's Modbus port 502. Because it is emulated, timing on this setup says nothing
about QNX on hardware; this repository gives no timing figures for that reason.

## 4. Deploy and run

```sh
export QNX_SSH="ssh -i ~/.ssh/qnxvm -p 2222 root@127.0.0.1"
scripts/fetch-upstream.sh
scripts/compile-st.sh examples/blink/blink.st
scripts/build-qnx.sh program                 # in the SDP environment
PY_LIB=$QNX_TARGET/aarch64le/usr/lib/libpython3.13.so.1.0 scripts/deploy.sh   # PY_LIB first time only
python tools/mbcheck.py                      # from the Mac: coil 0 toggles
```

`plc_main` links `libpython3.13` (upstream uses it for Python plugins; none is loaded here), and the
image has no Python, so the first deploy copies that one library to `/data/opl/lib`.

On the target:

```sh
cd /data/opl
./plcctl STATUS                  # STATUS:RUNNING
./plcctl STATS
slog2info -b openplc_runtime     # the runtime's log, in the QNX system logger
```
