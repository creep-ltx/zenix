/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
#include "hw.h"
#define ZENIX_KERNEL_CARD
#include "card.h"
#include "mmu.h"
#include "shebang.h"
#include "hwinfo.h"
#include "diag.h"

/* Processes. No MMU: all processes share one address space, so the
 * kernel never trusts a user pointer (user_ok_rd/wr) and contains a crashing
 * process by killing it and giving back everything it owned. */

struct proc *procs;                     /* nproc slots, from the pool at boot (proc_alloc) */
int nproc;
struct proc *current;
static int next_pid = 1;
int ntimer;                             /* how many are in P_SLEEP, plus the alarms set (D16 rule 3) */
volatile u32 wake_min;                  /* while ntimer: no sleeper or alarm is due before this tick */
volatile u8 need_resched;               /* a better process than the running one is ready, or a sleeper is due */

/* ---- the run queue (DESIGN D10) ----
 * One list per level (0 the highest) and a mask of the non-empty ones, level L as bit 31 - L, so that the 68020's
 * BFFFO (find the first set bit from the top; on every CPU up to the 68060) gives the best level in one instruction:
 * O(1). Round robin within a level: a process joins at the back, a woken one before those that used their turn up
 * (rq_push). pid 0 (idle) is never queued; it runs when the mask is
 * empty. Changed with interrupts masked where an interrupt path could also reach it (ready). */
static struct proc *rq_head[NLEVEL], *rq_tail[NLEVEL];
static u32 rq_mask;

static inline int rq_top(void)          /* the best non-empty level, NLEVEL if none */
{
    int off;
    __asm__("bfffo %1{#0:#32},%0" : "=d"(off) : "d"(rq_mask) : "cc");
    return off;
}

/* a level's line: first the woken ones that have some of their slice left, in the order they were woken (one woken later
 * never passes one that waits already), then one whose turn a woken one cut (LEFT_CUT: it goes on with the rest), then
 * those that used their turn up */
#define LEFT_CUT 0x80
#define WOKEN(p) ((u8)((p)->left - 1) < LEFT_CUT - 1)
static void rq_push(struct proc *p)
{
    u8 l = p->prio;
    struct proc *q = 0, *n = rq_head[l];
    if (!p->left)
        q = rq_tail[l], n = 0;
    else
        while (n && WOKEN(n))
            q = n, n = n->rnext;
    p->rnext = n;
    p->queued = 1;
    p->qlevel = l;
    if (q)
        q->rnext = p;
    else
        rq_head[l] = p;
    if (!n)
        rq_tail[l] = p;
    rq_mask |= 0x80000000u >> l;
}

static void rq_remove(struct proc *p)   /* p is queued: take it out of its level's list (short lists: a walk) */
{
    u8 l = p->qlevel;
    struct proc *prev = 0;
    for (struct proc *q = rq_head[l]; q && q != p; q = q->rnext)
        prev = q;
    if (prev)
        prev->rnext = p->rnext;
    else
        rq_head[l] = p->rnext;
    if (rq_tail[l] == p)
        rq_tail[l] = prev;
    if (!rq_head[l])
        rq_mask &= ~(0x80000000u >> l);
    p->rnext = 0;
    p->queued = 0;
}

/* a ready process better than the running one: switch at the next return to user mode (kwork's points) */
static inline void want_switch(const struct proc *p)
{
    if (p->prio < current->prio)
        need_resched = 1;
}

/* make a blocked process runnable (never call this on the running one). ready() leaves a stopped process stopped
 * (DESIGN D16 section 14 rule 2): a waker - a message for a server stopped in receive (the port's waiter still names
 * it), a reply, a timer - must not run it; only proc_cont and proc_kill end a stop, through ready_force. */
static void ready_(struct proc *p, int force)
{
    u16 s = irq_save();                 /* interrupts wake processes too */
    if (p->state != P_READY && p->state != P_FREE && p->state != P_ZOMBIE && (force || p->state != P_STOP)) {
        if (p->state == P_SLEEP)
            ntimer--;
        p->state = P_READY;
        if (p->pid != 0 && !p->queued) {
            if ((u16)((u16)ticks - p->off) >= SLICE)
                p->left = SLICE;        /* it waited a slice or longer: a whole one again */
            rq_push(p);                 /* one that did not use its turn up goes before those that did (woken_first) */
            want_switch(p);
        }
    }
    irq_restore(s);
}
void ready(struct proc *p) { ready_(p, 0); }
static void ready_force(struct proc *p) { ready_(p, 1); }

/* the server of p's request (0: answered) */
static __attribute__((noinline)) struct proc *prio_srv(struct proc *p)
{
    struct umsg *m = p->wait_msg;
    return m->state == MSG_SERVING ? proc_by_pid(m->server) : m->state == MSG_QUEUED ? port_owner(p->wait_port) : 0;
}

/* the effective level of p becomes l: a queued p moves to that level's list; a client in a call passes the change on
 * to the server of its request (fsd calling diskd for a client: the chain is short, depth caps it) */
static void prio_set(struct proc *p, u8 l, int depth)
{
    u8 old = p->prio;
    if (l == old)
        return;
    u16 s = irq_save();
    if (p->queued) {
        rq_remove(p);
        p->prio = l;
        rq_push(p);
        want_switch(p);
    } else {
        p->prio = l;
        if (p == current && rq_mask && rq_top() < l)
            need_resched = 1;           /* it dropped below a ready one */
    }
    irq_restore(s);
#ifndef NO_PRIO_INHERIT
    if (p->state == P_MSG && p->wait_msg && depth < 8) {
        struct proc *srv = prio_srv(p);
        if (srv) {
            if (l < srv->prio)
                prio_set(srv, l, depth + 1);
            else if (old == srv->prio && srv->prio < srv->blevel) {   /* its boost may have come from p */
                u8 c = ipc_best_client(srv->pid);
                prio_set(srv, c < srv->blevel ? c : srv->blevel, depth + 1);
            }
        }
    }
#else
    (void)depth;
#endif
}

/* QNX-style priority inheritance (DESIGN D10): a server holding or about to receive a request from a client at level l
 * runs at least at l until it replies; then it drops to its base or to the best client still waiting for it */
void prio_raise(struct proc *p, u8 l)
{
#ifndef NO_PRIO_INHERIT                 /* a test-only build (tools/prio-test.sh) shows what inheritance prevents */
    if (l < p->prio)
        prio_set(p, l, 0);
#else
    (void)p; (void)l;
#endif
}

void prio_recalc(struct proc *p)
{
    u8 l = p->blevel;
#ifndef NO_PRIO_INHERIT
    if (p->prio < l) {                  /* only a boosted one has anything to recompute */
        u8 c = ipc_best_client(p->pid);
        if (c < l)
            l = c;
    }
#endif
    prio_set(p, l, 0);
}

/* D57 22: a guest's interrupt has run in the middle of its server call. A request sent while that interrupt was due took its
 * level to the server; the guest was not waiting when it gave the level back, so the server's goes down here. Else the
 * server would hold up the next interrupt for a whole slice */
__attribute__((optimize("Os"))) void guest_calmed(struct proc *p)
{
    u16 s = irq_save();
    struct proc *srv = prio_srv(p);
    if (srv) {
        p->state = P_MSG;               /* (counted among its clients) */
        prio_recalc(srv);
        p->state = P_READY;
    }
    irq_restore(s);
}

/* the base priority (nice) of p; its effective level follows, keeping a boost it has while serving */
KCOLD int proc_renice(struct proc *p, int nice)
{
    if (nice < NICE_MIN)
        nice = NICE_MIN;
    if (nice > NICE_MAX)
        nice = NICE_MAX;
    p->nice = (s8)nice;
    p->blevel = NICE_LEVEL(nice);
    if (p->pid != 0)
        prio_recalc(p);                 /* the new base, or a client's level while it serves a better one */
    return nice;
}

/* current goes to sleep until tick t (the caller schedules); wake_min lets the tick and schedule() skip the scan of
 * the process table until a sleeper is due */
void sleep_until(u32 t)
{
    u16 s = irq_save();
    current->wake = t;
    current->state = P_SLEEP;
    if (ntimer++ == 0 || (s32)(t - wake_min) < 0)
        wake_min = t;
    irq_restore(s);
}

/* ready every sleeper that is due (each to its own level), send SIGALRM for every alarm that is due (D16 rule 3: every
 * live process with one, also a running one: a CPU-bound program gets it at the tick), and note when the next one is;
 * interrupts masked */
static void wake_sleepers(void)
{
    if (!ntimer || (s32)(ticks - wake_min) < 0)
        return;
    u32 next = ticks + 0x7FFFFFFFu;
    int k = ntimer;                     /* the sleepers and alarms not seen yet: none left, no more slots looked at */
    for (struct proc *q = procs + 1; k > 0 && q < procs + nproc; q++) {
        if (q->alarm_on) {
            k--;
            if ((s32)(ticks - q->alarm_at) >= 0) {
                q->alarm_on = 0;
                ntimer--;
                sig_send(q, SIGALRM);
            } else if ((s32)(q->alarm_at - next) < 0)
                next = q->alarm_at;
        }
        if (q->state != P_SLEEP)
            continue;
        k--;
        if ((s32)(ticks - q->wake) >= 0)
            ready(q);
        else if ((s32)(q->wake - next) < 0)
            next = q->wake;
    }
    wake_min = next;
}
static int slice;
static u8 slice_rest;                   /* the running one was woken and runs on the rest of its slice */
/* one of the running one's own level was woken with some of its slice left, and the running one is in a turn of its own:
 * the tick lets the woken one in (so a program beside a busy one waits a tick, not a slice, at each step). A woken one
 * is not cut that way, and one that used its slice up waits its turn at the back: neither can keep the other out */
static int woken_first(void)
{
    const struct proc *h = rq_head[current->prio];
    return h && WOKEN(h) && !slice_rest;
}
#define KSTACK 4096u
#define USTACK_DEFAULT 16384u

/* ---- the stack guard (future-ideas.md section 3, a fix since 2026-10-23) ----
 * Without an MMU nothing stops a stack from growing past its bottom into the memory below (the program's own bss for a
 * user stack, another block of the kernel heap for a kernel stack). So a pattern of GUARD_WORDS long words lies at the
 * bottom of every stack, and the stack pointers are compared with the stack's bounds: at every task switch (the
 * process leaving the CPU, and the saved pointers of the one coming in), on every system call, at the tick when it
 * interrupts user code, and when a program faults. A process that failed is told off on the kernel log - "pid N
 * (name) overflowed its user stack" - and killed (exit 139, as for a fault); pid 0 (idle, the boot stack, where
 * kmain and the interrupts taken while idle run) panics with the text in the kernel log, so the next boot shows it.
 * This finds an overflow, it cannot prevent one: what was written below the stack before the next check stays
 * written. A deep recursion that makes system calls is caught within one frame; one that never enters the kernel
 * within one tick (10 ms). */
#define GUARD_WORDS 4
#define GUARD_BYTES (GUARD_WORDS * 4u)
#define KSP_SLACK   64u                 /* what switch_to and its caller still push below the C frame that checks */
static const u32 guard_pat[GUARD_WORDS] = { STACK_GUARD0, 0xA5ACABB4u, 0x4B53545Au, 0xB4ABACA5u };   /* "ZSTK" ... */

/* ---- how deep a kernel stack was used (audit 2026-12-24 K-07) ----
 * The deepest chain of kernel calls was "about 2.1 KB" in the documents and about 2.9 KB by the audit's sum, and
 * nothing measured it. A mark every KS_STEP bytes in the lower 3 KB of each kernel stack, written when it is made (47
 * words); the lowest one overwritten says how deep the process went, to a step. Read when the stack is freed and in
 * the process dump (0x1d p on the serial port); over three quarters is said in the kernel log, which fails any test
 * (tools/serial-tap.py), long before the guard word at the bottom is reached. */
#define KS_MARK 0x4B534D4Bu             /* "KSMK" */
#define KS_STEP 64u
#define KS_TOP  1024u                   /* the top 1 KB has no marks: every system call uses some of it */
static u32 ks_peak;                     /* the deepest seen since the boot (the process dump says it) */

static void ks_marks(u32 bottom)
{
    for (u32 a = bottom + KS_STEP; a < bottom + KSTACK - KS_TOP; a += KS_STEP)
        *(u32 *)a = KS_MARK;
}

static u32 ks_used(const struct proc *p)        /* bytes, to a step; KS_TOP: no more than that */
{
    for (u32 a = p->kstk + KS_STEP; a < p->kstk + KSTACK - KS_TOP; a += KS_STEP)
        if (*(const u32 *)a != KS_MARK)
            return p->ktop - a;
    return KS_TOP;
}

