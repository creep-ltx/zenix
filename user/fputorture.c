// SPDX-License-Identifier: GPL-2.0-only
#include "libz.h"
#include "fpupart.h"
/* fputorture CHECK...: the kernel's FPU for processes (DESIGN D105, docs/d105-fpu.md 5, 10.1). Each check prints
 * "fputorture CHECK: PASS|FAIL (...)" (or INFO); the exit status is the number of failures. tools/fpu-test.sh runs
 * them in the emulator. The FPU is used only through inline assembly (fmove.l of integers, fmovem), so this program
 * is linked with the soft-float libz and passes no floating point to it; children are this program again, started
 * with an argument that begins with '_'.
 *   info    fpu(FPU_INFO) says an FPU this kernel keeps
 *   keep    8 FPU processes and 2 that use no FPU take turns 2,000 times: every process finds its own FP0-FP7, FPCR
 *           and FPSR after every turn, and its running sum
 *   exit    an FPU process that ends while it owns the FPU leaves nothing behind: the next one starts reset
 *   exc     an FPU process with divide-by-zero enabled divides by zero: killed (139); two FPU processes running at the
 *           same time keep their registers; the next FPU process starts reset
 *   sig     an FPU process takes a SIGALRM every tick while it counts in FP0-FP7; its handler uses FP0, FP1 and FPCR
 *           (and puts them back, as the FPU C library's signal entry does): the count comes out exact
 *   stray   a process without fpu(FPU_ON) writes FP0 and FPCR while an FPU process counts: on a 68060 it is killed
 *           (DFP); elsewhere INFO (lazy saving, D105 5.7); stray-protected (the test says protection is on): the
 *           kernel saved the owner before (decision 1) and its registers are right
 *   sp      (a real 68040 or 68060) Motorola's package (step 2): FTWOTOX, FETOX, FLOG2, FMOD and packed decimal both
 *           ways give the right numbers, and the kernel counted its entries
 *   spnull  a process whose first FPU instruction is one its FPU lacks (FMOVECR with an EA field, D0 a false frame's
 *           format): the FPU's state is a null frame, which the 68040's package refuses: it ends, the system goes on
 *   spmem   an operand the package reads or writes in another process's memory: killed (139), and that memory is as it
 *           was; the next FPU process starts reset
 *   spsig   two processes that do nothing but such instructions for 3 s, one with a SIGALRM every tick: every answer
 *           right, the signals arrive, both get their share */

typedef int s32;
#define FPU_INFO 0
#define FPU_ON 1
static int fpu(int op) { return sys3(104, (u32)op, 0, 0); }

static char self[64];
static int fails;

