# Porting notes: OpenPLC runtime v4.4.0 to QNX 8.0

Upstream: https://github.com/Autonomy-Logic/openplc-runtime at commit `4bae930` (v4.4.0).
Target: QNX 8.0, aarch64le, QEMU `virt` machine. Toolchain: `qcc`/`q++` from the QNX SDP 8.0.

The runtime core is POSIX C/C++ (pthreads, `SCHED_FIFO`, `clock_nanosleep`, `dlopen`,
`mlockall`, UNIX sockets) and most of it built unchanged. What did not:

| # | Where | What broke on QNX | Change |
|---|---|---|---|
| 1 | `plc_app/utils/utils.c` | `<sys/prctl.h>` and `PR_SET_TIMERSLACK` are Linux-only | behind `#ifdef __linux__` (QNX has no timer slack to reduce) |
| 2 | `plc_app/unix_socket.c` | the control-socket thread asks for `SCHED_OTHER` with priority 0. Linux accepts 0; on QNX the valid range for `SCHED_OTHER` starts at 1, so `pthread_create` fails with `EINVAL` | use `sched_get_priority_min(SCHED_OTHER)`, which is 0 on Linux and so changes nothing there |
| 3 | 5 headers | sockets and marker files hardcoded under `/run/runtime`. QNX has no `/run`, and `/` is usually a read-only boot image | one `OPENPLC_RUN_DIR` in `plc_app/runtime_paths.h`; `/run/runtime` on Linux, `/tmp/runtime` on QNX, overridable with `-DOPENPLC_RUN_DIR=...` |
| 4 | `scripts/Makefile.strucpp` | `-pipe` is rejected by `qcc` for C++; the link line hardcoded `g++` and `-lpthread -lrt` (both in libc on QNX) | `PIPE_FLAG ?= -pipe`, link with `$(CXX)`, `PLC_LDLIBS ?= -lpthread -lrt` |

All four keep the Linux build byte-for-byte the same by default.

## Not a patch, but needed

- **Modbus-TCP.** Upstream's Modbus slave is a Python plugin built on pymodbus. On a QNX target that
  means shipping the CPython stdlib (about 115 MB in the SDP) plus pymodbus. `plugins/modbus_tcp/` is a
  native plugin in plain C instead (one file, no dependencies), loaded through the runtime's existing
  native-plugin ABI (`plugin_types.h`). Reads copy from the process image under `image_lock()`;
  writes go through the runtime's journal, so no network I/O happens while the image is locked.
- **Debugger table.** The STruC++ command-line compiler does not emit `generated_debug.cpp`; the
  OpenPLC editor gets it from the STruC++ JS API. `tools/st2cpp.mjs` calls that API, so a program built
  here has the real debugger and retain tables (checked on the target: `DEBUG:41` reports 1 array of
  6 variables, `DEBUG:44` reads them back, `DEBUG:45` returns the program MD5).
- **Python.** `plc_main` links `libpython3.13` for Python plugins. QNX ships it in the SDP; the demo
  copies only the `.so` to the target. No Python plugin is loaded.

## Changing the program while running

`scripts/load-program.sh` uploads a program `.so` and runs `tools/plc-load.sh` on the target: STOP,
wait for STOPPED, replace `build/libplc_*.so`, START. It is the same sequence the upstream webserver
uses, without Python. The `plc_main` process stays up while the program changes. Plugins
are reloaded on START (upstream behaviour), so a Modbus client is disconnected once and has to
reconnect.

## Out of scope

The upstream Flask webserver and the editor upload path. Programs are compiled on the host
(`scripts/compile-st.sh`, `scripts/build-qnx.sh program`) and copied to the target (`scripts/deploy.sh`).

## Measured on QEMU

QEMU here runs in TCG (software emulation) on a Mac, so timing numbers are not evidence of
anything about QNX. Only the runtime's own counters are reported (`plcctl STATS`).
