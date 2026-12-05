# Porting notes: OpenPLC runtime v4.4.0 to QNX 8.0

Upstream: https://github.com/Autonomy-Logic/openplc-runtime at commit `4bae930` (v4.4.0).
Target: QNX 8.0, aarch64le, QEMU `virt` machine. Toolchain: `qcc`/`q++` from the QNX SDP 8.0.

## Prior work

Zen-cronic ported the same runtime core to QNX 8.0 first: issue
[openplc-runtime#287](https://github.com/Autonomy-Logic/openplc-runtime/issues/287) and PR
[#288](https://github.com/Autonomy-Logic/openplc-runtime/pull/288), and build files in
[qnx-ports/build-files#357](https://github.com/qnx-ports/build-files/pull/357), all opened on
2026-12-03. Their three source changes (the `prctl` guard, the `SCHED_OTHER` priority, a
configurable run directory) are the same as rows 1–3 below. Their issue and PRs were opened on
2026-12-03; this repository's first commit is dated 2026-12-04. For getting the core port upstream,
#288 and #357 are the place. #357 also shows a program swapped by hand in one running `plc_main`.
This repository adds what is around the core: the native Modbus plugin, slog2 logging, the debugger
table, a `plc-load.sh` script for the swap, and [programs from other projects](PROGRAMS.md) run
unchanged.

## What did not build

The runtime core is POSIX C/C++ (pthreads, `SCHED_FIFO`, `clock_nanosleep`, `dlopen`,
`mlockall`, UNIX sockets) and most of it built unchanged. What did not:

| # | Where | What broke on QNX | Change |
|---|---|---|---|
| 1 | `plc_app/utils/utils.c` | `<sys/prctl.h>` and `PR_SET_TIMERSLACK` are Linux-only | behind `#ifdef __linux__` (QNX has no timer slack to reduce) |
| 2 | `plc_app/unix_socket.c` | the worker thread that carries out a START or STOP asks for `SCHED_OTHER` with priority 0. Linux accepts 0; on QNX the valid range for `SCHED_OTHER` starts at 1, so `pthread_create` fails with `EINVAL` and the state change does not happen | use `sched_get_priority_min(SCHED_OTHER)`, which is 0 on Linux and so changes nothing there |
| 3 | 5 headers | sockets and marker files hardcoded under `/run/runtime`. QNX has no `/run`, and `/` is usually a read-only boot image | one `OPENPLC_RUN_DIR` in `plc_app/runtime_paths.h`; `/run/runtime` on Linux, `/tmp/runtime` on QNX, overridable with `-DOPENPLC_RUN_DIR=...` |
| 4 | `scripts/Makefile.strucpp` | `-pipe` is rejected by `qcc` for C++; the link line hardcoded `g++` and `-lpthread -lrt` (both in libc on QNX) | `PIPE_FLAG ?= -pipe`, link with `$(CXX)`, `PLC_LDLIBS ?= -lpthread -lrt` |

On Linux all four resolve to the values upstream already used, so the Linux build is unchanged.

`patches/0001-…` holds those four. `patches/0002-…` is about logging, and is the one change made
for QNX rather than to get it building:

| # | Where | What | Change |
|---|---|---|---|
| 5 | `plc_app/utils/log.c`, `CMakeLists.txt` | The runtime sends its log to a UNIX socket that the webserver listens on. With no webserver, the log went nowhere but stdout (`--print-logs`), and the reconnect loop logged "Log socket connection failed" every second. | On QNX every message also goes to **slog2**, the system logger (`slog2info -b openplc_runtime`), linked with `-lslog2`. The reconnect failure is reported once, then again only after a reconnect (on Linux too: this part is not QNX-specific). |

## Not a patch, but needed

- **Modbus-TCP.** Upstream's Modbus slave is a Python plugin built on pymodbus. On a QNX target that
  means shipping the CPython standard library plus pymodbus. `plugins/modbus_tcp/` is a native
  plugin in plain C instead (one file, no dependencies), loaded through the runtime's existing
  native-plugin ABI (`plugin_types.h`). Reads copy from the process image under `image_lock()`;
  writes go through the runtime's journal, so no network I/O happens while the image is locked.
  It serves the part of upstream's address map that covers `%QX`, `%IX`, `%IW`, `%QW` and `%MW`
  (holding registers 1024–2047), with function codes 1–6, 15 and 16. `%MD`/`%ML` and the other
  function codes are not served.
- **Simulated inputs.** With `simulate_inputs=1` (`conf/modbus_tcp-sim.conf`, off by default) the
  plugin also lets a client write `%IX` (coils from 20000) and `%IW` (holding registers from
  20000), and logs a warning at start. This is how [the programs](PROGRAMS.md) were checked with no
  I/O hardware. It is for simulation only, never for production or safety use: it lets anyone who
  can reach the port set what the program reads as its sensors.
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

## No timing figures

Everything here ran on QNX 8.0 in QEMU with TCG (software emulation) on a Mac. Timing measured that
way says nothing about QNX on real hardware, so this repository gives none, and makes no comparison
with Linux. `plcctl STATS` shows the runtime's own counters if you want to look on your target.