__attribute__((noinline, cold, optimize("Os"))) static void ks_report(const struct proc *p)      /* its stack is about to be freed */
{
    u32 n = ks_used(p);
    if (n > ks_peak) {
        ks_peak = n;
        if (n > KSTACK * 3 / 4)
            kprintf("kernel stack: pid %d (%s) used about %u of %u bytes: over three quarters\n", p->pid, p->name, n, KSTACK);
    }
}

static void guard_set(u32 bottom)
{
    u32 *g = (u32 *)bottom;
    for (int i = 0; i < GUARD_WORDS; i++)
        g[i] = guard_pat[i];
}

static int guard_ok(u32 bottom)
{
    const u32 *g = (const u32 *)bottom;
    return g[0] == guard_pat[0] && g[1] == guard_pat[1] && g[2] == guard_pat[2] && g[3] == guard_pat[3];
}

int stack_bad(const struct proc *p, u32 ksp, u32 usp)
{
    if (!guard_ok(p->kstk) || ksp < p->kstk + GUARD_BYTES || ksp > p->ktop)
        return STK_KERNEL;
    if (p->ustk && (!guard_ok(p->ustk) || (usp && (usp < p->ustk + GUARD_BYTES || usp > p->stop) &&
                                            !guest_stack(p, usp))))
        return STK_USER;
    return 0;
}

void stack_fail(struct proc *p, int which)
{
    const char *k = which == STK_KERNEL ? "kernel" : "user";
    if (p->pid == 0) {
        kprintf("\n[kernel] pid 0 (idle) overflowed its kernel stack\n");
        panic("pid 0 (idle) overflowed its kernel stack");
    }
    kprintf("\n[kernel] pid %d (%s) overflowed its %s stack: killed\n", p->pid, p->name, k);
    proc_kill(p);                       /* a blocked one is woken: it dies the moment it runs again (schedule) */
    p->killed = 2;                      /* 2: exit code 139, as for a fault */
}

/* The table's size (after mem_init, before mmu_setup, which sizes its own tables by it): NPROC_CHIP on a machine
 * without fast RAM (a slot is about 420 bytes, and the 2 MB A1200 is short of chip RAM), NPROC_MAX with 1 MB of fast
 * RAM free; zenixboot PROCS=n (or tools/kopts.py PROCS=n in the kernel file) asks for n, NPROC_MIN .. NPROC_MAX. A
 * table that does not fit is halved until it does (never below NPROC_MIN). */
KINIT void proc_alloc(const struct bootinfo *bi)
{
    u32 chip, fast, want = KOPT_PROCS(bi->kopts);
    if (!want)
        want = KOPT_PROCS(kopt_default[2]);
    mem_stats(&chip, &fast);
    if (!want)
        want = fast >= (1u << 20) ? NPROC_MAX : NPROC_CHIP;
    want = want < NPROC_MIN ? NPROC_MIN : want > NPROC_MAX ? NPROC_MAX : want;
    while (!(procs = mem_alloc(want * sizeof *procs, 0, 0)))
        if ((want /= 2) < NPROC_MIN)
            panic("no memory for the process table");
    nproc = (int)want;
    memset(procs, 0, want * sizeof *procs);
    kprintf("proc: %d process slots, %u bytes\n", nproc, want * (u32)sizeof *procs);
    /* K-04, K-05: the limits' defaults (SYS_limit changes them; init reads /etc/limits): 1/64 of the memory, 48 to 256
     * KB, kept for root; a user's processes at most three quarters of the slots */
    mem_totals(&chip, &fast);
    u32 k = (chip + fast) / 64;
    mem_keep = (k < (48u << 10) ? 48u << 10 : k > (256u << 10) ? 256u << 10 : k) & ~1023u;
    lim_uprocs = (u16)(want * 3 / 4);
}

u16 lim_uprocs;
static u32 lim_told;                    /* the tick of the last "limit reached" line (at most one a minute) */

/* a limit refused a user's request: said in the kernel log, not at every try */
__attribute__((cold, optimize("Os"))) static void lim_say(const struct proc *p, const char *what)
{
    if (lim_told && ticks - lim_told < 6000)
        return;
    lim_told = ticks | 1;
    kprintf("limit: uid %u (pid %d, %s): %s\n", p->ruid, p->pid, p->name, what);
}

__attribute__((cold, optimize("Os"))) long lim_call(u32 which, u32 v)
{
#ifdef DIAG_IRQSTORM                    /* a test build (main.c, tools/kern-test.sh storm): level 2 held (1), let go (0) */
    extern volatile u8 diag_storm;
    if (which == 0x570000) {
        diag_storm = (u8)v;
        return 0;
    }
#endif
    if (which > LIM_UPROCS)
        return -EINVAL;
    if (v != LIM_ASK) {
        if (current->uid != 0)
            return -EPERM;
        if (which == LIM_RESERVE ? v > 65536 : v < 1 || v > (u32)nproc)
            return -EINVAL;
        if (which == LIM_RESERVE)
            mem_keep = v << 10;
        else
            lim_uprocs = (u16)v;
    }
    return which == LIM_RESERVE ? (long)(mem_keep >> 10) : lim_uprocs;
}

KINIT void proc_init(void)         /* the boot: once, size first (proc_alloc) */
{
    for (int i = 0; i < nproc; i++)
        procs[i].slot = (u8)i;          /* (kernel.h: never changes) */
    procs[0].state = P_READY;           /* pid 0: idle, runs on the boot stack */
    fpu_init(BOOTINFO_K);               /* D105: the FPU found (after mmu_setup: decision 1 reads mmu_on) */
    procs[0].pid = 0;
    procs[0].cwd = cwd_root;            /* OS-6: never 0 */
    memcpy(procs[0].name, "idle", 5);
    procs[0].prio = procs[0].blevel = PRI_IDLE;     /* below every level: anything ready is better */
    procs[0].kstk = (u32)kstack_bottom;
    procs[0].ktop = (u32)kstack_bottom + 8192;
    guard_set(procs[0].kstk);           /* kmain is far above it by now */
    current = &procs[0];
}

/* User pointers (D13, docs/d13-shared-code.md section 5). What a process may hand the kernel to write into: its own
 * block and its memalloc regions. To read from: those and its code (a ZEX2 program's string literals live in the
 * shared part; nothing may ever write there: every process running the program runs that code). */
/* D129: p's other blocks (its regions; a split program's code and stack) are a table sorted by address. The entry
 * whose block holds a, -1 if none; an address just past a block's end counts as that block's (a pointer to the end
 * with a length of 0 was always accepted; no two blocks touch: a header lies between) */
int reg_below(const struct proc *p, u32 a)      /* the last entry starting at or below a, -1 if none */
{
    int lo = 0, hi = p->nreg;
    while (lo < hi) {
        int m = (lo + hi) >> 1;
        if (p->reg[m].base <= a)
            lo = m + 1;
        else
            hi = m;
    }
    return lo - 1;
}

__attribute__((noinline)) int reg_at(const struct proc *p, u32 a)        /* (one copy: every pointer check would inline it) */
{
    int i = reg_below(p, a);
    return i >= 0 && a - p->reg[i].base <= p->reg[i].size ? i : -1;
}

/* the entry of the region SYS_memalloc gave at base (never the program's code or stack block), or -1 */
__attribute__((optimize("Os"))) int reg_user(const struct proc *p, u32 base)
{
    int i = base && base != p->xcode && base != p->sblk ? reg_at(p, base) : -1;
    return i >= 0 && p->reg[i].base == base ? i : -1;
}

/* room for one more entry (asked before the block is made, so reg_add cannot fail): the table doubled when full, a
 * kernel block p owns */
__attribute__((cold, optimize("Os"))) int reg_room(struct proc *p)
{
    if (p->nreg < p->creg)
        return 0;
    u32 n = p->creg ? p->creg * 2u : REG_FIRST;
    struct preg *t = p->nreg < NREG_MAX ? mem_alloc(n * sizeof *t, p->uid ? MEM_KEEP : 0, (u32)p->pid) : 0;
    if (!t)
        return -ENOMEM;
    memcpy(t, p->reg, p->nreg * sizeof *t);
    struct preg *old = p->reg;
    p->reg = t;
    p->creg = (u16)n;
    mem_free(old);
    return 0;
}

__attribute__((optimize("Os"))) void reg_add(struct proc *p, u32 base, u32 size)
{
    int i = p->nreg++;
    for (; i > 0 && p->reg[i - 1].base > base; i--)
        p->reg[i] = p->reg[i - 1];
    p->reg[i] = (struct preg){ base, size };
}

__attribute__((optimize("Os"))) void reg_del(struct proc *p, int i)
{
    for (p->nreg--; i < p->nreg; i++)
        p->reg[i] = p->reg[i + 1];
}

/* mem.c's heal (audit 2026-12-24 K-02): the live process whose own block - its data block, a region, its code or
 * stack block - starts at data */
__attribute__((cold, optimize("Os"))) struct proc *proc_owning(u32 data)
{
    for (int i = 1; i < nproc; i++) {
        struct proc *p = &procs[i];
        if (p->state == P_FREE)         /* (one that ends is a zombie while its memory is freed: found too) */
            continue;
        int j = reg_below(p, data);
        if ((p->span && p->base == data) || (j >= 0 && p->reg[j].base == data))
            return p;
    }
    return 0;
}

/* ... and the process that damaged a block header, said and ended as for a fault (139); one that is ending anyway
 * is only named. Not pid 1 (the system cannot go on without init: the caller stops it) */
__attribute__((cold, optimize("Os"))) int proc_blame(struct proc *p, const char *what)
{
    if (!p || p->pid <= 1)
        return 0;
    kprintf("\n[kernel] pid %d (%s) %s: killed\n", p->pid, p->name, what);
    if (!p->exiting && p->state != P_ZOMBIE) {
        proc_kill(p);
        p->killed = 2;
    }
    return 1;
}

int user_ok_wr(const struct proc *p, u32 ptr, u32 len)
{
    if (ptr + len < ptr)
        return 0;
    if (ptr >= p->base && ptr + len <= p->base + p->span)
        return 1;
    int i = reg_at(p, ptr);
    return i >= 0 && ptr + len <= p->reg[i].base + p->reg[i].size;
}

int user_ok_rd(const struct proc *p, u32 ptr, u32 len)
{
    if (user_ok_wr(p, ptr, len))
        return 1;
    return p->csize && ptr + len >= ptr && ptr >= p->code && ptr + len <= p->code + p->csize;
}

/* D60 5.7: own memory, or (protection on) a window of a request p holds; mmu.c gives a copy page back to its client
 * for the rest of the system call when p is current */
int user_ok_call_wr(struct proc *p, u32 ptr, u32 len)
{
    return user_ok_wr(p, ptr, len) || (__builtin_expect(mmu_on, 0) && mmu_ops->callok(p, ptr, len, 1));    /* (its
                                                 * inbox, or a window) */
}

int user_ok_call_rd(struct proc *p, u32 ptr, u32 len)
{
    return user_ok_rd(p, ptr, len) || (__builtin_expect(mmu_on, 0) && mmu_ops->callok(p, ptr, len, 0));
}

u32 user_rd_extent(const struct proc *p, u32 ptr)
{
    if (ptr >= p->base && ptr < p->base + p->span)
        return p->base + p->span - ptr;
    int i = reg_at(p, ptr);
    if (i >= 0 && ptr < p->reg[i].base + p->reg[i].size)
        return p->reg[i].base + p->reg[i].size - ptr;
    if (p->csize && ptr >= p->code && ptr < p->code + p->csize)
        return p->code + p->csize - ptr;
    return 0;
}

struct proc *proc_by_pid(int pid)
{
    for (int i = 0; i < nproc; i++)
        if (procs[i].state != P_FREE && procs[i].pid == pid)
            return &procs[i];
    return 0;
}

/* a process's name (ps, pgrep): the last part of PATH, at most 15 bytes */
static void set_name(struct proc *p, const char *path)
{
    const char *b = path;
    for (const char *q = path; *q; q++)
        if (*q == '/')
            b = q + 1;
    for (int i = 0; i < 15; i++)
        p->name[i] = b[i] ? b[i] : 0;
    p->name[15] = 0;
}

/* Create a process from a ZEXE image in memory. `argv` points to kernel
 * memory. stdio[i] (parent's fd numbers, -1 = same number) picks the
 * child's fds 0-2; the child gets no other fds. */
/* put the image into the process's memory at base and relocate it: from a program built into the kernel ... */
typedef int (*fillfn)(const void *ctx, u8 *base, const struct zexe *h);
/* Every relocation offset must name a whole 32-bit word inside the image, at an even address (where the linker puts
 * addresses): a corrupt table must not write outside the program. All are checked before the first is applied. */
