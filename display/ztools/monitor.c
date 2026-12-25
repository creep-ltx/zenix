/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-monitor: Zenith's system monitor (DESIGN D71 4.2, docs/d71-zenith-tools.md; docs/man/zenith-monitor.txt).
 * Three views: Overview (the processor's use and the network's traffic as graphs, chip and fast memory, the system),
 * Processes (a table: sorted by a column, searched, a process ended after a question in the window), Disks (each
 * mount's use). Everything is read once a second; how busy the processor is comes from the kernel's idle count (D72:
 * slot 0's cpu); only what changed is drawn (a label's text, a bar, a graph column's changed rows).
 * D112 (docs/d112-zenith-prefs.md 10.4 A): made of the kit's classes (segments, the search field, buttons, the inline
 * bar with its questions, cards of labels and progress bars, the sortable table); only the two graphs are drawn
 * here, inside their canvases. */
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"
#include "socket.h"
#include <stdarg.h>

typedef unsigned char u8;
static const char USAGE[] = "usage: zenith-monitor [-v] [-at X Y] [-size W H] [overview|processes|disks]\n"
                            "       zenith-monitor -K\n";
#define ME "zenith-monitor"
void zx_kit_app(const char *prog, void (*setting)(const char *key, const char *value), int *w, int *h);
void zx_setting_set(const char *key, const char *value);
void zx_size_save(const char *prog, int w, int h);
void zx_size(char *o, unsigned bytes);
static int verbose, quit;
static void say(const char *fmt, ...)
{
    if (!verbose)
        return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}


/* ================================================================ the samples */
#define NP 64                           /* the kernel's process slots at most (kernel.h NPROC_MAX) */
#define NG 120                          /* a graph's samples (seconds) */
struct pr { u32 pid, ppid, state, mem, shared; int nice; char name[16]; };
static struct pr pr[NP], prev[NP];
static int npr;
static u32 me;
static int cpu_now = -1;
static u32 idle_at, idle_ticks;         /* the idle count and the tick at the last second's sample */
static u8 cpu_g[NG];                    /* percent */
static u32 rx_g[NG], tx_g[NG];          /* bytes a second */
static int ng;                          /* samples in the graphs */
static u32 mem_free[2], mem_total[2], shared_code, sharing_saves;
static u32 rx_last, tx_last, rx_rate, tx_rate;
static int net_up = -1;                 /* -1 not looked at, 0 no network server, 1 its interfaces */
static char cpu_name[64];
static struct { char name[8]; u32 rx, tx; u32 addr; } ifs[4];
static int nifs;

static void klog_lines(void)            /* the kernel log's "mem: " and "cpu: " lines (the totals, the processor) */
{
    char chunk[256], line[120];
    u32 ln = 0, off = (u32)sys_klog(0x40000000u, chunk, 1);
    int got;
    while ((got = sys_klog(off, chunk, sizeof chunk)) > 0) {
        off += (u32)got;
        for (int i = 0; i < got; i++) {
            if (chunk[i] != '\n') {
                if (ln + 1 < sizeof line) line[ln++] = chunk[i];
                continue;
            }
            line[ln] = 0;
            ln = 0;
            if (!strncmp(line, "mem: ", 5) && strstr(line, "KB chip, ") && !mem_total[0]) {   /* (the first: at boot) */
                char *f = strstr(line, "KB chip, ");
                mem_total[0] = (u32)atoi(line + 5) * 1024;
                mem_total[1] = f ? (u32)atoi(f + 9) * 1024 : 0;
            } else if (!strncmp(line, "cpu: ", 5)) {
                char *p = strstr(line, " (attnflags");
                int n = p ? (int)(p - line - 5) : (int)strlen(line + 5);
                if (n > (int)sizeof cpu_name - 1) n = sizeof cpu_name - 1;
                memcpy(cpu_name, line + 5, (u32)n);
                cpu_name[n] = 0;
            }
        }
    }
}
static void sample_cpu(void)            /* each second: the share of the ticks since the last at which the idle
                                         * process did not run (the kernel's own count, D72) */
{
    struct uproc u;
    u32 t = sys_ticks();
    if (sys_procinfo(0, &u) < 0) { cpu_now = -1; return; }
    if (idle_at) {
        u32 dt = t - idle_at, di = u.cpu - idle_ticks;
        if (di > dt) di = dt;
        cpu_now = dt ? (int)(((dt - di) * 100 + dt / 2) / dt) : 0;
    }
    static int said = -1;
    if (cpu_now >= 0 && cpu_now != said)
        say("cpu %d%%", said = cpu_now);    /* (-v: what the figure says, when it changes) */
    idle_at = t;
    idle_ticks = u.cpu;
}
static int net_sock = -1;
static void sample_net(void)
{
    nifs = 0;
    if (net_sock < 0) {                 /* no network server running: none is started for a look (a socket would) */
        struct uproc u;
        int found = 0;
        for (u32 i = 0; i < NP && !found; i++)
            found = sys_procinfo(i, &u) == 0 && u.state && u.state != 5 && !strcmp(u.name, "netd");
        if (!found) { net_up = 0; return; }
    }
    if (net_sock < 0 && (net_sock = socket(AF_INET, SOCK_DGRAM, 0)) < 0) {
        net_up = 0;
        return;
    }
    static struct unetif rows[4];
    struct usockreq r;
    memset(&r, 0, sizeof r);
    r.buf = (u32)rows;
    r.len = sizeof rows;
    r.flags = sizeof rows[0];
    int n = sys_sock(SOCK_IFLIST | (u32)sizeof r << 16, net_sock, &r);
    if (n < 0) { net_up = 0; return; }
    u32 rx = 0, tx = 0;
    for (int i = 0; i < n && i < 4; i++) {
        memcpy(ifs[nifs].name, rows[i].name, 8);
        ifs[nifs].name[7] = 0;
        ifs[nifs].rx = rows[i].rx_bytes;
        ifs[nifs].tx = rows[i].tx_bytes;
        ifs[nifs].addr = rows[i].addr;
        nifs++;
        if (strcmp(rows[i].name, "lo")) { rx += rows[i].rx_bytes; tx += rows[i].tx_bytes; }
    }
    rx_rate = net_up == 1 ? rx - rx_last : 0;
    tx_rate = net_up == 1 ? tx - tx_last : 0;
    rx_last = rx;
    tx_last = tx;
    net_up = 1;
}
static void sample_procs(void)
{
    memcpy(prev, pr, sizeof pr);
    npr = 0;
    struct uproc u;
    for (u32 i = 0; i < NP; i++) {
        if (sys_procinfo(i, &u) < 0 || u.state == 0 || u.state == 5 || u.pid == 0)
            continue;                   /* (an ended process its parent has not waited for is gone to the user) */
        struct pr *p = &pr[npr++];
        p->pid = u.pid; p->ppid = u.ppid; p->state = u.state; p->mem = u.mem; p->shared = u.shared; p->nice = u.nice;
        memcpy(p->name, u.name, 16);
        p->name[15] = 0;
    }
}
static void sample_second(void)
{
    sample_cpu();
    u32 m[5];
    if (sys_meminfo5(m) == 0) {
        mem_free[0] = m[0]; mem_free[1] = m[1]; shared_code = m[2]; sharing_saves = m[3];
    }
    sample_procs();
    sample_net();
    memmove(cpu_g, cpu_g + 1, NG - 1);
    memmove(rx_g, rx_g + 1, (NG - 1) * sizeof *rx_g);
    memmove(tx_g, tx_g + 1, (NG - 1) * sizeof *tx_g);
    cpu_g[NG - 1] = (u8)(cpu_now < 0 ? 0 : cpu_now);
    rx_g[NG - 1] = rx_rate;
    tx_g[NG - 1] = tx_rate;
    if (ng < NG) ng++;
}

/* ================================================================ the window: the kit's classes */
enum { V_OVER, V_PROC, V_DISK };
static int view;
static const char *const tabn[] = { "Overview", "Processes", "Disks" };
static struct zt_win *win;
static struct zt_w *seg, *search_f, *end_b, *cpu_l, *bar, *page[3], *table, *nomatch_l;
static struct zt_w *cpu_fig, *net_fig, *net_small, *graph[2], *mem_l[2], *mem_p[2], *shared_l, *sys_v[4];
#define NDISK 8
static struct zt_w *dcard[NDISK], *dpath[NDISK], *ddev[NDISK], *duse[NDISK], *dprog[NDISK], *nodisk_l;
static char searchbuf[32], searched[32] = "\x01";
static char cpu_t[16], net_t[24], net_st[64], mem_t[2][48], shared_t[80], sys_t[4][48];
static char dpath_t[NDISK][48], ddev_t[NDISK][40], duse_t[NDISK][64];
static int lastkind;
static void info(int kind, int ticks, const char *fmt, ...)
{
    static char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    lastkind = kind;
    zt_info(bar, kind, msg, 0, 0, 0);
    if (ticks) zt_info_timeout(bar, ticks);
    say("bar %s", msg);
}

/* ================================================================ the processes' table */
static const struct zt_col pcols[] = {
    { "Name", 0, 0 }, { "PID", 12, ZTC_RIGHT }, { "State", 18, 0 }, { "Memory", 18, ZTC_RIGHT },
    { "Shared code", 22, ZTC_RIGHT }, { "Nice", 11, ZTC_RIGHT },
};
static int order[NP], norder, sortcol = 3, sortdesc = 1;
static u32 sel_pid;
static const char *const stname[] = { "-", "running", "sleeping", "waiting", "waiting", "ending", "waiting", "stopped",
                                      "waiting" };
static int has_word(const char *s, const char *w)
{
    for (; *s; s++) {
        int i = 0;
        while (w[i] && s[i] && tolower((u8)s[i]) == tolower((u8)w[i])) i++;
        if (!w[i]) return 1;
    }
    return !*w;
}
static int pcmp(const void *a, const void *b)
{
    const struct pr *x = &pr[*(const int *)a], *y = &pr[*(const int *)b];
    long d = 0;
    switch (sortcol) {
    case 0: { const char *p = x->name, *q = y->name; while (*p && tolower((u8)*p) == tolower((u8)*q)) p++, q++; d = tolower((u8)*p) - tolower((u8)*q); break; }
    case 1: d = (long)x->pid - (long)y->pid; break;
    case 2: d = (long)x->state - (long)y->state; break;
    case 3: d = x->mem < y->mem ? -1 : x->mem > y->mem; break;
    case 4: d = x->shared < y->shared ? -1 : x->shared > y->shared; break;
    case 5: d = x->nice - y->nice; break;
    }
    if (!d) d = (long)x->pid - (long)y->pid;
    return sortdesc ? (d < 0) - (d > 0) : (d > 0) - (d < 0);
}
static void reorder(void)
{
    norder = 0;
    for (int i = 0; i < npr; i++)
        if (has_word(pr[i].name, searchbuf)) order[norder++] = i;
    qsort(order, (size_t)norder, sizeof *order, pcmp);
    int s = -1;
    for (int k = 0; k < norder; k++)
        if (pr[order[k]].pid == sel_pid) s = k;
    zt_setcount(table, norder);
    table->sortcol = (u8)sortcol;
    table->desc = (u8)sortdesc;
    if (s != table->value) zt_set(table, s);
    else zt_draw(table);
    int hid = (nomatch_l->flags & ZWF_HIDE) != 0, want = !norder && searchbuf[0];
    if (hid == want) { nomatch_l->flags ^= ZWF_HIDE; zt_relayout(win); }
    zt_enable(end_b, table->value >= 0);
}
static const char *pcell(struct zt_w *w, int r, int c)
{
    (void)w;
    static char b[24];
    if (r < 0 || r >= norder) return 0;
    const struct pr *p = &pr[order[r]];
    switch (c) {
    case 0: return p->name;
    case 1: snprintf(b, sizeof b, "%u", p->pid); return b;
    case 2: return stname[p->state < 9 ? p->state : 0];
    case 3: zx_size(b, p->mem); return b;
    case 4: if (!p->shared) return "-"; zx_size(b, p->shared); return b;
    case 5: snprintf(b, sizeof b, "%d", p->nice); return b;
    }
    return "";
}
static unsigned pcolour(struct zt_w *w, int r, int c)
{
    (void)w;
    if (r < 0 || r >= norder) return 0;
    const struct pr *p = &pr[order[r]];
    if (c == 2 && p->state == 1) return zt_th.col[ZC_ACCENT];
    if (c == 2 && p->state == 7) return zt_th.col[ZC_WARN];
    return p->pid == me ? zt_th.col[ZC_DIM] : 0;
}
static const char *picon(struct zt_w *w, int r) { (void)w; (void)r; return "program"; }
static void psort(struct zt_w *w, int col, int desc)
{
    (void)w;
    sortcol = col;
    sortdesc = desc;
    reorder();
    say("sorted by %s%s", pcols[col].name, desc ? ", descending" : "");
}

/* ================================================================ the overview's figures and graphs */
static void rate(char *o, u32 v)
{
    char s[16];
    zx_size(s, v);
    snprintf(o, 24, "%s/s", s);
}
static u32 gmax(const u32 *g)
{
    u32 m = 1024;
    for (int i = NG - ng; i < NG; i++) if (g[i] > m) m = g[i];
    return m;
}
static unsigned mixc(unsigned a, unsigned b, int t)
{
    unsigned o = 0;
    for (int s = 0; s < 24; s += 8) o |= ((((a >> s) & 255) * (unsigned)(256 - t) + ((b >> s) & 255) * (unsigned)t) >> 8) << s;
    return o;
}
/* a graph: inside its canvas (content), a column a sample from the right */
static void paint_graph(struct zt_w *w, int x0, int y0, int ww, int hh)
{
    int k = w == graph[1], id = w->win->id, gy = w->y, gh = w->h;
    unsigned bg = zt_th.col[ZC_FIELD], grid = mixc(bg, zt_th.col[ZC_BORDER], 160);
    zt_fill(id, x0, y0, ww, hh, bg);
    for (int q = 1; q < 4; q++) zt_fill(id, x0, gy + gh * q / 4, ww, 1, grid);   /* (only the part asked for) */
    int s = w->w / 60 < 1 ? 1 : w->w / 60, n = w->w / s, xr = w->x + w->w - n * s;
    u32 m = k ? (gmax(rx_g) > gmax(tx_g) ? gmax(rx_g) : gmax(tx_g)) : 1;
    int j0 = (x0 - xr) / s, j1 = (x0 + ww - xr + s - 1) / s;     /* (the columns that meet it: one, when a column
                                         * alone is drawn again each second, not all sixty sent to be clipped) */
    if (j0 < 0) j0 = 0;
    if (j1 > n) j1 = n;
    for (int j = j0; j < j1; j++) {
        int i = NG - n + j, x = xr + j * s;
        if (i < NG - ng || i < 0) continue;
        if (!k) {
            int h = gh * cpu_g[i] / 100;
            if (h > 0) { zt_fill(id, x, gy + gh - h, s, h, mixc(bg, zt_th.col[ZC_ACCENT], 200)); zt_fill(id, x, gy + gh - h, s, 1, zt_th.col[ZC_ACCENT]); }
        } else {
            int a = (int)((unsigned long long)gh * rx_g[i] / m), b = (int)((unsigned long long)gh * tx_g[i] / m);
            if (a > 0) zt_fill(id, x, gy + gh - a, s, a, mixc(bg, zt_th.col[ZC_ACCENT], 160));
            if (b > 0) zt_fill(id, x, gy + gh - b, s, b > 1 ? 2 : 1, zt_th.col[ZC_OK]);
        }
    }
}
/* Each second only what changed is drawn (as main's 1c710b9c: the whole overview drawn each second kept a 68020's
 * display server busy 90% of the time): a label whose text changed, a bar whose value changed, and in each graph the
 * rows of a column between its old and new heights */
static int figs_full = 1;               /* (the view drawn anew: everything) */
static void setl(struct zt_w *w, const char *now, char *was, u32 size)
{
    if (!figs_full && !strcmp(was, now)) return;
    snprintf(was, size, "%s", now);
    zt_settext(w, now);
}
static void setp(struct zt_w *w, int max, int v)
{
    if (!figs_full && w->max == max && w->value == v) return;
    w->max = max;
    zt_set(w, v);
}
static short gk[2][NG][2];              /* each graph's columns as drawn: their heights (-1: none) */
static short gn[2], gs[2], gw[2];       /* its columns, their width, the canvas's width when drawn */
static void graph_update(int k)
{
    struct zt_w *w = graph[k];
    if (!w->win || w->w <= 0) return;
    int gh = w->h, s = w->w / 60 < 1 ? 1 : w->w / 60, n = w->w / s, xr = w->x + w->w - n * s;
    if (n > NG) n = NG;
    u32 m = k ? (gmax(rx_g) > gmax(tx_g) ? gmax(rx_g) : gmax(tx_g)) : 1;
    int full = figs_full || gn[k] != n || gs[k] != s || gw[k] != w->w;
    gn[k] = (short)n; gs[k] = (short)s; gw[k] = (short)w->w;
    if (full) zt_draw(w);
    for (int j = 0; j < n; j++) {
        int i = NG - n + j;
        short a = -1, b = -1;
        if (i >= NG - ng && i >= 0) {
            if (!k) a = (short)(gh * cpu_g[i] / 100);
            else {
                a = (short)((unsigned long long)gh * rx_g[i] / m);
                b = (short)((unsigned long long)gh * tx_g[i] / m);
            }
        }
        short oa = gk[k][j][0], ob = gk[k][j][1];
        gk[k][j][0] = a; gk[k][j][1] = b;
        if (full || (oa == a && ob == b)) continue;
        int hi = a > oa ? a : oa, lo = a < oa ? a : oa;
        if (b != ob || b > 0) { hi = hi > b ? hi : b; hi = hi > ob ? hi : ob; lo = lo < b ? lo : b; lo = lo < ob ? lo : ob; }
        if (lo < 0) lo = 0;
        hi += 2;                        /* (the bar's top line) */
        if (hi > gh) hi = gh;
        if (hi > lo) zt_draw_part(w, xr + j * s, w->y + gh - hi, s, hi - lo);
    }
}
static char was_cpu[16], was_mem[2][64], was_shared[96], was_net[2][48], was_sys[4][48];
static void figs(void)                  /* the overview's figures: into their labels (each second) */
{
    if (cpu_now < 0) snprintf(cpu_t, sizeof cpu_t, "-");
    else snprintf(cpu_t, sizeof cpu_t, "%d%%", cpu_now);
    setl(cpu_fig, cpu_t, was_cpu, sizeof was_cpu);
    static const char *const kind[2] = { "Chip", "Fast" };
    for (int i = 0; i < 2; i++) {
        u32 used = mem_total[i] > mem_free[i] ? mem_total[i] - mem_free[i] : 0;
        char f[16], t[16];
        zx_size(f, used);
        zx_size(t, mem_total[i]);
        if (mem_total[i]) snprintf(mem_t[i], sizeof mem_t[i], "%s: %s of %s", kind[i], f, t);
        else if (mem_free[i]) { zx_size(f, mem_free[i]); snprintf(mem_t[i], sizeof mem_t[i], "%s: %s free", kind[i], f); }
        else snprintf(mem_t[i], sizeof mem_t[i], "%s: none", kind[i]);
        setl(mem_l[i], mem_t[i], was_mem[i], sizeof was_mem[i]);
        setp(mem_p[i], (int)(mem_total[i] >> 10) > 0 ? (int)(mem_total[i] >> 10) : 1, (int)(used >> 10));
    }
    char s1[16], s2[16];
    zx_size(s1, shared_code);
    zx_size(s2, sharing_saves);
    snprintf(shared_t, sizeof shared_t, "Shared code %s, sharing saves %s", s1, s2);
    setl(shared_l, shared_t, was_shared, sizeof was_shared);
    if (net_up == 1) {
        char r2[24];
        rate(net_t, rx_rate);
        rate(r2, tx_rate);
        snprintf(net_st, sizeof net_st, "in, %s out", r2);
    } else {
        snprintf(net_t, sizeof net_t, "Off");
        snprintf(net_st, sizeof net_st, "the network server is not running");
    }
    setl(net_fig, net_t, was_net[0], sizeof was_net[0]);
    setl(net_small, net_st, was_net[1], sizeof was_net[1]);
    u32 up = sys_uptime();
    if (up >= 86400) snprintf(sys_t[0], 48, "Up %u days, %u:%02u", up / 86400, up / 3600 % 24, up / 60 % 60);
    else snprintf(sys_t[0], 48, "Up %u:%02u:%02u", up / 3600, up / 60 % 60, up % 60);
    snprintf(sys_t[1], 48, "Processes %d", npr);
    snprintf(sys_t[2], 48, "Processor %s", cpu_name[0] ? cpu_name : "-");
    zx_size(s1, mem_total[0] + mem_total[1]);
    snprintf(sys_t[3], 48, "Memory %s", mem_total[0] ? s1 : "-");
    for (int i = 0; i < 4; i++) setl(sys_v[i], sys_t[i], was_sys[i], sizeof was_sys[i]);
    graph_update(0);
    graph_update(1);
    figs_full = 0;
}
static void disks(void)                 /* a card each mount: its path, device and kind, how full */
{
    struct umountinfo mi;
    int n = 0, relay = 0;
    for (u32 i = 0; n < NDISK && sys_mountinfo(i, &mi) == 0; i++, n++) {
        struct ustatfs f;
        int ok = sys_statfs_mount(&f, i) == 0;
        mi.path[47] = mi.dev[15] = mi.type[7] = 0;
        snprintf(dpath_t[n], sizeof dpath_t[n], "%s", mi.path);
        snprintf(ddev_t[n], sizeof ddev_t[n], "%s%s%s", mi.dev[0] ? mi.dev : "", mi.dev[0] && mi.type[0] ? ", " : "", mi.type);
        if (ok && f.blocks) {
            u32 kb = f.bsize / 1024 ? f.bsize / 1024 : 1, total = f.blocks * kb, fr = f.bfree * kb;
            char u1[16], u2[16];
            zx_size(u1, (total - fr) > 4194303 ? 0xFFFFFFFFu : (total - fr) << 10);
            zx_size(u2, total > 4194303 ? 0xFFFFFFFFu : total << 10);
            int pc = (int)((unsigned long long)(total - fr) * 100 / total);
            snprintf(duse_t[n], sizeof duse_t[n], "%s of %s used (%d%%)", u1, u2, pc);
            dprog[n]->max = (int)total > 0 ? (int)total : 1;
            zt_set(dprog[n], (int)(total - fr));
            if (dprog[n]->flags & ZWF_HIDE) { dprog[n]->flags &= (u8)~ZWF_HIDE; relay = 1; }
        } else {
            snprintf(duse_t[n], sizeof duse_t[n], "%s", ok ? "no size (a pseudo filesystem)" : "cannot be read");
            if (!(dprog[n]->flags & ZWF_HIDE)) { dprog[n]->flags |= ZWF_HIDE; relay = 1; }
        }
        zt_settext(dpath[n], dpath_t[n]);
        zt_settext(ddev[n], ddev_t[n]);
        zt_settext(duse[n], duse_t[n]);
        if (dcard[n]->flags & ZWF_HIDE) { dcard[n]->flags &= (u8)~ZWF_HIDE; relay = 1; }
    }
    for (int k = n; k < NDISK; k++)
        if (!(dcard[k]->flags & ZWF_HIDE)) { dcard[k]->flags |= ZWF_HIDE; relay = 1; }
    if (((nodisk_l->flags & ZWF_HIDE) != 0) != (n > 0)) { nodisk_l->flags ^= ZWF_HIDE; relay = 1; }
    if (relay) zt_relayout(win);
}

/* ================================================================ ending a process */
static u32 end_pid, force_at;
static char end_name[16];
static int asking;                      /* 1 "End X?", 2 "X did not end: Force?" */
static const char *const endb[2] = { "Cancel", "End process" }, *const forceb[2] = { "Wait", "Force end" };
static int alive(u32 pid)
{
    for (int i = 0; i < npr; i++) if (pr[i].pid == pid) return 1;
    return 0;
}
static void end_answer(struct zt_w *w)
{
    int was = asking;
    asking = 0;
    if (w->value != 1 || !was) return;
    int sig = was == 2 ? SIGKILL : SIGTERM, r = sys_killsig((int)end_pid, sig);
    if (r < 0) {
        info(ZTI_ERROR, 0, "%s was not ended: %s", end_name, r == -EPERM ? "it is another user's" : zstrerror(r) ? zstrerror(r) : "refused");
        return;
    }
    say("ended %s (PID %u) with %s", end_name, end_pid, sig == SIGKILL ? "SIGKILL" : "SIGTERM");
    info(ZTI_INFO, 0, "Ending %s...", end_name);
    force_at = sys_ticks() + 200;
}
static void ask_end(void)
{
    int s = table->value;
    if (s < 0 || s >= norder) return;
    const struct pr *p = &pr[order[s]];
    end_pid = p->pid;
    snprintf(end_name, sizeof end_name, "%s", p->name);
    static char q[120];
    snprintf(q, sizeof q, "End %s (PID %u)? Unsaved work in it is lost.", end_name, end_pid);
    zt_info(bar, ZTI_WARN, q, endb, 2, end_answer);
    say("bar %s", q);
    asking = 1;
}

/* ================================================================ keys, buttons, the menu */
enum { A_NONE, A_OVER, A_PROC, A_DISK, A_NEXTVIEW, A_END, A_FIND, A_SORT, A_HELP, A_QUIT, A_CANCEL, A_N };
static const char *const actname[A_N] = { "none", "overview", "processes", "disks", "next-view", "end", "find", "sort",
                                          "help", "quit", "cancel" };
static const char defaults[] =
    "# zenith-monitor's keys (docs/man/zenith-monitor.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "[main]\n<F2> overview\n<F3> processes\n<F4> disks\n<Tab> next-view\n<Del> end\n<C-k> end\n<C-f> find\n/ find\n"
    "<C-s> sort\n<F1> help\n<Help> help\n<C-q> quit\n<C-w> quit\n<Esc> cancel\n";
static struct kbind binds[40];
static struct keyset K = { actname, A_N, binds, 0, 40, "" };
static void set_view(int v)
{
    view = v;
    zt_set(seg, v);
    for (int i = 0; i < 3; i++) page[i]->flags = (u8)(i == v ? page[i]->flags & ~ZWF_HIDE : page[i]->flags | ZWF_HIDE);
    search_f->flags = (u8)(v == V_PROC ? search_f->flags & ~ZWF_HIDE : search_f->flags | ZWF_HIDE);
    end_b->flags = (u8)(v == V_PROC ? end_b->flags & ~ZWF_HIDE : end_b->flags | ZWF_HIDE);
    cpu_l->flags = (u8)(v != V_PROC && cpu_name[0] ? cpu_l->flags & ~ZWF_HIDE : cpu_l->flags | ZWF_HIDE);
    zt_relayout(win);
    win->focus = v == V_PROC ? table : seg;
    if (v == V_OVER) { figs_full = 1; figs(); }
    else if (v == V_DISK) disks();
    else reorder();
    say("view %s", tabn[v]);
}
static void seg_changed(struct zt_w *w) { if (w->value != view) set_view(w->value); }
static void act(int a)
{
    switch (a) {
    case A_OVER: set_view(V_OVER); break;
    case A_PROC: set_view(V_PROC); break;
    case A_DISK: set_view(V_DISK); break;
    case A_NEXTVIEW: set_view((view + 1) % 3); break;
    case A_END: if (view == V_PROC) ask_end(); break;
    case A_FIND: if (view != V_PROC) set_view(V_PROC); win->focus = search_f; zt_draw(search_f); break;
    case A_SORT: psort(table, (sortcol + 1) % 6, sortdesc); break;
    case A_HELP: info(ZTI_INFO, 1200, "F2-F4 views, Tab next, Del end the process, Ctrl+F find, a column's name sorts, Ctrl+Q quits"); break;
    case A_QUIT: quit = 1; break;
    case A_CANCEL:
        if (bar->text) { asking = 0; zt_info(bar, 0, 0, 0, 0, 0); }
        else if (searchbuf[0]) { searchbuf[0] = 0; search_f->len = search_f->cur = 0; zt_draw(search_f); reorder(); }
        if (view == V_PROC) win->focus = table;
        break;
    }
}
static void b_end(struct zt_w *w) { (void)w; act(A_END); }
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id)
        return 0;
    int k = keys_code(e);
    if (!k) return 0;
    struct zt_w *f = win->focus;
    if (f == bar) return 0;             /* (a question's buttons: the kit's keys) */
    if (f == search_f) {
        if (k == 27 || k == 13 || k == ZK_DOWN) { win->focus = table; zt_draw(search_f); if (k == 27) act(A_CANCEL); return 1; }
        return 0;
    }
    const struct kbind *b;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (keys_prefix(&K, k)) { prefix = k; return 1; }
    else b = keys_find(&K, k, 0);
    if (b && b->act) { act(b->act); return 1; }
    if (view == V_PROC && k > 32 && k < 127) {      /* typing starts a search */
        win->focus = search_f;
        zt_draw(search_f);
        return 0;
    }
    return 0;
}
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[2][4] = { { A_END, A_QUIT }, { A_OVER, A_PROC, A_DISK } };
    if (m >= 0 && m < 2 && item >= 0 && item < 4 && map[m][item]) act(map[m][item]);
}
static void on_close(struct zt_win *w) { (void)w; quit = 1; }

