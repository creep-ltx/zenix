/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-monitor: Zenith's system monitor (DESIGN D71 4.2, docs/d71-zenith-tools.md; docs/man/zenith-monitor.txt).
 * Three views: Overview (the processor's use and the network's traffic as graphs, chip and fast memory, the system),
 * Processes (a table: sorted by a column, searched, a process ended after a question in the window), Disks (each
 * mount's use). Everything is read once a second; how busy the processor is comes from the kernel's idle count (D72:
 * the 100 Hz ticks at which the idle process was the running one, slot 0's cpu); only what changed is drawn (a graph
 * scrolls by a copy and draws its new column). */
#include "zx.h"
#include "socket.h"

static const char USAGE[] = "usage: zenith-monitor [-v] [-at X Y] [-size W H] [overview|processes|disks]\n"
                            "       zenith-monitor -K\n";

/* ================================================================ the samples */
#define NP 32                           /* the kernel's processes (NPROC) */
#define NG 120                          /* a graph's samples (seconds) */
struct pr { u32 pid, ppid, state, mem, shared; int nice; char name[16]; };
static struct pr pr[NP], prev[NP];
static int npr;
static u32 me;
static int cpu_now = -1;
static u32 idle_at, idle_ticks;             /* the idle count and the tick at the last second's sample */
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
        zx_say_verbose("cpu %d%%", said = cpu_now);     /* (-v: what the figure says, when it changes) */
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

/* ================================================================ the layout */
enum { D_HEAD = 1, D_BAR = 2, D_VIEW = 4, D_GRAPHS = 8, D_FIG = 16, D_ROWS = 32 };
enum { V_OVER, V_PROC, V_DISK };
static int view;
static int hh, cy0;                     /* the header's height, the content's top */
static struct zx_bar bar;
static struct zx_seg tabs;
static const char *const tabn[] = { "Overview", "Processes", "Disks" };
static struct zx_field search;
static int end_bx, end_bw, hot_end, search_focus;
static struct { int x, y, w, h; } card[4], gr[2];   /* the overview's cards, its two graphs */

static void layout(void)
{
    int ch = zt_th.control;
    hh = zx_head_h();
    cy0 = hh + (bar.kind ? zx_bar_h() : 0);
    int W = zx_W, H = zx_H, pad = 2 * U, gap = 2 * U, cols = W >= 150 * U ? 2 : 1;
    int cw = (W - 2 * pad - (cols - 1) * gap) / cols, top = cy0 + pad, rows = cols == 2 ? 2 : 4;
    int chh = (H - top - pad - (rows - 1) * gap) / rows;
    if (chh < 24 * U && cols == 1) chh = 24 * U;
    /* (a card at least as tall as the memory card's lines: a low window clips the cards at its bottom, never draws one
     * card's lines over the next) */
    int need = 6 * U + zx_fh(ZF_BOLD) + 2 * (zx_fh(ZF_UI) + 4 * U) + zx_fh(ZF_SMALL);
    if (chh < need) chh = need;
    for (int i = 0; i < 4; i++) {
        int c = cols == 2 ? i % 2 : 0, r = cols == 2 ? i / 2 : i;
        card[i].x = pad + c * (cw + gap);
        card[i].y = top + r * (chh + gap);
        card[i].w = cw;
        card[i].h = chh;
    }
    int th = zx_fh(ZF_BOLD) + zx_fh(ZF_HEAD) + 4 * U;
    for (int i = 0; i < 2; i++) {       /* the processor's graph in card 0, the network's in card 2 */
        int k = i ? 2 : 0;
        gr[i].x = card[k].x + 3 * U;
        gr[i].y = card[k].y + th;
        gr[i].w = card[k].w - 6 * U;
        gr[i].h = card[k].h - th - 3 * U;
        if (gr[i].h < 4 * U) gr[i].h = 0;
    }
    search.h = ch;
    search.w = W >= 140 * U ? 48 * U : 32 * U;
    end_bw = zx_buttonw("End process");
    end_bx = W - 3 * U - end_bw;
    search.x = end_bx - 2 * U - search.w;
    search.y = (hh - ch) / 2;
}

/* ================================================================ the processes' table */
static const struct zx_col pcols[] = {
    { "Name", 0, 0 }, { "PID", 12, ZXT_RIGHT }, { "State", 18, 0 }, { "Memory", 18, ZXT_RIGHT },
    { "Shared code", 22, ZXT_RIGHT }, { "Nice", 11, ZXT_RIGHT },
};
static struct zx_table T = { 0, 0, 0, 0, pcols, 6, 0, -1, 0, 3, 1, -1, 0, 0, 0, { 0 }, { 0 } };
static int order[NP], norder;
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
    switch (T.sortcol) {
    case 0: { const char *p = x->name, *q = y->name; while (*p && tolower((u8)*p) == tolower((u8)*q)) p++, q++; d = tolower((u8)*p) - tolower((u8)*q); break; }
    case 1: d = (long)x->pid - (long)y->pid; break;
    case 2: d = (long)x->state - (long)y->state; break;
    case 3: d = x->mem < y->mem ? -1 : x->mem > y->mem; break;
    case 4: d = x->shared < y->shared ? -1 : x->shared > y->shared; break;
    case 5: d = x->nice - y->nice; break;
    }
    if (!d) d = (long)x->pid - (long)y->pid;
    return T.desc ? (d < 0) - (d > 0) : (d > 0) - (d < 0);
}
static void reorder(void)
{
    norder = 0;
    for (int i = 0; i < npr; i++)
        if (has_word(pr[i].name, search.e.b)) order[norder++] = i;
    qsort(order, (size_t)norder, sizeof *order, pcmp);
    T.count = norder;
    T.sel = -1;
    for (int k = 0; k < norder; k++)
        if (pr[order[k]].pid == sel_pid) T.sel = k;
}
static const char *pcell(int r, int c)
{
    static char b[24];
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
static unsigned pcolour(int r, int c)
{
    const struct pr *p = &pr[order[r]];
    if (c == 2 && p->state == 1) return C(ZC_ACCENT);
    if (c == 2 && p->state == 7) return C(ZC_WARN);
    return p->pid == me ? C(ZC_DIM) : 0;
}
static int picon(int r) { (void)r; return zt_icon("program", 16); }

/* ================================================================ drawing */
static void draw_head(void)
{
    unsigned bg = C(ZC_WINDOW);
    int ch = zt_th.control, y = (hh - ch) / 2;
    zt_fill(zx_win, 0, 0, zx_W, hh, bg);
    zt_fill(zx_win, 0, hh - 1, zx_W, 1, C(ZC_BORDER));
    tabs.x = 3 * U; tabs.y = y; tabs.h = ch; tabs.n = 3; tabs.sel = view; tabs.label = tabn;
    zx_seg_draw(&tabs, bg);
    if (view == V_PROC) {
        search.focus = search_focus;
        zx_field_draw(&search, bg);
        zx_button(end_bx, y, end_bw, ch, "End process", (T.sel < 0 ? ZXB_OFF : 0) | (hot_end ? ZXB_HOT : 0), bg);
    } else if (cpu_name[0] && zx_W >= 150 * U)
        zx_textr(ZF_SMALL, zx_W - 3 * U, zx_ty(ZF_SMALL, y, ch), C(ZC_DIM), (int)bg, cpu_name);
}
/* What each second draws is only what changed (fix-idle-slip: the whole overview drawn each second kept a 68020's
 * display server busy 90% of the time pushing it to a card): the figures, the memory card and the system card's rows
 * keep the text they last drew, the graphs each column's heights. figs_full: draw everything (the view drawn anew) */
static int figs_full = 1;
static char fig_was[2][80];             /* the processor's figure, the network's */
static int changed(char *was, u32 size, const char *now)
{
    if (!figs_full && !strcmp(was, now))
        return 0;
    snprintf(was, size, "%s", now);
    return 1;
}
static void figure(int x, int y, int w, const char *big, const char *small, unsigned bg, int k)
{
    char key[80];
    snprintf(key, sizeof key, "%s|%s", big, small);
    static int ext[2];                  /* how far each figure's text reached: only that much is cleared */
    if (!changed(fig_was[k], sizeof fig_was[k], key))
        return;
    int bw = zx_tw(ZF_HEAD, big) + 2 * U, e = bw + zx_tw(ZF_SMALL, small);
    if (e > w) e = w;
    zt_fill(zx_win, x, y, figs_full ? w : e > ext[k] ? e : ext[k], zx_fh(ZF_HEAD), bg);
    ext[k] = e;
    zt_text(zx_win, ZF_HEAD, x, y, C(ZC_TEXT), (int)bg, big, (int)strlen(big));
    zx_text(ZF_SMALL, x + bw, y + zt_font[ZF_HEAD].baseline - zt_font[ZF_SMALL].baseline, w - bw, C(ZC_DIM), (int)bg,
            small);
}
static void card_title(int i, const char *t, unsigned bg)
{
    zt_part(zx_win, ZP_GROUP, card[i].x, card[i].y, card[i].w, card[i].h);
    zt_text(zx_win, ZF_BOLD, card[i].x + 3 * U, card[i].y + 2 * U, C(ZC_DIM), (int)bg, t, (int)strlen(t));
}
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
static u32 gkey[2][NG];                 /* each graph's columns as drawn: their bars' heights */
static int gcols[2];                    /* the columns drawn (0: none yet, everything is drawn) */
static u32 col_key(int k, int i, int gh)        /* the heights sample i is drawn with (~0: no sample) */
{
    if (i < NG - ng) return ~0u;
    if (!k) return (u32)(gh * cpu_g[i] / 100);
    u32 m = gmax(rx_g) > gmax(tx_g) ? gmax(rx_g) : gmax(tx_g);
    return (u32)((unsigned long long)gh * rx_g[i] / m) << 16 | (u32)((unsigned long long)gh * tx_g[i] / m);
}
static int clip_a, clip_b;               /* the rows a column is drawn in (graph_col) */
static void cfill(int x, int y, int w, int h, unsigned c)      /* a fill, only its rows in clip_a..clip_b */
{
    int a = y > clip_a ? y : clip_a, b = y + h < clip_b ? y + h : clip_b;
    if (b > a) zt_fill(zx_win, x, a, w, b - a, c);
}
/* sample i of graph k drawn as the column at x, w wide; only the rows between the heights it had (was) and has now
 * change (was ~0: the whole column) */
static void graph_col(int k, int i, int x, int w, u32 was)
{
    int gy = gr[k].y, gh = gr[k].h;
    unsigned bg = C(ZC_FIELD), grid = zx_mix(bg, C(ZC_BORDER), 160);
    u32 key = col_key(k, i, gh);
    clip_a = gy, clip_b = gy + gh;
    if (was != ~0u && key != ~0u) {     /* the span between the old heights and the new, with the top lines */
        int lo = gh, hi = 0, v[4] = { (int)(was & 0xFFFF), (int)(key & 0xFFFF), (int)(was >> 16), (int)(key >> 16) };
        for (int q = 0; q < (k ? 4 : 2); q++) { if (v[q] < lo) lo = v[q]; if (v[q] > hi) hi = v[q]; }
        clip_a = gy + gh - hi;
        clip_b = gy + gh - lo + 2;
        if (clip_b > gy + gh) clip_b = gy + gh;
    }
    cfill(x, gy, w, gh, bg);
    for (int q = 1; q < 4; q++) cfill(x, gy + gh * q / 4, w, 1, grid);
    if (key == ~0u) return;
    if (!k) {
        int h = (int)key;
        if (h > 0) cfill(x, gy + gh - h, w, h, zx_mix(bg, C(ZC_ACCENT), 200));
        if (h > 0) cfill(x, gy + gh - h, w, 1, C(ZC_ACCENT));
    } else {
        int a = (int)(key >> 16), b = (int)(key & 0xFFFF);
        if (a > 0) cfill(x, gy + gh - a, w, a, zx_mix(bg, C(ZC_ACCENT), 160));
        if (b > 0) cfill(x, gy + gh - b, w, b > 1 ? 2 : 1, C(ZC_OK));
    }
}
static int gstep(int k) { int s = gr[k].w / 60; return s < 1 ? 1 : s; }
/* all of graph k, or (step) the graph one sample on: each column whose heights differ from what it shows is drawn
 * again between the old heights and the new, so a quiet graph (an idle machine) costs nothing and a busy one a few
 * rows a column; a copy of the whole graph would change every pixel of it */
static void draw_graph(int k, int step)
{
    if (gr[k].h <= 0) return;
    int s = gstep(k), n = gr[k].w / s, x0 = gr[k].x + gr[k].w - n * s;
    if (n > NG) n = NG;
    if (!step || gcols[k] != n) {
        if (x0 > gr[k].x) zt_fill(zx_win, gr[k].x, gr[k].y, x0 - gr[k].x, gr[k].h, C(ZC_FIELD));
        gcols[k] = 0;
    }
    for (int j = 0; j < n; j++) {
        u32 key = col_key(k, NG - n + j, gr[k].h);
        if (gcols[k] && gkey[k][j] == key) continue;
        graph_col(k, NG - n + j, x0 + j * s, s, gcols[k] ? gkey[k][j] : ~0u);
        gkey[k][j] = key;
    }
    gcols[k] = n;
}
static void draw_figs(void)             /* the overview's figures (each second) */
{
    unsigned bg = C(ZC_GROUP);
    char a[32], b[96];
    int fy = card[0].y + 2 * U + zx_fh(ZF_BOLD) + U, w;
    /* the processor */
    w = card[0].w - 6 * U;
    if (cpu_now < 0) snprintf(a, sizeof a, "-");
    else snprintf(a, sizeof a, "%d%%", cpu_now);
    figure(card[0].x + 3 * U, fy, w, a, "busy", bg, 0);
    /* memory */
    int x = card[1].x + 3 * U, y = card[1].y + 2 * U + zx_fh(ZF_BOLD) + 2 * U, bw = card[1].w - 6 * U;
    int bot = card[1].y + card[1].h - 2 * U;     /* (lines only inside the card) */
    /* (each line, and each bar by its filled width, drawn again only when it changed: the free memory moves by a few
     * KB all the time, and the whole card each second cost the display server more than the rest together) */
    static char mem_was[5][48];
    if (figs_full && bot > y) zt_fill(zx_win, x, y, bw, bot - y, bg);
    static const char *const kind[2] = { "Chip", "Fast" };
    int bh = zt_th.part[ZP_PTRACK].h ? zt_th.part[ZP_PTRACK].h : U + 2;
    for (int i = 0; i < 2 && y + zx_fh(ZF_UI) + 4 * U <= bot; i++) {
        u32 used = mem_total[i] > mem_free[i] ? mem_total[i] - mem_free[i] : 0;
        char f[16], t[16];
        zx_size(f, used);
        zx_size(t, mem_total[i]);
        if (mem_total[i]) snprintf(b, sizeof b, "%s of %s", f, t);
        else { zx_size(f, mem_free[i]); snprintf(b, sizeof b, "%s free", f); }
        if (!mem_total[i] && !mem_free[i]) snprintf(b, sizeof b, "none");
        if (changed(mem_was[2 * i], sizeof mem_was[0], b)) {
            if (!figs_full) zt_fill(zx_win, x, y, bw, zx_fh(ZF_UI), bg);
            zt_text(zx_win, ZF_UI, x, y, C(ZC_TEXT), (int)bg, kind[i], 4);
            zx_textr(ZF_UI, x + bw, y, C(ZC_TEXT), (int)bg, b);
        }
        y += zx_fh(ZF_UI) + U;
        u32 tk = mem_total[i] >> 10, uk = used >> 10;
        snprintf(t, sizeof t, "%d", tk ? (int)((long long)bw * (uk < tk ? uk : tk) / tk) : 0);
        if (changed(mem_was[2 * i + 1], sizeof mem_was[0], t)) {
            if (!figs_full) zt_fill(zx_win, x, y, bw, bh, bg);
            zx_progress(x, y, bw, (int)uk, (int)tk);
        }
        y += 3 * U;
    }
    char s1[16], s2[16];
    zx_size(s1, shared_code);
    zx_size(s2, sharing_saves);
    snprintf(b, sizeof b, "Shared code %s, sharing saves %s", s1, s2);
    if (y + zx_fh(ZF_SMALL) <= bot && changed(mem_was[4], sizeof mem_was[4], b)) {
        if (!figs_full) zt_fill(zx_win, x, y, bw, zx_fh(ZF_SMALL), bg);
        zx_text(ZF_SMALL, x, y, bw, C(ZC_DIM), (int)bg, b);
    }
    /* the network */
    fy = card[2].y + 2 * U + zx_fh(ZF_BOLD) + U;
    w = card[2].w - 6 * U;
    if (net_up == 1) {
        char r1[24], r2[24];
        rate(r1, rx_rate);
        rate(r2, tx_rate);
        snprintf(b, sizeof b, "in, %s out", r2);
        figure(card[2].x + 3 * U, fy, w, r1, b, bg, 1);
    } else
        figure(card[2].x + 3 * U, fy, w, "Off", "the network server is not running", bg, 1);
    /* the system */
    x = card[3].x + 3 * U;
    y = card[3].y + 2 * U + zx_fh(ZF_BOLD) + 2 * U;
    if (figs_full)
        zt_fill(zx_win, x, y, bw, card[3].y + card[3].h - y - 2 * U, bg);
    u32 up = sys_uptime();
    char rows[4][2][48];
    int nr = 0;
    snprintf(rows[nr][0], 48, "Up");
    if (up >= 86400) snprintf(rows[nr][1], 48, "%u days, %u:%02u", up / 86400, up / 3600 % 24, up / 60 % 60);
    else snprintf(rows[nr][1], 48, "%u:%02u:%02u", up / 3600, up / 60 % 60, up % 60);
    nr++;
    snprintf(rows[nr][0], 48, "Processes");
    snprintf(rows[nr][1], 48, "%d", npr);
    nr++;
    snprintf(rows[nr][0], 48, "Processor");
    snprintf(rows[nr][1], 48, "%s", cpu_name[0] ? cpu_name : "-");
    nr++;
    zx_size(s1, mem_total[0] + mem_total[1]);
    snprintf(rows[nr][0], 48, "Memory");
    snprintf(rows[nr][1], 48, "%s", mem_total[0] ? s1 : "-");
    nr++;
    bw = card[3].w - 6 * U;
    static char row_was[4][48];
    static int row_ext[4];
    for (int i = 0; i < nr && y + zx_fh(ZF_UI) <= card[3].y + card[3].h - 2 * U; i++) {
        int kw = 24 * U;
        if (changed(row_was[i], sizeof row_was[i], rows[i][1])) {
            int e = zx_tw(ZF_UI, rows[i][1]);
            if (e > bw - kw) e = bw - kw;
            if (figs_full)
                zt_text(zx_win, ZF_UI, x, y, C(ZC_DIM), (int)bg, rows[i][0], (int)strlen(rows[i][0]));
            else if (row_ext[i] > e)
                zt_fill(zx_win, x + kw + e, y, row_ext[i] - e, zx_fh(ZF_UI), bg);   /* (the text clears its own) */
            row_ext[i] = e;
            zx_text(ZF_UI, x + kw, y, bw - kw, C(ZC_TEXT), (int)bg, rows[i][1]);
        }
        y += zx_fh(ZF_UI) + U;
    }
    figs_full = 0;
}
static void draw_over(void)
{
    unsigned bg = C(ZC_WINDOW), gb = C(ZC_GROUP);
    zt_fill(zx_win, 0, cy0, zx_W, zx_H - cy0, bg);
    static const char *const titles[4] = { "Processor", "Memory", "Network", "System" };
    for (int i = 0; i < 4; i++)
        card_title(i, titles[i], gb);
    figs_full = 1;
    draw_figs();
    draw_graph(0, 0);
    draw_graph(1, 0);
}
static void draw_procs(void)
{
    T.x = 0; T.y = cy0; T.w = zx_W; T.h = zx_H - cy0;
    T.cell = pcell; T.colour = pcolour; T.icon = picon;
    if (!norder && search.e.n) {
        zt_fill(zx_win, 0, cy0, zx_W, zx_H - cy0, C(ZC_FIELD));
        zx_text(ZF_UI, 4 * U, cy0 + 4 * U, zx_W - 8 * U, C(ZC_DIM), (int)C(ZC_FIELD), "No process has that in its name.");
        return;
    }
    zx_table_draw(&T);
}
/* the disks: a row each, the mount, its device and kind, a bar of the used part, the figures */
static void draw_disks(void)
{
    unsigned bg = C(ZC_WINDOW);
    zt_fill(zx_win, 0, cy0, zx_W, zx_H - cy0, bg);
    struct umountinfo mi;
    int y = cy0 + 3 * U, x = 3 * U, w = zx_W - 6 * U, rh = zx_fh(ZF_BOLD) + zx_fh(ZF_SMALL) + 6 * U, n = 0;
    for (u32 i = 0; sys_mountinfo(i, &mi) == 0 && y + rh <= zx_H; i++) {
        struct ustatfs f;
        int ok = sys_statfs_mount(&f, i) == 0;
        mi.path[47] = mi.dev[15] = mi.type[7] = 0;
        zt_part(zx_win, ZP_GROUP, x, y, w, rh);
        unsigned gb = C(ZC_GROUP);
        int id = zt_icon(!strcmp(mi.path, "/") ? "disk" : !strcmp(mi.type, "nfs") ? "network" : "disk", 32);
        int ip = zt_iconpx(32), tx = x + 3 * U;
        if (id) { zt_icon_draw(zx_win, id, 32, tx, y + (rh - ip) / 2); tx += ip + 3 * U; }
        char b[96], u1[16], u2[16];
        snprintf(b, sizeof b, "%s", mi.path);
        zt_text(zx_win, ZF_BOLD, tx, y + 2 * U, C(ZC_TEXT), (int)gb, b, (int)strlen(b));
        int nw = zx_tw(ZF_BOLD, b) + 2 * U;
        snprintf(b, sizeof b, "%s%s%s", mi.dev[0] ? mi.dev : "", mi.dev[0] && mi.type[0] ? ", " : "", mi.type);
        zx_text(ZF_SMALL, tx + nw, y + 2 * U + zt_font[ZF_BOLD].baseline - zt_font[ZF_SMALL].baseline, w / 2 - nw,
                C(ZC_DIM), (int)gb, b);
        int by = y + 3 * U + zx_fh(ZF_BOLD), bw = x + w - 3 * U - tx;
        if (ok && f.blocks) {
            u32 kb = f.bsize / 1024 ? f.bsize / 1024 : 1, total = f.blocks * kb, fr = f.bfree * kb;
            zx_size(u1, (total - fr) > 4194303 ? 0xFFFFFFFFu : (total - fr) << 10);
            zx_size(u2, total > 4194303 ? 0xFFFFFFFFu : total << 10);
            int pc = (int)((unsigned long long)(total - fr) * 100 / total);
            snprintf(b, sizeof b, "%s of %s used (%d%%)", u1, u2, pc);
            zx_textr(ZF_SMALL, x + w - 3 * U, y + 2 * U + zt_font[ZF_BOLD].baseline - zt_font[ZF_SMALL].baseline,
                     pc >= 90 ? C(ZC_DANGER) : C(ZC_TEXT), (int)gb, b);
            zx_progress(tx, by + U, bw, (int)(total - fr), (int)total);
        } else
            zx_text(ZF_SMALL, tx, by, bw, C(ZC_DIM), (int)gb, ok ? "no size (a pseudo filesystem)" : "cannot be read");
        y += rh + 2 * U;
        n++;
    }
    if (!n)
        zx_text(ZF_UI, x, y, w, C(ZC_DIM), (int)bg, "Nothing is mounted.");
}
static void draw(unsigned d)
{
    if (d & D_HEAD) draw_head();
    if (d & D_BAR) {
        bar.x = 0; bar.y = hh; bar.w = zx_W; bar.h = bar.kind ? zx_bar_h() : 0;
        zx_bar_draw(&bar);
    }
    if (d & D_VIEW) {
        if (view == V_OVER) draw_over();
        else if (view == V_PROC) draw_procs();
        else draw_disks();
        return;
    }
    if (view == V_OVER) {
        if (d & D_FIG) draw_figs();
        if (d & D_GRAPHS) { draw_graph(0, 1); draw_graph(1, 1); }
    } else if (view == V_PROC && (d & D_ROWS)) {
        int rows = zx_table_rows(&T);
        if (!norder && search.e.n) { draw_procs(); return; }
        for (int r = T.top; r < T.top + rows; r++)
            zx_table_row(&T, r);
        if (T.count > rows) zx_table_draw(&T);
    }
}

/* ================================================================ ending a process */
static u32 end_pid, force_at;
static char end_name[16];
static int asking;                      /* 1 "End X?", 2 "X did not end: Force?" */
static int alive(u32 pid)
{
    for (int i = 0; i < npr; i++) if (pr[i].pid == pid) return 1;
    return 0;
}
static void ask_end(void)
{
    if (T.sel < 0 || T.sel >= norder) return;
    const struct pr *p = &pr[order[T.sel]];
    end_pid = p->pid;
    snprintf(end_name, sizeof end_name, "%s", p->name);
    zx_bar_set(&bar, ZXI_ASK, "End %s (PID %u)? Unsaved work in it is lost.", end_name, end_pid);
    bar.btn[0] = "Cancel"; bar.btn[1] = "End process"; bar.nbtn = 2;
    asking = 1;
}
static void bar_answer(int b)
{
    if (!asking) { bar.kind = 0; return; }
    int was = asking;
    asking = 0;
    if (b != 1) { bar.kind = 0; return; }
    int sig = was == 2 ? SIGKILL : SIGTERM, r = sys_killsig((int)end_pid, sig);
    if (r < 0) {
        zx_bar_set(&bar, ZXI_ERR, "%s was not ended: %s", end_name,
                   r == -EPERM ? "it is another user's" : zstrerror(r) ? zstrerror(r) : "refused");
        return;
    }
    zx_say_verbose("ended %s (PID %u) with %s", end_name, end_pid, sig == SIGKILL ? "SIGKILL" : "SIGTERM");
    zx_bar_set(&bar, ZXI_INFO, "Ending %s...", end_name);
    bar.until = 0;
    force_at = sys_ticks() + 200;
}

/* ================================================================ keys and the mouse */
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
    search_focus = 0;
    zx_dirty = ZX_ALL;
    zx_say_verbose("view %s", tabn[v]);
}
static void act(int a)
{
    switch (a) {
    case A_OVER: set_view(V_OVER); break;
    case A_PROC: set_view(V_PROC); break;
    case A_DISK: set_view(V_DISK); break;
    case A_NEXTVIEW: set_view((view + 1) % 3); break;
    case A_END: if (view == V_PROC) ask_end(); break;
    case A_FIND: if (view != V_PROC) set_view(V_PROC); search_focus = 1; zx_dirty |= D_HEAD; break;
    case A_SORT:
        T.sortcol = (T.sortcol + 1) % 6;
        reorder();
        zx_dirty |= D_VIEW;
        break;
    case A_HELP:
        zx_bar_set(&bar, ZXI_INFO, "F2-F4 views, Tab next, Del end the process, Ctrl+F find, a column's name sorts, Ctrl+Q quits");
        bar.until = sys_ticks() + 1200;
        break;
    case A_QUIT: zx_quit = 1; break;
    case A_CANCEL:
        if (bar.kind) { asking = 0; bar.kind = 0; }
        else if (search.e.n) { zx_field_set(&search, ""); reorder(); zx_dirty |= D_VIEW | D_HEAD; }
        break;
    }
    layout();
    zx_dirty |= D_HEAD | D_BAR | D_VIEW;
}
static void key(const struct dpyev *e, int code)
{
    (void)e;
    if (bar.kind == ZXI_ASK && (code == 13 || code == 27)) { bar_answer(code == 13 ? 1 : 0); layout(); zx_dirty = ZX_ALL; return; }
    if (search_focus && view == V_PROC) {
        if (code == 27 || code == 13 || code == KM_DOWN) { search_focus = 0; zx_dirty |= D_HEAD; if (code == 27) act(A_CANCEL); return; }
        int r = zx_field_key(&search, code);
        if (r == ZLED_MORE) { reorder(); zx_dirty |= D_HEAD | D_VIEW; }
        if (r != ZLED_OTHER) return;
    }
    if (view == V_PROC && zx_table_key(&T, code)) {
        sel_pid = T.sel >= 0 ? pr[order[T.sel]].pid : 0;
        zx_dirty |= D_VIEW | D_HEAD;
        return;
    }
    int a = zx_action(&K, code);
    if (a) { act(a); return; }
    if (view == V_PROC && code > 32 && code < 127) {    /* typing starts a search */
        search_focus = 1;
        zx_field_key(&search, code);
        reorder();
        zx_dirty |= D_HEAD | D_VIEW;
    }
}
static void button(const struct dpyev *e)
{
    int down = !(e->code & 0x80), x = e->x, y = e->y, b;
    if ((e->code & 0x7F) != 1) return;
    if (!down) {
        if (T.sb.drag) { T.sb.drag = 0; zx_dirty |= D_VIEW; }
        if (bar.down >= 0) { int k = zx_bar_at(&bar, x, y), was = bar.down; bar.down = -1; if (k == was) bar_answer(k); layout(); zx_dirty = ZX_ALL; }
        return;
    }
    if ((b = zx_bar_at(&bar, x, y)) >= 0) { bar.down = b; zx_dirty |= D_BAR; return; }
    if ((b = zx_seg_at(&tabs, x, y)) >= 0) { set_view(b); return; }
    if (view != V_PROC) return;
    if (y < hh) {
        if (x >= search.x && x < search.x + search.w) { search_focus = 1; zx_field_click(&search, x); zx_dirty |= D_HEAD; }
        else if (x >= end_bx && x < end_bx + end_bw) act(A_END);
        return;
    }
    search_focus = 0;
    if (zx_scroll_press(&T.sb, x, y)) { T.top = T.sb.pos; zx_dirty |= D_VIEW | D_HEAD; return; }
    int c = zx_table_head_at(&T, x, y);
    if (c >= 0) {
        if (T.sortcol == c) T.desc = !T.desc;
        else { T.sortcol = c; T.desc = c >= 3 && c <= 4; }
        reorder();
        zx_say_verbose("sorted by %s%s", pcols[c].name, T.desc ? ", descending" : "");
        zx_dirty |= D_VIEW | D_HEAD;
        return;
    }
    int r = zx_table_at(&T, x, y);
    if (r >= 0) {
        T.sel = r;
        sel_pid = pr[order[r]].pid;
        zx_dirty |= D_VIEW | D_HEAD;
    }
}
static void motion(const struct dpyev *e)
{
    if (T.sb.drag) { if (zx_scroll_motion(&T.sb, e->y)) { T.top = T.sb.pos; zx_dirty |= D_VIEW; } return; }
    int h = zx_seg_at(&tabs, e->x, e->y), he = view == V_PROC && e->y < hh && e->x >= end_bx && e->x < end_bx + end_bw;
    if (h != tabs.hot || he != hot_end) { tabs.hot = h; hot_end = he; zx_dirty |= D_HEAD; }
    int bh = zx_bar_at(&bar, e->x, e->y);
    if (bh != bar.hot) { bar.hot = bh; zx_dirty |= D_BAR; }
    if (view == V_PROC) {
        int r = zx_table_at(&T, e->x, e->y);
        if (r != T.hot) { int o = T.hot; T.hot = r; zx_table_row(&T, o); zx_table_row(&T, r); }
    }
}
static void menu(int m, int item)
{
    static const u8 map[2][4] = { { A_END, A_QUIT }, { A_OVER, A_PROC, A_DISK } };
    if (m >= 0 && m < 2 && item >= 0 && item < 4 && map[m][item]) act(map[m][item]);
}

