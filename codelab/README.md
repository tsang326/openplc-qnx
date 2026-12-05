# Codelab: port a Linux C daemon to QNX 8.0

You will take a small daemon written the usual Linux way, build it with the QNX toolchain, and fix
what breaks, one error at a time, until it runs on QNX 8.0 and logs to the QNX system logger. Every
QNX error and output below was produced by doing exactly these steps on QNX 8.0 (aarch64le, QEMU).

The four problems are the same ones met when porting the OpenPLC runtime to QNX. They were first
reported there by Zen-cronic ([openplc-runtime#287](https://github.com/Autonomy-Logic/openplc-runtime/issues/287),
[#288](https://github.com/Autonomy-Logic/openplc-runtime/pull/288), opened 2026-12-03); this
repository's first commit is dated 2026-12-04. They are common in Linux daemons, which is why they are worth learning on a small one.

**You need:** the QNX SDP 8.0 (free non-commercial licence), a QNX 8.0 target you can SSH into as
root (a QEMU image is enough: [docs/QEMU.md](../docs/QEMU.md)), and this folder. Time: about 30
minutes.

## The daemon

[`tickd/tickd.c`](tickd/tickd.c) is about 120 lines:

- a real-time thread (`SCHED_FIFO`, priority 50) that counts 10 ms ticks with `clock_nanosleep`;
- a control thread (`SCHED_OTHER`) that answers `ticks N` on a UNIX socket in `/run/tickd`;
- `prctl(PR_SET_TIMERSLACK)` for tighter wake-ups, and `syslog` for messages;
- `tickd` runs the daemon, `tickd status` asks it for the count.

On Linux, as root:

```console
$ make
cc -O2 -Wall -o tickd tickd.c -lpthread -lrt
$ ./tickd &
tickd[15]: started, socket /run/tickd/tickd.sock
$ ./tickd status
ticks 204
```

Now take it to QNX. Copy `tickd/` somewhere you can edit it, and keep a shell where the SDP
environment is loaded (`source ~/qnx800/qnxsdp-env.sh`). The examples use the 64-bit Arm target;
for x86_64 use `-Vgcc_ntox86_64`.

## Step 1: build it unchanged

```console
$ make CC="qcc -Vgcc_ntoaarch64le"
tickd.c:16:10: fatal error: sys/prctl.h: No such file or directory
```

`prctl()` is a Linux system call; QNX has no `<sys/prctl.h>`. Look at what the call is for before
removing it. Here it sets the *timer slack*, the amount by which Linux may delay a timer wake-up to
batch it with others. QNX has no timer slack to reduce, so the call has nothing to do there. Keep it
for Linux and compile it out elsewhere:

```c
#ifdef __linux__
#include <sys/prctl.h>
#endif
...
#ifdef __linux__
    prctl(PR_SET_TIMERSLACK, 1); /* tighter timer wake-ups on Linux */
#endif
```

Guard on `__linux__` (what the call needs), not on `__QNXNTO__`: the code then also builds on any
other system without `prctl`.

## Step 2: the libraries

```console
$ make CC="qcc -Vgcc_ntoaarch64le"
qcc -Vgcc_ntoaarch64le -O2 -Wall -o tickd tickd.c -lpthread -lrt
.../aarch64-unknown-nto-qnx8.0.0-ld: cannot find -lpthread: No such file or directory
.../aarch64-unknown-nto-qnx8.0.0-ld: cannot find -lrt: No such file or directory
```

On QNX, POSIX threads, `clock_nanosleep` and the rest of what Linux keeps in `libpthread` and `librt`
are in `libc`, which is always linked. There is nothing to add. Drop them and try again:

```console
$ make CC="qcc -Vgcc_ntoaarch64le" LDLIBS=
tickd.c:(.text+0x4c): undefined reference to `socket'
tickd.c:(.text+0x94): undefined reference to `bind'
...
```

The opposite case: the BSD socket API is in its own library on QNX, `libsocket`.

```console
$ make CC="qcc -Vgcc_ntoaarch64le" LDLIBS=-lsocket
qcc -Vgcc_ntoaarch64le -O2 -Wall -o tickd tickd.c -lsocket
```

It builds. In a real project, set these per target in the build system rather than on the command
line, e.g. `LDLIBS ?= -lpthread -lrt` on Linux and `-lsocket` on QNX, so the Linux build stays as it
was.

## Step 3: where it may write

Copy `tickd` to the target and run it:

```console
# ./tickd
tickd[671764-1]: mkdir /run/tickd: Function not implemented
# ls -ld /run
ls: /run: No such file or directory
# mount
ifs on / type ifs
/dev/hd0t179 on /data type qnx6
...
```

QNX has no `/run`, and `/` here is the boot image (IFS), which is read-only: creating a directory
in it fails. The QNX convention for runtime files is a writable place such as `/tmp` or a data
partition. Make the location a build setting, with a default per system:

```c
#ifndef RUN_DIR
#ifdef __QNXNTO__
#define RUN_DIR "/tmp/tickd" /* / is a read-only image on QNX; there is no /run */
#else
#define RUN_DIR "/run/tickd"
#endif
#endif
```

Because of the `#ifndef`, a system integrator can still choose with `-DRUN_DIR=...`. If the path is
used in several files, put it in one header.

## Step 4: thread priorities

Rebuild, copy, run:

```console
# ./tickd
tickd[770068-1]: control thread: Invalid argument
```

The real-time thread started; the control thread did not. It asks for `SCHED_OTHER` with priority 0,
a common Linux idiom. On QNX, priority 0 is reserved for the idle thread and the lowest usable
priority is 1 (QNX 8.0 *Getting Started*,
[Prioritization](https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.getting_started/topic/s1_procs_Prioritization.html);
*Programmer's Guide*,
[Priority range](https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/overview_Priority_range.html)),
so `pthread_create` returns `EINVAL`. Ask the target what it allows; [`tickd/prio.c`](tickd/prio.c)
prints it:

```console
# ./prio
SCHED_OTHER 1..253
SCHED_FIFO  1..253
SCHED_RR    1..253
```

This was printed by a root process; unprivileged threads get a smaller range (1 to 63 by default,
per the Programmer's Guide). Don't hard-code a number; ask for the lowest the policy allows:

```c
rc = start_thread(&ctl, control, SCHED_OTHER, sched_get_priority_min(SCHED_OTHER));
```

The call returns the right value on each system, so the Linux build behaves as before.

```console
# ./tickd &
tickd[925717-1]: started, socket /tmp/tickd/tickd.sock
# ./tickd status
ticks 207
```

The daemon runs.

## Step 5: logging the QNX way

Where did the `syslog` messages go? Ask the QNX system logger, slog2:

```console
# slog2info -b tickd
... tickd.925717   slog*   0  <30>Dec 05 12:19:22 tickd[925717-1]: started, socket /tmp/tickd/tickd.sock
```

On QNX 8 the `syslog()` call already lands in slog2, as raw syslog lines in a buffer named `slog`.
To use slog2 properly (your own buffer set, real severities, text without the syslog header) log to
it directly. Register a buffer set once at start-up and write with `slog2c()`:

```c
#ifdef __QNXNTO__
#include <sys/slog2.h>
static slog2_buffer_t slog;

static void log_open(void)
{
    slog2_buffer_set_config_t cfg = {0};
    cfg.num_buffers = 1;
    cfg.buffer_set_name = "tickd";
    cfg.verbosity_level = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "main";
    cfg.buffer_config[0].num_pages = 4;
    if (slog2_register(&cfg, &slog, 0) != 0)
        perror("slog2_register");
}

static void logmsg(int prio, const char *fmt, ...)
{
    char text[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    slog2c(slog, 0, prio == LOG_ERR ? SLOG2_ERROR : SLOG2_INFO, text);
    fprintf(stderr, "tickd: %s\n", text);
}
#else
/* Linux: the same two functions over openlog()/vsyslog() */
#endif
```

Replace `openlog(...)` with `log_open()` and each `syslog(` with `logmsg(`, and link `libslog2`:

```console
$ make CC="qcc -Vgcc_ntoaarch64le" LDLIBS="-lsocket -lslog2"
```

```console
# slog2info -b tickd
Dec 05 12:19:50.262   tickd.1069077   main*   0  started, socket /tmp/tickd/tickd.sock
Dec 05 12:19:52.334   tickd.1069077   main    0  stopping after 207 ticks
```

`slog2info -b <name>` shows one buffer set; this is how you find your daemon's lines.

## What you changed

The finished file is [`tickd/after/tickd.c`](tickd/after/tickd.c); `diff -u tickd/tickd.c
tickd/after/tickd.c` shows every change. It still builds on Linux with the original Makefile.

| Linux habit | On QNX 8.0 | Portable fix |
|---|---|---|
| `prctl()`, `<sys/prctl.h>` | does not exist | guard with `#ifdef __linux__`; check what the call was for |
| `-lpthread -lrt` | in libc; the linker does not find them | link flags per target |
| sockets in libc | in `libsocket` | `-lsocket` on QNX |
| `/run/<name>` | no `/run`; `/` is a read-only image | a configurable directory, `/tmp` or a data partition on QNX |
| `SCHED_OTHER` priority 0 | valid range starts at 1 | `sched_get_priority_min(policy)` |
| `syslog` | works, lands in slog2 as raw lines | slog2 directly: `slog2_register`, `slog2c`, `slog2info` |

When you port a bigger project, these are the first things to look for: `grep -rn "prctl\|/run/\|sched_priority = 0\|-lrt"`
finds most of them before the first build.