/* ================================================================ the clock */
static u32 next_second;
static int said_first, last_choice = -2;
static void idle(void)
{
    u32 t = sys_ticks();
    if (strcmp(searchbuf, searched)) { snprintf(searched, sizeof searched, "%s", searchbuf); if (view == V_PROC) reorder(); }
    if (table->value != last_choice) {
        last_choice = table->value;
        sel_pid = table->value >= 0 && table->value < norder ? pr[order[table->value]].pid : 0;
        zt_enable(end_b, table->value >= 0);
    }
    if ((int)(t - next_second) >= 0) {
        next_second = t + 100;
        sample_second();
        if (!said_first++) {
            char b[200];
            int k = 0;
            for (int i = 0; i < npr && k < 180; i++) k += snprintf(b + k, sizeof b - (u32)k, " %s", pr[i].name);
            say("%d processes:%s", npr, b);
            say("chip %u of %u KB free, fast %u of %u KB free", mem_free[0] >> 10, mem_total[0] >> 10,
                mem_free[1] >> 10, mem_total[1] >> 10);
        }
        if (view == V_PROC) reorder();
        else if (view == V_OVER) figs();
        else disks();
        if (force_at && end_pid) {
            if (!alive(end_pid)) {
                say("gone %u", end_pid);
                info(ZTI_OK, 600, "%s (PID %u) ended", end_name, end_pid);
                end_pid = 0;
                force_at = 0;
            } else if ((int)(t - force_at) >= 0) {
                static char q[100];
                snprintf(q, sizeof q, "%s (PID %u) did not end.", end_name, end_pid);
                zt_info(bar, ZTI_WARN, q, forceb, 2, end_answer);
                say("bar %s", q);
                asking = 2;
                force_at = 0;
            }
        }
    }
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "view")) view = !strcmp(v, "processes") ? V_PROC : !strcmp(v, "disks") ? V_DISK : V_OVER;
    else if (!strcmp(k, "sort")) { sortcol = atoi(v) % 6; sortdesc = strchr(v, '-') != 0; }
}
static struct zt_w *card(struct zt_w *box, const char *title)
{
    struct zt_w *c = zt_add(box, zt_group());
    c->flags |= ZWF_GROW | ZWF_FILL;
    struct zt_w *t = zt_add(c, zt_label(title));
    t->flags |= ZWF_DIM;
    return c;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, v0 = -1;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (a < argc) {
        v0 = !strcmp(argv[a], "processes") ? V_PROC : !strcmp(argv[a], "disks") ? V_DISK :
             !strcmp(argv[a], "overview") ? V_OVER : -2;
        if (v0 == -2 || argc - a > 1) zusage(USAGE);
    }
    u32 t0 = sys_hrtime();
    me = (u32)sys_getpid();
    klog_lines();
    sample_second();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    int u = zt_th.unit, sw = 170 * u, sh = 120 * u;
    zx_kit_app(ME, setting, &sw, &sh);
    if (ww <= 0) ww = sw;
    if (wh <= 0) wh = sh;
    if (v0 >= 0) view = v0;
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: %s\n", ME, K.bad);