int zexe_relocs_ok(const u32 *rel, const struct zexe *h)
{
    for (u32 i = 0; i < h->nreloc; i++)
        if (rel[i] > h->image_size - 4 || (rel[i] & 1))
            return 0;
    return 1;
}
void zexe_relocate(u8 *base, const u32 *rel, u32 n)
{
    for (u32 i = 0; i < n; i++)
        *(u32 *)(base + rel[i]) += (u32)base;
}
/* From here to proc_spawn_image, the program loader is -Os (audit block 2, the kernel's shrink): its time goes to
 * reading the file; the two loops over the relocations above stay -O2 */
#pragma GCC push_options
#pragma GCC optimize("Os")
static int fill_mem(const void *ctx, u8 *base, const struct zexe *h)
{
    const u8 *file = ctx;
    const u32 *rel = (const u32 *)(file + h->reloc_off);
    if (!zexe_relocs_ok(rel, h))
        return -ENOEXEC;
    memcpy(base, file, h->image_size);
    zexe_relocate(base, rel, h->nreloc);
    return 0;
}
/* D129 (docs/d129-process-memory.md 4): a program with a split record, its code part (the image's first ts bytes)
 * into the block CODE, the rest of the image into DATA. Every relocation must name a whole even word inside one of the
 * two parts; all are checked before the first is applied. The first sp->nrel_code point into the code part. */
struct img { u8 *code; u32 dbias, ts; };        /* where an image's bytes are: offset OFF below ts at code + OFF, from
                                                 * ts on at dbias + OFF (dbias: the data block's address less ts
                                                 * rounded down to 16, so every address keeps its alignment) */
static inline u32 *img_at(const struct img *m, u32 off)
{
    return (u32 *)(off < m->ts ? (u32)m->code + off : m->dbias + off);
}
static inline int img_ok(const struct img *m, u32 off, u32 image_size)   /* a whole even word of one part */
{
    return off <= image_size - 4 && !(off & 1) && (off >= m->ts || off + 4 <= m->ts);
}
/* The relocations are read RELBUF bytes at a time, each piece checked before it is applied (a bad one fails the spawn:
 * the blocks, written only inside, are freed): never the whole table in one piece of kernel memory (audit 2026-12-24:
 * zenith-web's is 132 KB, and on an 8 MB machine that piece, wanted for a moment with the program's own blocks taken
 * already, was not there: "out of memory"). ts 0: the whole image in one block. */
#define RELBUF 8192u
static int fill_split(const struct exec_src *x, const struct img *m, const struct zexe *h, u32 nrel_code)
{
    u32 ts = m->ts, n = h->nreloc, k;
    if ((ts && fs_exec_read(x, 0, m->code, ts)) ||
        (h->image_size > ts && fs_exec_read(x, ts, img_at(m, ts), h->image_size - ts)))
        return -EIO;
    memset((void *)(m->dbias + (ts & ~15u)), 0, ts & 15);      /* (the bytes before the data part in its block) */
    for (u32 i = 0; i < sizeof *h / 4; i++)     /* the file changed since its header was read: never run a mix */
        if (*img_at(m, i * 4) != ((const u32 *)h)[i])
            return -EIO;
    u32 *rel = kmalloc(n < RELBUF / 4 ? n * 4 + 4 : RELBUF);
    int r = rel ? 0 : -ENOMEM;
    for (u32 i = 0; !r && i < n; i += k) {
        k = n - i < RELBUF / 4 ? n - i : RELBUF / 4;
        if (fs_exec_read(x, h->reloc_off + i * 4, rel, k * 4))
            r = -EIO;
        for (u32 j = 0; !r && j < k; j++)
            if (!img_ok(m, rel[j], h->image_size))
                r = -ENOEXEC;
        for (u32 j = 0; !r && j < k; j++)
            *img_at(m, rel[j]) += i + j < nrel_code ? (u32)m->code : m->dbias;
    }
    kfree(rel);
    return r;
}
/* a file loaded in one block (proc_load's mark of a program from a file) */
static int fill_fs(const void *ctx, u8 *base, const struct zexe *h)
{
    struct img m = { 0, (u32)base, 0 };
    return fill_split(ctx, &m, h, 0);
}

/* The ZEXE header comes from a file: every field is checked, with arithmetic that cannot wrap, before anything is
 * allocated or read (audit B7). Returns 0, or what is wrong for the message. */
const char *zexe_bad(const struct zexe *h, u32 fsize)
{
    if (fsize < sizeof *h || h->magic != ZEXE_MAGIC)
        return "not a Zenix program (no ZEXE header)";
    if (h->image_size < sizeof *h || h->image_size > fsize)
        return "image size outside the file";
    if (h->reloc_off > fsize || h->nreloc > (fsize - h->reloc_off) / 4)
        return "relocation table outside the file";
    if (h->nreloc && h->image_size < 4)
        return "relocations in an empty image";
    if (h->nreloc > h->image_size / 2)  /* each names its own even word: more is no linker's (the table's kernel-heap
                                         * block is at most twice the image) */
        return "too many relocations";
    if (h->mem_size < h->image_size || h->mem_size > ZEXE_MEM_MAX)
        return "memory size impossible";
    if (h->stack_size && (h->stack_size < ZEXE_STACK_MIN || h->stack_size > ZEXE_STACK_MAX))
        return "stack size impossible";
    return 0;
}

/* ---- ZEX2: a program with shared code (D13, docs/d13-shared-code.md section 4) ----
 * The header comes from a file: every field is checked first, as for ZEXE */
static const char *zex2_bad(const struct zex2 *h, u32 fsize)
{
    if (fsize < sizeof *h)
        return "not a Zenix program (no ZEX2 header)";
    if (h->text_size < sizeof *h || (h->text_size & 15) || h->text_size > fsize)
        return "shared part outside the file";
    if (h->data_size > fsize - h->text_size || (h->data_size & 3))
        return "data image outside the file";
    if (h->reloc_off < h->text_size + h->data_size || h->reloc_off > fsize)
        return "relocation table overlaps the image or lies outside the file";
    u32 room = (fsize - h->reloc_off) / 4;
    if (h->nrel_code > room || h->nrel_data > room - h->nrel_code)
        return "relocation table outside the file";
    if (h->nrel_code + h->nrel_data > h->data_size / 2)    /* (as zexe_bad's; the sum cannot wrap: both fit room) */
        return "too many relocations";
    if (h->mem_size < h->data_size || h->mem_size > ZEXE_MEM_MAX)
        return "memory size impossible";
    if (h->magic == ZEX2_MAGIC && h->stack_size && (h->stack_size < ZEXE_STACK_MIN || h->stack_size > ZEXE_STACK_MAX))
        return "stack size impossible";     /* (a library's +32 is its export table: D72) */
    return 0;
}

/* ---- ZEXL and ZLB1: a program taking its library from a shared one (D72, docs/d72-zenith-kit.md 2.4) ---- */
#define ZL_OLD (-4098)                  /* not an errno: lib_bind said "too old" (-ENOEXEC to the caller) */
struct libld { struct exec_src x; struct zlb1 h; char path[24]; };     /* (kmalloc'd: not on proc_load's stack) */
static const char *zexl_bad(const struct zexl *h, u32 fsize)
{
    struct zexe z = *(const struct zexe *)h;
    z.magic = ZEXE_MAGIC;
    const char *bad = zexe_bad(&z, fsize);
    if (bad)
        return bad;
    u32 at = h->reloc_off + h->nreloc * 4;              /* inside the file (zexe_bad): no wrap */
    if (h->nimp > (fsize - at) / 8 || h->nimp > h->image_size / 4)   /* (each a distinct long word: the kernel heap's
                                                                   * table is at most twice the image) */
        return "bad imports";
    if (h->lib[0] != '/' || h->lib[23])
        return "no library path";     /* (any path: the library runs in the program's own process, as its code) */
    return 0;
}
/* the library opened as a program is (the caller's execute permission), its header read and checked */
static __attribute__((noinline)) int lib_open(const struct zexl *ph, const struct proc *parent, struct libld *L,
                                              const char *path)
{
    memcpy(L->path, ph->lib, sizeof L->path);
    long r = fs_exec_open(L->path, parent, &L->x);
    const char *bad = "cannot be opened";
    if (r >= 0) {
        bad = "not a library";
        r = -ENOEXEC;
        if (L->x.st.size >= sizeof L->h && !fs_exec_read(&L->x, 0, &L->h, sizeof L->h) && L->h.magic == ZLB1_MAGIC)
            bad = zex2_bad((const struct zex2 *)&L->h, L->x.st.size);
        if (!bad && ((L->h.exp_off & 3) || L->h.exp_off < sizeof L->h || L->h.exp_off > L->h.text_size ||
                     L->h.nexp > (L->h.text_size - L->h.exp_off) / 4))
            bad = "bad export table";
        if (!bad)
            return 0;
        fs_exec_close(&L->x);
    }
    kprintf("exec: %s refused: library %s: %s\n", path, L->path, bad);
    return (int)r;
}
/* the program's imports bound: each one checked (a whole even word of the image; a slot the library has) before it
 * is applied; where it points is the program's own business (written only into its own image) */
static int lib_bind(const struct exec_src *x, const struct img *m, const struct zexl *h, const struct zlb1 *lh, u32 code,
                    u32 ldata, const char *path)
{
    u32 n = h->nimp, *t = kmalloc(n ? n * 8 : 4), ts = lh->text_size;
    const u32 *ex = (const u32 *)(code + lh->exp_off);
    int r = -ENOMEM;
    if (!t)
        return r;
    r = -EIO;
    if (n && fs_exec_read(x, h->reloc_off + h->nreloc * 4, t, n * 8))
        goto out;
    r = -ENOEXEC;
    for (u32 i = 0; i < n; i++) {       /* (a refused one fails the spawn: the block, written only inside, is freed) */
        u32 at = t[2 * i], s = t[2 * i + 1] >> 16;
        if (s >= lh->nexp) {
            kprintf("exec: %s refused: library %s too old (%u exports, needs %u)\n", path,
                    h->lib, lh->nexp, s + 1);
            r = ZL_OLD;                 /* (said: not the loader's general line too) */
            goto out;
        }
        u32 e = ex[s];                  /* (where it points is the program's own business: written only into its image) */
        if (!img_ok(m, at, h->image_size))
            goto out;
        *img_at(m, at) = (e < ts ? code + e : ldata + e - ts) + (u32)(s32)(short)t[2 * i + 1];
    }
    r = 0;
out:
    kfree(t);
    return r;
}

/* Every relocation (link addresses: the first nrel_code point into the shared part, the rest into the data part) must
 * name a whole word of the data image at an even address (stage 1: none lies in the shared part), and the word's value
 * must lie in the part its list says. All are checked before the first is applied. */
static int rel2_ok(const u32 *rel, const struct zex2 *h, const u8 *data)
{
    u32 ts = h->text_size, n = h->nrel_code + h->nrel_data;
    for (u32 i = 0; i < n; i++) {
        u32 at = rel[i] - ts;
        if (rel[i] < ts || h->data_size < 4 || at > h->data_size - 4 || (at & 1))
            return 0;
        u32 v = *(const u32 *)(data + at);
        if (i < h->nrel_code ? v >= ts : v < ts || v - ts > h->mem_size)
            return 0;
    }
    return 1;
}

/* Load a ZEX2 program's data part into DATA (the process's block) and its code: the segment *segp already found (a
 * reference taken), else a copy of its own - listed as a segment for the next spawns when the file cannot have changed
 * (seg_enter), else kept private (owned by pid, freed with the process). *codep: where the code is. Nobody waits on a
 * half-loaded segment: each spawn that finds none loads its own copy; it is listed only when complete. */
static int fill_v2(struct exec_src *x, u8 *data, const struct zex2 *h, u32 pid, const char *path, struct seg **segp,
                   u32 *codep, int nolist)
{
    u32 ts = h->text_size, nrel = h->nrel_code + h->nrel_data, rsz = nrel * 4;     /* checked: no wrap */
    u8 *own = 0;
    if (!*segp) {
        if (!(own = mem_alloc(ts, MEM_USER | MEM_ZTAIL, pid)))      /* (K2-01: the last page's rest) */
            return -ENOMEM;
        if (fs_exec_read(x, 0, own, ts))
            return -EIO;
        for (u32 i = 0; i < sizeof *h; i++)     /* the file changed between the two reads: never run a mix */
            if (own[i] != ((const u8 *)h)[i])
                return -EIO;
    }
    if (h->data_size && fs_exec_read(x, ts, data, h->data_size))
        return -EIO;
    u32 *rel = kmalloc(rsz ? rsz : 4);
    if (!rel)
        return -ENOMEM;
    if (rsz && fs_exec_read(x, h->reloc_off, rel, rsz)) {
        kfree(rel);
        return -EIO;
    }
    if (!rel2_ok(rel, h, data)) {
        kfree(rel);
        return -ENOEXEC;
    }
    if (own && !nolist) {               /* (nolist: started under a debugger, a private copy: D54 section 10) */
        int made;
        struct seg *s = seg_enter(x, (u32)own, ts, seg_sum((u32)own, ts), path, &made);
        if (s && !made)
            mem_free(own);              /* another spawn listed the same file first: use that one */
        *segp = s;
    }
    u32 code = *segp ? (*segp)->code : (u32)own, dd = (u32)data - ts;
    for (u32 i = 0; i < nrel; i++)
        *(u32 *)(data + rel[i] - ts) += i < h->nrel_code ? code : dd;
    kfree(rel);
    *codep = code;
    return 0;
}

