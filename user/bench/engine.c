// SPDX-License-Identifier: GPL-2.0-only
/* bench's engine and command (docs/d136-bench.md): how a test is timed, checked, compared and printed. No floating
 * point here: figures are kept in thousandths of their unit in 64 bits. */
#include "bench.h"
#include "../zhost.h"
#include "ref.h"

static const char USAGE[] =
    "usage: bench [-rv] [-n RUNS] [-t MS] [-c FILE] [GROUP|TEST]...\n"
    "       bench -l\n"
    "       bench files | screen\n"
    "       bench dir [-q] DIRECTORY\n"
    "       bench mmu [FILE]\n";
int bench_old(int argc, char **argv, const char *usage);
int bench_serve(void);

#define E_HZ 709379u
#define MAXRUNS 15
static int runs = 5, raw, verbose, wrong;
static u32 ms = 100;
static u32 call_e;                              /* what reading the clock twice costs, in its own ticks */

static struct bgroup groups[] = {
    { "cpu",  "Processor",                         bench_cpu_t, 0 },
    { "fpu",  "Floating point, by the FPU",        bench_hard_t, 0 },
    { "soft", "Floating point, in software",       bench_soft_t, 0 },
    { "mem",  "Memory",                            bench_mem_t, 0 },
    { "sys",  "Zenix",                             bench_sys_t, 0 },
};
#define NG ((int)(sizeof groups / sizeof groups[0]))

static u32 timed(const struct btest *t, u32 n, u32 *bad)
{
    u32 t0 = sys_hrtime();
    *bad += t->run(n);
    u32 e = sys_hrtime() - t0;
    return e > call_e ? e - call_e : 1;
}
static void clock_cost(void)
{
    call_e = ~0u;
    for (int i = 0; i < 20; i++) { u32 t = sys_hrtime(), e = sys_hrtime() - t; if (e < call_e) call_e = e; }
}
/* the figure, in thousandths: a second's operations or bytes, or nanoseconds each */
static bu64 figure(const struct btest *t, u32 n, u32 e)
{
    bu64 work = (bu64)n * t->ops;
    if (t->kind == BK_TIME) return (bu64)e * 1000000000ull / E_HZ * 1000 / work;
    return work < 1ull << 34 ? work * (E_HZ * 1000ull) / e : work * E_HZ / e * 1000;
}
/* the test's best run and the spread (how much longer the middle run took, in tenths of a percent): 0, or why not */
static const char *measure(const struct btest *t, bu64 *v, u32 *spread)
{
    u32 bad = 0, want = ms * (E_HZ / 1000), n = 1, e, r[MAXRUNS];
    const char *why = t->prep ? t->prep() : 0;
    if (why) { if (t->done) t->done(); return why; }
    while ((e = timed(t, n, &bad)) < want / 8 && n < 1u << 28 && !bad) n *= e < want / 64 ? 8 : 2;
    for (int again = 0; ; again++) {            /* as many as fill the time asked for; when that falls short, the first */
        bu64 k = (bu64)n * want / e;            /* rounds held something done once: count again from this run */
        n = k < 1 ? 1 : k > 1u << 30 ? 1u << 30 : (u32)k;
        if (bad || n == 1 || (e = timed(t, n, &bad)) >= want / 2) break;
        if (again == 5) { if (t->done) t->done(); return "WRONG TIME"; }    /* ever more work, no longer: not done */
    }
    for (int i = 0; i < runs && !bad; i++) {
        e = timed(t, n, &bad);
        int j = i;
        for (; j && r[j - 1] > e; j--) r[j] = r[j - 1];
        r[j] = e;
    }
    if (t->done) t->done();
    if (bad) return "WRONG RESULT";
    *v = figure(t, n, r[0]);
    *spread = (u32)((bu64)(r[runs / 2] - r[0]) * 1000 / r[0]);
    return 0;
}

