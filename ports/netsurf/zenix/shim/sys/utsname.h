/* SPDX-License-Identifier: GPL-2.0-only */
/* POSIX's uname, which Zenix's C library has not: NetSurf's user agent names the system with it ("Zenix", zsys.c;
 * upstream's own stand-in would say "windows") */
#pragma once
struct utsname {
    char sysname[65], nodename[65], release[65], version[65], machine[65];
};
int uname(struct utsname *buf);
