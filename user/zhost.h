/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "libz.h"
/* the machine's name (hostname, uname -n): $HOSTNAME (login sets it from /etc/hostname), else /etc/hostname's first
 * line, else "zenix"; B holds 64 bytes for it */
static inline const char *zhostname(char *b)
{
    const char *u = getenv("HOSTNAME");
    if (u && *u) return u;
    int fd = sys_open("/etc/hostname", O_RDONLY), n = fd >= 0 ? sys_read(fd, b, 63) : -1;
    if (fd >= 0) sys_close(fd);
    b[n > 0 ? n : 0] = 0;
    char *e = strchr(b, '\n');
    if (e) *e = 0;
    return b[0] ? b : "zenix";
}
