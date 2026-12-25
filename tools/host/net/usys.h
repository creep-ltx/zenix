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

#include <stdlib.h>
/* (round 14) ZHOST_TLSPIPE=PROGRAM: a stand-in for tlspipe, started with the three descriptors as tlspipe gets them
 * (the random pool's wait and its message tested on the PC) */
static inline int sys_spawn(const char *path, char *const *argv, const int *stdio)
{
    const char *fake = getenv("ZHOST_TLSPIPE");
    (void)path;
    if (!fake)
        return -1;
    int pid = fork();
    if (pid == 0) {
        int fd[3];
        for (int i = 0; i < 3; i++) fd[i] = dup(stdio[i]);
        for (int i = 0; i < 3; i++) dup2(fd[i], i);
        execv(fake, argv);
        _exit(127);
    }
    return pid;
}

static inline int zconnect_begin(const char *host, int port, int flags, const char **why)
{
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *ai = 0;
    char ps[8];
    (void)flags;
    snprintf(ps, sizeof ps, "%d", port);
    /* (ZHOST_ALL=ADDRESS: every name is there: other sites' names on this PC) */
    if (getaddrinfo(getenv("ZHOST_ALL") ? getenv("ZHOST_ALL") : host, ps, &hints, &ai) != 0 || !ai) {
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