/* ================================================================ the clock */
static u32 next_second;
static int minimised_seen, said_first, lastbar;
static void idle(void)
{
    u32 t = sys_ticks();
    if ((int)(t - next_second) >= 0) {
        next_second = t + 100;
        sample_second();
        if (!said_first++) {
            char b[200];
            int k = 0;
            for (int i = 0; i < npr && k < 180; i++) k += snprintf(b + k, sizeof b - (u32)k, " %s", pr[i].name);
            zx_say_verbose("%d processes:%s", npr, b);
            zx_say_verbose("chip %u of %u KB free, fast %u of %u KB free", mem_free[0] >> 10, mem_total[0] >> 10,
                           mem_free[1] >> 10, mem_total[1] >> 10);
        }
        if (view == V_PROC) {
            int changed = npr != (int)norder;
            reorder();
            changed |= memcmp(prev, pr, sizeof pr) != 0;
            if (changed) zx_dirty |= D_ROWS;
        } else if (view == V_OVER)
            zx_dirty |= D_FIG | D_GRAPHS;
        else
            zx_dirty |= D_VIEW;         /* (the disks: their figures each second) */
        if (force_at && end_pid) {
            if (!alive(end_pid)) {
                zx_say_verbose("gone %u", end_pid);
                zx_bar_set(&bar, ZXI_OK, "%s (PID %u) ended", end_name, end_pid);
                end_pid = 0;
                force_at = 0;
            } else if ((int)(t - force_at) >= 0) {
                zx_bar_set(&bar, ZXI_ASK, "%s (PID %u) did not end.", end_name, end_pid);
                bar.btn[0] = "Wait"; bar.btn[1] = "Force end"; bar.nbtn = 2;
                asking = 2;
                force_at = 0;
            }
        }
    }
    (void)minimised_seen;
    if (zx_bar_tick(&bar) || (bar.kind != 0) != lastbar) {
        lastbar = bar.kind != 0;
        layout();
        zx_dirty = ZX_ALL;
    }
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "view")) view = !strcmp(v, "processes") ? V_PROC : !strcmp(v, "disks") ? V_DISK : V_OVER;
    else if (!strcmp(k, "sort")) { T.sortcol = atoi(v) % 6; T.desc = strchr(v, '-') != 0; }
}