static int proc_load(const union zhdr *hu, u32 fsize, fillfn fill, const void *fillctx, const char *path, const char *name,
                     char *const *argv, int argc, struct proc *parent, const int *stdio, int tty, int priv, int suid,
                     int rdok)
{
    const struct zexe *h = &hu->v1;
    int v2 = h->magic == ZEX2_MAGIC && fill == fill_fs;    /* the programs built into the kernel stay ZEXE */
    int zl = h->magic == ZEXL_MAGIC && fill == fill_fs;    /* D72: its library from a shared one */
    const char *bad = v2 ? zex2_bad(&hu->v2, fsize) : zl ? zexl_bad(&hu->l, fsize) : zexe_bad(h, fsize);
    if (bad) {
        kprintf("exec: %s refused: %s\n", path, bad);
        return -ENOEXEC;
    }
    u32 img = v2 ? hu->v2.data_size : h->image_size, memsz = v2 ? hu->v2.mem_size : h->mem_size;
    struct exec_src *x = fill == fill_fs ? (struct exec_src *)fillctx : 0;
    struct libld *L = 0;
    u32 lmem = 0;                       /* D72: the library's data part, after the program's image and bss */
    struct dbg *dd = 0;
    if (parent && (parent->dbgf & DBGF_NEXT)) {     /* D54 section 11: started under its debugger - the parent's bit,
                                                     * never current's (a service's server); any attempt takes it */
        parent->dbgf &= (u8)~DBGF_NEXT;
        if (!rdok)
            return -EACCES;             /* a program the caller may not read is not dumped through a debugger */
        if (!(dd = dbg_pending(parent)))
            return -EAGAIN;
        suid = -1;                      /* set-user-id not honoured */
    }
    if (zl) {
        int r = suid >= 0 ? -EPERM : (L = kmalloc(sizeof *L)) ? lib_open(&hu->l, parent, L, path) : -ENOMEM;
        if (r) {
            if (suid >= 0)
                kprintf("exec: %s refused: set-user-id with a library\n", path);
            kfree(L);
            return r;
        }
        lmem = (L->h.mem_size + 15) & ~15u;
    }
    /* a segment of this file (D72: of the library) already in memory: the reference is taken now, before anything
     * below can block */
    struct seg *seg = dd ? 0 : v2 ? seg_find(x, hu->v2.text_size, path) : zl ? seg_find(&L->x, L->h.text_size, L->path) : 0;
    u32 code = 0;

    u32 strsz = 0;
    for (int i = 0; i < argc; i++) {
        u32 n = 0;
        while (argv[i][n])
            n++;
        strsz += n + 1;
    }
    u32 argsz = (strsz + (u32)(argc + 1) * 4 + 8 + 15) & ~15u;
    u32 stk = v2 ? hu->v2.stack_size : h->stack_size;
    u32 stack = stk ? stk : USTACK_DEFAULT;
    u32 pmem = (memsz + 15) & ~15u;
    u32 stsz = ((stack + 15) & ~15u) + argsz;           /* the stack and the arguments */
    /* D129: a big program's stack is a block of its own, and its code too when the file says where the code ends (a
     * split record after its tables); a small one is one block as ever */
    int big = pmem + lmem + stsz >= SPLIT_MIN;
    struct zspl spl = { 0, 0, 0, 0 };
    if (big && x && !v2) {
        u32 at = h->reloc_off + h->nreloc * 4 + (zl ? hu->l.nimp * 8 : 0);     /* (inside the file: checked) */
        if (fsize - at >= sizeof spl && !fs_exec_read(x, at, &spl, sizeof spl) && spl.magic == ZSPL_MAGIC) {
            if ((spl.text_size & 1) || spl.text_size < (zl ? sizeof hu->l : sizeof *h) || spl.text_size > h->image_size ||
                spl.nrel_code > h->nreloc || spl.flags > ZSPLF_CHIP) {
                kprintf("exec: %s refused: %s\n", path, "bad split record");
                if (zl) {
                    fs_exec_close(&L->x);
                    kfree(L);
                }
                seg_put(seg);
                return -ENOEXEC;
            }
        } else
            spl.text_size = spl.flags = 0;
    }
    u32 ts = spl.text_size, tsa = ts & ~15u;            /* (the data block starts at link address tsa) */
    int pid = next_pid++;
    u32 span = pmem - tsa + lmem + (big ? 0 : stsz);
    if (!span)
        span = 16;                      /* (a split program without data: the record still names a block) */
    u32 mf = MEM_USER | MEM_ZTAIL | (parent && parent->uid ? MEM_KEEP : 0);    /* K-05: a user's program leaves
                                                 * root's reserve; K2-01: each block's last page cleared past its bytes */
    _Static_assert(ZSPLF_CHIP == MEM_CHIP, "the flag is mem_alloc's");
    u8 *base = mem_alloc(span, mf | spl.flags, (u32)pid);           /* D41: whole pages while protection is on (D60: services too) */
    u8 *xc = ts ? mem_alloc(ts, mf, (u32)pid) : 0;
    u8 *sb = big ? mem_alloc(stsz, mf, (u32)pid) : 0;
    struct preg *rt = mem_alloc(REG_FIRST * sizeof *rt, 0, (u32)pid);
    u32 *ks = mem_alloc(KSTACK, 0, (u32)pid);
    u32 envlen = parent ? parent->envlen : 0;
    char *env = envlen ? mem_alloc(envlen, 0, (u32)pid) : 0;      /* the parent cannot change it while it spawns */
    int fr = -ENOMEM;
    struct img m = { xc, (u32)base - tsa, ts };
    if (base && ks && rt && (!ts || xc) && (!big || sb) && (!envlen || env)) {
        /* Reading the image can block (messages to the filesystem server), and another process may spawn meanwhile:
         * so the process slot is chosen only afterwards, and nothing below blocks. */
        fr = v2 ? fill_v2(x, base, &hu->v2, (u32)pid, path, &seg, &code, dd != 0) :
             ts ? fill_split(x, &m, h, spl.nrel_code) : fill(fillctx, base, h);
        if (!fr) {
            memset(base + (img - tsa), 0, span - (img - tsa));
            if (sb)
                memset(sb, 0, stsz);
        }
        if (!fr && zl && !(fr = fill_v2(&L->x, base + pmem - tsa, (const struct zex2 *)&L->h, (u32)pid, L->path, &seg, &code,
                                        dd != 0)))
            fr = lib_bind(x, &m, &hu->l, &L->h, code, (u32)base + pmem - tsa, path);
    }
    u32 lts = 0;
    if (zl) {
        lts = L->h.text_size;
        fs_exec_close(&L->x);
        kfree(L);
    }
    if (fr) {
        if (fr == -ENOEXEC)
            kprintf("exec: %s refused: a relocation points outside the program\n", path);
        if (fr == ZL_OLD)
            fr = -ENOEXEC;
        mem_free_owner((u32)pid);
        seg_put(seg);
        return fr;
    }
    u32 ustk = sb ? (u32)sb : (u32)base + pmem + lmem;          /* the user stack starts above image and bss, or is a
                                                                 * block of its own */
    u32 entry = v2 ? code : ts ? (u32)xc : (u32)base;
    guard_set(ustk);
    guard_set((u32)ks);
    ks_marks((u32)ks);
    if (dd)
        dbg_entry(dd, entry);           /* D54: an ILLEGAL at its entry, before the flush */
    cache_flush_code();         /* the image is code the CPU has not seen: no stale I-cache lines or Emu68 translations
                                 * (another program ran at this address before) may run instead */
    struct proc *p = 0;
    proc_reap_orphans();                /* zombies nobody will wait for give their slots back first */
    int nfree = 0, mine = 0;
    for (int i = nproc - 1; i > 0; i--)
        if (procs[i].state == P_FREE) {
            p = &procs[i];              /* (the lowest free one, as before) */
            nfree++;
        } else if (parent && procs[i].ruid == parent->ruid)
            mine++;
    /* K-04: the last KEEP_PROCS slots are root's, and one user has at most lim_uprocs processes */
    if (p && parent && parent->uid && (nfree <= KEEP_PROCS || mine >= lim_uprocs)) {
        lim_say(parent, nfree <= KEEP_PROCS ? "the last slots are root's" : "its processes' limit");
        p = 0;
    }
    if (!p) {
        mem_free_owner((u32)pid);
        seg_put(seg);
        return -EAGAIN;
    }

    /* arguments at the top of the stack: usp -> argc, argv, argv[]..., strings */
    u8 *top = (u8 *)ustk + stsz;
    u8 *sp = top - strsz;
    u32 *vec = (u32 *)(top - argsz + 8);
    u8 *str = sp;
    for (int i = 0; i < argc; i++) {
        vec[i] = (u32)str;
        const char *a = argv[i];
        while ((*str++ = *a++))
            ;
    }
    vec[argc] = 0;
    u32 *usp = (u32 *)(top - argsz);
    usp[0] = (u32)argc;
    usp[1] = (u32)vec;

    /* kernel stack for the first switch_to: d2-d7,a2-a6 and the return address. A ZEX2 program's code needs a5 = the
     * start of its data part (the table): the 10th of the 11 words movem pops (index 9); user_first_entry keeps it. */
    u32 *kt = ks + KSTACK / 4;
    *--kt = (u32)user_first_entry;
    for (int i = 0; i < 11; i++)
        *--kt = 0;
    u32 a5 = v2 ? (u32)base : zl ? (u32)base + pmem - tsa : 0;     /* D72: the library's data part */
    kt[9] = a5;

    u8 slot = p->slot;
    memset(p, 0, sizeof *p);
    p->slot = slot;
    mmu_slot_new(p);                                /* D41: nothing of the slot's last tree */
    p->ksp = kt;
    p->usp = (u32)usp;
    p->entry = entry;
    p->seg = seg;
    p->code = code;
    p->csize = v2 ? hu->v2.text_size : lts;
    p->a5 = a5;
    p->pid = pid;
    p->ppid = parent ? parent->pid : 0;
    p->base = (u32)base;
    p->span = span;
    p->kstk = (u32)ks;
    p->ktop = (u32)ks + KSTACK;
    p->ustk = ustk;
    p->stop = (u32)top;
    p->reg = rt;
    p->creg = REG_FIRST;
    p->xcode = (u32)xc;
    p->xsize = ts;
    p->sblk = (u32)sb;
    if (xc)
        reg_add(p, (u32)xc, ts);
    if (sb)
        reg_add(p, (u32)sb, stsz);
    p->cwd_ino = parent ? parent->cwd_ino : 2;
    p->uid = parent ? parent->uid : 0;
    p->ruid = parent ? parent->ruid : 0;
    p->gchips = parent ? parent->gchips : 0;            /* (D57 22: from /bin/zine to its guest) */
    p->gid = parent ? parent->gid : 0;
    if (parent) {                                   /* the supplementary groups too (kept by set-user-id) */
        p->ngroups = parent->ngroups; p->grp_id = parent->grp_id;
        for (int i = 0; i < NGROUPS; i++) p->groups[i] = parent->groups[i];
    }
    p->umask = parent ? parent->umask : 022;
    p->nice = parent ? parent->nice : 0;            /* a child inherits the base priority (not a server's boost) */
    p->pgid = parent ? parent->pgid : pid;          /* D16 rule 7: no parent (boot, the servers): its own group */
    if (parent) {                                   /* as fork and exec: ignored and blocked signals are kept, handled
                                                     * ones (the new program has no handlers) go back to the default */
        p->sig_ign = parent->sig_ign;
        p->sig_block = parent->sig_block;
    }
    p->blevel = p->prio = NICE_LEVEL(p->nice);
    if (suid >= 0) p->uid = (u16)suid;                 /* set-user-id program: runs as its owner */
    if (env) {
        memcpy(env, parent->env, envlen);
        p->env = env;
        p->envlen = (u16)envlen;
    }
    p->cwd = parent ? parent->cwd : cwd_root;       /* shared, counted (OS-6) */
    cwd_hold(p->cwd);
    set_name(p, name);                 /* (a script's interpreter: the script's, D53 3.8) */

    /* file descriptors and the controlling tty */
    if (parent) {
        /* only fds 0-2 are passed on (so a pipe's write end cannot leak
         * into a reader and keep it from seeing end-of-file) */
        for (int i = 0; i < 3; i++) {
            int src = (stdio && stdio[i] >= 0) ? stdio[i] : i;
            if (src < NFD && parent->fd[src])
                p->fd[i] = file_dup(parent->fd[src]);
        }
        /* a console as standard input makes it the controlling tty (init starting login on /dev/ttyN); otherwise the
         * parent's, so the second stage of `ls | less` still reads the keys of the console it runs on */
        p->ctty = (p->fd[0] && p->fd[0]->type == FT_TTY) ? (u8)p->fd[0]->off : parent->ctty;
    } else {
        struct file *t = file_new(tty ? FT_TTY : FT_KLOG);  /* no parent: boot on console 1, a service's server
                                                             * writes into the kernel log (D11 step 8) */
        if (!t) {                       /* every open-file slot taken: the slot p is still free (state 0) */
            mem_free_owner((u32)pid);
            seg_put(seg);
            p->seg = 0;
            return -ENFILE;
        }
        t->off = (u32)tty;
        for (int i = 0; i < 3; i++)
            p->fd[i] = i == 0 ? t : file_dup(t);
        p->ctty = (u8)tty;
    }
    if (p->ctty < 1 || p->ctty >= NTTYS)
        p->ctty = 1;
    if (parent)
        tty_spawned(p, parent->ctty), sig_born(p, parent);      /* the session leader rule (D20 7.2); its group */
    p->priv = priv;
    if (suid >= 0 || !rdok)
        p->dbgf |= DBGF_NODEBUG;        /* D54 section 4: only root may debug it */
    if (dd)
        dbg_link(dd, p);
    p->state = P_READY;
    {
        u16 s = irq_save();
        rq_push(p);
        irq_restore(s);
    }
    if (current->svc_depth) {
        svc_born(pid);                  /* a service's server (D11): its entry is starting from now on (confined: D60) */
        mmu_sysmark(p);                 /* (MMU=D41, D60 12: D41 7's system process) */
    }
    return pid;
}

