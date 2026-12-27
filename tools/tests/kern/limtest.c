// SPDX-License-Identifier: GPL-2.0-only
/* limtest: the limits that keep a machine usable for root when a user takes all he may, and a full memory that no
 * longer stops the system (audit 2026-12-24 K-04, K-05, K-14; docs/d129-process-memory.md 10). Run as root by
 * tools/kern-test.sh (part oom); its children become user 1000 themselves (setuid).
 * Each check prints "limtest NAME: PASS (...)" or "... FAIL (...)"; the exit status is the number of failures. */
#include "libz.h"

static int fails;
static char *self;
static void result(const char *name, int ok, const char *fmt, ...)
{
    char buf[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    dprintf(1, "limtest %s: %s (%s)\n", name, ok ? "PASS" : "FAIL", buf);
    if (!ok)
        fails++;
}
static int child(const char *mode)
{
    char *av[] = { self, (char *)mode, 0 };
    return sys_spawn(self, av, 0);
}
static void end(int pid) { if (pid > 0) { sys_kill(pid); sys_wait(pid); } }
static u32 freemem(void) { u32 m[4]; sys_meminfo(m); return m[0] + m[1]; }

#define NHOLD 1000
#define READY "/tmp/limtest.ready"
static u32 take_all(void **held, int *n)        /* every piece of 256 bytes or more this process may have */
{
    u32 total = 0, sz = 32u << 20;
    while (sz >= 256 && *n < NHOLD) {
        void *p = sys_memalloc(sz);
        if (p) {
            held[(*n)++] = p;
            total += sz;
        } else
            sz -= sz / 8 < 256 ? 256 : sz / 8;
    }
    return total;
}

static void *held[NHOLD];
static int nheld;

static int user_mode(const char *m)
{
    if (!strcmp(m, "_true"))
        return 0;
    if (!strcmp(m, "_sleep")) {
        sys_sleep(3000);
        return 0;
    }
    if (sys_setuid(1000) || sys_getuid() != 1000)
        return 99;
    if (!strcmp(m, "_set"))                     /* a user may ask, not set */
        return sys_limit(LIM_UPROCS, LIM_ASK) > 0 && sys_limit(LIM_RESERVE, 0) == -EPERM &&
               sys_limit(LIM_UPROCS, 60) == -EPERM ? 0 : 1;
    if (!strcmp(m, "_procs")) {                 /* as many processes as one user may have */
        int lim = sys_limit(LIM_UPROCS, LIM_ASK), pid[64], n = 0, r = 0;
        while (n < 64 && (r = child("_sleep")) > 0)
            pid[n++] = r;
        result("a user's processes", r == -EAGAIN && n == lim - 1,
               "user 1000 started %d sleepers beside itself, then %d (the limit is %d processes, wanted %d)", n, r, lim,
               -EAGAIN);
        sys_sleep(300);                         /* (the parent starts a program of root's meanwhile) */
        for (int i = 0; i < n; i++)
            end(pid[i]);
        return fails;
    }
    if (!strcmp(m, "_mem")) {                   /* all the memory a user may take */
        u32 keep = (u32)sys_limit(LIM_RESERVE, LIM_ASK) << 10, took = 0, more;
        do                                      /* (again while another program gives memory back meanwhile) */
            took += more = take_all(held, &nheld);
        while (more && nheld < NHOLD);
        u32 left = freemem();
        result("a user's memory", left + 4096 >= keep,
               "user 1000 took %u KB in %d regions: %u KB stay free (%u KB are kept for root)", took >> 10, nheld,
               left >> 10, keep >> 10);
        int p[2], pr, np = 0;                   /* (a last one may fit above the reserve) */
        while (!(pr = sys_pipe(p)) && np < 5)
            np++;
        result("a user's pipe", pr == -ENOMEM && freemem() >= keep, "its pipes then: %d, then %d (wanted %d), %u KB stay free",
               np, pr, -ENOMEM, freemem() >> 10);
        sys_close(sys_open(READY, O_WRONLY | O_CREAT));
        sys_sleep(3000);                        /* held until the parent ends this */
        return fails;
    }
    if (!strcmp(m, "_files")) {                 /* open files until the table says no */
        int n = 0, r;
        while ((r = sys_open("/etc/passwd", O_RDONLY)) >= 0)
            n++;
        dprintf(1, "limtest: a user's holder has %d files, then %d\n", n, r);
        sys_sleep(3000);                        /* held until the parent ends this */
        return 0;
    }
    return 98;
}

int main(int argc, char **argv)
{
    self = argv[0];
    if (argc > 1 && argv[1][0] == '_')
        return user_mode(argv[1]);
    if (sys_getuid() != 0) {
        dprintf(1, "limtest: run it as root\n");
        return 2;
    }
    int keep = sys_limit(LIM_RESERVE, LIM_ASK), up = sys_limit(LIM_UPROCS, LIM_ASK);
    result("the limits", keep >= 48 && keep <= 256 && up >= 12, "%d KB of memory kept for root, %d processes a user", keep, up);
    int pid = child("_set"), st = pid > 0 ? sys_wait(pid) : -1;
    result("only root sets them", st == 0, "a user asks and is refused the change: status %d", st);
    result("root sets them", sys_limit(LIM_UPROCS, 12) == 12 && sys_limit(LIM_UPROCS, LIM_ASK) == 12 &&
           sys_limit(LIM_UPROCS, 0) == -EINVAL && sys_limit(LIM_RESERVE, 70000) == -EINVAL && sys_limit(2, 1) == -EINVAL,
           "12 processes a user; impossible values refused");

    pid = child("_procs");
    sys_sleep(150);
    int t = child("_true"), ts = t > 0 ? sys_wait(t) : -1;
    result("root's process", t > 0 && ts == 0, "while a user has all the processes he may: root starts one (%d)", t);
    st = pid > 0 ? sys_wait(pid) : -1;
    if (st)
        fails++;
    sys_limit(LIM_UPROCS, (u32)up);

    pid = child("_mem");                        /* (with memory protection on its memory is cleared: seconds) */
    for (int i = 0, fd = -1; i < 120 && fd < 0; i++) {
        sys_sleep(50);
        if ((fd = sys_open(READY, O_RDONLY)) >= 0)
            sys_close(fd);
    }
    sys_unlink(READY);
    t = child("_true"), ts = t > 0 ? sys_wait(t) : -1;
    result("root's memory", t > 0 && ts == 0, "while a user holds all the memory he may: root starts a program (%d)", t);
    int p[2], pr = sys_pipe(p);
    result("root's pipe", pr == 0, "... and makes a pipe (%d)", pr);
    if (!pr) { sys_close(p[0]); sys_close(p[1]); }
    end(pid);

    int h[6], nh = 0;
    while (nh < 6) {                            /* six holders of up to 13 files each: more than the table gives users */
        if ((h[nh] = child("_files")) <= 0)
            break;
        nh++;
        sys_sleep(60);
    }
    sys_sleep(100);
    int f1 = sys_open("/etc/passwd", O_RDONLY), f2 = sys_open("/etc/group", O_RDONLY);
    pr = sys_pipe(p);
    result("root's files", f1 >= 0 && f2 >= 0 && pr == 0,
           "while users hold all the open files they may: root opens two and a pipe (%d %d %d)", f1, f2, pr);
    if (f1 >= 0) sys_close(f1);
    if (f2 >= 0) sys_close(f2);
    if (!pr) { sys_close(p[0]); sys_close(p[1]); }
    for (int i = 0; i < nh; i++)
        end(h[i]);

    /* K-14: memory full to the last crumb (root may), then a console never used */
    u32 took = take_all(held, &nheld);
    int c9 = sys_open("/dev/tty9", O_RDWR);
    /* (with memory protection on a program takes whole pages: the crumbs between them can hold a console) */
    result("a console with memory full", c9 == -ENOMEM || (c9 >= 0 && freemem() > 65536), "root took %u KB (%u bytes free): /dev/tty9 opened: %d (wanted %d)",
           took >> 10, freemem(), c9, -ENOMEM);
    if (c9 >= 0)
        sys_close(c9);
    dprintf(1, "limtest: memory is full: switch consoles now\n");
    sys_sleep(700);
    for (int i = 0; i < nheld; i++)
        sys_memfree(held[i]);
    c9 = sys_open("/dev/tty9", O_RDWR);
    result("the console afterwards", c9 >= 0, "the machine lives; /dev/tty9 opens with memory free again (%d)", c9);
    if (c9 >= 0)
        sys_close(c9);
    dprintf(1, "limtest: done, %d failed\n", fails);
    return fails;
}
