# OpenPLC runtime on QNX 8.0

Seven of twelve PLC programs that other people wrote for [OpenPLC](https://github.com/Autonomy-Logic/openplc-runtime)
and published on GitHub load and scan on QNX 8.0 without editing a line (two of the seven are empty
starter templates); three of them had every output checked. This is a port of the OpenPLC runtime (v4.4.0) to QNX 8.0 with
a native Modbus-TCP plugin. IEC 61131-3 Structured Text programs are compiled with
[STruC++](https://github.com/Autonomy-Logic/STruCpp), cross-built with the QNX toolchain and run by
the OpenPLC scan engine on QNX.

Built and tested on QNX 8.0, aarch64le, QEMU `virt` machine, with `qcc` from the QNX SDP 8.0.

- **[Programs from other projects](docs/PROGRAMS.md)**: 12 programs from other people's repositories
  with a licence file were tried. 7 run on QNX unchanged, and 3 of those had their outputs checked against their
  source. For the 5 that fail, the table gives the reason.
- **[Porting notes](docs/PORTING.md)**: what had to change and why.
- **[Running it in QEMU](docs/QEMU.md)**: image, boot, deploy.
- **[Codelab: port a Linux C daemon to QNX 8.0](codelab/README.md)**: the porting problems met here, on a 120-line daemon you fix step by step.
- **Prior work.** Zen-cronic ported the runtime core to QNX 8.0 first
  ([openplc-runtime#287](https://github.com/Autonomy-Logic/openplc-runtime/issues/287),
  [#288](https://github.com/Autonomy-Logic/openplc-runtime/pull/288),
  [qnx-ports/build-files#357](https://github.com/qnx-ports/build-files/pull/357), opened 2026-12-03).
  Their three source changes are the same as three of the four changes in patch 0001 here. Their
  issue and PRs were opened on 2026-12-03; this repository's first commit is dated 2026-12-04. Details in
  [PORTING.md](docs/PORTING.md#prior-work).

Made for the QNX Global Hackathon 2026. The code, tests, documentation, Devpost text, images and video were written by an AI coding assistant (Claude) at the author's direction; the author chose or approved the project, its scope and its limits.

## Layout

| Path | What |
|---|---|
| `patches/` | changes to upstream, applied by `scripts/fetch-upstream.sh` |
| `plugins/modbus_tcp/` | native Modbus-TCP slave plugin (C, no dependencies) |
| `tools/st2cpp.mjs` | ST → C++ plus the debugger table, through the STruC++ API |
| `tools/plcctl.c` | small client for the runtime's control socket (`STATUS`, `STATS`, `DEBUG:..`) |
| `tools/plc-load.sh` | runs on the target: swaps the program while the runtime keeps running |
| `tools/mbcheck.py` | Modbus client check run from the host (pymodbus) |
| `tools/iocheck.py` | drives a program's inputs over Modbus and checks its outputs |
| `programs/third-party.txt` | the third-party programs, pinned by commit (not copied here) |
| `host/` | Dockerfile for the SDP tools on a Mac, QEMU boot script |
| `examples/blink/` | sample program: TON toggles `%QX0.0` every 500 ms, scan counter in `%QW0` |

## Build

You need the QNX SDP 8.0 (not included: QNX files are not redistributed here), node ≥ 20 and git.

```sh
scripts/fetch-upstream.sh                     # upstream at the pinned commit + patches
scripts/compile-st.sh examples/blink/blink.st # ST -> upstream/core/generated
source ~/qnx800/qnxsdp-env.sh
scripts/build-qnx.sh program                  # out/aarch64le/
scripts/deploy.sh                             # copy to the target over SSH and start
python tools/mbcheck.py                       # watch coil 0 toggle from the host
scripts/load-program.sh <program.so>          # swap the program while the runtime keeps running
```

To try the third-party programs, see [docs/PROGRAMS.md](docs/PROGRAMS.md#checking-a-programs-io).

## Limits

- **Simulation only; not for production or safety use.** This is a hackathon port, tested only on
  QEMU.
- **The runtime runs as root** on the target. Dropping privileges was not attempted.
- **Modbus has no authentication**, as the protocol has none: anyone who can reach port 502 can
  write the outputs. With `simulate_inputs=1` they can also set the inputs. Keep the port on an
  isolated network.
- **A program swap disconnects Modbus clients once.** Plugins restart on START, as upstream does,
  so a client has to reconnect.
- **No webserver and no editor upload.** Programs are compiled on a host and copied to the target.
- **No timing figures.** QEMU with software emulation says nothing about QNX timing, so none are
  given.

## Licence

GPL-3.0, the same as the upstream runtime. See [LICENSE](LICENSE).
