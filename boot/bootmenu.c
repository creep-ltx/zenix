/* SPDX-License-Identifier: GPL-2.0-only */
/* bootmenu: a boot menu for an Amiga with several systems on one disk (docs/man/bootmenu.txt). It runs from the
 * S:Startup-Sequence of a small AmigaDOS boot partition, reads S:BootMenu.conf there, shows the entries in the Shell
 * window and starts the one chosen (or the default when the countdown runs out):
 *   - "partition NAME": boot that AmigaOS partition. The menu leaves a small helper in chip RAM (kt_blob in
 *     boot/bootmenu-start.S) that moves the partition to the head of Kickstart's boot list at the next reset, and
 *     reboots. Nothing is written to the disk; the next power-on or reset shows the menu again.
 *     "partition NAME kickstart FILE": with that Kickstart, "partition NAME clean": without what was kept over the restart.
 *   - "run COMMAND": run an AmigaDOS command (zenixboot starts Zenix and does not come back).
 *   - "shell": leave the menu; the Startup-Sequence goes on (a rescue Shell).
 * On an Emu68 that can be another CPU, the key C leads to a page where one is chosen for the next start.
 * The same menu is on the serial port (DESIGN D131): printed there once, answered by whole typed lines.
 * Freestanding (no C library): every AmigaOS call goes through bm_os. Built like zenixboot (Makefile). */

typedef unsigned long u32;
typedef unsigned short u16;
typedef unsigned char u8;

#define BM_VERSION "0.1b13"
#define BM_DATE "01.01.2027"
static const char version[] __attribute__((used, section(".text.start"))) = "$VER: bootmenu " BM_VERSION " (" BM_DATE ")";

long bm_os(void *base, long lvo, long d0, long d1, long d2, long d3, long a0, long a1);
void *SysBase;
static void *DOSBase;

extern u8 kt_blob[], kt_blob_end[], kt_memlist[], kt_tags[], kt_res[], kt_name[], kt_code[], kt_target[];
extern u8 kt_oldmem[], kt_oldtag[];
extern u8 sr_isr[];
u32 bm_super(void (*f)(void), u32 v);

/* exec.library */
#define Forbid()            bm_os(SysBase, -132, 0, 0, 0, 0, 0, 0)
#define Permit()            bm_os(SysBase, -138, 0, 0, 0, 0, 0, 0)
#define AllocMem(n, f)      ((u8 *)bm_os(SysBase, -198, (long)(n), (long)(f), 0, 0, 0, 0))
#define AllocAbs(n, a)      ((u8 *)bm_os(SysBase, -204, (long)(n), 0, 0, 0, 0, (long)(a)))
#define FreeMem(a, n)       bm_os(SysBase, -210, (long)(n), 0, 0, 0, 0, (long)(a))
#define OpenLibrary(n, v)   ((void *)bm_os(SysBase, -552, (long)(v), 0, 0, 0, 0, (long)(n)))
#define CloseLibrary(b)     bm_os(SysBase, -414, 0, 0, 0, 0, 0, (long)(b))
#define SumKickData()       ((u32)bm_os(SysBase, -612, 0, 0, 0, 0, 0, 0))
#define CacheClearU()       bm_os(SysBase, -636, 0, 0, 0, 0, 0, 0)
#define ColdReboot()        bm_os(SysBase, -726, 0, 0, 0, 0, 0, 0)
#define FindTask(n)         ((void *)bm_os(SysBase, -294, 0, 0, 0, 0, 0, (long)(n)))
#define SetIntVector(n, i)  ((void *)bm_os(SysBase, -162, (long)(n), 0, 0, 0, 0, (long)(i)))
#define OpenResource(n)     ((void *)bm_os(SysBase, -498, 0, 0, 0, 0, 0, (long)(n)))
#define RawIOInit()         bm_os(SysBase, -504, 0, 0, 0, 0, 0, 0)
#define SetTaskPri(t, p)    bm_os(SysBase, -300, (long)(p), 0, 0, 0, 0, (long)(t))
#define MEMF_CHIP  (1L << 1)
#define MEMF_CLEAR (1L << 16)
/* dos.library */
#define Open(n, m)          bm_os(DOSBase, -30, 0, (long)(n), (long)(m), 0, 0, 0)
#define Close(f)            bm_os(DOSBase, -36, 0, (long)(f), 0, 0, 0, 0)
#define Read(f, b, n)       bm_os(DOSBase, -42, 0, (long)(f), (long)(b), (long)(n), 0, 0)
#define Write(f, b, n)      bm_os(DOSBase, -48, 0, (long)(f), (long)(b), (long)(n), 0, 0)
#define Input()             bm_os(DOSBase, -54, 0, 0, 0, 0, 0, 0)
#define Output()            bm_os(DOSBase, -60, 0, 0, 0, 0, 0, 0)
#define WaitForChar(f, us)  bm_os(DOSBase, -204, 0, (long)(f), (long)(us), 0, 0, 0)
#define SetMode(f, m)       bm_os(DOSBase, -426, 0, (long)(f), (long)(m), 0, 0, 0)
#define SystemTagList(c, t) bm_os(DOSBase, -606, 0, (long)(c), (long)(t), 0, 0, 0)
#define DateStamp(d)        bm_os(DOSBase, -192, 0, (long)(d), 0, 0, 0, 0)
#define GetProgramName(b, n) bm_os(DOSBase, -576, 0, (long)(b), (long)(n), 0, 0, 0)
#define MODE_OLDFILE 1005

#define EXEC_L(off) (*(volatile u32 *)((u8 *)SysBase + (off)))
#define KICKMEMPTR   0x222
#define KICKTAGPTR   0x226
#define KICKCHECKSUM 0x22A
#define EXEC_W(off) (*(volatile u16 *)((u8 *)SysBase + (off)))

/* The boot note: a one-shot choice left by Zenix's "reboot amigaos" or by "bootzenix" here, in the spare bytes of the
 * first header of Zenix's log area at the top of chip RAM (kernel/kernel.h: BOOTNOTE_*, KLOG_AREA_SIZE; the same
 * numbers). Read and written only after AllocAbs() succeeded on it, so memory AmigaOS is using is never touched. */
#define KLOG_AREA_SIZE   0x4200u
#define BOOTNOTE_OFF     0xF0u
#define BOOTNOTE_MAGIC   0x5A4E5854u
#define BOOTNOTE_AMIGAOS 1u
#define BOOTNOTE_ZENIX   2u
#define BOOTNOTE_ENTRY   0x10u                          /* + 1-9: that entry; only from the menu to itself (cpu_start) */

#define MAXENTRY 9
#define LINEMAX 80

enum { A_PARTITION, A_RUN, A_SHELL };
struct entry { char label[LINEMAX]; int action; char arg[LINEMAX]; char kick[LINEMAX]; int clean; };
static struct entry entries[MAXENTRY];
static int nentries, timeout = 5, defchoice, black, serial_off;
/* the mouse buttons held at power-on, left and right: an entry's number, 0 the menu, B_AMIGAOS or B_ZENIX the first of these */
enum { B_AMIGAOS = -1, B_ZENIX = -2 };
static int button[2] = { B_AMIGAOS, B_ZENIX };
static long out;

/* the compiler copies initialised local arrays (the tag lists) with these */
void *memcpy(void *d, const void *s, unsigned long n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, unsigned long n) { u8 *a = d; while (n--) *a++ = (u8)c; return d; }

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void puts_(const char *s) { Write(out, s, slen(s)); }
static void putn(int n) { char b[12]; int i = 11; b[i] = 0; if (n < 0) { puts_("-"); n = -n; } do { b[--i] = '0' + n % 10; n /= 10; } while (n && i); puts_(b + i); }
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int startswith(const char *s, const char *w)
{
    while (*w) if (lower(*s++) != *w++) return 0;
    return *s == ' ' || *s == '\t' || *s == 0;
}
static const char *skipsp(const char *s) { while (*s == ' ' || *s == '\t') s++; return s; }
static void copytrim(char *d, const char *s, int max)
{
    int n = 0;
    s = skipsp(s);
    while (*s && n < max - 1) d[n++] = *s++;
    while (n && (d[n - 1] == ' ' || d[n - 1] == '\t')) n--;
    d[n] = 0;
}
static int atoi_(const char *s) { int n = 0; s = skipsp(s); while (*s >= '0' && *s <= '9') n = n * 10 + *s++ - '0'; return n; }

