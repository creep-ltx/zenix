// SPDX-License-Identifier: GPL-2.0-only
/* bench's system tests: what a program pays for asking Zenix for something. Nothing here waits for a disk. */
#include "bench.h"

static u32 run_null(u32 n) { u32 bad = 0; int me = sys_getpid(); do bad += sys_getpid() != me; while (--n); return bad; }

static void *q[64];
static const u32 sz[8] = { 12, 16, 24, 32, 40, 64, 100, 200 };
static u32 mr;
static const char *malloc_prep(void) { mr = 5; for (int i = 0; i < 64; i++) if (!(q[i] = malloc(sz[i & 7]))) return "no memory"; return 0; }
static void malloc_done(void) { for (int i = 0; i < 64; i++) { free(q[i]); q[i] = 0; } }
#define MALLOCS 64
static u32 run_malloc(u32 n)                    /* 64 blocks kept, one of them given back and taken anew at a time */
{
    u32 r = mr, bad = 0;
    do for (int i = 0; i < MALLOCS; i++) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        u32 s = r & 63;
        free(q[s]);
        bad += !(q[s] = malloc(sz[r >> 8 & 7]));
    } while (--n);
    mr = r;
    return bad;
}
static u32 run_mem(u32 n)
{
    u32 bad = 0;
    do { u32 *p = sys_memalloc(65536); if (p) { p[16383] = n; bad += sys_memfree(p) < 0; } else bad++; } while (--n);
    return bad;
}
static u32 run_stat(u32 n) { struct ustat st; u32 bad = 0; do bad += sys_stat("/bin/sh", &st) < 0; while (--n); return bad; }

static const char *stat_prep(void) { return run_stat(1) ? "no /bin/sh" : 0; }     /* now in the caches */

static int fd = -1;
static char *rb;
static const char *read_prep(void)
{
    if (!(rb = malloc(4096))) return "no memory";
    if ((fd = sys_open("/bin/sh", O_RDONLY)) < 0) { free(rb); rb = 0; return "cannot open /bin/sh"; }
    return sys_read(fd, rb, 4096) == 4096 ? 0 : "cannot read /bin/sh";
}
static u32 run_cached(u32 n) { u32 bad = 0; do { sys_lseek(fd, 0, 0); bad += sys_read(fd, rb, 4096) != 4096; } while (--n); return bad; }
static void read_done(void) { if (fd >= 0) sys_close(fd); fd = -1; free(rb); rb = 0; }

/* the server is bench itself, started once more with the word _serve: nothing else needs to be installed */
#define PORT "benchping"
int bench_serve(void)
{
    int p = sys_port_create(PORT);
    struct umsg *m;
    if (p < 0) return 1;
    for (m = sys_recv(p, 1); m; m = sys_replyrecv(m, 0, p)) {
        if (m->type == 9) { sys_reply(m, 0); return 0; }
        m->a[2] = m->a[0] + m->a[1];
    }
    return 1;
}
static int pid = -1, port = -1;
static const char *msg_prep(void)
{
    static char *const av[] = { "bench", "_serve", 0 };
    if ((pid = sys_spawn("/bin/bench", av, 0)) < 0) return "no /bin/bench to answer";
    for (int i = 0; i < 200 && (port = sys_port_find(PORT)) < 0; i++) sys_sleep(1);
    return port < 0 ? "its server did not start" : 0;
}
static u32 run_msg(u32 n)
{
    struct umsg m;
    u32 bad = 0;
    do { m.type = 1; m.a[0] = n; m.a[1] = 1; sys_call(port, &m); bad += m.a[2] != n + 1; } while (--n);
    return bad;
}
static void msg_done(void)
{
    struct umsg m;
    m.type = 9;
    if (port >= 0) sys_call(port, &m); else if (pid >= 0) sys_kill(pid);
    if (pid >= 0) sys_wait(pid);
    pid = port = -1;
}

static int to = -1, from = -1;
static char *pb;
static const char *cat_prep(void)               /* cat between two pipes of ours */
{
    static char *const av[] = { "cat", 0 };
    int a[2], b[2];
    if (!(pb = malloc(2048))) return "no memory";
    memset(pb, 'p', 2048);
    if (sys_pipe(a) < 0) return "no pipe";
    if (sys_pipe(b) < 0) { sys_close(a[0]); sys_close(a[1]); return "no pipe"; }
    int io[3] = { a[0], b[1], 2 };
    pid = sys_spawn("/bin/cat", av, io);
    sys_close(a[0]); sys_close(b[1]);
    to = a[1]; from = b[0];
    return pid < 0 ? "no cat" : 0;
}
static u32 pipes(u32 n, int bytes)
{
    u32 bad = 0;
    do {
        int got = 0, r;
        if (sys_write(to, pb, (u32)bytes) != bytes) { bad++; continue; }
        while (got < bytes && (r = sys_read(from, pb + got, (u32)(bytes - got))) > 0) got += r;
        bad += got != bytes || pb[bytes - 1] != 'p';
    } while (--n);
    return bad;
}
static u32 run_trip(u32 n) { return pipes(n, 1); }
static u32 run_pipe(u32 n) { return pipes(n, 2048); }
static void cat_done(void)
{
    if (to >= 0) sys_close(to);
    if (pid >= 0) sys_wait(pid);
    if (from >= 0) sys_close(from);
    to = from = pid = -1;
    free(pb); pb = 0;
}
static u32 run_spawn(u32 n)
{
    static char *const av[] = { "true", 0 };
    u32 bad = 0;
    do { int p = sys_spawn("/bin/true", av, 0); bad += p < 0 || sys_wait(p) != 0; } while (--n);
    return bad;
}

struct btest bench_sys_t[] = {
    { "sys.call",   "a system call",                    BK_TIME,  1, 1,    run_null, 0, 0 },
    { "sys.malloc", "malloc and free, small",           BK_TIME,  1, MALLOCS, run_malloc, malloc_prep, malloc_done },
    { "sys.memory", "64 KB from the system and back",   BK_TIME,  1, 1,    run_mem, 0, 0 },
    { "sys.msg",    "a message to a server and back",   BK_TIME,  1, 1,    run_msg, msg_prep, msg_done },
    { "sys.trip",   "a byte to cat and back (pipes)",   BK_TIME,  1, 1,    run_trip, cat_prep, cat_done },
    { "sys.pipe",   "data through cat (pipes)",         BK_BYTES, 1, 2048, run_pipe, cat_prep, cat_done },
    { "sys.stat",   "stat of a file, cached",           BK_TIME,  1, 1,    run_stat, stat_prep, 0 },
    { "sys.read",   "reading a file, cached",           BK_BYTES, 1, 4096, run_cached, read_prep, read_done },
    { "sys.start",  "starting a program (true)",        BK_TIME,  1, 1,    run_spawn, 0, 0 },
};
const int bench_sys_n = sizeof bench_sys_t / sizeof bench_sys_t[0];