#define SPAWN_HUNK (-4096)                  /* not an errno: spawn1 found an AmigaOS program */
#define SPAWN_SCRIPT (-4097)                /* not an errno: spawn1 found a #! script, its first line in *LINE */
/* load the program PATH, the process named after NAME. LINE 0 (an interpreter, ZINE): a script or an AmigaOS program is -ENOEXEC. NOSUID: a
 * script's interpreter, whose set-user-id bit is not honoured (D53 3.7). Not inlined:
 * its frame (exec_src, the header) is on the stack once, whichever call proc_spawn makes (D53 4). */
static __attribute__((noinline)) int spawn1(const char *path, const char *name, char *const *argv, int argc,
                                            struct proc *parent, const int *stdio, int tty, char **line, int nosuid)
{
    struct exec_src x;
    union zhdr h;                       /* a ZEXE header, or the longer ZEX2 one */
    long r = fs_exec_open(path, parent, &x);
    if (r < 0)
        return (int)r;
    memset(&h, 0, sizeof h);
    u32 hn = x.st.size < sizeof h ? x.st.size : sizeof h;
    if (x.st.size >= 2 && fs_exec_read(&x, 0, &h, hn)) {      /* shorter: proc_load says why it is refused */
        fs_exec_close(&x);
        return -EIO;
    }
    r = 0;
    if (*(const u32 *)&h == 0x3F3)      /* HUNK_HEADER: an AmigaOS program (proc_spawn below runs zine) */
        r = SPAWN_HUNK;
    else if (*(const u16 *)&h == 0x2321) {     /* "#!": a script (D53): its first SHEBANG_MAX bytes for proc_spawn */
        r = SPAWN_SCRIPT;
        if (line) {
            u32 n = x.st.size < SHEBANG_MAX ? x.st.size : SHEBANG_MAX;
            char *b = *line = kmalloc(SHEBANG_MAX);
            if (!b)
                r = -ENOMEM;
            else {
                memset(b, 0, SHEBANG_MAX);              /* a shorter file's line ends at its end */
                if (fs_exec_read(&x, 0, b, n))
                    r = -EIO;
            }
        }
    } else if (x.st.size > ZEXE_FILE_MAX) {    /* the largest Zenix program file, as the most memory one may ask for
                                                 * (an AmigaOS one may be bigger: zine reads it) */
        kprintf("exec: %s refused: %s\n", path, "larger than 16 MB");
        r = -EFBIG;
    }
    if (r && !line && r < -4095)        /* an interpreter, or zine itself, that is not a Zenix program (D53 3.5) */
        r = -ENOEXEC;
    if (r) {
        fs_exec_close(&x);
        return (int)r;
    }
    int pid = proc_load(&h, x.st.size, fill_fs, &x, path, name, argv, argc, parent, stdio, tty, 0,
                        (x.st.mode & 04000) && !nosuid ? (int)x.st.uid : -1,   /* set-user-id: runs as its owner (su,
                                                                                * passwd) */
                        dbg_readable(x.st.mode, x.st.uid, x.st.gid, parent));
    fs_exec_close(&x);                  /* the image is in memory: the server may forget this open */
    return pid;
}

/* D29 12.1, running by name: an executable AmigaOS program (an x bit, the file starts with HUNK_HEADER 0x3F3) runs as
 * `/bin/zine PATH ARGS...` (frozen behaviour); without /bin/zine it is -ENOEXEC, said in the kernel log.
 * D53: a script (an x bit, the file starts with "#!") runs as `INTERPRETER [ARG] PATH ARGS...`, the interpreter and
 * its one argument from the script's first line (kernel/shebang.h); the process is named after the script (before it
 * is made ready). */
int proc_spawn(const char *path, char *const *argv, int argc, struct proc *parent, const int *stdio, int tty)
{
    char *line = 0, *interp = "/bin/zine", *arg = 0;
    int pid = spawn1(path, path, argv, argc, parent, stdio, tty, &line, 0);
    if (pid != SPAWN_HUNK && pid != SPAWN_SCRIPT) {
        kfree(line);                    /* a script's line read, then -EIO / -ENOMEM: given back */
        if (parent)
            parent->dbgf &= (u8)~DBGF_NEXT, parent->nextpg = 0;     /* D54 11: any attempt takes it (a failed open too) */
        return pid;
    }
    char **v = 0;
    if (line) {
        const char *bad = shebang_parse(line, &interp, &arg);
        if (bad) {
            kprintf("exec: %s refused: %s\n", path, bad);
            pid = -ENOEXEC;
            goto out;
        }
    }
    pid = -ENOMEM;
    if (!(v = kmalloc((u32)(argc + 3) * 4)))
        goto out;
    int n = 0;
    u32 bytes = 0;
    v[n++] = line ? interp : "zine";
    if (arg)
        v[n++] = arg;
    v[n++] = (char *)path;
    for (int i = 1; i < argc; i++)
        v[n++] = argv[i];
    v[n] = 0;
    for (int i = 0; i < n; i++)
        for (const char *q = v[i]; ; q++, bytes++)
            if (!*q) { bytes++; break; }
    if (line && (n > SPAWN_ARGC || bytes > SPAWN_ARGBYTES))   /* a script's rewritten list keeps spawn's limits
                                                                 * (D53 3.10; ZINE's as it was) */
        pid = -E2BIG;
    else
        pid = line && current->killed ? -EINTR : spawn1(interp, line ? path : interp, v, n, parent, stdio, tty, 0,
                                                        line != 0);
    if (!line && (pid == -ENOENT || pid == -ENOEXEC)) {     /* (-ENOEXEC: /bin/zine is not a Zenix program) */
        kprintf("exec: %s is an AmigaOS program: ZINE is not installed\n", path);
        pid = -ENOEXEC;
    }
out:
    kfree(v);
    kfree(line);
    if (parent)
        parent->dbgf &= (u8)~DBGF_NEXT, parent->nextpg = 0;     /* (the interpreter's spawn took it, or nothing did) */
    return pid;
}

/* a program built into the kernel image (no filesystem needed): no parent (uid 0, /, nice 0), output to console tty
 * (0: the kernel log, a service's server) */
int proc_spawn_image(const void *img, u32 len, char *const *argv, int argc, int priv, int tty)
{
    return proc_load((const union zhdr *)img, len, fill_mem, img, argv[0], argv[0], argv, argc, 0, 0, tty, priv, -1, 1);
}

#pragma GCC pop_options

/* may killed process p end now? Never inside a message call (the server may still use the client's buffers, and the
 * kernel code around the call - a program load, the list of loads in progress through the kernel stacks - must reach
 * its end): it ends at the end of its system call. A service process killed while serving a request ends only between
 * requests (D11 5.6) - unless it was killed twice or 5 s ago (a hung server); a fault ends it at once. */
static int kill_now(const struct proc *p)
{
    if (p->exiting || p->wait_msg)
        return 0;
    return p->killed != 1 || (s32)(ticks - p->kill_at) >= 500 || !ipc_serving(p->pid);
}
int proc_kill_now(void) { return current->killed && kill_now(current); }

void schedule(void)
{
    u16 s = irq_save();
    struct proc *old = current, *n;

    /* the stack guard: the one leaving the CPU (its stacks now), unless it is already on its way out */
    if (!old->killed && old->state != P_ZOMBIE) {
        int bad = stack_bad(old, (u32)__builtin_frame_address(0) - KSP_SLACK, get_usp());
        if (bad)
            stack_fail(old, bad);       /* pid 0: a panic; else killed when it next runs */
    }

    if (old->state == P_READY) {
        if (old->pid != 0 && !old->queued)
            rq_push(old);           /* yielded or preempted: back of its level's line; cut (resched): before those */
    } else {
        old->off = (u16)ticks;
        old->left = slice > 0 ? (u8)slice : 0;
    }
    wake_sleepers();
    need_resched = 0;
    int l = rq_top();
    if (l < NLEVEL) {
        n = rq_head[l];
        if (!(rq_head[l] = n->rnext)) {
            rq_tail[l] = 0;
            rq_mask &= ~(0x80000000u >> l);
        }
        n->rnext = 0;
        n->queued = 0;
    } else {
        n = &procs[0];                  /* nothing to run: idle */
    }
    if (n->prio != n->blevel)
        n->left = 0;                /* one that serves a better client, a guest's interrupt: a whole slice */
    slice_rest = WOKEN(n);
    slice = n->left ? n->left & ~LEFT_CUT : SLICE;
    n->left = 0;
    if (n != old) {
        /* ... and the saved stack pointers of the one coming in (pid 0 has no user stack: ustk 0). A kernel stack
         * pointer outside its stack means the process table itself is damaged: it cannot be resumed, nor killed in
         * its own context. */
        if (n->ksp && ((u32)n->ksp < n->kstk + GUARD_BYTES || (u32)n->ksp > n->ktop)) {
            kprintf("\n[kernel] pid %d (%s): saved kernel stack pointer %p outside its stack\n", n->pid, n->name, n->ksp);
            panic("a saved kernel stack pointer is outside its stack");
        }
        if (n->ustk && !n->killed && (n->usp < n->ustk + GUARD_BYTES || n->usp > n->stop) &&
            !guest_stack(n, n->usp))      /* (D57: a guest's tasks run on stacks in its regions) */
            stack_fail(n, STK_USER);
        /* D105 5.2 (docs/d105-fpu.md): lazy FPU ownership. An FPU user's registers go in when it is not the one whose
         * registers the FPU holds (the owner's saved first); a non-FPU process changes nothing, except with protection
         * without the 68060's DFP (decision 1: the owner saved, the FPU reset). Then the 68060's DFP: set for a non-FPU
         * process (its FPU instruction traps), clear for an FPU user, written only when it changes. */
        if (__builtin_expect(n->fpu != 0, 0)) {
            if (fpu_owner != n)
                fpu_take(n);
        } else if (__builtin_expect(fpu_eager, 0) && fpu_owner)
            fpu_flush();
        if (__builtin_expect(fpu_dfps, 0) && dfp_now != (n->fpu == 0))
            fpu_dfp(n->fpu == 0);
        if (__builtin_expect(n->g4 != 0, 0)) {
            guest_put4(n->g0 ? 0 : n->g4);      /* D57 K1: its ExecBase at address 4 */
            input_wheel_ask(1);         /* (a question to the wheel ends: the guest may read that pin) */
        } else if (__builtin_expect(old->g4 != 0, 0))
            guest_put4(0);              /* never left there for a reset to find (12.3) */
        current = n;
        mmu_switch(n);                  /* D41: its view in, or every access let through for a system process */
        switch_to(old, n);
    }
    irq_restore(s);
    /* A process that was killed while blocked or preempted dies here - but not while it is already exiting (proc_exit's
     * own FS_CLOSE calls end up here: a nested exit closed its files twice, the u16 refs wrapped, audit G3), and a kill
     * (not a fault) waits while it is in a message call: the reply readies it, the call returns, and it dies at the end
     * of its system call, so a close or a program load is not cut in half (G4); a killed server ends between requests
     * (G5, D11): kill_now */
    if (current->killed && current->state == P_READY && current->pid != 0 && kill_now(current))
        proc_exit(kill_status(current));
    if (current->stop_req && current->state == P_READY && current->pid != 0 && !current->wait_msg &&
        !current->svc_depth && !(current->dbgf & DBGF_INEXC)) {     /* D54 5: never while loading a service; one held
                                                                     * in exc_c stops there (its own block) */
        struct proc *p = current;                       /* stopped: not runnable until proc_cont */
        p->stop_req = 0;
        p->stop_rep = 0;
        p->state = P_STOP;
        struct proc *par = (p->dbgf & DBGF_TRACED) && dbg_stopped(p) ? 0 : proc_by_pid(p->ppid);
        if (par) {                                      /* the parent's wait sees it (not a debugger's stop, D54);
                                                         * SIGCHLD (D16 4) */
            ev_post(par, EV_CHILD);
            sig_send(par, SIGCHLD);
        }
        schedule();
    }
}

