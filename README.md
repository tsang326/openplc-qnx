# OpenPLC runtime on QNX 8.0

A port of the [OpenPLC runtime](https://github.com/Autonomy-Logic/openplc-runtime) (v4.4.0) to QNX 8.0,
with a native Modbus-TCP plugin. IEC 61131-3 Structured Text programs are compiled with
[STruC++](https://github.com/Autonomy-Logic/STruCpp), cross-built with the QNX toolchain and run by
the OpenPLC scan engine on QNX.

Work in progress for the QNX Global Hackathon 2026. Porting details: [docs/PORTING.md](docs/PORTING.md).

## Layout

| Path | What |
|---|---|
| `patches/` | changes to upstream, applied by `scripts/fetch-upstream.sh` |
| `plugins/modbus_tcp/` | native Modbus-TCP slave plugin (C, no dependencies) |
| `tools/st2cpp.mjs` | ST → C++ plus the debugger table, through the STruC++ API |
| `tools/plcctl.c` | small client for the runtime's control socket (`STATUS`, `STATS`, `DEBUG:..`) |
| `tools/mbcheck.py` | Modbus client check run from the host (pymodbus) |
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

## Licence

GPL-3.0, the same as the upstream runtime. See [LICENSE](LICENSE).
