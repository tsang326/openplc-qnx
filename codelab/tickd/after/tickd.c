// SPDX-License-Identifier: GPL-3.0-only
/*
 * tickd: a small Linux daemon, as Linux daemons are usually written.
 * A real-time thread counts 10 ms ticks; a control thread answers on a UNIX
 * socket in /run/tickd. `tickd` runs the daemon, `tickd status` asks it.
 * This is the starting point of the codelab: it builds and runs on Linux.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <stdarg.h>
#include <syslog.h>
#ifdef __QNXNTO__
#include <sys/slog2.h>
#endif
#include <time.h>
#include <unistd.h>

#ifndef RUN_DIR
#ifdef __QNXNTO__
#define RUN_DIR "/tmp/tickd" /* / is a read-only image on QNX; there is no /run */
#else
#define RUN_DIR "/run/tickd"
#endif
#endif
#define SOCK_PATH RUN_DIR "/tickd.sock"
#define PERIOD_NS 10000000L

static volatile sig_atomic_t running = 1;
static volatile unsigned long ticks;

#ifdef __QNXNTO__
/* QNX: log to slog2, the system logger; read it with: slog2info -b tickd */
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
static void log_open(void) { openlog("tickd", LOG_PID | LOG_PERROR, LOG_DAEMON); }

static void logmsg(int prio, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsyslog(prio, fmt, ap);
    va_end(ap);
}
#endif

static void on_signal(int sig) { (void)sig; running = 0; }

static void *ticker(void *arg)
{
    (void)arg;
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    while (running) {
        next.tv_nsec += PERIOD_NS;
        if (next.tv_nsec >= 1000000000L) { next.tv_nsec -= 1000000000L; next.tv_sec++; }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
        ticks++;
    }
    return NULL;
}

static void *control(void *arg)
{
    (void)arg;
    int srv = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    strncpy(a.sun_path, SOCK_PATH, sizeof a.sun_path - 1);
    unlink(SOCK_PATH);
    if (bind(srv, (struct sockaddr *)&a, sizeof a) != 0 || listen(srv, 4) != 0) {
        logmsg(LOG_ERR, "control socket %s: %s", SOCK_PATH, strerror(errno));
        running = 0;
        return NULL;
    }
    while (running) {
        int c = accept(srv, NULL, NULL);
        if (c < 0) continue;
        char msg[64];
        int n = snprintf(msg, sizeof msg, "ticks %lu\n", ticks);
        if (write(c, msg, (size_t)n) < 0) { /* client went away */ }
        close(c);
    }
    close(srv);
    return NULL;
}

static int start_thread(pthread_t *t, void *(*fn)(void *), int policy, int prio)
{
    pthread_attr_t at;
    struct sched_param sp = {.sched_priority = prio};
    pthread_attr_init(&at);
    pthread_attr_setinheritsched(&at, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&at, policy);
    pthread_attr_setschedparam(&at, &sp);
    int rc = pthread_create(t, &at, fn, NULL);
    pthread_attr_destroy(&at);
    return rc;
}

static int status(void)
{
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    strncpy(a.sun_path, SOCK_PATH, sizeof a.sun_path - 1);
    if (connect(s, (struct sockaddr *)&a, sizeof a) != 0) { perror(SOCK_PATH); return 1; }
    char buf[64];
    ssize_t n = read(s, buf, sizeof buf - 1);
    if (n > 0) { buf[n] = 0; fputs(buf, stdout); }
    close(s);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "status") == 0)
        return status();

    log_open();
#ifdef __linux__
    prctl(PR_SET_TIMERSLACK, 1); /* tighter timer wake-ups on Linux */
#endif
    if (mkdir(RUN_DIR, 0755) != 0 && errno != EEXIST) {
        logmsg(LOG_ERR, "mkdir %s: %s", RUN_DIR, strerror(errno));
        return 1;
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    pthread_t rt, ctl;
    int rc = start_thread(&rt, ticker, SCHED_FIFO, 50);
    if (rc) { logmsg(LOG_ERR, "ticker thread: %s", strerror(rc)); return 1; }
    rc = start_thread(&ctl, control, SCHED_OTHER, sched_get_priority_min(SCHED_OTHER));
    if (rc) { logmsg(LOG_ERR, "control thread: %s", strerror(rc)); return 1; }

    logmsg(LOG_INFO, "started, socket %s", SOCK_PATH);
    while (running) sleep(1);
    logmsg(LOG_INFO, "stopping after %lu ticks", ticks);
    return 0;
}
