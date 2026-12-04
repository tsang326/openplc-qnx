// SPDX-License-Identifier: GPL-3.0-only
// plcctl: send one command line to the OpenPLC runtime's UNIX control socket
// and print the reply. Usage: plcctl [-s socket] COMMAND   (e.g. STATUS, STATS, DEBUG:41)
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    const char *path = "/tmp/runtime/plc_runtime.socket";
    int i = 1;
    if (argc > 2 && strcmp(argv[1], "-s") == 0)
    {
        path = argv[2];
        i = 3;
    }
    if (i >= argc)
    {
        fprintf(stderr, "usage: %s [-s socket] COMMAND\n", argv[0]);
        return 2;
    }
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un sa = {0};
    sa.sun_family = AF_UNIX;
    strncpy(sa.sun_path, path, sizeof sa.sun_path - 1);
    if (fd < 0 || connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0)
    {
        perror(path);
        return 1;
    }
    char line[512];
    snprintf(line, sizeof line, "%s\n", argv[i]);
    if (write(fd, line, strlen(line)) < 0)
    {
        perror("write");
        return 1;
    }
    char buf[4096];
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0)
    {
        fwrite(buf, 1, (size_t)n, stdout);
        if (memchr(buf, '\n', (size_t)n))
            break;
    }
    close(fd);
    return 0;
}