static struct zx_app app = { "zenith-monitor", "System Monitor", 0, 0, 0, 0, layout, draw, key, button, motion, menu, 0,
                             idle, setting };

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, v0 = -1;
    if (argc == 2 && !strcmp(argv[1], "-K")) {
        dprintf(1, "%s", defaults);
        return 0;
    }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) zx_verbose++;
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
    zx_field_init(&search, "", "Search");
    app.w = 170 * 4;
    app.h = 120 * 4;
    app.minw = 80 * 4;
    app.minh = 50 * 4;
    klog_lines();
    sample_second();
    if (zx_open(&app, ax, ay, ww, wh) < 0)
        return 1;
    if (v0 >= 0) view = v0;
    zx_keys(&K, defaults, sizeof defaults - 1);
    static const char m[] = "Process\tEnd\tQuit\nView\tOverview\tProcesses\tDisks\n";
    dpy_menu(zx_win, m, (int)sizeof m - 1);
    reorder();
    next_second = sys_ticks() + 100;
    zx_step(0, 0, 0);
    zx_say_verbose("shown in %u ms (%dx%d)", (sys_hrtime() - t0) / 709u, zx_W, zx_H);
    zx_run(0, 0, 10);
    char s[8];
    snprintf(s, sizeof s, "%d%s", T.sortcol, T.desc ? "-" : "");
    zx_setting_set("sort", s);
    zx_setting_set("view", view == V_PROC ? "processes" : view == V_DISK ? "disks" : "overview");
    if (net_sock >= 0) sys_close(net_sock);
    zx_end();
    return 0;
}