    struct zt_w *root = zt_vbox(), *head = zt_add(root, zt_hbox());
    seg = zt_add(head, zt_segment(tabn, 3, view, seg_changed));
    zt_add(head, zt_space());
    search_f = zt_add(head, zt_field(searchbuf, sizeof searchbuf, 0));
    search_f->sw = (short)(ww >= 140 * u ? 48 * u : 32 * u);
    end_b = zt_add(head, zt_button("End process", b_end));
    cpu_l = zt_add(head, zt_label(cpu_name));
    cpu_l->flags |= ZWF_SMALL | ZWF_DIM;
    bar = zt_add(root, zt_infobar());
    /* the overview: four cards, two by two on a wide window */
    page[V_OVER] = zt_add(root, zt_vbox());
    page[V_OVER]->flags |= ZWF_GROW | ZWF_FILL;
    int two = ww >= 150 * u;
    struct zt_w *r1 = zt_add(page[V_OVER], two ? zt_hbox() : zt_vbox()), *r2 = two ? zt_add(page[V_OVER], zt_hbox()) : r1;
    r1->flags |= ZWF_GROW | ZWF_FILL;
    r2->flags |= ZWF_GROW | ZWF_FILL;
    struct zt_w *c0 = card(r1, "Processor"), *c1 = card(r1, "Memory"), *c2 = card(r2, "Network"), *c3 = card(r2, "System");
    cpu_fig = zt_add(c0, zt_head("-"));
    struct zt_w *bz = zt_add(c0, zt_label("busy (estimated)"));
    bz->flags |= ZWF_SMALL | ZWF_DIM;
    graph[0] = zt_add(c0, zt_canvas(0, 6 * u, paint_graph, 0));
    for (int i = 0; i < 2; i++) {
        mem_l[i] = zt_add(c1, zt_label(""));
        mem_p[i] = zt_add(c1, zt_progress(0, 1));
        mem_p[i]->flags |= ZWF_FILL;
    }
    shared_l = zt_add(c1, zt_label(""));
    shared_l->flags |= ZWF_SMALL | ZWF_DIM;
    net_fig = zt_add(c2, zt_head("-"));
    net_small = zt_add(c2, zt_label(""));
    net_small->flags |= ZWF_SMALL | ZWF_DIM;
    graph[1] = zt_add(c2, zt_canvas(0, 6 * u, paint_graph, 0));
    for (int i = 0; i < 4; i++) sys_v[i] = zt_add(c3, zt_label(""));
    /* the processes */
    page[V_PROC] = zt_add(root, zt_vbox());
    page[V_PROC]->flags |= ZWF_GROW | ZWF_FILL;
    table = zt_add(page[V_PROC], zt_table(pcols, 6, 0, pcell, 0));
    table->flags |= ZWF_GROW | ZWF_FILL;
    table->colour = pcolour;
    table->icon = picon;
    table->sort = psort;
    nomatch_l = zt_add(page[V_PROC], zt_label("No process has that in its name."));
    nomatch_l->flags |= ZWF_DIM | ZWF_HIDE;
    /* the disks */
    page[V_DISK] = zt_add(root, zt_vbox());
    page[V_DISK]->flags |= ZWF_GROW | ZWF_FILL;
    for (int i = 0; i < NDISK; i++) {
        dcard[i] = zt_add(page[V_DISK], zt_group());
        dcard[i]->flags |= ZWF_FILL | ZWF_HIDE;
        struct zt_w *row = zt_add(dcard[i], zt_hbox());
        row->flags |= ZWF_FILL;
        dpath[i] = zt_add(row, zt_label(""));
        ddev[i] = zt_add(row, zt_label(""));
        ddev[i]->flags |= ZWF_SMALL | ZWF_DIM;
        zt_add(row, zt_space());
        duse[i] = zt_add(row, zt_label(""));
        duse[i]->flags |= ZWF_SMALL;
        dprog[i] = zt_add(dcard[i], zt_progress(0, 1));
        dprog[i]->flags |= ZWF_FILL;
    }
    nodisk_l = zt_add(page[V_DISK], zt_label("Nothing is mounted."));
    nodisk_l->flags |= ZWF_DIM | ZWF_HIDE;
    zt_add(page[V_DISK], zt_space());
    for (int i = 0; i < 3; i++) if (i != view) page[i]->flags |= ZWF_HIDE;

    win = zt_window_at("System Monitor", root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    zt_event_hook = keyhook;
    zt_menu(win, "Process\tEnd\tQuit\nView\tOverview\tProcesses\tDisks\n");
    set_view(view);
    next_second = sys_ticks() + 100;
    zt_step(0);
    say("shown in %u ms (%dx%d)", (sys_hrtime() - t0) / 709u, win->w, win->h);
    for (int w; !quit && (w = (int)(next_second - sys_ticks()), zt_step(w < 1 ? 1 : w > 100 ? 100 : w)) > 0;)
        idle();                         /* (woken by events and at the next second's sample, not ten times a second) */
    char s[8];
    snprintf(s, sizeof s, "%d%s", sortcol, sortdesc ? "-" : "");
    zx_setting_set("sort", s);
    zx_setting_set("view", view == V_PROC ? "processes" : view == V_DISK ? "disks" : "overview");
    zx_size_save(ME, win->w, win->h);
    if (net_sock >= 0) sys_close(net_sock);
    zt_end();
    return 0;
}
