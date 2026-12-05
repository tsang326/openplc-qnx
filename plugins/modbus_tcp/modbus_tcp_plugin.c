// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file modbus_tcp_plugin.c
 * @brief Native Modbus-TCP slave plugin for the OpenPLC runtime.
 *
 * Written for the QNX 8.0 port, where the upstream Python modbus_slave plugin
 * (pymodbus) would need the full CPython stdlib on the target. This plugin is
 * plain POSIX C with no dependency beyond libc/libsocket, so it builds the same
 * way on Linux and QNX.
 *
 * Address map (the %QX/%IX/%IW/%QW/%MW part of the upstream Python plugin's map):
 *   coils             FC 1, 5, 15  0..         -> %QX  (bool_output)
 *   discrete inputs   FC 2         0..         -> %IX  (bool_input)
 *   input registers   FC 4         0..         -> %IW  (int_input)
 *   holding registers FC 3, 6, 16  0..1023     -> %QW  (int_output)
 *                                  1024..2047  -> %MW  (int_memory)
 *
 * Simulation only (simulate_inputs=1 in the config, off by default): a client
 * can also write the inputs, which the Modbus standard has no function for:
 *   coils             FC 1, 5, 15  20000..     -> %IX  (bool_input)
 *   holding registers FC 3, 6, 16  20000..     -> %IW  (int_input)
 * This is for driving a program on a bench with no I/O hardware. It lets any
 * client on the network set what the program reads as its sensors: never turn
 * it on for production or safety use.
 *
 * Reads copy from the image under image_lock(); writes go through the
 * runtime's journal (applied at the start of the next scan), so no request
 * ever holds the image lock while doing network I/O.
 *
 * Config file (optional, key=value per line): port=502, max_clients=4,
 * simulate_inputs=0
 */

#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../../../lib/plc_image_types.h"
#include "../../../plugin_types.h"
#include "../plugin_logger.h"

#define MB_MAX_CLIENTS 8
#define MB_ADU_MAX 260
#define MB_POLL_MS 200

/* journal_buffer_type_t values, see plugin_types.h */
#define J_BOOL_INPUT 0
#define J_BOOL_OUTPUT 1
#define J_INT_INPUT 5
#define J_INT_OUTPUT 6
#define J_INT_MEMORY 7

#define MW_BASE 1024  /* holding register where %MW starts, as upstream */
#define SIM_BASE 20000 /* coil / holding register where simulated inputs start */

enum
{
    EX_ILLEGAL_FUNCTION = 0x01,
    EX_ILLEGAL_ADDRESS = 0x02,
    EX_ILLEGAL_VALUE = 0x03,
};

typedef struct
{
    int fd;
    uint8_t buf[MB_ADU_MAX];
    size_t have;
} mb_client_t;

static plugin_runtime_args_t g_args; /* copied by value: the runtime frees args after init */
static plugin_logger_t g_log;
static int g_initialized;
static int g_port = 502;
static int g_max_clients = 4;
static int g_simulate_inputs;

static pthread_t g_thread;
static int g_thread_started;
static atomic_int g_stop;
static int g_listen_fd = -1;
static mb_client_t g_clients[MB_MAX_CLIENTS];

/* statistics, read by get_stats() without locking */
static atomic_ulong st_requests;
static atomic_ulong st_exceptions;
static atomic_ulong st_connections;
static atomic_int st_clients;

static void load_config(const char *path)
{
    if (!path || !path[0])
        return;
    FILE *f = fopen(path, "r");
    if (!f)
    {
        plugin_logger_warn(&g_log, "config %s not readable (%s), using defaults", path,
                           strerror(errno));
        return;
    }
    char line[128];
    while (fgets(line, sizeof line, f))
    {
        int v;
        if (sscanf(line, " port = %d", &v) == 1 && v > 0 && v < 65536)
            g_port = v;
        else if (sscanf(line, " max_clients = %d", &v) == 1 && v > 0 && v <= MB_MAX_CLIENTS)
            g_max_clients = v;
        else if (sscanf(line, " simulate_inputs = %d", &v) == 1)
            g_simulate_inputs = (v != 0);
    }
    fclose(f);
}

static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static inline void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

/* Number of bits / words addressable. buffer_size is the smallest image table,
 * so it is a safe bound for every table (see plugin_types.h). */
static int bit_limit(void) { return g_args.buffer_size * 8; }
static int word_limit(void) { return g_args.buffer_size; }
static int qw_limit(void) { return word_limit() < MW_BASE ? word_limit() : MW_BASE; }

/* Which table a coil range [addr, addr+qty) falls in. 0 if the whole range is
 * inside one segment, else -1 (a request never spans two segments). */
static int coil_segment(int addr, int qty, IEC_BOOL *(**table)[8], int *jtype, int *first)
{
    if (addr + qty <= bit_limit())
    {
        *table = g_args.bool_output;
        *jtype = J_BOOL_OUTPUT;
        *first = addr;
        return 0;
    }
    if (g_simulate_inputs && addr >= SIM_BASE && addr - SIM_BASE + qty <= bit_limit())
    {
        *table = g_args.bool_input;
        *jtype = J_BOOL_INPUT;
        *first = addr - SIM_BASE;
        return 0;
    }
    return -1;
}

/* The same for a holding register range. */
static int holding_segment(int addr, int qty, IEC_UINT ***table, int *jtype, int *first)
{
    if (addr + qty <= qw_limit())
    {
        *table = g_args.int_output;
        *jtype = J_INT_OUTPUT;
        *first = addr;
    }
    else if (addr >= MW_BASE && addr - MW_BASE + qty <= word_limit() &&
             addr - MW_BASE + qty <= MW_BASE)
    {
        *table = g_args.int_memory;
        *jtype = J_INT_MEMORY;
        *first = addr - MW_BASE;
    }
    else if (g_simulate_inputs && addr >= SIM_BASE && addr - SIM_BASE + qty <= word_limit())
    {
        *table = g_args.int_input;
        *jtype = J_INT_INPUT;
        *first = addr - SIM_BASE;
    }
    else
        return -1;
    return 0;
}

static int exception_pdu(uint8_t *pdu, uint8_t fc, uint8_t code)
{
    pdu[0] = fc | 0x80;
    pdu[1] = code;
    atomic_fetch_add(&st_exceptions, 1);
    return 2;
}

/* FC 1 (coils) and FC 2 (discrete inputs). */
static int read_bits(uint8_t *pdu, int len)
{
    uint8_t fc = pdu[0];
    if (len != 5)
        return exception_pdu(pdu, fc, EX_ILLEGAL_VALUE);
    int addr = rd16(pdu + 1), qty = rd16(pdu + 3);
    if (qty < 1 || qty > 2000)
        return exception_pdu(pdu, fc, EX_ILLEGAL_VALUE);
    IEC_BOOL *(*table)[8] = g_args.bool_input;
    int jtype, first = addr;
    if (fc == 0x01 ? coil_segment(addr, qty, &table, &jtype, &first) != 0
                   : addr + qty > bit_limit())
        return exception_pdu(pdu, fc, EX_ILLEGAL_ADDRESS);

    int nbytes = (qty + 7) / 8;
    memset(pdu + 2, 0, (size_t)nbytes);
    g_args.image_lock();
    for (int i = 0; i < qty; i++)
    {
        int a = first + i;
        IEC_BOOL *p = table ? table[a / 8][a % 8] : NULL;
        if (p && *p)
            pdu[2 + i / 8] |= (uint8_t)(1u << (i % 8));
    }
    g_args.image_unlock();
    pdu[1] = (uint8_t)nbytes;
    return 2 + nbytes;
}

/* FC 3 (holding registers) and FC 4 (input registers). */
static int read_words(uint8_t *pdu, int len)
{
    uint8_t fc = pdu[0];
    if (len != 5)
        return exception_pdu(pdu, fc, EX_ILLEGAL_VALUE);
    int addr = rd16(pdu + 1), qty = rd16(pdu + 3);
    if (qty < 1 || qty > 125)
        return exception_pdu(pdu, fc, EX_ILLEGAL_VALUE);
    IEC_UINT **table = g_args.int_input;
    int jtype, first = addr;
    if (fc == 0x03 ? holding_segment(addr, qty, &table, &jtype, &first) != 0
                   : addr + qty > word_limit())
        return exception_pdu(pdu, fc, EX_ILLEGAL_ADDRESS);

    g_args.image_lock();
    for (int i = 0; i < qty; i++)
    {
        IEC_UINT *p = table ? table[first + i] : NULL;
        wr16(pdu + 2 + 2 * i, p ? *p : 0);
    }
    g_args.image_unlock();
    pdu[1] = (uint8_t)(2 * qty);
    return 2 + 2 * qty;
}

static int write_single_coil(uint8_t *pdu, int len)
{
    if (len != 5)
        return exception_pdu(pdu, 0x05, EX_ILLEGAL_VALUE);
    int addr = rd16(pdu + 1), val = rd16(pdu + 3);
    if (val != 0xFF00 && val != 0x0000)
        return exception_pdu(pdu, 0x05, EX_ILLEGAL_VALUE);
    IEC_BOOL *(*table)[8];
    int jtype, first;
    if (coil_segment(addr, 1, &table, &jtype, &first) != 0)
        return exception_pdu(pdu, 0x05, EX_ILLEGAL_ADDRESS);
    g_args.journal_write_bool(jtype, first / 8, first % 8, val == 0xFF00);
    return 5; /* echo */
}

static int write_single_reg(uint8_t *pdu, int len)
{
    if (len != 5)
        return exception_pdu(pdu, 0x06, EX_ILLEGAL_VALUE);
    int addr = rd16(pdu + 1);
    IEC_UINT **table;
    int jtype, first;
    if (holding_segment(addr, 1, &table, &jtype, &first) != 0)
        return exception_pdu(pdu, 0x06, EX_ILLEGAL_ADDRESS);
    g_args.journal_write_int(jtype, first, rd16(pdu + 3));
    return 5; /* echo */
}

static int write_multi_coils(uint8_t *pdu, int len)
{
    if (len < 6)
        return exception_pdu(pdu, 0x0F, EX_ILLEGAL_VALUE);
    int addr = rd16(pdu + 1), qty = rd16(pdu + 3), nbytes = pdu[5];
    if (qty < 1 || qty > 1968 || nbytes != (qty + 7) / 8 || len != 6 + nbytes)
        return exception_pdu(pdu, 0x0F, EX_ILLEGAL_VALUE);
    IEC_BOOL *(*table)[8];
    int jtype, first;
    if (coil_segment(addr, qty, &table, &jtype, &first) != 0)
        return exception_pdu(pdu, 0x0F, EX_ILLEGAL_ADDRESS);
    for (int i = 0; i < qty; i++)
    {
        int a = first + i;
        int bit = (pdu[6 + i / 8] >> (i % 8)) & 1;
        g_args.journal_write_bool(jtype, a / 8, a % 8, bit);
    }
    return 5; /* fc, addr, qty */
}

static int write_multi_regs(uint8_t *pdu, int len)
{
    if (len < 6)
        return exception_pdu(pdu, 0x10, EX_ILLEGAL_VALUE);
    int addr = rd16(pdu + 1), qty = rd16(pdu + 3), nbytes = pdu[5];
    if (qty < 1 || qty > 123 || nbytes != 2 * qty || len != 6 + nbytes)
        return exception_pdu(pdu, 0x10, EX_ILLEGAL_VALUE);
    IEC_UINT **table;
    int jtype, first;
    if (holding_segment(addr, qty, &table, &jtype, &first) != 0)
        return exception_pdu(pdu, 0x10, EX_ILLEGAL_ADDRESS);
    for (int i = 0; i < qty; i++)
        g_args.journal_write_int(jtype, first + i, rd16(pdu + 6 + 2 * i));
    return 5;
}

/* Handles one PDU in place; returns the response PDU length. */
static int handle_pdu(uint8_t *pdu, int len)
{
    atomic_fetch_add(&st_requests, 1);
    if (len < 1)
        return 0;
    switch (pdu[0])
    {
    case 0x01:
    case 0x02: return read_bits(pdu, len);
    case 0x03:
    case 0x04: return read_words(pdu, len);
    case 0x05: return write_single_coil(pdu, len);
    case 0x06: return write_single_reg(pdu, len);
    case 0x0F: return write_multi_coils(pdu, len);
    case 0x10: return write_multi_regs(pdu, len);
    default: return exception_pdu(pdu, pdu[0], EX_ILLEGAL_FUNCTION);
    }
}

static void close_client(mb_client_t *c)
{
    if (c->fd >= 0)
    {
        close(c->fd);
        c->fd = -1;
        c->have = 0;
        atomic_fetch_sub(&st_clients, 1);
    }
}

static int send_all(int fd, const uint8_t *p, size_t n)
{
    while (n > 0)
    {
        ssize_t w = send(fd, p, n, 0);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return -1;
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

/* Reads what is available and serves every complete ADU in the buffer. */
static void service_client(mb_client_t *c)
{
    ssize_t r = recv(c->fd, c->buf + c->have, sizeof c->buf - c->have, 0);
    if (r <= 0)
    {
        if (r < 0 && errno == EINTR)
            return;
        close_client(c);
        return;
    }
    c->have += (size_t)r;

    while (c->have >= 7)
    {
        uint16_t proto = rd16(c->buf + 2), mlen = rd16(c->buf + 4);
        if (proto != 0 || mlen < 2 || mlen > MB_ADU_MAX - 6)
        {
            plugin_logger_warn(&g_log, "bad MBAP header (proto=%u len=%u), dropping client", proto,
                               mlen);
            close_client(c);
            return;
        }
        size_t adu_len = 6u + mlen;
        if (c->have < adu_len)
            return;

        uint8_t out[MB_ADU_MAX];
        memcpy(out, c->buf, 7); /* transaction id, protocol, unit id */
        memcpy(out + 7, c->buf + 7, adu_len - 7);
        int plen = handle_pdu(out + 7, (int)(adu_len - 7));
        wr16(out + 4, (uint16_t)(plen + 1));
        if (send_all(c->fd, out, 7u + (size_t)plen) != 0)
        {
            close_client(c);
            return;
        }
        memmove(c->buf, c->buf + adu_len, c->have - adu_len);
        c->have -= adu_len;
    }
}

static void accept_client(void)
{
    int fd = accept(g_listen_fd, NULL, NULL);
    if (fd < 0)
        return;
    for (int i = 0; i < g_max_clients; i++)
    {
        if (g_clients[i].fd < 0)
        {
            int one = 1;
            setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
            g_clients[i].fd = fd;
            g_clients[i].have = 0;
            atomic_fetch_add(&st_clients, 1);
            atomic_fetch_add(&st_connections, 1);
            return;
        }
    }
    plugin_logger_warn(&g_log, "client limit (%d) reached, refusing connection", g_max_clients);
    close(fd);
}

static void *server_thread(void *unused)
{
    (void)unused;
    struct pollfd pfd[1 + MB_MAX_CLIENTS];
    while (!atomic_load(&g_stop))
    {
        int n = 0;
        pfd[n++] = (struct pollfd){.fd = g_listen_fd, .events = POLLIN};
        int map[MB_MAX_CLIENTS];
        for (int i = 0; i < g_max_clients; i++)
        {
            if (g_clients[i].fd >= 0)
            {
                map[n - 1] = i;
                pfd[n++] = (struct pollfd){.fd = g_clients[i].fd, .events = POLLIN};
            }
        }
        int rc = poll(pfd, (nfds_t)n, MB_POLL_MS);
        if (rc <= 0)
            continue;
        if (pfd[0].revents & POLLIN)
            accept_client();
        for (int k = 1; k < n; k++)
            if (pfd[k].revents & (POLLIN | POLLHUP | POLLERR))
                service_client(&g_clients[map[k - 1]]);
    }
    return NULL;
}

static int open_listener(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa = {0};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = htons((uint16_t)g_port);
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(fd, 4) != 0)
    {
        int e = errno;
        close(fd);
        errno = e;
        return -1;
    }
    return fd;
}

/* ---- plugin ABI --------------------------------------------------------- */

int init(void *args)
{
    plugin_logger_init(&g_log, "MODBUS_TCP", args);
    if (!args)
        return -1;
    memcpy(&g_args, args, sizeof g_args);
    if (!g_args.image_lock || !g_args.image_unlock || !g_args.journal_write_bool ||
        !g_args.journal_write_int)
    {
        plugin_logger_error(&g_log, "runtime did not provide image/journal functions");
        return -1;
    }
    g_port = 502;
    g_max_clients = 4;
    g_simulate_inputs = 0;
    load_config(g_args.plugin_specific_config_file_path);
    for (int i = 0; i < MB_MAX_CLIENTS; i++)
        g_clients[i].fd = -1;
    g_initialized = 1;
    plugin_logger_info(&g_log, "initialised: port %d, %d clients, %d bits / %d words addressable",
                       g_port, g_max_clients, bit_limit(), word_limit());
    if (g_simulate_inputs)
        plugin_logger_warn(&g_log,
                           "simulate_inputs=1: clients can write %%IX (coils %d..) and %%IW "
                           "(holding registers %d..). Simulation only; not for production or "
                           "safety use.",
                           SIM_BASE, SIM_BASE);
    return 0;
}

int start_loop(void)
{
    if (!g_initialized)
        return -1;
    if (g_thread_started)
        return 0;
    g_listen_fd = open_listener();
    if (g_listen_fd < 0)
    {
        plugin_logger_error(&g_log, "cannot listen on port %d: %s", g_port, strerror(errno));
        return -1;
    }
    atomic_store(&g_stop, 0);
    if (pthread_create(&g_thread, NULL, server_thread, NULL) != 0)
    {
        plugin_logger_error(&g_log, "cannot start server thread");
        close(g_listen_fd);
        g_listen_fd = -1;
        return -1;
    }
    g_thread_started = 1;
    plugin_logger_info(&g_log, "listening on 0.0.0.0:%d", g_port);
    return 0;
}

void stop_loop(void)
{
    if (!g_thread_started)
        return;
    atomic_store(&g_stop, 1);
    pthread_join(g_thread, NULL);
    g_thread_started = 0;
    for (int i = 0; i < MB_MAX_CLIENTS; i++)
        close_client(&g_clients[i]);
    close(g_listen_fd);
    g_listen_fd = -1;
    plugin_logger_info(&g_log, "stopped");
}

void cleanup(void)
{
    stop_loop();
    g_initialized = 0;
}

int get_stats(char *out, size_t out_size)
{
    snprintf(out, out_size,
             "{\"requests\":%lu,\"exceptions\":%lu,\"connections\":%lu,\"clients\":%d}",
             atomic_load(&st_requests), atomic_load(&st_exceptions),
             atomic_load(&st_connections), atomic_load(&st_clients));
    return 0;
}