/* One line of S:BootMenu.conf: "timeout N", "default N", "background black|grey", "serial no|yes",
 * "LMB amigaos|zenix|menu|N", "RMB ..." (the same), or "LABEL = partition NAME | run COMMAND | shell".
 * Anything else (blank lines, "#" comments, unknown words) is ignored, so an older menu reads a newer file. */
static void conf_line(char *l)
{
    l = (char *)skipsp(l);
    if (*l == '#' || *l == 0) return;
    if (startswith(l, "timeout")) { timeout = atoi_(l + 7); return; }
    if (startswith(l, "default")) { defchoice = atoi_(l + 7) - 1; return; }
    if (startswith(l, "background")) { black = lower(*skipsp(l + 10)) == 'b'; return; }     /* black or grey */
    if (startswith(l, "serial")) {                      /* D131: "serial no"; an entry's label may begin with it */
        const char *v = skipsp(l + 6);
        if (startswith(v, "no")) { serial_off = 1; return; }
        if (startswith(v, "yes")) { serial_off = 0; return; }
    }
    int b = startswith(l, "lmb") ? 0 : startswith(l, "rmb") ? 1 : -1;
    if (b >= 0) {
        const char *v = skipsp(l + 3);
        if (startswith(v, "amigaos")) { button[b] = B_AMIGAOS; return; }
        if (startswith(v, "zenix")) { button[b] = B_ZENIX; return; }
        if (startswith(v, "menu")) { button[b] = 0; return; }
        if (*v >= '1' && *v <= '9') { button[b] = atoi_(v); return; }
    }
    char *eq = l;
    while (*eq && *eq != '=') eq++;
    if (*eq != '=' || nentries == MAXENTRY) return;
    *eq = 0;
    struct entry *e = &entries[nentries];
    copytrim(e->label, l, LINEMAX);
    const char *a = skipsp(eq + 1);
    e->kick[0] = 0;
    e->clean = 0;
    if (startswith(a, "partition")) {
        e->action = A_PARTITION;
        for (char *w = (char *)skipsp(a + 9); *w; w++) {    /* "NAME kickstart FILE", "NAME clean"; NAME may be "clean" */
            if (*w != ' ' && *w != '\t') continue;
            if (startswith(w + 1, "kickstart")) { copytrim(e->kick, w + 10, LINEMAX); e->clean = 1; *w = 0; break; }
            if (startswith(w + 1, "clean") && !*skipsp(w + 6)) { e->clean = 1; *w = 0; break; }
        }
        copytrim(e->arg, a + 9, 32);
    }
    else if (startswith(a, "run")) { e->action = A_RUN; copytrim(e->arg, a + 3, LINEMAX); }
    else if (startswith(a, "shell")) { e->action = A_SHELL; e->arg[0] = 0; }
    else return;
    int n = slen(e->arg);
    if (e->action == A_PARTITION && n && e->arg[n - 1] == ':') e->arg[n - 1] = 0;
    if (e->label[0] && (e->action == A_SHELL || e->arg[0])) nentries++;
}

static int read_conf(void)
{
    static char buf[4096];
    long f = Open("S:BootMenu.conf", MODE_OLDFILE);
    if (!f) return 0;
    long n = Read(f, buf, sizeof buf - 1);
    Close(f);
    if (n <= 0) return 0;
    buf[n] = 0;
    char *l = buf;
    for (long i = 0; i <= n; i++)
        if (buf[i] == '\n' || buf[i] == '\r' || buf[i] == 0) { buf[i] = 0; conf_line(l); l = buf + i + 1; }
    return nentries;
}

/* ---- another CPU ----
 * A private Emu68 can be a 68020, 68030, 68040 or 68060, as fast as a real one, with or without FPU, MMU and a PowerPC,
 * and with less fast memory. Its control registers say what it is now and what it will be after the next restart; it
 * forgets them when the Raspberry Pi starts again (Ctrl-Amiga-Amiga, power off). Anywhere else cpu_can stays 0 and the
 * menu is as it always was. The choice is written only when an entry is started (cpu_start), so looking costs nothing. */
extern void er_ctrl(void), ew_ctrl(void), er_type(void), ew_type(void), er_clock(void), ew_clock(void), er_ppc(void),
    ew_ppc(void), er_fast(void), ew_fast(void), er_rom(void), ew_rom(void), er_tc(void);
#define CAN_TYPE 0x080000u                              /* er_ctrl */
#define CAN_PPC  0x100000u
#define CAN_FAST 0x200000u
#define CAN_ROM  0x400000u                              /* another Kickstart: er_rom bit 0 now, bit 1 after the next restart */
#define CTRL_MMU 0x010000u
#define T_NOFPU 0x100u                                  /* er_type: 0x20-0x60 and these */
#define T_NOMMU 0x200u                                  /* a 68030 only */
#define KHZ 0xFFFFFu

static u32 cpu_can;
struct cpu { u32 type, clock, mmu, ppc, fast; };        /* fast: MB, 0 all of it */
static struct cpu cpu_now, cpu_want;                    /* as it is now (the clock and the MMU change without a restart) */

/* the same as EmuCPU's AS, without the 68000 (an A1200's Kickstart does not start on one) */
static const struct { const char *name, *label; u32 type, clock; } machines[] = {
    { "full",      "Emu68 at full speed",          0x40,  0 },
    { "a1200",     "A1200, chip memory only",      0x120, 14180u | 0x52000000u },
    { "a1200fast", "A1200 with fast memory",       0x120, 14180u | 0x12000000u },
    { "a1220",     "A1200, 68020 card and FPU",    0x20,  28360u | 0x12000000u },
    { "a1230",     "A1200, 68030 card",            0x130, 50000u | 0x12000000u },
    { "a1230fpu",  "A1200, 68030 card and FPU",    0x30,  50000u | 0x12000000u },
    { "a3000",     "A3000",                        0x30,  25000u | 0x12800000u },
    { "a4000030",  "A4000/030",                    0x330, 25000u | 0x12800000u },
    { "a4000040",  "A4000/040",                    0x40,  25000u | 0x12C00000u },
    { "a1240",     "A1200, 68040 card",            0x40,  40000u | 0x12000000u },
    { "a1260",     "A1200, 68060 card",            0x60,  50000u },
};
#define MACHINES ((int)(sizeof machines / sizeof *machines))
static const u32 speeds[] = { 7090, 14180, 16000, 20000, 25000, 28360, 33000, 40000, 50000, 66000, 75000, 80000, 100000, 0 };
#define SPEEDS ((int)(sizeof speeds / sizeof *speeds))  /* the last: no limit */
static const u16 fasts[] = { 1, 2, 4, 8, 16, 32, 64, 128, 0 };
#define FASTS ((int)(sizeof fasts / sizeof *fasts))     /* the last: all */