/* from the level-2 interrupt. Every tick counts the running process's slice, whether it cut into user code or into a
 * system call (a program that spends most of its time in system calls has its slice end too); the end of the slice,
 * like a better process becoming ready, only sets need_resched. The switch itself happens when user code was cut (here)
 * or at the end of the system call (syscall_c): the kernel is never preempted. */
static void kstuck_tick(u16 sr);
__attribute__((noinline, cold)) static void guest_slice(void) { prio_recalc(current); }

void sched_tick(u16 sr, int tick)
{
    if (tick)
        kstuck_tick(current->pid ? sr : 0);     /* D111: the idle process counts as a switch */
    if (current->pid == 0)
        return;
    if (tick && __builtin_expect(current->gtick != 0, 0)) {
        *(u32 *)current->gtick = ticks; /* (D57 23.38) */
        u8 *q = (u8 *)current->gcia + 1;        /* (23.53) the joystick's fire button, in CIA-A's port of its own */
        if (current->gcia)
            *q = (*q & 0x7F) | (*(volatile u8 *)0xBFE001 & 0x80);
    }
    if (tick && slice > 0 && --slice == 0) {
        need_resched = 1;
        if (__builtin_expect(current->g4 != 0, 0))
            guest_slice();              /* (D57 22: a guest's interrupt that ran a whole slice is no interrupt) */
    }
    if (tick && woken_first())
        need_resched = 1;
    if (!(sr & 0x2000) && need_resched)
        resched();
}

/* act on need_resched (at a return to user mode): a strictly better level takes the CPU at once; at the end of the
 * slice the next one of the same level gets its turn, a woken one with some of its slice left at the next tick
 * (woken_first); with nobody of the same level waiting, the running one starts a new slice */
void resched(void)
{
    u16 s = irq_save();
    need_resched = 0;
    wake_sleepers();
    int l = rq_top();
    int go = l < current->prio || (l == current->prio && (slice <= 0 || woken_first()));
    irq_restore(s);
    if (go) {
        if (l == current->prio && slice > 0)
            current->left = (u8)slice | LEFT_CUT;       /* a woken one cuts in: the rest of the turn comes after */
        schedule();
    } else if (slice <= 0)
        slice = SLICE, slice_rest = 0;
}

void proc_stop(struct proc *p)
{
    if (p->pid == 0 || p->priv || p->state == P_ZOMBIE || p->state == P_FREE || p->state == P_STOP) {
        if (p->state == P_STOP && (p->dbgf & DBGF_TRACED))
            dbg_jobstop(p);             /* D54 5: remembered while its debugger holds it */
        return;
    }
    p->stop_req = 1;
    if (p->state == P_EV || p->state == P_SLEEP ||
        (p->state == P_MSG && !p->wait_msg))            /* wake it so that it notices */
        ready(p);
}

void proc_cont(struct proc *p)
{
    p->stop_req = 0;
    if (p->state == P_STOP)
        ready_force(p);
}

int kill_status(const struct proc *p)
{
    return p->killed == 2 ? 139 : p->kill_sig ? 128 + p->kill_sig : 130;
}

/* From proc_kill to proc_wait: a kill, a process's end and the wait for it, once per program: -Os (audit block 2) */
#pragma GCC push_options
#pragma GCC optimize("Os")
void proc_kill(struct proc *p)
{
    if (p->killed == 1)
        p->killed = 3;                  /* a second kill: at once, even in the middle of a request (D11 5.6) */
    else if (!p->killed) {
        p->killed = 1;
        p->kill_at = ticks;
    }
    if (p->state == P_STOP || p->state == P_EV || p->state == P_SLEEP ||
        (p->state == P_MSG && !p->wait_msg))        /* a server in recv, not a client in call */
        ready_force(p);
    else if (in_call(p) && p->msg_cancel)
        ipc_cancel(p);                  /* a socket call not yet taken by the server (audit O9) */
    if (p->wait_msg)
        ipc_cancel_mark(p);             /* D23 5.1: its server may answer -EINTR (a call taken back above is done) */
}
u16 nguest;                             /* the guests there are (D139 3: without protection they write the blitter themselves) */
static u8 gt_held;                      /* guests that write the timer's registers themselves (GUEST_TIMER 2) */

static __attribute__((noinline)) void gtimer_off(struct proc *p);
void proc_exit(int code)
{
    if (current->upsp) {                /* D57 22: a guest's interrupt ended it (a fault, its exit) in the middle of a server
                                         * call: the answer first (its memory may be lent) */
        current->killed = 2;
        up_leave(current->upsp);
    }
    if (cbl_on)
        cblit_own();                    /* D69 4: a blit of its own ends first (its memory is freed below) */
    if (current->g4)
        nguest--;
    /* Interrupts stay on (audit 2026-12-24 K-01, DRV-04; until then this whole function ran at level 7: the walk of
     * every memory block below, a driver's quiesce wait of up to 20 ms and the log lines of a released claim, long
     * enough on a 68020 to lose received serial bytes, Paula holding one, and ticks). Nothing here needs the mask: the
     * kernel is never preempted, an interrupt only queues and readies (ready masks for itself; no interrupt allocates
     * or frees), and the two things an interrupt shares with this function, the alarm and the FPU's owner, mask for
     * themselves below. */
    struct proc *p = current;
    p->exiting = 1;
    p->gtick = 0;
    if (ndbg)
        dbg_exit(p, code);              /* D54 13-14: as a debugger and as a debugged process */
    mmu_forget(p);                      /* D41: its view never applied again (before seg_put drops its code) */
    drv_exit(p);                        /* D19 2.4: a device it claimed is stopped before anything of it is freed */
    fd_exit(p);                         /* DRV-05: a floppy operation it slept in */
    gcon_proc_exit(p->pid);             /* D38: a console it grabbed is given back (its chip RAM goes with it) */
    card_grab_end(p->pid);              /* D65: a card picture it made without a grab (pidisplay test) is undone */
    seg_put(p->seg);                    /* D13: after exc_c's crash check; the last user frees the code */
    if (p->seg)
        p->csize = 0;
    p->seg = 0;
    for (int i = 0; i < NFD; i++)
        if (p->fd[i]) {
            file_close(p->fd[i]);
            p->fd[i] = 0;
        }
    if (tty_fgpid(tty_of(p)) == p->pid)
        tty_setfg(tty_of(p), 0, 0);     /* a single-process foreground only: a group keeps it (D16 rule 7) */
    {
        u16 s = irq_save();             /* (the tick's wake_sleepers ends a due alarm the same way) */
        if (p->alarm_on) {
            p->alarm_on = 0;
            ntimer--;
        }
        irq_restore(s);
    }
    if (p->fpu) {                       /* D105 5.4: its registers dropped from the FPU (if it owns it) and the owner
                                         * cleared before the area is freed: no pointer to a freed area remains */
        u16 s = irq_save();
        fpu_drop(p);
        u8 *f = p->fpu;
        p->fpu = 0;
        irq_restore(s);
        kfree(f);
    }
    mem_free((void *)p->g0);            /* ZINE-03 (its tree is gone: mmu_forget) */
    p->g0 = 0;
    mem_free((void *)p->gcia);
    p->gcia = p->gblit = p->gsnd = p->gstray = 0;
    gtimer_off(p);
    gt_held -= p->gheld;
    p->gheld = 0;
    kfree(p->sig_mask);                 /* D16: the handlers' masks (no handler runs once exiting) */
    p->sig_mask = 0;
    cwd_drop(p->cwd);                   /* OS-6: a zombie's working directory is "/" (umount's busy check) */
    p->cwd = cwd_root;
    for (int i = 1; i < nproc; i++) {   /* rule 12: its stopped children go on, and SIGHUP ends them by default */
        struct proc *c = &procs[i];
        if (c->ppid == p->pid && (c->state == P_STOP || c->stop_req)) {
            sig_send(c, SIGCONT);
            sig_send(c, SIGHUP);
        }
    }
    p->exit_code = code;
    p->state = P_ZOMBIE;
    struct proc *par = proc_by_pid(p->ppid);
    if (par) {
        ev_post(par, EV_CHILD);
        sig_send(par, SIGCHLD);
    }
    tty_release(p->pid);
    tty_proc_gone(p);                   /* D20 7.2: its leadership ends; a pty nobody names any more is freed */
    term_release(p->pid);               /* D20: the console fonts and rules it set */
    ipc_proc_exit(p->pid);
    /* D115 (docs/d115-exit-memory.md): its memory goes now, not when its parent waits: the image (code, data, bss), the
     * user stack and the arguments, the environment, its regions. Everything that could still use it is done above (a
     * process never ends inside a message call; its claims, grabs, shares, files and ports are gone). Shared code is
     * not its own (seg_put above, SEG_OWNER); what it shared went to a holder (mmu_forget). Kept: the kernel stack it
     * runs on until schedule() has switched away (freed by the next proc_reap_orphans) and its entry in the table
     * (the exit code, the times). Nothing below touches its user memory. */
    mem_free_owner_but((u32)p->pid, (const void *)p->kstk);
    p->span = p->ustk = 0;              /* (ps: no memory of its own; the process dump reads no stack of it) */
    p->reg = 0;                         /* (its table went with the rest) */
    p->nreg = p->creg = 0;
    p->xcode = p->xsize = p->sblk = 0;
    proc_reap_orphans();                /* its zombie children have nobody to wait for them now */
    schedule();
    for (;;)
        ;
}

/* SYS_exit's second argument (the 2 MB diet, DESIGN D18: login steps aside): the caller's child `pid` becomes the
 * caller's parent's child, as if the parent had started it (Linux's CLONE_PARENT, after the fact); one that has
 * already ended or stopped is told to the new parent at once. Not a child of the caller, or no parent: nothing. */
void proc_handover(int pid)
{
    struct proc *c = proc_by_pid(pid), *par = proc_by_pid(current->ppid);
    if (!c || c == current || c->ppid != current->pid || !par || par->state == P_ZOMBIE)
        return;
    c->ppid = par->pid;
    if (c->ctty == current->ctty)
        tty_lead_move(current->pid, c->pid);    /* D20 7.2: the session's leader is the shell login hands to */
    if (c->state == P_ZOMBIE || c->state == P_STOP) {
        ev_post(par, EV_CHILD);
        sig_send(par, SIGCHLD);
    }
}

/* a zombie's slot given back: what was kept for its reap goes too (D115: a stopped device's DMA region, REAP_OWNER;
 * the kernel stack if no pass has freed it yet) */
static void proc_free(struct proc *c)
{
    if (c->kstk)
        ks_report(c);                   /* (K-07: its kernel stack goes below, not yet freed by a pass) */
    mem_free_owner((u32)c->pid);
    mem_free_owner(REAP_OWNER(c->pid));
    c->state = P_FREE;
}

/* wait for a child; returns its exit code and releases it, -1 if none. With WAIT_CONSOLE (root, init) it also returns
 * ST_CONSOLE + n when console n was shown with nobody on it (con_switch), so that init starts a login there. */