/* log2 of v in 1/65536, and back (thousandths in, thousandths out): the geometric mean without floating point */
static int lg(bu64 v)
{
    int l = 31;
    while (v >= 1ull << 32) { v >>= 1; l++; }
    if (!v) return 0;
    while (v < 1ull << 31) { v <<= 1; l--; }
    u32 m = (u32)v, f = 0;
    for (int i = 0; i < 16; i++) {
        bu64 s = (bu64)m * m;
        f <<= 1;
        if (s >> 63) { f |= 1; m = (u32)(s >> 32); } else m = (u32)(s >> 31);
    }
    return l * 65536 + (int)f;
}
static bu64 unlg(int x)
{
    bu64 lo = 1, hi = 1ull << 40;
    while (lo < hi) { bu64 mid = (lo + hi) >> 1; if (lg(mid) < x) lo = mid + 1; else hi = mid; }
    return lo;
}

/* what to compare with: the built-in stock A1200 (ref.h), or a file `bench -r` wrote */
static char *cmpfile, *cmptext;
static bu64 parse3(const char *s)               /* "123.456" in thousandths */
{
    bu64 v = 0;
    int d = 3;
    for (; *s >= '0' && *s <= '9'; s++) v = v * 10 + (u32)(*s - '0');
    if (*s == '.') for (s++; d && *s >= '0' && *s <= '9'; s++, d--) v = v * 10 + (u32)(*s - '0');
    while (d--) v *= 10;
    return v;
}
static bu64 reference(const char *name)
{
    if (!cmptext) {
        if (!strncmp(name, "fpu.", 4)) name = name + 4; /* a stock A1200 has no FPU: its software is what an FPU beats */
        else if (!strncmp(name, "soft.", 5)) name = name + 5;
        for (u32 i = 0; i < sizeof ref / sizeof ref[0]; i++) if (!strcmp(ref[i].name, name)) return ref[i].v;
        return 0;
    }
    u32 l = strlen(name);
    for (char *p = cmptext; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : 0)
        if (!strncmp(p, "bench: ", 7) && !strncmp(p + 7, name, l) && p[7 + l] == ' ') return parse3(p + 8 + l);
    return 0;
}

static void put3(char *o, u32 n, bu64 v)        /* thousandths with three significant digits or more */
{
    bu64 w = v / 1000;
    u32 f = (u32)(v % 1000);
    if (w >= 100) snprintf(o, n, "%u", (u32)w + (f >= 500));
    else if (w >= 10) snprintf(o, n, "%u.%u", (u32)w, f / 100);
    else snprintf(o, n, "%u.%02u", (u32)w, f / 10);
}
static void human(char *o, u32 n, int kind, bu64 v)
{
    static const char *const u[3][4] = { { "/s", "K/s", "M/s", "G/s" }, { "B/s", "KB/s", "MB/s", "GB/s" }, { "ns", "us", "ms", "s" } };
    u32 k = kind == BK_BYTES ? 1024 : 1000;
    int i = 0;
    char b[24];
    while (i < 3 && v >= (kind == BK_BYTES ? 1024 : 1000) * 1000ull) { v /= k; i++; }
    put3(b, sizeof b, v);
    snprintf(o, n, "%s %s", b, u[kind][i]);
}

static int picked(int argc, char **argv, const char *group, const char *name)
{
    if (!argc) return 1;
    for (int i = 0; i < argc; i++)
        if (!strcmp(argv[i], group) || (name && !strcmp(argv[i], name)) ||
            (!name && !strncmp(argv[i], group, strlen(group)) && argv[i][strlen(group)] == '.')) return 1;
    return 0;
}