static char *app(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *appn(char *p, u32 n) { if (n > 9) p = appn(p, n / 10); *p++ = (char)('0' + n % 10); *p = 0; return p; }
static char *appmhz(char *p, u32 khz)
{
    p = appn(p, khz / 1000);
    if (khz % 1000) {
        *p++ = '.';
        for (u32 d = 100; khz % (d * 10); d /= 10) *p++ = (char)('0' + khz / d % 10);
        *p = 0;
    }
    return app(p, " MHz");
}

static u32 cpu_type(u32 t) { t &= 0xFFFF; return t & 0xFF ? t : t | 0x40; }     /* 0: as Emu68 comes, a 68040 */
static u32 cpu_mb(u32 f) { return f & 0x8000 ? f & 0xFFF : 0; }
/* what there is; what comes after a restart may be set already (EmuCPU), and then it is the choice to begin with */
static void cpu_look(void)
{
    if (!OpenResource("devicetree.resource")) return;   /* Emu68's: without it these registers are not there to be read */
    u32 c = bm_super(er_ctrl, 0);
    if (!(c & CAN_TYPE)) return;
    cpu_can = c;
    if (*(u16 *)((u8 *)SysBase + 20) < 39) cpu_can &= ~CAN_PPC;         /* its library needs AmigaOS 3.0 */
    u32 t = bm_super(er_type, 0), p = cpu_can & CAN_PPC ? bm_super(er_ppc, 0) : 0;
    u32 f = cpu_can & CAN_FAST ? bm_super(er_fast, 0) : 0;
    cpu_now.type = cpu_type(t);
    cpu_now.clock = bm_super(er_clock, 0);
    if (!(cpu_now.clock & KHZ)) cpu_now.clock = 0;
    cpu_now.mmu = (c & CTRL_MMU) != 0;
    cpu_now.ppc = p >> 1 & 1;
    cpu_now.fast = cpu_mb(f);
    cpu_want = cpu_now;
    cpu_want.type = cpu_type(t >> 16);
    cpu_want.ppc = p & 1;
    cpu_want.fast = cpu_mb(f >> 16);
}
static int cpu_restart(void) { return cpu_want.type != cpu_now.type || cpu_want.ppc != cpu_now.ppc || cpu_want.fast != cpu_now.fast; }
static int cpu_changed(void) { return cpu_restart() || cpu_want.clock != cpu_now.clock || cpu_want.mmu != cpu_now.mmu; }

static void cpu_write(void)
{
    bm_super(ew_type, cpu_want.type);
    if (cpu_can & CAN_PPC) bm_super(ew_ppc, cpu_want.ppc);
    if (cpu_can & CAN_FAST) bm_super(ew_fast, cpu_want.fast ? cpu_want.fast | 0x8000u : 0);
    bm_super(ew_clock, cpu_want.clock);
    /* an MMU in use stays on. Only a 68040 and a 68060 have TC as a MOVEC register: an illegal instruction on the others */
    if (cpu_want.mmu || (cpu_now.type & 0xFF) < 0x40 || !(bm_super(er_tc, 0) & 0x8000)) {
        u32 c = bm_super(er_ctrl, 0) & 0x1FFFFFFFu;                     /* the top three do something when written */
        bm_super(ew_ctrl, cpu_want.mmu ? c | CTRL_MMU : c & ~CTRL_MMU);
    }
}

static int cpu_machine(void)
{
    for (int i = 0; i < MACHINES; i++)
        if (machines[i].type == cpu_want.type && machines[i].clock == cpu_want.clock) return i;
    return -1;
}
static void cpu_set_machine(int i) { cpu_want.type = machines[i].type; cpu_want.clock = machines[i].clock; }
/* an accelerator with this CPU for an A1200: how fast, and how slow its memory */
static u32 cpu_card(u32 type)
{
    u32 cpu = type & 0xFF, c = 0;
    for (int i = 1; i < MACHINES; i++)
        if (machines[i].type == cpu && machines[i].name[1] == '1') c = machines[i].clock;
    return c;
}
static void cpu_set_khz(u32 khz)
{
    u32 above = cpu_want.clock ? cpu_want.clock & ~KHZ : cpu_card(cpu_want.type) & ~KHZ;
    cpu_want.clock = khz ? above | khz : 0;
}

/* "68030 at 50 MHz, FPU, MMU, 8 MB fast" */
static char *cpu_text(char *p, const struct cpu *c)
{
    u32 cpu = c->type & 0xFE;
    p = appn(app(p, "680"), cpu == 0 ? 0 : (cpu >> 4) * 10);
    p = c->clock ? appmhz(app(p, " at "), c->clock & KHZ) : app(p, " at full speed");
    if (!(c->type & T_NOFPU)) p = app(p, ", FPU");
    if (cpu == 0x30 ? !(c->type & T_NOMMU) : cpu >= 0x40 && c->mmu) p = app(p, ", MMU");
    if (c->ppc) p = app(p, ", PowerPC");
    if (c->fast) p = app(appn(app(p, ", "), c->fast), " MB fast");
    return p;
}

enum { R_MACHINE, R_CPU, R_SPEED, R_FPU, R_MMU, R_PPC, R_FAST, ROWS };
static const char *const row_name[ROWS] = { "Machine", "CPU", "Speed", "FPU", "MMU", "PowerPC", "Fast memory" };
static int row_there(int row) { return row == R_PPC ? (cpu_can & CAN_PPC) != 0 : row == R_FAST ? (cpu_can & CAN_FAST) != 0 : 1; }
static void row_text(char *p, int row)
{
    u32 cpu = cpu_want.type & 0xFE;
    int m = cpu_machine();
    *p = 0;
    if (row == R_MACHINE) app(p, m < 0 ? "Own settings" : machines[m].label);
    else if (row == R_CPU) appn(app(p, "680"), (cpu >> 4) * 10);
    else if (row == R_SPEED) { if (cpu_want.clock) appmhz(p, cpu_want.clock & KHZ); else app(p, "Full speed"); }
    else if (row == R_FPU) app(p, cpu_want.type & T_NOFPU ? "No" : "Yes");
    else if (row == R_MMU) app(p, cpu < 0x30 ? "No (a 68020 has none)" : cpu == 0x30 ? (cpu_want.type & T_NOMMU ? "No" : "Yes") :
                               cpu_want.mmu ? "Yes" : "Hidden from AmigaOS");
    else if (row == R_PPC) app(p, cpu_want.ppc ? "Yes" : "No");
    else if (cpu_want.fast) app(appn(p, cpu_want.fast), " MB");
    else app(p, "All");
}
/* the row's next value (by 1) or the one before (by -1); the ends are ends */
static void row_step(int row, int by)
{
    u32 cpu = cpu_want.type & 0xFE;
    if (row == R_MACHINE) {
        int m = cpu_machine() + by;
        if (m >= 0 && m < MACHINES) cpu_set_machine(m);
    } else if (row == R_CPU) {
        u32 t = by > 0 ? (cpu == 0x40 ? 0x60 : cpu + 0x10) : cpu == 0x60 ? 0x40 : cpu - 0x10;
        if (t < 0x20 || t > 0x60) return;
        cpu_want.type = t;
        if (cpu_want.clock) cpu_want.clock = cpu_card(t);
    } else if (row == R_SPEED) {
        u32 k = cpu_want.clock & KHZ;
        if (by > 0 && k) {
            int i = 0;
            while (i < SPEEDS - 1 && speeds[i] <= k) i++;
            cpu_set_khz(speeds[i]);
        } else if (by < 0) {
            int i = SPEEDS - 2;
            while (i > 0 && k && speeds[i] >= k) i--;
            if (!k || speeds[i] < k) cpu_set_khz(speeds[i]);
        }
    } else if (row == R_FPU) cpu_want.type ^= T_NOFPU;
    else if (row == R_MMU) {
        if (cpu == 0x30) cpu_want.type ^= T_NOMMU;
        else if (cpu > 0x30) cpu_want.mmu ^= 1;
    } else if (row == R_PPC) cpu_want.ppc ^= 1;
    else {
        int i = 0;
        while (i < FASTS - 1 && fasts[i] < cpu_want.fast) i++;
        if (!cpu_want.fast) i = FASTS - 1;
        i += by;
        if (i >= 0 && i < FASTS) cpu_want.fast = fasts[i];
    }
}
/* the serial port's "cpu WORDS": a machine's name, mhz N|full, fpu, nofpu, mmu, nommu, ppc, noppc, fast N|all. 0: not understood,
 * and nothing is changed */
static int cpu_words(const char *l)
{
    struct cpu was = cpu_want;
    for (l = skipsp(l); *l; l = skipsp(l)) {
        int m = 0, ok = 1;
        while (m < MACHINES && !startswith(l, machines[m].name)) m++;
        if (m < MACHINES) cpu_set_machine(m);
        else if (startswith(l, "fpu")) cpu_want.type &= ~T_NOFPU;
        else if (startswith(l, "nofpu")) cpu_want.type |= T_NOFPU;
        else if (startswith(l, "mmu")) { cpu_want.mmu = 1; cpu_want.type &= ~T_NOMMU; }
        else if (startswith(l, "nommu")) { cpu_want.mmu = 0; if ((cpu_want.type & 0xFE) == 0x30) cpu_want.type |= T_NOMMU; }
        else if (startswith(l, "ppc") && cpu_can & CAN_PPC) cpu_want.ppc = 1;
        else if (startswith(l, "noppc")) cpu_want.ppc = 0;
        else if (startswith(l, "mhz") || (startswith(l, "fast") && cpu_can & CAN_FAST)) {
            int mhz = lower(*l) == 'm';
            l = skipsp(l + (mhz ? 3 : 4));
            int all = startswith(l, mhz ? "full" : "all"), n = all ? 0 : atoi_(l);
            if (!all && (n < 1 || n > 999)) ok = 0;
            else if (mhz) cpu_set_khz((u32)n * 1000u);
            else cpu_want.fast = (u32)n;
        } else ok = 0;
        if (!ok) { cpu_want = was; return 0; }
        while (*l && *l != ' ' && *l != '\t') l++;
    }
    return 1;
}

/* ---- the screen: the Shell window, drawn with the console's own control sequences ---- */
static int redraw;                                      /* the console shows something else: clear it first */
/* "C  CPU: 68040 at full speed, FPU"; "New CPU" for one that has been chosen and not started yet. The window has 61 columns */
static void cpu_line(char *t)
{
    cpu_text(app(t, cpu_changed() ? "C  New CPU: " : "C  CPU: "), &cpu_want);
}

static void draw(int sel, int left)
{
    static int drawn;
    /* the first time: clear the window and hide the cursor; later: go home and write over the same text, line by
     * line with "erase to the end of the line", so that a real display does not flash at every countdown second */
    if (redraw) { drawn = 0; redraw = 0; }
    puts_(drawn ? "\x9b" "H" : "\x9b" "0 p\x9b" "H\x9b" "J");
    drawn = 1;
    puts_("\x9b" "K\n  \x9b" "1mBoot menu\x9b" "0m\x9b" "K\n\x9b" "K\n");
    for (int i = 0; i < nentries; i++) {
        puts_(i == sel ? "  \x9b" "7m " : "   ");
        putn(i + 1);
        puts_("  ");
        puts_(entries[i].label);
        puts_(" \x9b" "0m\x9b" "K\n");
    }
    if (cpu_can) { char t[100]; cpu_line(t); puts_("\x9b" "K\n  "); puts_(t); puts_("\x9b" "K\n"); }
    puts_("\x9b" "K\n  Up/Down or 1-");
    putn(nentries);
    puts_(", Return to start.");
    if (left >= 0) { puts_("  Starting in "); putn(left); puts_(" s."); }
    puts_("\x9b" "K");
}

/* A key: '1'..'9', 'U'p, 'D'own, 'L'eft, 'R'ight, '\r', Esc (0x1b), or 0 when nothing came within us microseconds. */
static int key(long in, long us)
{
    u8 c;
    if (!WaitForChar(in, us)) return 0;
    if (Read(in, &c, 1) != 1) return 0;
    if (c == 0x1b) {                                    /* ESC [ A as well as CSI A */
        if (!WaitForChar(in, 50000)) return 0x1b;       /* Esc itself */
        if (Read(in, &c, 1) != 1 || c != '[') return -1;
        c = 0x9b;
    }
    if (c == 0x9b) {
        u8 d = 0;
        while (WaitForChar(in, 50000) && Read(in, &d, 1) == 1)
            if (d >= 0x40 && d <= 0x7e) break;              /* the end of the sequence */
        return d == 'A' ? 'U' : d == 'B' ? 'D' : d == 'C' ? 'R' : d == 'D' ? 'L' : -1;
    }
    if (c == '\n') c = '\r';
    return c;
}

/* seconds since an earlier call, from the system clock (DateStamp: days, minutes, ticks of 1/50 s) */
static u32 now_ticks(void)
{
    long d[3];
    DateStamp(d);
    return ((u32)d[0] * 1440u + (u32)d[1]) * 3000u + (u32)d[2];
}

/* ---- the menu on the serial port (DESIGN D131): 115200 8N1, as Zenix's console, so one terminal follows the menu,
 * zenixboot and the kernel. The port is AmigaOS's to give (misc.resource): someone else's means no serial menu. What
 * arrives is taken by an RBF interrupt (sr_isr, boot/bootmenu-start.S) into a ring that holds 89 ms, twice what comes
 * between two looks. Only whole lines count ("boot 2" and Return), so noise neither chooses nor stops the countdown.
 * Sending never waits for the other end: Paula sends with or without one, and if its buffer does not get empty in a
 * few byte times, the text is dropped. ---- */
#define CUSTOM(r) (*(volatile u16 *)(0xDFF000 + (r)))
#define SERDATR 0x18
#define INTENAR 0x1C
#define SERDAT  0x30
#define SERPER  0x32
#define INTENA  0x9A
#define INTREQ  0x9C
#define INTB_RBF 11
#define INTF_RBF 0x0800
#define SER_115200 30                                   /* kernel/serial.c serial_init: the same number */
#define TBE  0x2000                                     /* SERDATR: the transmit buffer is empty */
#define TSRE 0x1000                                     /* ... and the shift register */
#define SR_SIZE 1024                                    /* sr_isr has the same number */
#define AllocMisc(u, n)     bm_os(MiscBase, -6, (long)(u), 0, 0, 0, 0, (long)(n))      /* 0, or the owner's name */
#define FreeMisc(u)         bm_os(MiscBase, -12, (long)(u), 0, 0, 0, 0, 0)
#define MR_SERIALPORT 0
#define MR_SERIALBITS 1

static void *MiscBase, *ser_oldvec;
static int ser_on;
static u16 ser_oldena;
static struct { volatile u16 head, tail; volatile u8 b[SR_SIZE]; } ser_ring;
static struct {                                         /* exec's struct Interrupt: 22 bytes, no padding */
    u16 link[4]; u8 type, pri; u16 name[2], data[2], code[2];
} ser_int;
static void putptr(u16 *d, const void *p) { d[0] = (u16)((u32)p >> 16); d[1] = (u16)(u32)p; }

/* wait until SERDATR has these bits, at most about four byte times: each look also reads a CIA, which takes one of its
 * clocks (0.7 microseconds or more on any CPU, Emu68 too) */
static int ser_wait(u16 bits, int looks)
{
    while ((CUSTOM(SERDATR) & bits) != bits) {
        if (!--looks) return 0;
        (void)*(volatile u8 *)0xBFE001;
    }
    return 1;
}
static void ser_raw(u8 c)
{
    static u8 stuck;                                    /* it did not empty last time: one look, no wait */
    stuck = !ser_wait(TBE, stuck ? 1 : 500);
    if (!stuck) CUSTOM(SERDAT) = 0x100 | c;             /* a stop bit and the byte */
}
static void ser_puts(const char *s)
{
    if (!ser_on) return;
    for (; *s; s++) {
        if (*s == '\n') ser_raw('\r');
        ser_raw((u8)*s);
    }
}
static void ser_putn(int n)
{
    if (n < 0) { ser_puts("-"); n = -n; }
    char b[2] = { (char)('0' + n % 10), 0 };
    if (n > 9) ser_putn(n / 10);
    ser_puts(b);
}

static void ser_open(void)
{
    static const char me[] = "bootmenu";
    if (ser_on || serial_off || !(MiscBase = OpenResource("misc.resource"))) return;
    if (AllocMisc(MR_SERIALPORT, me)) return;
    if (AllocMisc(MR_SERIALBITS, me)) { FreeMisc(MR_SERIALPORT); return; }
    ser_int.type = 2;                                   /* NT_INTERRUPT */
    putptr(ser_int.name, me);
    putptr(ser_int.data, &ser_ring);
    putptr(ser_int.code, sr_isr);
    ser_oldena = CUSTOM(INTENAR) & INTF_RBF;
    CUSTOM(INTENA) = INTF_RBF;                          /* off while the vector changes */
    ser_ring.head = ser_ring.tail = 0;
    ser_oldvec = SetIntVector(INTB_RBF, &ser_int);
    CUSTOM(SERPER) = SER_115200;
    (void)CUSTOM(SERDATR);
    CUSTOM(INTREQ) = INTF_RBF;                          /* what came before is nobody's */
    CUSTOM(INTENA) = 0x8000 | INTF_RBF;
    ser_on = 1;
}

/* everything back as it was, before anything else is started: the last byte out, the vector, the interrupt's enable
 * bit, AmigaOS's own rate (RawIOInit: 9600; the register cannot be read), the port */
static void ser_close(void)
{
    if (!ser_on) return;
    ser_on = 0;
    ser_wait(TBE | TSRE, 500);
    CUSTOM(INTENA) = INTF_RBF;
    (void)SetIntVector(INTB_RBF, ser_oldvec);
    RawIOInit();
    CUSTOM(INTREQ) = INTF_RBF;
    CUSTOM(INTENA) = ser_oldena ? 0x8000 | INTF_RBF : INTF_RBF;
    FreeMisc(MR_SERIALBITS);
    FreeMisc(MR_SERIALPORT);
}

static void ser_menu(int sel, int left)
{
    ser_puts("\n\nBoot menu (bootmenu " BM_VERSION ")\n\n");
    for (int i = 0; i < nentries; i++) {
        ser_puts(i == sel ? " * " : "   ");
        ser_putn(i + 1);
        ser_puts("  ");
        ser_puts(entries[i].label);
        ser_puts("\n");
    }
    if (left >= 0) {
        ser_puts("\nEntry ");
        ser_putn(sel + 1);
        ser_puts(" (*) starts in ");
        ser_putn(left);
        ser_puts(" s.\n");
    } else
        ser_puts("\nThe countdown is stopped.\n");
    if (cpu_can) {
        static char t[100];
        cpu_text(t, &cpu_want);
        ser_puts("CPU: "); ser_puts(t); ser_puts(cpu_changed() ? ", from the next start\n" : "\n");
    }
    ser_puts("Type a line and Return: boot N (start entry N), stop (the countdown), menu (again).\n");
    if (cpu_can) ser_puts("cpu WORDS: another CPU, as cpu a1230fpu (docs/man/bootmenu.txt).\n");
}

/* the typed lines: 1..9 for "boot N", SER_STOP, SER_MENU, or 0 when no such line has come */
enum { SER_STOP = 10, SER_MENU, SER_CPU };
static int ser_command(const char *l)
{
    l = skipsp(l);
    if (cpu_can && startswith(l, "cpu")) return cpu_words(l + 3) ? SER_CPU : 0;
    int r = startswith(l, "boot") ? 1 : startswith(l, "stop") ? SER_STOP : startswith(l, "menu") ? SER_MENU : 0;
    if (!r) return 0;
    l = skipsp(l + 4);
    if (r == 1) {
        r = *l - '0';
        if (r < 1 || r > nentries) return 0;
        l = skipsp(l + 1);
    }
    return *l ? 0 : r;
}
static int ser_poll(void)
{
    static char line[64];
    static int len, over, cr;
    static u32 hinted;
    if (!ser_on) return 0;
    for (int n = 0; n < 128 && ser_ring.tail != ser_ring.head; n++) {   /* (bounded: endless noise holds nothing up) */
        u8 c = ser_ring.b[ser_ring.tail];
        int lf = cr;
        ser_ring.tail = (ser_ring.tail + 1) & (SR_SIZE - 1);
        cr = c == '\r';
        if (c == '\r' || c == '\n') {
            if ((c == '\n' && lf) || (!len && !over)) continue;         /* CR LF is one end; an empty line nothing */
            line[len] = 0;
            int r = over ? 0 : ser_command(line);
            len = over = 0;
            ser_puts("\n");
            if (r) return r;
            if (now_ticks() - hinted >= 50) {           /* at most one a second */
                hinted = now_ticks();
                ser_puts("Not understood: boot 1-");
                ser_putn(nentries);
                ser_puts(", stop or menu, and Return.\n");
            }
        } else if (c == 8 || c == 127) {
            if (len) { len--; ser_puts("\b \b"); }
        } else if (c >= 32 && c < 127) {
            if (len == (int)sizeof line - 1) { over = 1; continue; }
            line[len++] = (char)c;
            ser_raw(c);
        }
    }
    return 0;
}

/* a look at the serial port while the menu is shown: 0 nothing for the screen, 1 draw it again, 2 start *sel */
static int ser_look(int *sel, int *left)
{
    int r = ser_poll();
    if (!r) return 0;
    if (r == SER_MENU) { ser_menu(*sel, *left); return 0; }
    *left = -1;
    if (r == SER_CPU) { ser_menu(*sel, -1); return 1; }
    if (r == SER_STOP) { ser_puts("The countdown is stopped.\n"); return 1; }
    *sel = r - 1;
    return 2;
}

/* ---- the menu's own screen: no title bar, no mouse pointer, the text drawn here and the keys read directly ----
 * A screen like the Workbench's (SA_LikeWorkbench: the same mode and font), quiet (no title bar), with one borderless
 * backdrop window that takes the keys (IDCMP VANILLAKEY for 1-9 and Return, RAWKEY for the cursor keys) and has a
 * blank pointer. Values from the NDK headers (intuition/screens.h, intuition.h). If any of it fails, the console
 * window below is used. */
static void *IntuitionBase, *GfxBase;
static u8 *gui_scr, *gui_win, *gui_ptr;
#define TAG_DONE 0u
#define SA_Depth 0x80000025u
#define SA_ShowTitle 0x80000036u
#define SA_Quiet 0x80000038u
#define SA_LikeWorkbench 0x80000047u
#define WA_Left 0x80000064u
#define WA_Top 0x80000065u
#define WA_Width 0x80000066u
#define WA_Height 0x80000067u
#define WA_IDCMP 0x8000006Au
#define WA_Flags 0x8000006Bu
#define WA_CustomScreen 0x80000070u
#define WFLG_SIMPLE_REFRESH 0x40u
#define WFLG_BACKDROP 0x100u
#define WFLG_BORDERLESS 0x800u
#define WFLG_ACTIVATE 0x1000u
#define WFLG_RMBTRAP 0x10000u
#define WFLG_NOCAREREFRESH 0x20000u
#define IDCMP_RAWKEY 0x400u
#define IDCMP_VANILLAKEY 0x200000u
#define GUI_RP() ((void *)*(u32 *)(gui_win + 50))           /* Window.RPort */
#define GUI_PORT() ((void *)*(u32 *)(gui_win + 86))         /* Window.UserPort */

static void gui_close(void)
{
    if (gui_win) bm_os(IntuitionBase, -72, 0, 0, 0, 0, (long)gui_win, 0);       /* CloseWindow */
    if (gui_scr) bm_os(IntuitionBase, -66, 0, 0, 0, 0, (long)gui_scr, 0);       /* CloseScreen */
    if (gui_ptr) FreeMem(gui_ptr, 16);
    gui_win = gui_scr = gui_ptr = 0;
}

static int gui_open(void)
{
    if (!IntuitionBase) IntuitionBase = OpenLibrary("intuition.library", 39);
    if (!GfxBase) GfxBase = OpenLibrary("graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 0;
    u32 st[] = { SA_LikeWorkbench, 1, SA_Depth, 2, SA_Quiet, 1, SA_ShowTitle, 0, TAG_DONE };
    gui_scr = (u8 *)bm_os(IntuitionBase, -612, 0, 0, 0, 0, 0, (long)st);        /* OpenScreenTagList(NULL, tags) */
    if (!gui_scr)
        return 0;
    u32 wt[] = { WA_CustomScreen, (u32)gui_scr, WA_Left, 0, WA_Top, 0,
                 WA_Width, *(u16 *)(gui_scr + 12), WA_Height, *(u16 *)(gui_scr + 14),
                 WA_Flags, WFLG_BORDERLESS | WFLG_BACKDROP | WFLG_ACTIVATE | WFLG_RMBTRAP | WFLG_SIMPLE_REFRESH |
                           WFLG_NOCAREREFRESH,
                 WA_IDCMP, IDCMP_VANILLAKEY | IDCMP_RAWKEY, TAG_DONE };
    gui_win = (u8 *)bm_os(IntuitionBase, -606, 0, 0, 0, 0, 0, (long)wt);        /* OpenWindowTagList(NULL, tags) */
    gui_ptr = AllocMem(16, MEMF_CHIP | MEMF_CLEAR);                             /* a blank one-line sprite */
    if (!gui_win || !gui_ptr) {
        gui_close();
        return 0;
    }
    bm_os(IntuitionBase, -270, 1, 16, 0, 0, (long)gui_win, (long)gui_ptr);     /* SetPointer: invisible */
    if (black) {                                        /* colour 0 the background, 1 the text, 2 the text on the bar */
        void *vp = gui_scr + 44;                        /* Screen.ViewPort */
        bm_os(GfxBase, -288, 0, 0, 0, 0, (long)vp, 0);                         /* SetRGB4(vp, 0, 0, 0, 0) */
        bm_os(GfxBase, -288, 1, 0xC, 0xC, 0xC, (long)vp, 0);                   /* light grey */
        bm_os(GfxBase, -288, 2, 0, 0, 0, (long)vp, 0);                         /* black */
    }
    return 1;
}

/* one line of text at text row `row`, padded with spaces to the full width, so it covers what was there */
static void gui_line(int row, const char *s, int inverse)
{
    void *rp = GUI_RP();
    u32 h = *(u16 *)((u8 *)rp + 58), base = *(u16 *)((u8 *)rp + 62);          /* TxHeight, TxBaseline */
    u32 x = 2 * *(u16 *)((u8 *)rp + 60);                                       /* two characters in (TxWidth) */
    static char buf[84];
    int n = 0;
    while (*s && n < 78) buf[n++] = *s++;
    int end = inverse ? n : 78;
    while (n < end) buf[n++] = ' ';
    bm_os(GfxBase, -354, 1, 0, 0, 0, 0, (long)rp);                               /* SetDrMd(JAM2) */
    if (inverse) {                                       /* the padding outside the bar in the normal colours */
        bm_os(GfxBase, -342, 1, 0, 0, 0, 0, (long)rp);
        bm_os(GfxBase, -348, 0, 0, 0, 0, 0, (long)rp);
        bm_os(GfxBase, -240, 0, (long)(8 + row * h + base), 0, 0, 0, (long)rp);
        static const char sp[] = "                                                                                ";
        bm_os(GfxBase, -60, 80, 0, 0, 0, (long)sp, (long)rp);
    }
    bm_os(GfxBase, -342, inverse ? 2 : 1, 0, 0, 0, 0, (long)rp);                /* SetAPen */
    bm_os(GfxBase, -348, inverse ? 1 : 0, 0, 0, 0, 0, (long)rp);                /* SetBPen */
    bm_os(GfxBase, -240, (long)x, (long)(8 + row * h + base), 0, 0, 0, (long)rp);   /* Move(rp, x, y) */
    bm_os(GfxBase, -60, n, 0, 0, 0, (long)buf, (long)rp);                       /* Text(rp, buf, n) */
}

static void gui_draw(int sel, int left)
{
    static char t[120];
    int row = 1;
    gui_line(row++, "Boot menu", 0);
    gui_line(row++, "", 0);
    for (int i = 0; i < nentries; i++) {
        int n = 0;
        t[n++] = ' '; t[n++] = (char)('1' + i); t[n++] = ' '; t[n++] = ' ';
        for (const char *s = entries[i].label; *s && n < 70; ) t[n++] = *s++;
        t[n++] = ' '; t[n] = 0;
        gui_line(row++, t, i == sel);
    }
    gui_line(row++, "", 0);
    if (cpu_can) { cpu_line(t); gui_line(row++, t, 0); gui_line(row++, "", 0); }
    int n = 0;
    for (const char *s = "Up/Down or 1-"; *s; ) t[n++] = *s++;
    t[n++] = (char)('0' + nentries);
    for (const char *s = ", Return to start."; *s; ) t[n++] = *s++;
    if (left >= 0) {
        for (const char *s = "  Starting in "; *s; ) t[n++] = *s++;
        if (left >= 10) t[n++] = (char)('0' + left / 10);
        t[n++] = (char)('0' + left % 10);
        for (const char *s = " s."; *s; ) t[n++] = *s++;
    }
    t[n] = 0;
    gui_line(row, t, 0);
}

/* the next key from the window: '1'..'9', '\r', 'U', 'D', 'L', 'R', Esc, -1 for any other, 0 when there is none */
static int gui_key(void)
{
    u8 *m;
    while ((m = (u8 *)bm_os(SysBase, -372, 0, 0, 0, 0, (long)GUI_PORT(), 0))) {   /* GetMsg */
        u32 cls = *(u32 *)(m + 20);
        u32 code = *(u16 *)(m + 24);
        bm_os(SysBase, -378, 0, 0, 0, 0, 0, (long)m);                            /* ReplyMsg */
        if (cls == IDCMP_VANILLAKEY)
            return code == '\n' ? '\r' : (int)code;
        if (cls == IDCMP_RAWKEY && !(code & 0x80))
            return code == 0x4C ? 'U' : code == 0x4D ? 'D' : code == 0x4E ? 'R' : code == 0x4F ? 'L' : -1;
    }
    return 0;
}

/* The menu window: a borderless console window as big as the Workbench screen, so the menu fills the screen. 0 if it
 * cannot be opened (then the Shell's own window is used, as before). */
static long menu_con;
static long menu_in(void) { return menu_con ? menu_con : Input(); }
static void menu_open(void)
{
    if (gui_open())
        return;
    void *ib = OpenLibrary("intuition.library", 37);
    if (!ib)
        return;
    u8 *scr = (u8 *)bm_os(ib, -510, 0, 0, 0, 0, 0, 0);          /* LockPubScreen(NULL): the default screen */
    if (scr) {
        u32 w = *(u16 *)(scr + 12), h = *(u16 *)(scr + 14);
        bm_os(ib, -516, 0, 0, 0, 0, 0, (long)scr);              /* UnlockPubScreen(NULL, scr) */
        static char spec[100];
        int n = 0;
        for (const char *q = "CON:0/0/"; *q; ) spec[n++] = *q++;
        u32 v[2] = { w, h };
        for (int k = 0; k < 2; k++) {
            char b[8]; int i = 7; b[i] = 0;
            do { b[--i] = '0' + v[k] % 10; v[k] /= 10; } while (v[k] && i);
            while (b[i]) spec[n++] = b[i++];
            spec[n++] = '/';
        }
        const char *rest = "/NOBORDER/NOSIZE/NOCLOSE/NODEPTH/NODRAG/SIMPLE";    /* no title: no title bar */
        while (*rest) spec[n++] = *rest++;
        spec[n] = 0;
        menu_con = Open(spec, MODE_OLDFILE);
        if (menu_con)
            out = menu_con;
    }
    CloseLibrary(ib);
}
static void menu_close(void)
{
    gui_close();
    if (!menu_con)
        return;
    Close(menu_con);
    menu_con = 0;
    out = Output();
}

/* ---- the CPU page: Up/Down a row, Left/Right its value, Return keeps the choice, Esc leaves it as it was ---- */
#define PAGE_ROWS 18
static void page_line(int row, const char *s, int inverse)
{
    if (gui_win) { gui_line(row, s, inverse); return; }
    if (row == 1) puts_("\x9b" "H");
    puts_(inverse ? "\x9b" "K\n  \x9b" "7m" : "\x9b" "K\n  ");
    puts_(s);
    puts_("\x9b" "0m\x9b" "K");
}
static void page_draw(int sel)
{
    static char t[120];
    int row = 1;
    page_line(row++, "Which CPU", 0);
    page_line(row++, "", 0);
    for (int i = 0; i < ROWS; i++) {
        if (!row_there(i)) continue;
        char *p = app(app(t, " "), row_name[i]);
        while (p < t + 15) *p++ = ' ';
        row_text(p, i);
        p += slen(p);
        while (p < t + 46) *p++ = ' ';
        *p = 0;
        page_line(row++, t, i == sel);
    }
    page_line(row++, "", 0);
    cpu_text(app(t, "Now:   "), &cpu_now);
    page_line(row++, t, 0);
    cpu_text(app(t, "Then:  "), &cpu_want);
    page_line(row++, t, 0);
    page_line(row++, cpu_restart() ? "The Amiga restarts once when an entry is started." : "", 0);
    page_line(row++, "Ctrl-Amiga-Amiga or power off gives the normal CPU back.", 0);
    page_line(row++, "", 0);
    page_line(row++, "Up/Down, Left/Right. Return keeps the choice, Esc does not.", 0);
}
static void page_clear(void)
{
    if (gui_win) for (int i = 1; i <= PAGE_ROWS; i++) gui_line(i, "", 0);
    else puts_("\x9b" "H\x9b" "J");
    redraw = 1;
}
static void cpu_page(void)
{
    struct cpu was = cpu_want;
    int sel = 0;
    page_clear();
    page_draw(sel);
    for (;;) {
        int k = gui_win ? gui_key() : key(menu_in(), 200000);
        if (k == 0) { if (gui_win) bm_os(DOSBase, -198, 0, 2, 0, 0, 0, 0); continue; }      /* Delay(2) */
        if (k == '\r') break;
        if (k == 0x1b) { cpu_want = was; break; }
        int to = sel + (k == 'D') - (k == 'U');
        while (to > 0 && to < ROWS && !row_there(to)) to += k == 'D' ? 1 : -1;
        if (to >= 0 && to < ROWS && row_there(to)) sel = to;
        if (k == 'L' || k == 'R' || k == ' ') row_step(sel, k == 'L' ? -1 : 1);
        page_draw(sel);
    }
    page_clear();
}

/* The menu runs at priority 21 while it is shown, above the disk tasks (their filesystems run at 10) and the input
 * handler (20): at boot those are busy mounting the other partitions and would otherwise leave it no time to draw or
 * answer a key for seconds (seen on the A1200: the countdown stood at 5 for 3 s, then jumped to 2). It only waits for
 * keys, so it takes nothing from them. The countdown follows the clock, not the number of waits. */
#define Delay(t) bm_os(DOSBase, -198, 0, (long)(t), 0, 0, 0, 0)
static int choose_gui(void)
{
    void *me = FindTask(0);
    long oldpri = SetTaskPri(me, 21);
    int sel = defchoice, left = timeout, s;
    u32 start = now_ticks();
    gui_draw(sel, left);
    ser_menu(sel, left);
    for (;;) {
        int k = gui_key();
        if (k == 0) {
            if ((s = ser_look(&sel, &left))) {
                gui_draw(sel, left);
                if (s == 2) break;
            }
            Delay(2);                                   /* 40 ms between looks at the keys */
            if (left < 0) continue;
            int l = timeout - (int)((now_ticks() - start) / 50u);
            if (l < 0) break;
            if (l != left) { left = l; gui_draw(sel, left); }
            continue;
        }
        left = -1;                                      /* any key stops the countdown */
        if (k == '\r') break;
        if (cpu_can && (k == 'c' || k == 'C')) { cpu_page(); ser_menu(sel, left); }
        if (k == 'U' && sel > 0) sel--;
        else if (k == 'D' && sel < nentries - 1) sel++;
        else if (k >= '1' && k < '1' + nentries) { sel = k - '1'; gui_draw(sel, left); break; }
        gui_draw(sel, left);
    }
    SetTaskPri(me, oldpri);
    return sel;
}

static int choose(void)
{
    if (gui_win)
        return choose_gui();
    long in = menu_in();
    void *me = FindTask(0);
    long oldpri = SetTaskPri(me, 21);
    int sel = defchoice, left = timeout, s;
    u32 start = now_ticks();
    SetMode(in, 1);                                     /* raw: keys arrive one by one, not echoed */
    draw(sel, left);
    ser_menu(sel, left);
    for (;;) {
        int k = key(in, ser_on ? 40000 : left >= 0 ? 200000 : 0x7fffffff);
        if (k == 0) {
            if ((s = ser_look(&sel, &left))) {
                draw(sel, left);
                if (s == 2) break;
            }
            if (left < 0) continue;
            int l = timeout - (int)((now_ticks() - start) / 50u);
            if (l < 0) break;
            if (l != left) { left = l; draw(sel, left); }
            continue;
        }
        left = -1;                                      /* any key stops the countdown */
        if (k == '\r') break;
        if (cpu_can && (k == 'c' || k == 'C')) { cpu_page(); ser_menu(sel, left); }
        if (k == 'U' && sel > 0) sel--;
        else if (k == 'D' && sel < nentries - 1) sel++;
        else if (k >= '1' && k < '1' + nentries) { sel = k - '1'; draw(sel, left); break; }
        draw(sel, left);
    }
    SetMode(in, 0);
    SetTaskPri(me, oldpri);
    puts_("\x9b" " p\n\n");                         /* the cursor back on */
    return sel;
}

/* Boot partition NAME at the next reset (kt_blob, boot/bootmenu-start.S), then reboot. Returns only on failure. */
static void boot_partition(const char *name, int clean)
{
    u32 n = kt_blob_end - kt_blob;
    u8 *p = AllocMem(n, MEMF_CHIP | MEMF_CLEAR);
    if (!p) { puts_("bootmenu: no chip memory for the boot helper\n"); return; }
    for (u32 i = 0; i < n; i++) p[i] = kt_blob[i];
#define AT(sym) (p + ((sym) - kt_blob))
#define L(sym, i) (((u32 *)AT(sym))[i])
    for (int i = 0; i < 31 && name[i]; i++) AT(kt_target)[i] = name[i];
    Forbid();
    u32 oldmem = EXEC_L(KICKMEMPTR), oldtag = EXEC_L(KICKTAGPTR);
    if (clean) {                                        /* another system's modules and patches do not come along */
        u16 sum = 0;
        oldmem = oldtag = 0;
        EXEC_L(42) = EXEC_L(46) = EXEC_L(50) = 0;       /* Cold-, Cool-, WarmCapture: under ExecBase's own checksum */
        for (int i = 34; i < 82; i += 2) sum += EXEC_W(i);
        EXEC_W(82) = (u16)~sum;                         /* ChkSum */
    }
    L(kt_memlist, 0) = oldmem;                          /* ln_Succ: the lists already there stay */
    *(u32 *)(AT(kt_memlist) + 16) = (u32)p;             /* me_Addr */
    *(u32 *)(AT(kt_memlist) + 20) = n;                  /* me_Length */
    L(kt_tags, 0) = (u32)AT(kt_res);
    L(kt_tags, 1) = oldtag ? (oldtag | 0x80000000u) : 0;
    L(kt_oldmem, 0) = oldmem;
    L(kt_oldtag, 0) = oldtag;
    *(u32 *)(AT(kt_res) + 2) = (u32)AT(kt_res);         /* rt_MatchTag */
    *(u32 *)(AT(kt_res) + 6) = (u32)(p + n);            /* rt_EndSkip */
    *(u32 *)(AT(kt_res) + 14) = (u32)AT(kt_name);       /* rt_Name */
    *(u32 *)(AT(kt_res) + 18) = (u32)AT(kt_name);       /* rt_IdString */
    *(u32 *)(AT(kt_res) + 22) = (u32)AT(kt_code);       /* rt_Init */
    EXEC_L(KICKMEMPTR) = (u32)AT(kt_memlist);
    EXEC_L(KICKTAGPTR) = (u32)AT(kt_tags);
    EXEC_L(KICKCHECKSUM) = SumKickData();
    CacheClearU();                                      /* the helper is code: out of the data cache, into memory */
    ColdReboot();
    Permit();
}

/* the klog area (the note lies inside it). The whole area is taken with AllocAbs(), never just the note's 16 bytes:
 * exec writes a free-memory header (8 bytes) at the start of whatever free remainder an allocation leaves, and a
 * remainder starting at the note's end was slot 0's first text bytes, which FreeMem() then left damaged. The area
 * ends at the (rounded) top of chip RAM, so taking all of it leaves no remainder inside it */
static u32 *klog_area(void)
{
    u32 top = EXEC_L(0x3E) & ~0xFFFu;                   /* MaxLocMem: the end of chip RAM, rounded as the kernel does */
    return (u32 *)(top - KLOG_AREA_SIZE);
}
#define NOTE(a) ((u32 *)((u8 *)(a) + BOOTNOTE_OFF))

/* take the note if there is one: its kind, or 0. FreeMem() writes a free-memory header (8 bytes: slot 0's magic and
 * size) at the area's start unless the free memory just below it ends there, so the two calls run under Forbid()
 * (audit3 B8): no other task can take the memory below meanwhile, and FreeMem() then merges the area back into the
 * free block it came from. A header is written at the area's start only when a free block already began there,
 * whose header was in those bytes before bootmenu ran. Restoring the 8 bytes after FreeMem() (the audit's proposal)
 * would overwrite that header and break AmigaOS's memory list, so it is not done. */
static u32 note_take(void)
{
    Forbid();
    u32 *a = (u32 *)AllocAbs(KLOG_AREA_SIZE, klog_area()), kind = 0;
    if (a) {                                            /* else in use by AmigaOS: no note can be there */
        u32 *n = NOTE(a);
        if (n[0] == BOOTNOTE_MAGIC && n[2] == ~(BOOTNOTE_MAGIC + n[1]) &&
            (n[1] == BOOTNOTE_AMIGAOS || n[1] == BOOTNOTE_ZENIX || (n[1] > BOOTNOTE_ENTRY && n[1] <= BOOTNOTE_ENTRY + MAXENTRY)))
            kind = n[1];
        n[0] = n[1] = n[2] = n[3] = 0;
        FreeMem(a, KLOG_AREA_SIZE);
    }
    Permit();
    return kind;
}

/* started as "bootzenix" (or "bootamigaos"): leave the note and reboot */
static long note_reboot(u32 kind)
{
    u32 *a = (u32 *)AllocAbs(KLOG_AREA_SIZE, klog_area());
    if (!a) {
        puts_("bootmenu: the memory for the boot note is in use; reboot and choose in the menu\n");
        return 10;
    }
    u32 *n = NOTE(a);
    n[0] = BOOTNOTE_MAGIC;
    n[1] = kind;
    n[2] = ~(BOOTNOTE_MAGIC + kind);
    n[3] = 0;
    CacheClearU();
    ColdReboot();
    return 10;
}

/* the entry a note asks for: the one with its number (cpu_start), else the first "partition" entry for AmigaOS, the first "run ...zenixboot" for Zenix */
static int note_entry(u32 kind)
{
    if (kind > BOOTNOTE_ENTRY) return (int)(kind - BOOTNOTE_ENTRY) <= nentries ? (int)(kind - BOOTNOTE_ENTRY) - 1 : -1;
    for (int i = 0; i < nentries; i++) {
        if (kind == BOOTNOTE_AMIGAOS && entries[i].action == A_PARTITION)
            return i;
        if (kind == BOOTNOTE_ZENIX && entries[i].action == A_RUN) {
            const char *a = entries[i].arg;
            for (; *a; a++)
                if (lower(a[0]) == 'z' && lower(a[1]) == 'e' && lower(a[2]) == 'n' && lower(a[3]) == 'i' &&
                    lower(a[4]) == 'x' && lower(a[5]) == 'b')
                    return i;
        }
    }
    return -1;
}

/* the Kickstart for entry e, from the next restart on: its own, or the one Emu68 started with. 0: it cannot be, and why is said */
static int rom_choose(const struct entry *e)
{
    const char *why = "this Amiga cannot change its Kickstart";
    if (!e->kick[0]) {
        if (cpu_can & CAN_ROM) bm_super(ew_rom, 0);
        return 1;
    }
    if (cpu_can & CAN_ROM) {
        const long half = 524288;
        long f = Open(e->kick, MODE_OLDFILE), n = 0;
        u8 *m = AllocMem(2 * half, 0), more;
        why = !f ? "the file is not there" : !m ? "no memory" : "it is not a Kickstart for this Emu68";
        if (f && m) n = Read(f, m, 2 * half);
        if (n != half && (n != 2 * half || Read(f, &more, 1) != 0)) n = 0;
        if (f) Close(f);
        bm_super(ew_rom, 0);                            /* so that bit 1 tells whether this one was taken */
        if (n) { CacheClearU(); bm_super(ew_rom, (u32)m | (n > half)); }
        if (m) FreeMem(m, 2 * half);
        if (bm_super(er_rom, 0) & 2) return 1;
    }
    puts_("bootmenu: "); puts_(e->kick); puts_(": "); puts_(why); puts_("\n");
    ser_open();
    ser_puts("bootmenu: "); ser_puts(e->kick); ser_puts(": "); ser_puts(why); ser_puts("\n");
    return 0;
}

static const char cpu_refused[] = "The CPU that was chosen did not come: started with this one.\n";
/* before entry n is started: the CPU that was chosen. One that needs a restart: a partition is started by one anyway
 * (boot_partition), for anything else the menu restarts with a note to itself. Returns when the entry can go on */
static void cpu_start(int n)
{
    int restart = (cpu_can & CAN_ROM) && (bm_super(er_rom, 0) & 1);     /* the other Kickstart is there: the own one comes back */
    if (!cpu_can || !(restart || cpu_changed())) return;
    restart |= cpu_restart();
    cpu_write();
    if (restart && entries[n].action != A_PARTITION) note_reboot(BOOTNOTE_ENTRY + 1 + (u32)n);
    cpu_look();
}

/* the mouse button held (port 1): 0 left, 1 right, -1 none, or both (Kickstart's own Early Startup menu took those, and a
 * mouse that is not there reads as none). Three looks over 40 ms, all the same. The right button's pin has to be driven high
 * to be read: input.device's mouse driver does that when it has the pin, else it is done here (potgo.resource) */
static int held(void)
{
    void *potgo = OpenResource("potgo.resource");
    long pin = potgo ? bm_os(potgo, -6, 0x0C00, 0, 0, 0, 0, 0) & 0x0C00 : 0;        /* AllocPotBits: OUTLY, DATLY */
    if (pin == 0x0C00) { bm_os(potgo, -18, 0x0C00, 0x0C00, 0, 0, 0, 0); Delay(1); } /* WritePotgo */
    u32 was = 3;
    for (int i = 0; i < 3; i++) {
        if (i) Delay(1);
        was &= (*(volatile u8 *)0xBFE001 & 0x40 ? 0u : 1u) | (CUSTOM(0x16) & 0x0400 ? 0u : 2u);     /* CIA-A; POTGOR */
    }
    if (pin) bm_os(potgo, -12, pin, 0, 0, 0, 0, 0);                                 /* FreePotBits */
    return was == 1 ? 0 : was == 2 ? 1 : -1;
}
/* the entry the button held asks for, or -1: the menu */
static int button_entry(void)
{
    int b = held(), n = b < 0 ? 0 : button[b];
    if (n < 0) return note_entry(n == B_AMIGAOS ? BOOTNOTE_AMIGAOS : BOOTNOTE_ZENIX);
    return n >= 1 && n <= nentries ? n - 1 : -1;
}

long bm_main(void)
{
    DOSBase = OpenLibrary("dos.library", 37);
    if (!DOSBase) return 20;
    out = Output();
    {
        char name[108];
        const char *me = name;
        if (GetProgramName(name, sizeof name)) {
            for (char *q = name; *q; q++)
                if (*q == ':' || *q == '/')
                    me = q + 1;
            int z = 1, a = 1;
            const char *zw = "bootzenix", *aw = "bootamigaos";
            for (int i = 0; i < 12; i++) {
                if (z && lower(me[i]) != zw[i]) z = 0;
                if (a && lower(me[i]) != aw[i]) a = 0;
                if (!me[i]) break;
            }
            if (z || a) {
                long rc = note_reboot(z ? BOOTNOTE_ZENIX : BOOTNOTE_AMIGAOS);
                CloseLibrary(DOSBase);
                return rc;
            }
        }
    }
    if (!read_conf()) {
        puts_("bootmenu: no entries in S:BootMenu.conf\n");
        CloseLibrary(DOSBase);
        return 5;
    }
    if (defchoice < 0 || defchoice >= nentries) defchoice = 0;
    cpu_look();
    u32 note = note_take();
    int asked = note_entry(note), b = button_entry();   /* reboot amigaos / bootzenix: no menu this time */
    int restarted = note > BOOTNOTE_ENTRY;          /* for another CPU (cpu_start): never twice for the same start */
    if (b >= 0) asked = b;                          /* a button held now says more than the note */
    menu_open();
    ser_open();
    for (;;) {
        if (asked < 0) asked = choose();
        struct entry *e = &entries[asked];
        /* Zenix reads a held left button as "no memory protection": give the hand five seconds to let go */
        for (int i = 0; b >= 0 && e->action == A_RUN && i < 250 && !(*(volatile u8 *)0xBFE001 & 0x40); i++) Delay(1);
        b = -1;
        ser_puts("Starting ");
        ser_putn(asked + 1);
        ser_puts("  ");
        ser_puts(e->label);
        ser_puts("...\n");
        int refused = restarted && cpu_restart();
        if (refused) ser_puts(cpu_refused);
        ser_close();                                    /* the port is AmigaOS's again before anything runs */
        asked = -1;
        puts_("Starting ");
        puts_(e->label);
        puts_("...\n");
        if (refused) puts_(cpu_refused);
        int go = rom_choose(e);
        if (go && !restarted) cpu_start((int)(e - entries));
        restarted = 0;
        if (e->action != A_PARTITION)
            menu_close();                               /* the command or the rescue Shell gets the Shell's window */
        if (e->action == A_SHELL) break;
        if (e->action == A_PARTITION) { if (go) boot_partition(e->arg, e->clean); }
        else {
            u32 tags[1] = { 0 };                        /* TAG_DONE */
            long rc = SystemTagList(e->arg, tags);
            puts_("bootmenu: ");
            puts_(e->arg);
            puts_(" ended with code ");
            putn((int)rc);
            puts_("\n");
            ser_open();
            ser_puts("\nbootmenu: ");
            ser_puts(e->arg);
            ser_puts(" ended with code ");
            ser_putn((int)rc);
            ser_puts("\n");
        }
        ser_open();
        puts_("Press Return for the menu.\n");
        ser_puts("Type menu or boot N, and Return.\n");
        long in = Input();
        int r = 0;
        redraw = 1;
        SetMode(in, 1);
        while (r != SER_MENU && (r < 1 || r > nentries) && key(in, ser_on ? 40000 : 0x7fffffff) != '\r')
            r = ser_poll();
        SetMode(in, 0);
        if (r >= 1 && r <= nentries) asked = r - 1;
        else menu_open();
    }
    CloseLibrary(DOSBase);
    return 0;
}