int proc_wait(int pid, int flags)
{
    int nohang = flags & WAIT_NOHANG;
    int con = (flags & WAIT_CONSOLE) && current->uid == 0;
    int ign = (current->sig_ign & SIGBIT(SIGCHLD)) != 0;   /* SIGCHLD ignored: children are reaped, never reported */
    for (;;) {
        int have = 0;
        current->ev_pending &= ~(EV_CHILD | EV_CON);    /* D16 step 1: children and consoles post to us directly */
        if (con && kbd_reset_state == KRS_HELD)
            kbd_reset_flush();          /* Ctrl+Amiga+Amiga: init syncs the disks before the reset (kbd.c) */
        if (con && con_want) {
            for (int n = 0; n <= NCONS; n++)            /* (bit 0: the Unicode font wanted, CONUF_LAZY) */
                if (con_want & (1u << n)) {
                    con_want &= (u16)~(1u << n);
                    return ST_CONSOLE + n;
                }
        }
        for (int i = 1; i < nproc; i++) {
            struct proc *c = &procs[i];
            if (c->state == P_FREE || c->ppid != current->pid ||
                (pid != -1 && c->pid != pid))
                continue;
            have++;
            if (c->state == P_STOP && (flags & WAIT_UNTRACED) && !c->stop_rep && !((c->dbgf & DBGF_TRACED) && dbg_held(c))) {
                c->stop_rep = 1;
                return ST_STOPPED;
            }
            if (c->state == P_ZOMBIE) {
                int code = c->exit_code;
                proc_free(c);
                if (ign) {
                    have--;
                    continue;
                }
                return code;
            }
        }
        if (!have && !con)
            return ign ? -ECHILD : -1;  /* rule 10: -ECHILD when nothing is left (only a program that ignores SIGCHLD) */
        if (nohang)
            return have ? -2 : -1;
        current->wait_con = (u8)con;    /* con_switch posts EV_CON (event.c's order: no lost wake-up) */
        long e = ev_block(EV_CHILD | (con ? EV_CON : 0), 0, 0, 1);
        current->wait_con = 0;
        if (e)
            return (int)e;              /* -EINTR: a handler runs (and the call is restarted with SA_RESTART) */
    }
}

#pragma GCC pop_options

/* Free zombies nobody will wait for: the parent is gone or is itself a zombie (it can never wait). Called by the idle
 * loop, by every process exit (for its own children) and before a spawn looks for a free slot, so a busy machine that
 * never idles does not fill its process table with them. A process never frees itself (it runs on its kernel stack). */
KCOLD void proc_reap_orphans(void)
{
    for (int pass = 0; pass < 2; pass++)            /* a second pass for the children of zombies freed in the first */
        for (int i = 1; i < nproc; i++) {
            struct proc *c = &procs[i];
            if (c->state != P_ZOMBIE || c == current)
                continue;
            if (c->kstk) {              /* D115: the kernel stack its end ran on (it has switched away for good) */
                ks_report(c);
                mem_free((void *)c->kstk);
                c->kstk = 0;
                c->ksp = 0;                 /* (the process dump reads no stack of it now) */
            }
            struct proc *par = c->ppid ? proc_by_pid(c->ppid) : 0;
            if (!par || par->state == P_ZOMBIE || (par->sig_ign & SIGBIT(SIGCHLD)))      /* D16 rule 10 */
                proc_free(c);
        }
}

/* ---- D57 (docs/d57-zine-guest.md 12.3): ZINE's guest mode, its kernel part ---- */
/* usp lies in one of the process's own regions: stack_bad accepts it. First for ZINE's guests (their tasks' stacks,
 * D57); since the audit of 2026-12-24 (K-03) for every program: a coroutine or thread library runs its stacks in
 * memory it asked for, and such a program was ended as "overflowed its user stack" at its next system call or tick.
 * The main stack's guard and bounds are checked as before whenever the stack pointer is in or near it (the memory
 * below the main stack is the program's bss or a block's header, never a region), and never the program's own code
 * or stack block. A stack in a region has no guard of the kernel's: its overflow is the program's to guard. */
int guest_stack(const struct proc *p, u32 usp)
{
    int i = reg_at(p, usp);             /* (its end counts: an empty stack) */
    return i >= 0 && p->reg[i].base != p->xcode && p->reg[i].base != p->sblk && usp > p->reg[i].base + 16;
}

/* before a reset the kernel makes: no guest's ExecBase at address 4 (a guest could have made it one the ROM
 * believes: its ColdCapture would run in supervisor mode) */
void guest_reset4(void)
{
    for (int i = 1; i < nproc; i++)
        if (procs[i].g4) {
            guest_put4(0);
            return;
        }
}

#pragma GCC push_options
#pragma GCC optimize("Os")              /* cold: once a guest */
long cpu_pcr(void);                     /* start.S: the 68060's PCR, -1 without one */

/* ---- DESIGN D105 (docs/d105-fpu.md 5): the FPU for ordinary processes. The kernel itself never uses the FPU: its
 * only FPU instructions are gfpu.S's (FSAVE, FRESTORE, FMOVEM) and the boot probe. fpu_owner is read and written only
 * with interrupts masked (the switch reads it). ---- */
struct proc *fpu_owner;                 /* whose registers the FPU holds (0: no one's: reset, or saved) */
u8 fpu_kind;                            /* FK_*, set by fpu_init */
u8 fpu_eager;                           /* decision 1: protection on, no 68060's DFP */
u8 fpu_dfps;                            /* a real 68060: its DFP keeps the others out (Emu68's does not: d105 5.7) */
u8 fpu_sp;                              /* step 2: the FPSP part of a real 68040/060 loaded */
static const struct fspinfo *fspi;      /* ... its count and entries */
static u16 fpu_bytes;                   /* an area's size: GFPU_BYTES' registers (112) and this FPU's largest frame */
static u8 fpu_idle_len;
static u32 fpu_idle[15];                /* the FPU's idle frame, from the boot probe (a 68882's is 60 bytes) */

static void dfp_off(void)
{
    if (dfp_now)
        fpu_dfp(0);
}

static void dfp_back(void)              /* the 68060's DFP as the running process needs it */
{
    if (fpu_dfps && dfp_now != (current->fpu == 0))
        fpu_dfp(current->fpu == 0);
}

KINIT void fpu_init(const struct bootinfo *bi)
{
    static const char *const name[] = { 0, "68881", "68882", "68040", "68060", "Emu68's" };
    const struct hwinfo *hw = HWINFO_K;
    int emu = hw->magic == HWINFO_MAGIC && (hw->flags & HW_DT);
    long pcr = cpu_pcr();
    (void)bi;
    if (pcr != -1) {
        if ((u32)pcr >> 16 != 0x0430)
            return;                     /* an LC/EC 68060: no FPU */
        gfpu_060 = 1;
        fpu_dfp(0);                     /* (AmigaOS without 68060.library left it off) */
    }
    u16 s = irq_save();
    long l = fpu_probe(fpu_idle);
    if (l == -1) {                      /* no FPU (a 68020/030 without one, an LC/EC 68040) */
        irq_restore(s);
        return;
    }
    u32 size = ((u32)l >> 16) & 0xFF;
    /* by the PCR and the idle frame, under Emu68 too: as a 68060 it lacks what a real one lacks, as a 68020/030 its
     * frame is a 6888x's 60 bytes; every other frame there is Emu68's own FPU */
    fpu_kind = pcr != -1 ? FK_060 : emu && size != 0x18 && size != 0x38 ? FK_EMU68 : ((u32)l >> 24) == 0x41 ? FK_040 :
               size == 0x18 ? FK_68881 : FK_68882;
    if (fpu_kind == FK_040 && fpu_fullset())
        fpu_kind = FK_EMU68;            /* a "68040" that runs FSIN itself: Emu68 without its hardware table (no FPSP) */
    fpu_idle_len = fpu_kind == FK_060 ? 12 : fpu_kind >= FK_040 ? 4 : (u8)(size + 4);
    if (fpu_idle_len > sizeof fpu_idle)
        fpu_idle_len = 4, fpu_kind = FK_68882;  /* (a frame no 6888x makes: kept as the larger part, its size ours) */
    fpu_bytes = (u16)(112 + (fpu_kind <= FK_68882 ? 216 : fpu_kind == FK_040 ? 100 : fpu_kind == FK_060 ? 12 : 4));
    gfpu_null();                        /* the FPU reset: nothing AmigaOS left in it is taken later */
    fpu_dfps = fpu_kind == FK_060 && !emu;
    if (fpu_dfps)
        fpu_dfp(1);                     /* (the idle process: no FPU user) */
    irq_restore(s);
    fpu_eager = mmu_on && !fpu_dfps;
    kprintf("fpu: %s FPU%s\n", name[fpu_kind], fpu_eager ? ", saved at every switch away (protection on)" : "");
}

/* the switch (interrupts masked): n's registers into the FPU, the owner's saved first */
void fpu_take(struct proc *n)
{
    dfp_off();
    if (fpu_owner)
        gfpu_save(fpu_owner->fpu);      /* (and the FPU reset) */
    gfpu_restore(n->fpu);
    fpu_owner = n;
}

/* the owner's registers saved and the FPU reset (decision 1's switch, a ZINE take-over) */
void fpu_flush(void)
{
    u16 s = irq_save();
    if (fpu_owner) {
        dfp_off();
        gfpu_save(fpu_owner->fpu);
        fpu_owner = 0;
        dfp_back();
    }
    irq_restore(s);
}

/* p's registers dropped (it ends, or a fault ends it): the FPU reset if they are in it (interrupts masked) */
void fpu_drop(struct proc *p)
{
    if (fpu_owner == p) {
        dfp_off();
        gfpu_reset();
        fpu_owner = 0;
        dfp_back();
    }
}

/* after a ZINE take-over: whatever the session left in the FPU goes (the owner was flushed before it) */
void fpu_resumed(void)
{
    if (fpu_kind) {
        u16 s = irq_save();
        if (fpu_kind == FK_060)
            fpu_dfp(0);                 /* (the session may have left either) */
        gfpu_null();
        fpu_owner = 0;
        dfp_back();
        irq_restore(s);
    }
}

u8 *fpu_area(void)                      /* a zeroed area (a null frame: the FPU as after a reset), or 0 */
{
    u8 *f = kmalloc(fpu_bytes);
    if (f)
        memset(f, 0, fpu_bytes);
    return f;
}

/* c becomes an FPU user with the area f; if it is the running process the FPU is taken for it at once (interrupts
 * masked) */
void fpu_adopt(struct proc *c, u8 *f)
{
    c->fpu = f;
    if (c == current) {
        fpu_take(c);
        dfp_back();
    }
}

/* SYS_fpu (104): FPU_INFO, FPU_ON, FPU_LOAD (a real 68040/060's FPSP part, once a boot: its entries into the vector
 * table) */
long fpu_call(u32 op, u32 a, u32 b)
{
    struct proc *c = current;
    int need = (fpu_kind == FK_040 || fpu_kind == FK_060) && !fpu_sp;
    if (op == FPU_INFO && a)
        return fspi ? (long)*fspi->count : 0;
    if (op == FPU_INFO)
        return fpu_kind | (fpu_kind && !need ? FPUI_USABLE : 0) | (need ? FPUI_NEEDSP : 0);
    if (op == FPU_LOAD) {
        if (!need)
            return fpu_sp ? 0 : -ENODEV;
        const void *e;
        long r = kmod_load(fpu_kind == FK_040 ? KMOD_FPSP40 : KMOD_FPSP60, b, a, &e);
        if (r)
            return r;
        u16 s = irq_save();
        fspi = e;
        for (u32 i = 0; i < fspi->n; i++)
            vector_table[fspi->v[i].vec] = fspi->v[i].at;
        fpu_sp = 1;
        irq_restore(s);
        return 0;
    }
    if (op != FPU_ON)
        return -EINVAL;
    if (!fpu_kind)
        return -ENODEV;
    if (need)
        return -EAGAIN;
    if (c->fpu)
        return 0;
    u8 *f = fpu_area();
    if (!f)
        return -ENOMEM;
    u16 s = irq_save();
    fpu_adopt(c, f);
    irq_restore(s);
    return 0;
}

/* exc_c, before a user-mode fault kills current (after the debugger's hold): an FPU exception named, and the FPU left
 * as no one's. A stray (a process that is not the owner: an FPU instruction without FPU_ON on a 6888x or 68040, where
 * nothing traps it) may have left an exceptional state in the FPU over the owner's registers: the registers are saved
 * into the owner's area with the boot's idle frame instead of that state, then the FPU is reset (review A S1). */
void fpu_fault(u32 fv)
{
    static const char *const fx[] = { "branch on unordered", "inexact", "divide by zero", "underflow", "operand error",
                                      "overflow", "signalling NaN", "unsupported data type" };
    struct proc *c = current;
    u32 vec = (fv & 0xFFF) >> 2, fmt = (fv >> 12) & 0xF;
    int fp = vec >= 48 && vec <= 55;
    const char *w = fp ? fx[vec - 48] : vec == 60 ? "an FPU operand this CPU lacks" :
                    vec != 11 || fpu_kind < FK_040 ? 0 : fmt == 4 && !c->fpu ? "an FPU instruction without fpu(FPU_ON)" :
                    fmt == 2 ? "an FPU instruction this CPU lacks" : 0;
    if (!w || !fpu_kind)
        return;
    kprintf("\n[kernel] pid %d (%s): %s%s", c->pid, c->name, fp ? "an FPU exception: " : "", w);
    u16 s = irq_save();
    if (fpu_owner == c)
        fpu_drop(c);
    else {
        dfp_off();
        if (fpu_owner) {
            u8 *f = fpu_owner->fpu;
            gfpu_save(f);
            memcpy(f + 112, fpu_idle, fpu_idle_len);
            *(u16 *)f = 1;              /* kept: the registers, then the idle frame */
            fpu_owner = 0;
        } else
            gfpu_reset();
        dfp_back();
    }
    irq_restore(s);
}
/* D57 22: CIA-A's timer B, which Zenix uses only for the wheel, is one guest's: its interrupt (gtimer_isr, level 2) as SIGVTALRM */
static struct proc *gt_proc;
#pragma GCC push_options
#pragma GCC optimize("Os")
static void gtimer_off(struct proc *p)
{
    if (p != gt_proc)
        return;
    CIAA(CIA_ICR) = 0x02;
    CIAA(CIA_CRB) = 0;
    gt_proc = 0;
}
/* ... or a guest runs right now: it may read the middle button's pin, which a question pulls low (D135) */
int gtimer_busy(void) { return gt_proc || gt_held || current->g4; }
void gtimer_isr(void)
{
    if (!input_wheel_isr() && gt_proc)  /* (between guests the mouse's wheel has the timer: D135) */
        sig_send(gt_proc, SIGVTALRM);
}
/* out of a server call's wait (not one that loads a service), and, for a guest that may have the chips, before every
 * other process until its handler is done: an interrupt's place */