static void group(struct bgroup *g, int argc, char **argv)
{
    int sum = 0, cnt = 0, fpu = !strcmp(g->name, "fpu");
    if (!picked(argc, argv, g->name, 0)) return;
    if (fpu) {
        int r = bench_hard_on();
        if (r < 0) {
            if (!raw) dprintf(1, "\n%s: not measured (%s)\n", g->title,
                              r == -EAGAIN ? "the FPU's support code for this processor is not in Zenix yet" : r == -ENODEV ? "no FPU" : zstrerror(r));
            return;
        }
    }
    if (!raw) dprintf(1, "\n%s\n", g->title);
    for (int i = 0; i < g->n; i++) {
        struct btest *t = &g->t[i];
        bu64 v, rv, x = 0;
        u32 sp;
        char a[32], b[32];
        if (!picked(argc, argv, g->name, t->name)) continue;
        const char *why = measure(t, &v, &sp);
        if (why) {
            int w = !strncmp(why, "WRONG", 5);
            wrong |= w;
            if (raw) dprintf(w ? 1 : 2, "bench: %s %s\n", t->name, why);
            else if (w || verbose) dprintf(1, "  %-16s %-31s %s\n", t->name, t->what, why);
            continue;
        }
        if (raw) {
            static const char *const unit[3] = { "1/s", "B/s", "ns" };
            dprintf(1, "bench: %s ", t->name);
            if (v / 1000 >= 1000000000u) dprintf(1, "%u%09u", (u32)(v / 1000 / 1000000000u), (u32)(v / 1000 % 1000000000u));
            else dprintf(1, "%u", (u32)(v / 1000));
            dprintf(1, ".%03u %s %u.%u\n", (u32)(v % 1000), unit[t->kind], sp / 10, sp % 10);
            continue;
        }
        human(a, sizeof a, t->kind, v);
        dprintf(1, "  %-16s %-31s %11s", t->name, t->what, a);
        if ((rv = reference(t->name))) {
            x = t->kind == BK_TIME ? rv * 1000 / (v ? v : 1) : v * 1000 / rv;
            put3(b, sizeof b, x);
            dprintf(1, " %8s x", b);
            if (t->score && x) { sum += lg(x); cnt++; }
        }
        if (verbose || sp > 50) dprintf(1, "%s  +-%u.%u%%", rv ? "" : "           ", sp / 10, sp % 10);
        dprintf(1, "\n");
    }
    if (cnt > 1) {
        char b[24];
        put3(b, sizeof b, unlg(sum / cnt));
        dprintf(1, "  %-16s %-31s %11s %8s x\n", "", "together (geometric mean)", "", b);
    }
    if (!raw && !strcmp(g->name, "mem") && bench_mem_kb())
        dprintf(1, "  (in a block of %u KB)\n", bench_mem_kb());
}

/* The processor's clock from its slowest certainty: a chain of ADD.L D0,D0, each waiting for the one before, takes 2
 * clocks each on a 68020 and 68030 and 1 on a 68040 and 68060 (M68020UM 8, M68030UM 11.6, M68040UM 10, M68060UM 10).
 * Two loops that differ only in the chain's length are timed: their difference holds no loop, no call, no clock read. */
static u32 chain_e(u32 n, int longer)
{
    u32 best = ~0u;
#define A8 "add.l %%d0,%%d0\n\tadd.l %%d0,%%d0\n\tadd.l %%d0,%%d0\n\tadd.l %%d0,%%d0\n\tadd.l %%d0,%%d0\n\tadd.l %%d0,%%d0\n\tadd.l %%d0,%%d0\n\tadd.l %%d0,%%d0\n\t"
    for (int i = 0; i < 7; i++) {
        u32 k = n, t0 = sys_hrtime();
        if (longer) __asm__ volatile("1:\t" A8 A8 A8 A8 A8 A8 A8 A8 A8 A8 "subq.l #1,%0\n\tbne 1b" : "+d"(k) : : "d0", "cc");
        else __asm__ volatile("1:\t" A8 A8 "subq.l #1,%0\n\tbne 1b" : "+d"(k) : : "d0", "cc");
        t0 = sys_hrtime() - t0;
        if (t0 < best) best = t0;
    }
    return best;
}
static void machine(void)
{
    u32 zi[8] = { 0 }, mi[5] = { 0 }, n = 64, e;
    struct uupdate u;
    char host[64];
    int m = sys_machine(zi, 8) >= 0, f = sys3(104, 0, 0, 0);
    u32 a = zi[UZI_ATTN], per = a & (UZA_68040 | UZA_68060) ? 1 : 2;
    const char *cpu = !m ? "unknown" : a & UZA_68060 ? "68060" : a & UZA_68040 ? "68040" : a & UZA_68030 ? "68030" : "68020";
    static const char *const fk[6] = { "none", "68881", "68882", "68040's own", "68060's own", "Emu68's" };
    memset(&u, 0, sizeof u);
    if (sys_update(UPD_INFO, (u32)&u, sizeof u) < 0) strcpy(u.kver, "?");
    u.kver[15] = 0;
    while ((e = chain_e(n, 1)) < E_HZ / 50 && n < 1u << 26) n *= 2;
    e -= chain_e(n, 0);
    u32 khz = e ? (u32)((bu64)n * 64 * per * E_HZ / e / 1000) : 0;
    sys_meminfo5(mi);
    if (raw) {
        dprintf(1, "bench: # Zenix %s, %s%s, %u kHz by ADD.L, FPU %s, protection %u\n", u.kver, uzi_emu68(zi) ? "Emu68 " : "", cpu, khz,
                f < 0 || (f & 255) > 5 ? "unknown" : fk[f & 255], mi[4]);
        return;
    }
    dprintf(1, "%s: Zenix %s\n", zhostname(host), u.kver);
    dprintf(1, "  Processor   %s%s, %u.%02u MHz%s\n", uzi_emu68(zi) ? "Emu68 as a " : "", cpu, khz / 1000, khz % 1000 / 10,
            uzi_emu68(zi) ? " (what a real one would need for its additions)" : "");
    dprintf(1, "  FPU         %s%s\n", f < 0 || (f & 255) > 5 ? "unknown" : (f & 255) == 5 && !uzi_emu68(zi) ? "complete, needs no support code" : fk[f & 255], f > 0 && !(f & 0x100) ? f & 0x200 ? " (its support package loads at the first use)" : " (not usable)" : "");
    dprintf(1, "  Memory      chip %u KB (%u free), fast %u KB (%u free)\n", zi[UZI_CHIP] >> 10, zi[UZI_CHIPFREE] >> 10, zi[UZI_FAST] >> 10, zi[UZI_FASTFREE] >> 10);
    dprintf(1, "  Protection  %s\n", mi[4] == 2 ? "on (each program its own memory)" : mi[4] == 1 ? "the kernel only" : "none");
}