static void result(const char *name, int ok, const char *fmt, ...)
{
    char buf[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    dprintf(1, "fputorture %s: %s (%s)\n", name, ok ? "PASS" : "FAIL", buf);
    if (!ok)
        fails++;
}

static int child(const char *a1, const char *a2)
{
    char *argv[4] = { self, (char *)a1, (char *)a2, 0 };
    return sys_spawn(self, argv, 0);
}

/* FP0-FP7 from v[0..7] (integers), and back (rounded as FPCR says; the values are integers, exact either way) */
static void fp_load(const s32 *v)
{
    __asm__ volatile("fmove.l (%0),%%fp0\n\tfmove.l 4(%0),%%fp1\n\tfmove.l 8(%0),%%fp2\n\tfmove.l 12(%0),%%fp3\n\t"
                     "fmove.l 16(%0),%%fp4\n\tfmove.l 20(%0),%%fp5\n\tfmove.l 24(%0),%%fp6\n\tfmove.l 28(%0),%%fp7"
                     : : "a"(v) : "memory");
}
static void fp_store(s32 *v)
{
    __asm__ volatile("fmove.l %%fp0,(%0)\n\tfmove.l %%fp1,4(%0)\n\tfmove.l %%fp2,8(%0)\n\tfmove.l %%fp3,12(%0)\n\t"
                     "fmove.l %%fp4,16(%0)\n\tfmove.l %%fp5,20(%0)\n\tfmove.l %%fp6,24(%0)\n\tfmove.l %%fp7,28(%0)"
                     : : "a"(v) : "memory");
}
static void fp_inc(void)                /* every register + 1 (exact) */
{
    __asm__ volatile("fadd.l #1,%%fp0\n\tfadd.l #1,%%fp1\n\tfadd.l #1,%%fp2\n\tfadd.l #1,%%fp3\n\t"
                     "fadd.l #1,%%fp4\n\tfadd.l #1,%%fp5\n\tfadd.l #1,%%fp6\n\tfadd.l #1,%%fp7" : : : "memory");
}
static u32 get_fpcr(void) { u32 v; __asm__ volatile("fmove.l %%fpcr,%0" : "=d"(v)); return v; }
static void set_fpcr(u32 v) { __asm__ volatile("fmove.l %0,%%fpcr" : : "d"(v)); }
static u32 get_fpsr(void) { u32 v; __asm__ volatile("fmove.l %%fpsr,%0" : "=d"(v)); return v; }
static void set_fpsr(u32 v) { __asm__ volatile("fmove.l %0,%%fpsr" : : "d"(v)); }
static int fp0_nan(void)                /* FP0 is a NaN (an FPU after a reset) */
{
    int r;
    __asm__ volatile("moveq #0,%0\n\tftst.x %%fp0\n\tfbun 1f\n\tbra.s 2f\n1:\tmoveq #1,%0\n2:" : "=d"(r));
    return r;
}

/* _keep K ROUNDS: an FPU process's own pattern and modes kept across ROUNDS turns; exit 0 or the round that failed */
static int keeper(int k, int rounds, int yield_each)
{
    if (fpu(FPU_ON) < 0)
        return 200;
    s32 v[8], w[8];
    for (int i = 0; i < 8; i++)
        v[i] = k * 100000 + i * 1000;
    u32 cr = (u32)(k & 1) << 4 | 0x80;          /* its own rounding mode (to nearest or to zero; Amiberry's 68881 is
                                                 * not exact for integers to plus infinity), double precision */
    u32 sr = (u32)(k & 7) << 3;                 /* accrued exception bits as its own pattern */
    set_fpcr(cr);
    fp_load(v);
    for (int r = 1; r <= rounds; r++) {
        fp_inc();
        set_fpsr(sr);
        if (yield_each)
            sys_yield();
        if (get_fpsr() != sr || get_fpcr() != cr)
            return 100 + (r & 63);
        fp_store(w);
        for (int i = 0; i < 8; i++)
            if (w[i] != v[i] + r)
                return 1 + (r & 63);
    }
    return 0;
}

static void spinner(int rounds)         /* a process that uses no FPU */
{
    for (int r = 0; r < rounds; r++)
        sys_yield();
}

static void check_keep(void)
{
    int pids[10], n = 0, bad = 0, st[10];
    char ks[8];
    for (int k = 0; k < 8; k++) {
        snprintf(ks, sizeof ks, "%d", k + 1);
        pids[n++] = child("_keep", ks);
    }
    pids[n++] = child("_spin", "4000");
    pids[n++] = child("_spin", "4000");
    for (int i = 0; i < n; i++) {
        st[i] = pids[i] < 0 ? -1 : sys_wait(pids[i]);
        if (st[i] != 0)
            bad++;
    }
    result("keep", !bad && n == 10, "8 FPU processes and 2 others, 2000 turns: statuses %d %d %d %d %d %d %d %d, %d %d",
           st[0], st[1], st[2], st[3], st[4], st[5], st[6], st[7], st[8], st[9]);
}

/* _exitown: takes the FPU, fills it, ends while it owns it */
static int exitown(void)
{
    s32 v[8] = { 12345, 2, 3, 4, 5, 6, 7, 8 };
    if (fpu(FPU_ON) < 0)
        return 200;
    set_fpcr(0x3400);
    fp_load(v);
    return 0;
}

/* _fresh: a new FPU process's FPU is reset: FPCR 0 and nothing of the last owner's in FP0 (a real FPU's reset makes it
 * a NaN; Amiberry's leaves the value), as fpu(FPU_ON) leaves it */
static int fresh(void)
{
    if (fpu(FPU_ON) < 0)
        return 200;
    u32 cr = get_fpcr();
    s32 v[8];
    int nan = fp0_nan();
    fp_store(v);
    return (cr != 0) * 2 + (!nan && v[0] == 12345);
}

static void check_exit(void)
{
    int a = child("_exitown", 0), sa = a < 0 ? -1 : sys_wait(a);
    int b = child("_fresh", 0), sb = b < 0 ? -1 : sys_wait(b);
    result("exit", sa == 0 && sb == 0, "the owner ended (%d); the next one started reset (%d: 0, else 1 FP0 kept, "
           "2 FPCR kept)", sa, sb);
}

/* _divzero: divide-by-zero enabled, then 1 / 0 */
static int divzero(void)
{
    if (fpu(FPU_ON) < 0)
        return 200;
    set_fpcr(0x0400 | 0x80);
    __asm__ volatile("fmove.l #1,%%fp0\n\tfmove.l #0,%%fp1\n\tfdiv.x %%fp1,%%fp0\n\tfmove.l %%fp0,%%d0\n\tnop"
                     : : : "d0", "memory");
    return 0;                           /* (not reached: the fault kills it) */
}

static void check_exc(void)
{
    int k1 = child("_keep", "21"), k2 = child("_keep", "22");
    int d = child("_divzero", 0), sd = d < 0 ? -1 : sys_wait(d);
    int s1 = k1 < 0 ? -1 : sys_wait(k1), s2 = k2 < 0 ? -1 : sys_wait(k2);
    int f = child("_fresh", 0), sf = f < 0 ? -1 : sys_wait(f);
    if (sd == 0)                        /* (FS-UAE and Amiberry raise no 6888x arithmetic exception) */
        dprintf(1, "fputorture exc: INFO (the FPU raised no exception: the emulator's; the two beside it %d %d, the "
                "next one %d)\n", s1, s2, sf);
    else
        result("exc", sd == 139 && s1 == 0 && s2 == 0 && sf == 0,
               "the divider %d (139), the two beside it %d %d, the next one %d", sd, s1, s2, sf);
}

/* _sig: counts in FP0-FP7 while SIGALRM arrives every tick; the handler uses FP0, FP1, FPCR (saving them first) */
static volatile int alarms;
static void on_alarm(int sig)
{
    (void)sig;
    u32 save[7];
    __asm__ volatile("fmovem.x %%fp0-%%fp1,(%0)\n\tfmove.l %%fpcr,24(%0)" : : "a"(save) : "memory");
    __asm__ volatile("fmove.l #0x10,%%fpcr\n\tfmove.l #7,%%fp0\n\tfmove.l #3,%%fp1\n\tfdiv.x %%fp1,%%fp0\n\t"
                     "fmove.l %%fp0,%%d0" : : : "d0", "memory");
    __asm__ volatile("fmovem.x (%0),%%fp0-%%fp1\n\tfmove.l 24(%0),%%fpcr" : : "a"(save) : "memory");
    alarms++;
    sys_alarm(1);
}

static int sigcount(void)
{
    if (fpu(FPU_ON) < 0)
        return 200;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_alarm;
    sigaction(SIGALRM, &sa, 0);
    sys_alarm(1);
    s32 v[8] = { 0, 10, 20, 30, 40, 50, 60, 70 }, w[8];
    set_fpcr(0x80);
    fp_load(v);
    int rounds = 0;
    u32 t0 = sys_ticks();
    while (sys_ticks() - t0 < 300) {    /* 3 s: about 300 handlers */
        fp_inc();
        rounds++;
    }
    signal(SIGALRM, SIG_IGN);
    fp_store(w);
    for (int i = 0; i < 8; i++)
        if (w[i] != v[i] + rounds)
            return 1 + i;
    if (get_fpcr() != 0x80)
        return 9;
    return alarms < 50 ? 10 : 0;
}

static void check_sig(void)
{
    int p = child("_sig", 0), s = p < 0 ? -1 : sys_wait(p);
    result("sig", s == 0, "a count through 3 s of SIGALRM every tick: %d (0; 1-8 a register wrong, 9 FPCR, 10 too few "
           "signals)", s);
}

/* _stray: no fpu(FPU_ON): writes FP0 and FPCR many times */
static int stray(void)
{
    for (int r = 0; r < 2000; r++) {
        __asm__ volatile("fmove.l #-7,%%fp0\n\tfmove.l #0x30,%%fpcr" : : : "memory");
        sys_yield();
    }
    return 0;
}

/* the instructions a 68040/060 lacks: 0, or which one was wrong (every answer exact) */
static s32 pk[3] __attribute__((aligned(4)));
static int spcalc(void)
{
    s32 r;
    __asm__ volatile("ftwotox.l #3,%%fp0\n\tfmove.l %%fp0,%0" : "=d"(r));
    if (r != 8)
        return 1;
    __asm__ volatile("fetox.l #0,%%fp0\n\tfmove.l %%fp0,%0" : "=d"(r));
    if (r != 1)
        return 2;
    __asm__ volatile("flog2.l #4096,%%fp0\n\tfmove.l %%fp0,%0" : "=d"(r));
    if (r != 12)
        return 3;
    __asm__ volatile("fmove.l #100,%%fp0\n\tfmod.l #7,%%fp0\n\tfmove.l %%fp0,%0" : "=d"(r));
    if (r != 2)
        return 4;
    __asm__ volatile("fmove.l #1995,%%fp0\n\tfmove.p %%fp0,(%0){#17}" : : "a"(pk) : "memory");
    if (pk[0] != 0x00030001 || pk[1] != (s32)0x99500000 || pk[2]) {     /* +1.995E+3 */
        dprintf(1, "fputorture: packed 1995 is %x %x %x\n", pk[0], pk[1], pk[2]);
        return 5;
    }
    __asm__ volatile("fmove.p (%1),%%fp0\n\tfmove.l %%fp0,%0" : "=d"(r) : "a"(pk) : "memory");
    return r == 1995 ? 0 : 6;
}

static int sp_needed(const char *name)
{
    int kind = fpu(FPU_INFO) & 0xFF;
    if (kind == 3 || kind == 4)
        return 1;
    dprintf(1, "fputorture %s: INFO (this FPU has the instructions itself)\n", name);
    return 0;
}

static void check_sp(void)
{
    if (!sp_needed("sp"))
        return;
    int n0 = sys3(104, FPU_INFO, 1, 0), p = child("_sp", 0), s = p < 0 ? -1 : sys_wait(p);
    int n1 = sys3(104, FPU_INFO, 1, 0);
    result("sp", s == 0 && n1 - n0 >= 6, "the package's answers (%d: 0, else which was wrong), its entries %d", s, n1 - n0);
}

static int spnull(void)
{
    if (fpu(FPU_ON) < 0)
        return 200;
    __asm__ volatile("move.l #0x5024,%%d0\n\t.short 0xF201,0x5C00" : : : "d0");
    return 0;
}

static void check_spnull(void)
{
    if (!sp_needed("spnull"))
        return;
    int p = child("_spnull", 0), s = p < 0 ? -1 : sys_wait(p), f = child("_fresh", 0), t = f < 0 ? -1 : sys_wait(f);
    result("spnull", (s == 0 || s == 139) && !t, "it ended %d (0 or 139), the next one %d", s, t);
}

/* _spmem r|wADDRESS: FTWOTOX of the long there, or packed decimal to it */
static int spmem(const char *a)
{
    if (fpu(FPU_ON) < 0)
        return 200;
    u32 at = strtoul(a + 1, 0, 16);
    if (*a == 'r')
        __asm__ volatile("ftwotox.x (%0),%%fp0" : : "a"(at) : "memory");
    else
        __asm__ volatile("fmove.l #1995,%%fp0\n\tfmove.p %%fp0,(%0){#17}" : : "a"(at) : "memory");
    __asm__ volatile("fnop");
    return 0;
}

static void check_spmem(void)
{
    if (!sp_needed("spmem"))
        return;
    s32 *m = malloc(12);                /* (this process's: the child has no right to it) */
    char a[16];
    int st[3];
    m[0] = 0x3FFF0000, m[1] = (s32)0x80000000, m[2] = 0;
    for (int i = 0; i < 2; i++) {
        snprintf(a, sizeof a, "%c%x", "rw"[i], (u32)m);
        int p = child("_spmem", a);
        st[i] = p < 0 ? -1 : sys_wait(p);
    }
    int f = child("_fresh", 0);
    st[2] = f < 0 ? -1 : sys_wait(f);
    result("spmem", st[0] == 139 && st[1] == 139 && !st[2] && m[0] == 0x3FFF0000 && m[1] == (s32)0x80000000 && !m[2],
           "a read %d, a write %d (139), the memory %x %x %x, the next one %d", st[0], st[1], m[0], m[1], m[2], st[2]);
    free(m);
}

/* _spsig 0|1: 3 s of spcalc (1: with a SIGALRM every tick); 0, or what was wrong */
static int spsig(int sig)
{
    if (fpu(FPU_ON) < 0)
        return 200;
    if (sig) {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_alarm;
        sigaction(SIGALRM, &sa, 0);
        sys_alarm(1);
    }
    int r = 0, n = 0;
    u32 t0 = sys_ticks();
    for (; !r && sys_ticks() - t0 < 300; n++)
        for (int i = 0; !r && i < 20; i++)
            r = spcalc();
    if (sig)
        signal(SIGALRM, SIG_IGN);
    dprintf(1, "fputorture: spsig %d: %d rounds, %d signals\n", sig, n, alarms);
    return r ? r : n < 10 ? 20 : sig && alarms < 50 ? 21 : 0;
}

static void check_spsig(void)
{
    if (!sp_needed("spsig"))
        return;
    int a = child("_spsig", "0"), b = child("_spsig", "1");
    int sa = a < 0 ? -1 : sys_wait(a), sb = b < 0 ? -1 : sys_wait(b);
    result("spsig", !sa && !sb, "without signals %d, with %d (0; 1-6 an answer wrong, 20 no share, 21 too few signals)", sa, sb);
}

static int on_emu68(void)
{
    u32 zi[8] = { 0 };
    return sys_machine(zi, 8) >= 0 && uzi_emu68(zi);
}
static void check_stray(int protected)
{
    int k = child("_keep", "31"), s = child("_stray", 0);
    int sk = k < 0 ? -1 : sys_wait(k), ss = s < 0 ? -1 : sys_wait(s);
    int info = fpu(FPU_INFO);
    int kind = info & 0xFF;
    if (kind == 4 && !on_emu68())       /* a 68060: DFP makes the stray's FPU instruction a fault (Emu68's: D105 5.7) */
        result("stray", ss == 139 && sk == 0, "the 68060 kills the stray (%d, 139); the owner %d", ss, sk);
    else if (protected)
        result("stray", sk == 0, "protection on: the owner keeps its registers (%d), the stray %d", sk, ss);
    else
        dprintf(1, "fputorture stray: INFO (lazy saving without protection: the owner %d, the stray %d; D105 5.7)\n",
                sk, ss);
}

int main(int argc, char **argv)
{
    strncpy(self, argv[0], sizeof self - 1);
    if (argc > 1 && argv[1][0] == '_') {
        const char *c = argv[1] + 1;
        if (!strcmp(c, "keep"))
            return keeper(atoi(argc > 2 ? argv[2] : "1"), 2000, 1);
        if (!strcmp(c, "spin"))
            return spinner(atoi(argv[2])), 0;
        if (!strcmp(c, "exitown"))
            return exitown();
        if (!strcmp(c, "fresh"))
            return fresh();
        if (!strcmp(c, "divzero"))
            return divzero();
        if (!strcmp(c, "sig"))
            return sigcount();
        if (!strcmp(c, "stray"))
            return stray();
        if (!strcmp(c, "sp"))
            return fpu(FPU_ON) < 0 ? 200 : spcalc();
        if (!strcmp(c, "spnull"))
            return spnull();
        if (!strcmp(c, "spmem"))
            return spmem(argv[2]);
        if (!strcmp(c, "spsig"))
            return spsig(atoi(argv[2]));
        return 99;
    }
    int lr = fpu_part_load(), info = fpu(FPU_INFO);
    if (lr)
        dprintf(1, "fputorture: the FPSP part: %d\n", lr);
    if (info < 0 || !(info & 0x100)) {
        dprintf(1, "fputorture info: %s (FPU_INFO %x)\n", info < 0 ? "FAIL" : "INFO: no usable FPU", info);
        return info < 0 ? 1 : 0;
    }
    result("info", 1, "kind %d", info & 0xFF);
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "keep")) check_keep();
        else if (!strcmp(argv[i], "exit")) check_exit();
        else if (!strcmp(argv[i], "exc")) check_exc();
        else if (!strcmp(argv[i], "sig")) check_sig();
        else if (!strcmp(argv[i], "stray")) check_stray(0);
        else if (!strcmp(argv[i], "sp")) check_sp();
        else if (!strcmp(argv[i], "spnull")) check_spnull();
        else if (!strcmp(argv[i], "spmem")) check_spmem();
        else if (!strcmp(argv[i], "spsig")) check_spsig();
        else if (!strcmp(argv[i], "stray-protected")) check_stray(1);
        else { dprintf(2, "fputorture: %s: no such check\n", argv[i]); return 2; }
    }
    return fails;
}
