/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/browser-host-test.sh: what zenith-web's http: fetcher (ports/netsurf/zenix/fetch_http.c) takes from Zenix's
 * user/usys.h and user/socket.h, made of the PC's own calls, so that the headless front end with JavaScript talks
 * plain HTTP to the test's local server (docs/d82-browser.md section 17). No TLS here: sys_spawn (tlspipe) fails. */
#pragma once
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define ZC_NONBLOCK 2
#define ZHOST_NET 1                     /* (D117: fetch_http.c looks names up through zconnect_begin here) */

static inline int sys_spawn(const char *path, char *const *argv, const int *stdio)
{
    (void)path; (void)argv; (void)stdio;
    return -1;
}

static inline int zconnect_begin(const char *host, int port, int flags, const char **why)
{
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *ai = 0;
    char ps[8];
    (void)flags;
    snprintf(ps, sizeof ps, "%d", port);
    if (getaddrinfo(host, ps, &hints, &ai) != 0 || !ai) {
        *why = "no such host";
        return -1;
    }
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        freeaddrinfo(ai);
        *why = "no socket";
        return -1;
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    int r = connect(fd, ai->ai_addr, ai->ai_addrlen);
    freeaddrinfo(ai);
    if (r < 0 && errno != EINPROGRESS) {
        close(fd);
        *why = "connection refused";
        return -1;
    }
    return fd;
}

static inline int zconnect_end(int fd, int ms, const char **why)
{
    struct pollfd p = { .fd = fd, .events = POLLOUT };
    if (poll(&p, 1, ms) <= 0)
        return 0;
    int err = 0;
    socklen_t l = sizeof err;
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &l);
    if (err) {
        close(fd);
        *why = "connection refused";
        return -1;
    }
    return 1;
}