void guest_urgent(struct proc *p)
{
    if (p->state == P_MSG && p->wait_msg && !p->svc_role && !p->svc_depth)
        ready(p);
    if (p->gchips && p->state == P_READY) {
        prio_set(p, 0, 8);
        slice = SLICE;                  /* (the running one's anew: a slice of the handler's own, guest_slice) */
    }
}
/* the disk driver's, before a sector and while the drive seeks: a transfer (20 ms and more on a stock A1200) lets that
 * interrupt in. Only the guest runs meanwhile: at the handler's end the disk server is before every other program */
void guest_point(void)
{
    if (gt_proc && gt_proc->queued && !gt_proc->prio)
        schedule();
}
static long gtimer_set(struct proc *c, u32 a)
{
    if (!c->g4)
        return -EPERM;
    if (a == 2) {                       /* (until it ends: a program sets the timer first and asks for the interrupt then) */
        if (!c->gheld)
            c->gheld = 1, gt_held++;
        input_wheel_isr();
        return 0;
    }
    if (gt_proc && gt_proc != c)
        return -EBUSY;
    if (!a) {
        gtimer_off(c);
        return 0;
    }
    if (--a) {
        if (a < 999 || a > 65535)
            return -EINVAL;
        input_wheel_isr();              /* (a question to the wheel ends) */
        CIAA(CIA_TBLO) = (u8)a;         /* (running: the new length from the next round on, as a program's own write) */
        CIAA(CIA_TBHI) = (u8)(a >> 8);
        if (gt_proc != c)
            CIAA(CIA_CRB) = 0x11;       /* the E-clock, continuous, load, start */
    }
    gt_proc = c;
    CIAA(CIA_ICR) = 0x82;
    return 0;
}
long guest_call(u32 op, u32 a, u32 b)
{
    struct proc *c = current;
    if (op == GUEST_CACHE) {
        cache_flush_code();
        return 0;
    }
    if (op == GUEST_ALLOW) {
        if (c->uid)
            return -EPERM;
        c->gchips = 1;
        return 0;
    }
    if (op == GUEST_TIMER)
        return gtimer_set(c, a);
    if (op == GUEST_BLIT) {
        if (a && (!c->g4 || (a & 1) || !user_ok_wr(c, a, sizeof(struct gblits))))
            return -EINVAL;
        c->gblit = a;
        return 0;
    }
    if (op == GUEST_TICKS) {            /* (its data block's: that one lives as long as it does) */
        if (a && (!c->g4 || (a & 1) || a < c->base || a - c->base > c->span - 4))
            return -EINVAL;
        if (a)
            *(u32 *)a = ticks;
        c->gtick = a;
        return 0;
    }
    if (op == GUEST_CHIPS) {            /* D57 22: a player writes Paula itself. The chips' DMA reaches all memory, so it
                                         * is as ZINE's whole machine: root and the group zine only, never MMU=STRICT */
        if (!mmu_on)
            return 0;                   /* (nothing holds a program off the chips) */
        if (!c->gchips || !c->g4 || mmu_strict)
            return -EPERM;
        c->gsnd = a == 2;
        mmu_ungrant(c, 0xDFF000u);
        return mmu_grant(c, 0xDFF000u, 0xDFF200u, a == 1 ? G_IO : G_IO | G_RO);
    }
    if (op == GUEST_PAULA) {
        if (!c->gsnd)
            return -EPERM;
        paula_put(a & 0xFFFFFF, b, a >> 24);
        return 0;
    }
#ifdef DIAG_IRQSTORM                    /* (tools/kern-test.sh guest4: what a reset would find at address 4) */
    if (op == 0x570004)
        return *(volatile s32 *)4;
#endif
    if (op != GUEST_ON || c->g4 || !a || (a & 1) || !user_ok_wr(c, a, 616))
        return -EINVAL;
    if (*(const u32 *)(a + 38) == ~a)   /* ChkBase: a valid ExecBase is refused */
        return -EINVAL;
    if (mmu_on && MMU_PG != 4096)
        return -EINVAL;                 /* 8 KB pages (a test variant): page 0 would show bootinfo at 0x1000 */
    u32 attn = BOOTINFO_K->attn;
    if (fpu_kind == FK_060 && !(attn & 0x70))
        attn |= 0x40;                   /* a full 68060 whose FPU AmigaOS left off without its 68060.library (fpu_init
                                         * found it): said in the guest's AttnFlags (AFF_FPU40) */
    u8 *f = 0;
    if (fpu_kind && !c->fpu && !(f = fpu_area()))
        return -ENOMEM;                 /* K3, D105 5.3: every guest is an FPU user on a machine with an FPU */
    /* K1 under D60: page 0: a page of its own that holds nothing but the long at 4, the program's to write since D57 23.19
     * (its trap vectors, a pointer that is NULL). Never the real one
     * (audit 2026-12-24 ZINE-03): a keyboard without the reset warning (A500, A600, A1200) resets at once, and the ROM
     * would believe an ExecBase the guest had finished after this call: its ColdCapture run in supervisor mode */
    if (mmu_on) {
        u32 *z = mem_alloc(MMU_PG, MEM_USER | MEM_CHIP, 0);     /* (chip RAM: it is shown for chip RAM too, 22.14) */
        if (z) {
            memset(z, 0, MMU_PG);
            z[1] = a;
            cache_push_range((u32)z, (u32)z + MMU_PG);
        }
        /* D57 22: the CIAs' addresses and the clock's (0xDC0000: read as a random number's seed) show a page of its own
         * too (0xBFD000 the even bytes, 0xBFE001 the odd ones), so
         * a program's LED, mouse button and timer accesses do no harm; ZINE reads the timer's latch there */
        u8 *q = mem_alloc(MMU_PG, MEM_USER, 0);
        if (q) {
            memset(q, 0xFF, MMU_PG);
            for (u32 i = 0x800; i < MMU_PG; i++)
                q[i] = 0;               /* (the clock, the serial byte, the interrupts, both control registers) */
            cache_push_range((u32)q, (u32)q + MMU_PG);
        }
        c->gcia = (u32)q;
        c->g0 = (u32)z;
        if (!z || !q || mmu_grant(c, 0, MMU_PG, 0) < 0) {
            mem_free(z);
            mem_free(q);
            c->g0 = c->gcia = 0;
            kfree(f);
            return -ENOMEM;
        }
        if (!mmu_strict)                /* D57 22: the chips to read (the beam's place, PAL or NTSC); a write is a fault */
            mmu_grant(c, 0xDFF000u, 0xDFF200u, G_IO | G_RO);
        mmu_grant(c, 0xF80000u, 0x1000000u, G_RO);      /* the Kickstart, its version and size asked for (22.11) */
    }
    u16 s = irq_save();
    c->g4 = a;
    nguest++;
    guest_put4(c->g0 ? 0 : a);
    if (f)
        fpu_adopt(c, f);                /* the FPU taken last, when nothing can fail any more (review A) */
    irq_restore(s);
    return (long)attn;
}
#pragma GCC pop_options
#pragma GCC pop_options

/* ---- D111: the process table on the serial port (a machine that stands still: who waits on what) ----
 * Asked for by the serial command 0x1d 'p' (serial_work, process context: kwork runs at every tick that cut user code,
 * so a program that keeps the CPU at a better level does not keep it from running), and once by itself when one
 * process has been in kernel code for 10 s without a switch (kstuck_tick, from the tick: then the dump runs in the
 * interrupt, as a panic's text does; nothing is allocated, nothing is changed, the port is polled). The text goes
 * into the kernel log too, which survives a reset in chip RAM (dmesg -p after the next boot). Per process: pid,
 * parent, name, state, level, CPU ticks so far, what it waits for (the port and its name, the event bits, the tick),
 * its user PC (and its offset in its code, for addr2line on the .uelf) and the kernel text addresses on its kernel
 * stack (the innermost first: for m68k-elf-addr2line on kernel.elf). Cold code: size first. */
extern const char _start[], __kro_end[];
static const char *const pst[] = { "free", "ready", "sleep", "wait", "io", "zombie", "msg", "stop", "event" };

__attribute__((cold, optimize("Os"))) static void kd_stack(const struct proc *p, u32 from)
{
    int n = 0;
    u32 lo = p->kstk + GUARD_BYTES, hi = p->ktop;
    if (from < lo || from >= hi)
        return;
    kprintf("   kstack:");
    for (u32 a = from & ~1u; a + 4 <= hi && n < 8; a += 2) {
        u32 v = *(const u32 *)a;
        if (v > (u32)_start && v < (u32)__kro_end && !(v & 1)) {
            kprintf(" %x", v - (u32)_start);
            n++;
            a += 2;
        }
    }
    kprintf("\n");
}

__attribute__((cold, optimize("Os"))) void proc_dump(int self)
{
    u32 chip, fast, sp = (u32)__builtin_frame_address(0);
    mem_stats(&chip, &fast);
    kprintf("kdump: %s at tick %u: pid %d (%s) running, chip %u KB, fast %u KB free; kernel at %p\n",
            self ? "one process in kernel code for 10 s" : "asked for", ticks, current->pid, current->name,
            chip >> 10, fast >> 10, (u32)_start);
    for (int i = 0; i < nproc; i++) {
        const struct proc *p = &procs[i];
        if (p->state == P_FREE)
            continue;
        kprintf("kdump: %d<%d %s %s L%u/%u cpu %u", p->pid, p->ppid, p->name,
                p->state >= 0 && p->state <= P_EV ? pst[p->state] : "?", p->prio, p->blevel, p->cpu);
        if (p->state == P_MSG) {
            u32 pi = (u32)p->wait_port & 0xFF;
            kprintf(" %s port %x %s", p->wait_msg ? "calls" : "serves", (u32)p->wait_port,
                    pi < NPORT && ports[pi].used ? ports[pi].name : "?");
            if (p->wait_msg)
                kprintf(" type %x (server %d)", p->wait_msg->type, p->wait_msg->server);
        }
        if (p->state == P_EV)
            kprintf(" ev %x/%x", p->ev_wait, p->ev_pending);
        if (p->state == P_SLEEP)
            kprintf(" in %d ticks", (s32)(p->wake - ticks));
        if (p->killed)
            kprintf(" killed");
        if (p->queued)
            kprintf(" queued");
        if (p->pid && p->ustk) {
            const u32 *rb = (const u32 *)(p->ktop - 68);
            u16 sr = *(const u16 *)((const u8 *)rb + 60), fmt = *(const u16 *)((const u8 *)rb + 66);
            u32 pc = *(const u32 *)((const u8 *)rb + 62), org = p->code && pc - p->code < p->csize ? p->code :
                                                              p->xsize ? p->xcode : p->code ? p->code : p->base;
            if (!(sr & 0x2000) && !(fmt >> 12))
                kprintf(" upc %x (+%x)", pc, pc - org);
        }
        if (p->pid && p->kstk)
            kprintf(" kstack %u", ks_used(p));          /* K-07: the deepest it went, to 64 bytes (1024: no more) */
        kprintf("\n");
        if (p->pid)
            kd_stack(p, p == current ? sp : (u32)p->ksp);
    }
    kprintf("kdump: end (deepest ended kstack %u)\n", ks_peak);
}

/* the tick (sched_tick): one process in kernel code at 1000 ticks in a row, no switch between, no idle */
static u32 kstuck_n;
static const struct proc *kstuck_p;
static u8 kstuck_told;

static void kstuck_tick(u16 sr)
{
    if (!(sr & 0x2000) || current != kstuck_p) {
        kstuck_p = current;
        kstuck_n = 0;
        return;
    }
    if (++kstuck_n == 1000 && !kstuck_told) {
        kstuck_told = 1;
        proc_dump(1);
    }
}