static u32 number(const char *s, u32 lo, u32 hi)
{
    char *e;
    u32 v = strtoul(s, &e, 10);
    if (*e || e == s || v < lo || v > hi) { dprintf(2, "bench: %s: a number from %u to %u is wanted\n", s, lo, hi); sys_exit(2); }
    return v;
}
int main(int argc, char **argv)
{
    int c, list = 0;
    if (argc == 2 && !strcmp(argv[1], "_serve")) return bench_serve();
    zopt(argc, argv, USAGE);
    if (argc >= 2 && *argv[1] != '-' && (c = bench_old(argc, argv, USAGE)) >= 0) return c;
    while ((c = zoptget(argc, argv, "rvln:t:c:", USAGE)) >= 0) switch (c) {
        case 'r': raw = 1; break;
        case 'v': verbose = 1; break;
        case 'l': list = 1; break;
        case 'n': runs = (int)number(zoptval, 1, MAXRUNS); break;
        case 't': ms = number(zoptval, 10, 5000); break;
        case 'c': cmpfile = zoptval; break;
    }
    argc -= zoptnext; argv += zoptnext;
    groups[0].n = bench_cpu_n; groups[1].n = bench_hard_n; groups[2].n = bench_soft_n; groups[3].n = bench_mem_n; groups[4].n = bench_sys_n;
    for (int i = 0; i < argc; i++) {
        int ok = 0;
        for (int g = 0; g < NG; g++) {
            ok |= !strcmp(argv[i], groups[g].name);
            for (int k = 0; k < groups[g].n; k++) ok |= !strcmp(argv[i], groups[g].t[k].name);
        }
        if (!ok) { dprintf(2, "bench: %s: no such test (bench -l lists them)\n", argv[i]); return 2; }
    }
    if (list) {
        for (int g = 0; g < NG; g++) for (int k = 0; k < groups[g].n; k++)
            if (picked(argc, argv, groups[g].name, groups[g].t[k].name)) dprintf(1, "%-16s %s\n", groups[g].t[k].name, groups[g].t[k].what);
        return 0;
    }
    if (cmpfile && !(cmptext = zslurp(cmpfile, 65536, 0))) { dprintf(2, "bench: %s: %s\n", cmpfile, zwhy("cannot read")); return 1; }
    clock_cost();
    machine();
    if (!raw) dprintf(1, "\nThe best of %d runs; x: times as fast as %s%s\n", runs, cmpfile ? cmpfile : REF_NAME, cmpfile ? "" : " (" REF_FROM ")");
    for (int g = 0; g < NG; g++) group(&groups[g], argc, argv);
    if (wrong) dprintf(2, "bench: WRONG: a result or a time cannot be right (the lines above)\n");
    return wrong;
}
