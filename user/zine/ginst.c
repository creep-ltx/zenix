/* SPDX-License-Identifier: GPL-2.0-only */
/* An installer script at work (DESIGN D57, docs/d57-zine-guest.md 26.2). `zine install` sets ZINE_INSTALL=FILE for the
 * interpreter it starts, and the commands that one starts have it too. While FILE is there:
 *  - nothing is written, made, renamed or deleted outside the prefix (SYS:, ENV:, Work:) and T:, wherever ".." or a link
 *    leads: a guard against a script's mistake, not against a program that means harm;
 *  - what is done is appended to FILE, a line each, for the prefix tool to list what this install put where:
 *    "+ PATH" made where nothing was, "= PATH" one that was there written over or deleted, "> OLD<TAB>NEW" renamed,
 *    "* PATH" a new folder that something else fills (unlha), "# rc N" the end of a program. */
#include "guest.h"

#define PMAX 256
const char *gx_prefix(void);            /* gdos.c */
const char *gx_tdir(void);

static const char *file(void)           /* 0: no install going on (FILE gone: it is over, a program it started is not) */
{
    static const char *f;
    static u8 asked;
    struct ustat st;
    if (!asked)
        asked = 1, f = getenv("ZINE_INSTALL");
    return f && *f && sys_lstat(f, &st) >= 0 ? f : 0;
}
static int under(const char *p, const char *top)
{
    u32 n = strlen(top);
    return !strncmp(p, top, n) && (!p[n] || p[n] == '/');
}
static const char *const part[] = { "/SYS", "/ENV", "/Work", "" };
/* where p really is: its folder resolved, its last part as it is (whole: resolved too, as an open follows it); then its
 * name as the prefix has it (a home or a Work: that is a link) in out. 0 inside the prefix, 1 in T:, -1 elsewhere, 2: its
 * folder is not there (the call itself will say so) */
static int place(const char *p, int whole, char *out)
{
    char d[PMAX], r[PMAX], top[PMAX], real[PMAX];
    const char *s = strrchr(p, '/'), *b = s ? s + 1 : p;
    u32 n = s ? (u32)(s - p) : 0;
    if (n >= sizeof d)
        return -1;
    memcpy(d, p, n), d[n] = 0;
    if (!strcmp(b, "..") || !strcmp(b, ".") || !*b)
        b = "", snprintf(d, sizeof d, "%s", p);
    if (zrealpath(d[0] ? d : s ? "/" : ".", r, sizeof r) < 0)
        return 2;
    if (*b) {
        if (strlen(r) + strlen(b) + 2 > sizeof r)
            return -1;
        if (strcmp(r, "/"))
            strcat(r, "/");
        strcat(r, b);
    }
    if (whole && zrealpath(r, d, sizeof d) >= 0)
        strcpy(r, d);
    for (u32 i = 0; i < sizeof part / sizeof part[0]; i++) {
        snprintf(top, sizeof top, "%s%s", gx_prefix(), part[i]);
        if (zrealpath(top, real, sizeof real) >= 0 && under(r, real))
            return (u32)snprintf(out, PMAX, "%s%s", top, r + strlen(real)) < PMAX ? 0 : -1;
    }
    return zrealpath(gx_tdir(), real, sizeof real) >= 0 && under(r, real) ? 1 : -1;
}
int gx_inst_ro(const char *p)
{
    char o[PMAX];
    return file() && strncmp(p, "/dev/", 5) && place(p, 1, o) < 0;
}
/* -EACCES: a write to p is refused while an installer runs. whole: p is opened (a link followed) */
int gx_inst_out(const char *p, int whole)
{
    char o[PMAX];
    if (!file() || !strcmp(p, "/dev/null"))
        return 0;
    for (const u8 *c = (const u8 *)p; *c; c++)
        if (*c < 32 || *c == 127)
            return -EACCES;             /* (a name that would forge a line of the list) */
    if (place(p, whole, o) >= 0)
        return 0;
    gx_say("%s: not written: an installer writes only in ZINE's own folders (SYS:, Work:, ENV:, T:)", p);
    return -EACCES;
}
/* before the call: is p there? (-1: nobody asks) */
int gx_inst_was(const char *p)
{
    struct ustat st;
    return file() ? sys_lstat(p, &st) >= 0 : -1;
}
static void line(const char *t, u32 n)
{
    int fd = sys_open(file(), O_WRONLY | O_APPEND);
    if (fd < 0 || sys_write(fd, t, n) != (int)n)
        gx_say("the installer's list: %s", zwhy("cannot be written"));
    if (fd >= 0)
        sys_close(fd);
}
/* after it: kind c, p, and for a rename its new name q */
void gx_inst_note(char c, const char *p, const char *q)
{
    if (!file())
        return;
    char *t = malloc(2 * PMAX + 8), *o = malloc(2 * PMAX);
    if (t && o && place(p, 0, o) == 0 && (!q || place(q, 0, o + PMAX) == 0))
        line(t, (u32)snprintf(t, 2 * PMAX + 8, "%c %s%s%s\n", c, o, q ? "\t" : "", q ? o + PMAX : ""));
    else if (t && o && q && place(q, 0, o) == 0)        /* from T: into the prefix: made there */
        line(t, (u32)snprintf(t, 2 * PMAX + 8, "+ %s\n", o));
    free(t), free(o);
}
void gx_inst_rc(int rc)
{
    char t[24];
    if (file())
        line(t, (u32)snprintf(t, sizeof t, "# rc %d\n", rc));
}
