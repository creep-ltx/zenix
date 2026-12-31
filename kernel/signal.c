/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
#include "mmu.h"

/* Unix signals (DESIGN D16, docs/d16-events-and-signals.md sections 4-7 and 14). Numbers and default actions as Linux.
 * The kernel keeps per process the masks (pending, blocked, caught, ignored, restart), one sa_mask per signal and one
 * entry point in the program (Exec's tc_ExceptCode idea): libz's table of handlers lives in the program, the kernel only
 * knows "caught". A signal that is caught and not blocked is pending until the process next returns to user mode;
 * there sig_deliver writes a frame on its user stack and sends it to the entry, which calls the handler and then
 * SYS_sigreturn. Everything else - ignore, stop, continue, terminate - is done at once by sig_send. */

#define DFL_IGN   (SIGBIT(SIGCHLD) | SIGBIT(SIGWINCH) | SIGBIT(SIGCONT))
#define STOPSIGS  (SIGBIT(SIGSTOP) | SIGBIT(SIGTSTP) | SIGBIT(SIGTTIN) | SIGBIT(SIGTTOU))

/* wake p out of an interruptible wait: the signal will run a handler (section 4: only then is a call interrupted) */
static void sig_wake(struct proc *p)
{
    if (p->state == P_MSG && !p->wait_msg)
        ready(p);                       /* a server in an untimed receive: -EINTR there */
    else
        ev_post(p, EV_SIG);             /* event waits, sleep, wait: rule 1 decides */
    if (__builtin_expect(p->g4 != 0, 0) && (SIG_DUE(p) & SIG_URGENT))
        guest_urgent(p);                /* (last: awake by now, it gets an interrupt's level) */
}

/* the default action of sig for p (not caught, not ignored, not blocked) */
static void sig_default(struct proc *p, int sig)
{
    u32 b = SIGBIT(sig);
    if ((DFL_IGN & b) || p->pid == 1)   /* rule 6: boot (pid 1) is never ended or stopped by a default action */
        return;
    if (STOPSIGS & b) {
        proc_stop(p);
        return;
    }
    if (!p->kill_sig)
        p->kill_sig = (u8)sig;          /* the wait status: 128 + sig */
    proc_kill(p);
    if (sig == SIGKILL && p->killed == 1)
        p->killed = 3;                  /* at once, as a second kill (D11 5.6) */
}

/* send sig (1..31) to p; the caller checked the permission */
void sig_send(struct proc *p, int sig)
{
    u32 b = SIGBIT(sig);
    if (p->state == P_FREE || p->state == P_ZOMBIE || p->exiting || p->pid == 0)
        return;
    if (sig == SIGINT && (p->dbgf & DBGF_TRACED) && dbg_sigint(p))
        return;                         /* D54 section 6: ^C stops a debugged program for its debugger */
    if (sig == SIGKILL || sig == SIGSTOP) {
        sig_default(p, sig);            /* never caught, blocked or ignored */
        return;
    }
    if (sig == SIGCONT) {               /* continues it always, then (if caught) runs its handler */
        p->sig_pend &= ~STOPSIGS;
        if (!(p->dbgf & DBGF_TRACED) || !dbg_held(p))
            proc_cont(p);               /* (a debugger's stop is the debugger's to end, D54 section 5) */
    }
    if (STOPSIGS & b)
        p->sig_pend &= ~SIGBIT(SIGCONT);
    if (p->sig_ign & b)
        return;
    if (!(p->sig_catch & b) && !(p->sig_block & b)) {
        sig_default(p, sig);
        return;
    }
    p->sig_pend |= b;                   /* caught, or blocked: acted on when unblocked */
    if ((p->sig_catch & b) && !(p->sig_block & b))
        sig_wake(p);
}

/* pending signals that are no longer blocked and not caught take their default action now */
static void sig_unblocked(struct proc *p)
{
    u32 m = p->sig_pend & ~p->sig_block & ~p->sig_catch;
    for (int s = 1; m; s++)
        if (m & SIGBIT(s)) {
            m &= ~SIGBIT(s);
            p->sig_pend &= ~SIGBIT(s);
            sig_send(p, s);
        }
}

/* kill (new form) and the tty's ^C/^Z: a group. check: the may_signal rule per member (syscall.c); check 2 (setfg's
 * group form, audit 2026-11-14 K1): every member must pass, else -EPERM. Rule 15: 0 if at least one process got the
 * signal, -EPERM if none was allowed, -ESRCH if the group is empty */
long sig_group(int g, int sig, int check)
{
    int found = 0, sent = 0;
    for (int i = 1; i < nproc; i++) {
        struct proc *p = &procs[i];
        if (p->state == P_FREE || p->state == P_ZOMBIE || p->pgid != g)
            continue;
        found = 1;
        if (check && may_signal(p)) {
            if (check == 2)
                return -EPERM;
            continue;
        }
        sent = 1;
        if (sig)
            sig_send(p, sig);
    }
    return sent ? 0 : found ? -EPERM : -ESRCH;
}

/* SYS_sigaction: sig, struct usigaction * (0: only ask) -> the old disposition (0 default, 1 ignored, 2 caught) */
long sig_action(u32 sig, u32 uact)
{
    struct proc *c = current;
    if (sig == 0 || sig >= NSIG)
        return -EINVAL;
    u32 b = SIGBIT(sig);
    long old = (c->sig_ign & b) ? 1 : (c->sig_catch & b) ? 2 : 0;
    if (!uact)
        return old;
    if ((b & SIG_UNCATCHABLE) || !user_ok_rd(c, uact, USIGACT_FIRST))
        return (b & SIG_UNCATCHABLE) ? -EINVAL : -EFAULT;
    const struct usigaction *a = (const struct usigaction *)uact;
    if (a->size < USIGACT_FIRST || (a->flags & ~SA_RESTART))
        return -EINVAL;
    u32 mask = a->mask & ~SIG_UNCATCHABLE;
    if (mask && !c->sig_mask) {         /* the masks' table, at the first one (most programs never set one) */
        if (!(c->sig_mask = kmalloc(NSIG * 4)))
            return -ENOMEM;
        memset(c->sig_mask, 0, NSIG * 4);
    }
    if (a->handler > 1) {               /* caught: the entry is registered (or was by an earlier call) and checked */
        u32 e = a->entry ? a->entry : c->sig_entry;
        if (!e || (e & 1) || !user_ok_rd(c, e, 2))
            return -EINVAL;
        c->sig_entry = e;
        c->sig_catch |= b;
        c->sig_ign &= ~b;
    } else {
        c->sig_catch &= ~b;
        if (a->handler)
            c->sig_ign |= b;
        else
            c->sig_ign &= ~b;
    }
    if (c->sig_mask)
        c->sig_mask[sig] = mask;
    if (a->flags & SA_RESTART)
        c->sig_rest |= b;
    else
        c->sig_rest &= ~b;
    if ((c->sig_pend & b) && !(c->sig_catch & b)) {
        c->sig_pend &= ~b;              /* now ignored (dropped) or default (acted on, or pending while blocked) */
        sig_send(c, (int)sig);
    }
    return old;
}

/* SYS_sigprocmask: how (SIG_BLOCK, SIG_UNBLOCK, SIG_SETMASK), set, u32 *old (0: not wanted) */
long sig_procmask(u32 how, u32 set, u32 uold)
{
    struct proc *c = current;
    if (how > SIG_SETMASK)
        return -EINVAL;
    if (uold) {
        if (!user_ok_wr(c, uold, 4))
            return -EFAULT;
        *(u32 *)uold = c->sig_block;
    }
    u32 m = how == SIG_BLOCK ? c->sig_block | set : how == SIG_UNBLOCK ? c->sig_block & ~set : set;
    c->sig_block = m & ~SIG_UNCATCHABLE & ~1u;
    sig_unblocked(c);
    if (c->g4 && !(c->sig_block & SIGBIT(SIGVTALRM))) {     /* (its interrupt lets the next one in: ... */
        if (SIG_DUE(c) & SIG_URGENT)
            guest_urgent(c);            /* ... one came meanwhile: now */
        else
            prio_recalc(c);             /* ... no longer guest_urgent's level) */
    }
    return 0;
}

/* SYS_alarm: SIGALRM after t ticks (0: none); the ticks the previous one had left (0: none). A kernel deadline that
 * joins the sleepers' (ntimer, wake_min: proc.c), so it fires in CPU-bound code too (rule 3) */
long sig_alarm(u32 t)
{
    struct proc *c = current;
    u16 s = irq_save();
    u32 left = 0;
    if (c->alarm_on) {
        left = (s32)(c->alarm_at - ticks) > 0 ? c->alarm_at - ticks : 1;
        c->alarm_on = 0;
        ntimer--;
    }
    if (t) {
        c->alarm_at = ticks + t;
        c->alarm_on = 1;
        if (ntimer++ == 0 || (s32)(c->alarm_at - wake_min) < 0)
            wake_min = c->alarm_at;
    }
    irq_restore(s);
    return (long)left;
}

/* SYS_setpgid: pid (0: the caller), pgid (0: pid). Rule 7: only oneself or one's own children (a zombie child too);
 * the group is the process's own pid or one that exists, every member of it one the caller may signal (audit
 * 2026-11-14 K1: joining root's or another user's group, then making it the foreground, gave ^C and ^Z over it).
 * SETPG_NEXT, SETPG_NEXTFG: noted for the next spawn (sig_born). A group set after the spawn comes too late for what the
 * child has started by then: a subshell's program stayed in the shell's group, so in the background */
static long pg_join(struct proc *p, int pg)
{
    if (pg != p->pid) {
        int ok = 0;
        for (int i = 1; i < nproc; i++)
            if (procs[i].state != P_FREE && procs[i].pgid == pg) {   /* a zombie member keeps it */
                if (may_signal(&procs[i]))
                    return -EPERM;
                ok = 1;
            }
        if (!ok)
            return -EPERM;
    }
    p->pgid = pg;
    return 0;
}
long sig_setpgid(int pid, int pg)
{
    struct proc *p = pid ? proc_by_pid(pid) : current;
    int next = pid == SETPG_NEXT || pid == SETPG_NEXTFG;
    if (!next && (!p || (p != current && p->ppid != current->pid)))
        return -ESRCH;
    if (pg < 0)
        return -EINVAL;
    if (!next)
        return pg_join(p, pg ? pg : p->pid);
    current->nextpg = pg ? pg : -1;
    current->nextfg = pid == SETPG_NEXTFG;
    return 0;
}
void sig_born(struct proc *p, struct proc *parent)
{
    int pg = parent->nextpg;
    if (pg && !pg_join(p, pg < 0 ? p->pid : pg) && parent->nextfg && p->ctty == parent->ctty)
        tty_setfg(p->ctty, p->pgid, 1);
}

/* The last step before a return to user mode, on both paths: the end of a system call (nr: its number) and the level-2
 * interrupt when it cut into user code (nr 0). Rule 3: a kill is acted on first, then a stop, then one handler: the
 * frame goes on the user stack and the process continues at its entry. More pending ones follow at the end of the
 * entry's SYS_sigreturn (nested, each masked as its sa_mask says). rb: d0-d7, a0-a6, then the CPU's format-0 frame
 * (SR word, PC long), which is edited in place: the kernel never writes a format word. */
void sig_deliver(u32 *rb, u32 nr)
{
    struct proc *c = current;
    if (c->pid == 0)
        return;
    if (c->upsp && c->killed)
        up_leave(c->upsp);              /* (killed inside a guest's interrupt: the server call it cut is waited for) */
    if (proc_kill_now())
        proc_exit(kill_status(c));
    if (c->stop_req && !c->wait_msg) {
        schedule();                     /* a stop asked by the process itself, or at a tick: it stops now */
        if (proc_kill_now())
            proc_exit(kill_status(c));
    }
    u32 due = SIG_DUE(c);
    if (!due || c->killed || c->exiting) {
        c->sig_intr = 0;
        return;
    }
    int sig = 1;
    while (!(due & SIGBIT(sig)))
        sig++;
    u32 b = SIGBIT(sig);
    c->sig_pend &= ~b;
    u8 *fr = (u8 *)(rb + 15);
    u32 pc = *(u32 *)(fr + 2);
    if (c->sig_intr && nr && (c->sig_rest & b)) {   /* SA_RESTART: trap #0 again (2 bytes), d0 = the call */
        pc -= 2;
        rb[0] = nr;
    }
    c->sig_intr = 0;
    u32 usp = get_usp(), f = (usp - sizeof(struct sigframe)) & ~3u;
    int ok = f < usp && user_ok_wr(c, f, sizeof(struct sigframe));
    if (ok && c->ustk && f >= c->ustk && f <= c->stop)
        ok = f >= c->ustk + SIG_STACK_ROOM;     /* rule 5: 512 bytes above the guard left for the handler */
    if (!ok) {
        kprintf("\n[kernel] pid %d (%s): stack overflow in a signal: killed\n", c->pid, c->name);
        c->killed = 2;
        proc_exit(139);
    }
    struct sigframe *sf = (struct sigframe *)f;
    sf->size = SIGFRAME_FIRST;
    memcpy(sf->regs, rb, 60);
    sf->regs[15] = usp;
    sf->pc = pc;
    sf->ccr = *(u16 *)fr & 0x1F;
    sf->sig = (u32)sig;
    sf->blocked = c->sig_block;
    c->sig_block = (c->sig_block | b | (c->sig_mask ? c->sig_mask[sig] : 0)) & ~SIG_UNCATCHABLE;
    set_usp(f);
    rb[1] = ticks;                      /* d1: the tick (ZINE's clock without a call, D57 22.15) */
    rb[0] = (u32)sig;                   /* d0: the signal, a0: the frame (passed back to sigreturn), a5: D13's base */
    rb[8] = f;
    rb[13] = c->a5;
    *(u32 *)(fr + 2) = c->sig_entry;
}

/* a guest's handler has ended: guest_urgent's level goes back, unless the next interrupt came while it ran: that one is
 * handled first (at the level the handler had: guest_slice may have taken it) */
static void guest_done(struct proc *c)
{
    if (c->g4 && !(SIG_DUE(c) & SIG_URGENT))
        prio_recalc(c);
}

/* SYS_sigreturn: back from a handler. Rule 5 and section 5: the frame must lie in the process's memory before a word
 * of it is read; the PC must be even; only the condition codes come from the frame (the status register's upper byte
 * is always 0: user mode, interrupts on); the blocked mask never holds SIGKILL or SIGSTOP. A bad frame kills the
 * process (139). Returns the frame's d0 (the system call's result store would otherwise overwrite it). */
long sig_return(u32 *rb, u32 f)
{
    struct proc *c = current;
    if (c->upsp && f == c->upf)
        up_leave(c->upsp);              /* sig_upcall's */
    const struct sigframe *sf = (const struct sigframe *)f;
    if ((f & 1) || !user_ok_rd(c, f, SIGFRAME_FIRST) || sf->size < SIGFRAME_FIRST || !user_ok_rd(c, f, sf->size) ||
        (sf->pc & 1)) {
        kprintf("\n[kernel] pid %d (%s): bad signal frame at %p: killed\n", c->pid, c->name, f);
        c->killed = 2;
        proc_exit(139);
    }
    u8 *fr = (u8 *)(rb + 15);
    memcpy(rb, sf->regs, 60);
    set_usp(sf->regs[15]);
    *(u16 *)fr = (u16)((*(u16 *)fr & 0xC000) | (sf->ccr & 0x1F));    /* the trace bits stay (a debugger's, D54 6) */
    *(u32 *)(fr + 2) = sf->pc;
    c->sig_block = sf->blocked & ~SIG_UNCATCHABLE & ~1u;
    sig_unblocked(c);
    guest_done(c);
    return (long)sf->regs[0];
}

/* D57 22: the guest waits for a server's answer and its timer (or alarm) signal is due: the handler runs now, called
 * from inside the wait (ipc_wait) on the user stack, its system calls and interrupts above this place on the kernel
 * stack, every other signal held off; its sigreturn (or a kill, or its end by a fault: proc_exit) comes back here. As
 * an interrupt runs on AmigaOS while a task waits for a device. -> 1 it ran, 0 it must wait for the answer (a service is being
 * loaded, or a stack has no room: 2 KB of the kernel's for what a trap and an interrupt from user mode take) */
#pragma GCC push_options
#pragma GCC optimize("Os")
int sig_upcall(void)
{
    struct proc *c = current;
    u32 usp = get_usp(), f = (usp - sizeof(struct sigframe)) & ~3u, bl = c->sig_block;
    int sig = SIG_DUE(c) & SIGBIT(SIGALRM) ? SIGALRM : SIGVTALRM;
    if (c->killed || c->exiting || c->upsp || c->svc_depth || !c->sig_entry ||
        (u32)__builtin_frame_address(0) - c->kstk < 2048 || f >= usp || !user_ok_wr(c, f, sizeof(struct sigframe)) ||
        (c->ustk && f >= c->ustk && f <= c->stop && f < c->ustk + SIG_STACK_ROOM))
        return 0;
    struct sigframe *sf = (struct sigframe *)f;
    memset(sf, 0, sizeof *sf);
    sf->size = SIGFRAME_FIRST;
    sf->sig = (u32)sig;
    c->sig_pend &= ~SIGBIT(sig);
    c->sig_block = ~SIG_UNCATCHABLE & ~1u;
    c->upf = f;
    set_usp(f);
    up_enter(c->sig_entry, f, c->a5, &c->upsp);
    c->upsp = 0;
    set_usp(usp);
    c->sig_block = bl;
    sig_unblocked(c);
    guest_done(c);
    return 1;
}

/* a guest's sleep in a server call: its due handler runs instead (looked for and slept with interrupts off: a timer's
 * interrupt is never missed) */
void guest_wait(void)
{
    u16 s = irq_save();
    if (SIG_DUE(current) & SIG_URGENT) {
        irq_restore(s);
        if (sig_upcall()) {
            guest_calmed(current);
            return;
        }
        irq_save();
    }
    current->state = P_MSG;
    schedule();
    irq_restore(s);
}
#pragma GCC pop_options

/* D57 K2 (docs/d57-zine-guest.md 12.3): a guest's illegal, privileged, line-A or line-F instruction, a division by zero, CHK
 * or TRAPV (whose PC is the next instruction's) as SIGILL, when
 * it catches SIGILL and does not block it (a fault inside its own handler is killed by the caller as before). Not
 * sig_deliver: that one takes the lowest pending signal. The frame is struct sigframe and the vector after it (size
 * SIGFRAME_GUEST), on the user stack as sig_deliver puts one; the PC is the faulting instruction's, so the handler can
 * emulate it, edit the saved registers and the PC, and sigreturn. */
#pragma GCC push_options
#pragma GCC optimize("Os")              /* cold */
/* what an access error's frame f (its format fmt: a 68040's 7, a 68060's 4, a 68030's $A or $B) says: ACC_*, its address in *a (a 68030's
 * instruction fetch: the PC) */
int mmu_access(const u8 *f, u32 fmt, u32 *a)
{
    u32 st = *(const u32 *)(f + 0x0C);
    if (fmt == 7) {                     /* SSW: TM, LK, RW */
        *a = *(const u32 *)(f + 0x14);
        st >>= 16;
        return (st & 7) == 2 ? ACC_CODE : st & 0x200 ? ACC_LOCK : st & 0x100 ? ACC_RD : ACC_WR;
    }
    if (fmt == 4) {                     /* FSLW: IO, RW (3: read-modify-write) */
        *a = *(const u32 *)(f + 0x08);
        return st & 0x8000 ? ACC_CODE : (int)((st >> 23) & 3);
    }
    if ((fmt & 14) != 10)
        return -1;
    st = *(const u16 *)(f + 0x0A);      /* SSW: DF, RM, RW */
    *a = *(const u32 *)(f + (st & 0x100 ? 0x10 : 2));
    return !(st & 0x100) ? ACC_CODE : st & 0x80 ? ACC_LOCK : st & 0x40 ? ACC_RD : ACC_WR;
}

/* D57 22.14: a guest's access that memory protection stopped and that does no harm. A write to DMACON,
 * INTENA or INTREQ (old programs' own Disable and Enable, 23.19), a sprite's registers or a colour (what AmigaOS programs
 * do in passing: no sprites while they measure, a colour of their own), or to an A3000's chips (a look whether a value
 * stays):
 * 1 done, the write is dropped; 2: the CPU would run the instruction again, so the guest's handler steps over it. A
 * read of memory that is not its own (SysInfo times chip RAM; a stray pointer): 1, a page of nothing is there now and the read
 * runs again.
 * 0: a fault as before (the other chip registers need the whole machine). fr: the CPU's frame.
 * The blitter's registers (GUEST_BLIT, 23.21): the write is noted for the guest; 3: it has to act on it now. A 68030 stands inside
 * the instruction, which only its RTE can end: there the trace bit brings the guest back here behind it. */
static int gblit_note(struct gblits *g, u32 a, u32 d, u32 n)
{
    if (a - 0xDFF040u >= 0x40)
        return 0;
    g->w[g->n].a = a | n << 24;
    g->w[g->n++].d = d;
    a &= 0x7F;
    return g->n >= 28 || (a <= 0x58 && a + n > 0x58) || (a <= 0x5E && a + n > 0x5E);
}
/* D57 23.33: a guest's write of n bytes to Paula's registers (GUEST_CHIPS 2), done for it: a channel's as it is; of DMACON, INTREQ
 * and ADKCON only the sound's bits. Every other register is left alone */
static int is_paula(u32 a)
{
    a -= 0xDFF000u;
    return a - 0xA0 < 0x40 || a - 0x96 < 2 || a - 0x9C < 4;
}
void paula_put(u32 a, u32 d, u32 n)
{
    if (n == 1)
        d = (u8)d * 0x101;              /* (a byte is on both halves of the bus) */
    if (n != 4)
        d <<= 16;
    for (int k = n == 4; k >= 0; k--, a += 2, d <<= 16) {
        u32 r = a & 0x1FE, v = d >> 16, m = r == 0x96 ? 0x000F : r == 0x9C ? 0x0780 : r == 0x9E ? 0x00FF : 0xFFFF;
        if (is_paula(a) && (m == 0xFFFF || (v & m)))
            *(volatile u16 *)(a & ~1u) = (u16)(v & (m | 0x8000));
    }
}
#define NSTRAY 64
static int guest_access(struct proc *c, u8 *fr, u32 fmt)
{
    u32 fa;
    int k = mmu_access(fr, fmt, &fa), rd = k == ACC_RD;
    if (mmu_strict || (!rd && k != ACC_WR))
        return 0;
    struct gblits *g = c->gblit && user_ok_wr(c, c->gblit, sizeof *g) ? (struct gblits *)c->gblit : 0;
    if (g) {
        g->fa = fa;
        if (g->n >= 28)
            return 0;                   /* (not one that was ever filled here) */
    }
    int snd = !rd && c->gsnd && is_paula(fa);
    if (rd) {
        /* (chip RAM, 22.14, and $B80000, where a CD32 has its Akiko: programs look for one, 23.35; since 23.47 all but
         * the hardware's own addresses, NSTRAY pages: a pointer that is none does no harm on an Amiga) */
        int chip = fa - MMU_PG < 0x200000u - MMU_PG || fa - 0xB80000u < 0x10000;
        if ((!chip && (fa - MMU_PG >= 0xA00000u - MMU_PG && fa < 0x1000000u)) || (!chip && c->gstray >= NSTRAY) || !c->g0 ||
            mmu_grant(c, fa, 0, G_STUB))
            return 0;
        if (!chip && !c->gstray++)
            kprintf("\n[kernel] pid %d (%s) read %p, memory not its own: shown as empty\n", c->pid, c->name, fa);
    } else if (fa - 0xDFF096u >= 10 && fa - 0xDFF120u >= 0x0A0 && fa - 0xDE0000u >= 0x2000 &&
               fa - 0xDFF0A0u >= 0x40 && fa != 0xDFF032 && fa != 0xDFF034 && fa != 0xDFF102 && fa != 0xDFF1DC &&
               fa < 0xFFFFF000u && !snd && !(g && fa - 0xDFF040u < 0x40))
        /* ($DFF0A0: Paula's channels, silent; $DFF032, SERPER: a MIDI program's speed (the port is
         * serial.device's); $DFF034, POTGO: before a look at the right button; $DFF102, BPLCON1: a
         * packer's flicker while it unpacks a program, 23.28; $DFF1DC, BEAMCON0: a music player's PAL or NTSC;
         * the last 4 KB of all: a pointer or a library base of 0 less a few bytes: no Amiga has anything there, 29.4) */
        return 0;
    if (fmt == 4)
        return rd ? 1 : 2;
    if (fmt != 7) {                     /* the 68030 */
        if (!rd) {
            u16 *ssw = (u16 *)(fr + 0x0A);
            *ssw &= (u16)~0x0100;       /* with DF clear the CPU takes the write as done */
            u32 n = *ssw >> 4 & 3;      /* its size: 0 a long, 1 a byte, 2 a word */
            if (snd)
                paula_put(fa, *(u32 *)(fr + 0x18), n ? n : 4);
            else if (g && gblit_note(g, fa, *(u32 *)(fr + 0x18), n ? n : 4))
                *(u16 *)fr |= 0x8000;
        }
        return 1;
    }
    int movem = !rd && (fr[0x0C] & 0xF0);      /* (to be continued: the blitter's is done anew by the guest) */
    if (movem && !(g && (snd || fa - 0xDFF040u < 0x40)))
        return 0;
    int act = 0, r = rd ? 1 : 2;                 /* (no write-back: Emu68, its PC is the instruction's) */
    for (u32 i = 0x10; i >= 0x0E; i -= 2) {     /* write-backs 2 and 3, the older first: this write, and perhaps another one */
        u32 ws = *(u16 *)(fr + i), a = *(u32 *)(fr + i * 4 - 0x20), d = *(u32 *)(fr + i * 4 - 0x1C);
        if (!(ws & 0x80))
            continue;
        r = 1;
        u32 n = (0x0214u >> (ws >> 3 & 12)) & 7;        /* the size: 0 a long, 1 a byte, 2 a word */
        if ((a ^ (rd ? 0xDFF000u : fa)) < 0x2000) {
            if (!movem && c->gsnd && is_paula(a))
                paula_put(a, d, n);
            else
                act |= g && !movem && gblit_note(g, a, d, n);
            continue;                   /* (dropped) */
        }
        if (!user_ok_wr(c, a, n))
            return 0;
        memcpy((void *)a, (u8 *)&d + 4 - n, n);
    }
    if (movem)
        fr[0x0C] &= 0x0F;               /* (or the RTE into the handler would go on with it there) */
    return movem ? 2 : act ? 3 : r;
}

int guest_fault(u32 *rb, u32 vf)
{
    struct proc *c = current;
    u32 b = SIGBIT(SIGILL), vec = vf & 0xFFFF, fmt = vf >> 16;
    u8 *fr = (u8 *)(rb + 15);
    u32 pc = *(u32 *)(fr + 2);
    if (vec == 2) {
        int r = guest_access(c, fr, fmt);
        if (r < 2)
            return r;
    } else if (vec == 9 && c->gblit && !(c->dbgf & DBGF_TRACED)) {      /* behind a 68030's write (guest_access) */
        *(u16 *)fr &= 0x7FFF;
        if (!user_ok_rd(c, c->gblit, 4) || !*(u32 *)c->gblit)
            return 1;
        vec = 2;
    } else if ((vec - 4 > 4 && vec != 10 && vec != 11 && vec != 61 && vec - 32 >= 16) || (fmt != 0 && fmt != 2))
        return 0;
    if (vec == 4 && (c->dbgf & DBGF_TRACED) && user_ok_rd(c, pc, 2) && *(const u16 *)pc == 0x4AFC)
        return 0;                       /* zdb's breakpoint stays the debugger's */
    if (!(c->sig_catch & b) || (c->sig_block & b) || c->killed || c->exiting || !c->sig_entry)
        return 0;
    u32 usp = get_usp(), f = (usp - SIGFRAME_GUEST - 8) & ~3u;   /* (8 under usp stay free: a trap's frame, 23.19) */
    if (f >= usp || !user_ok_wr(c, f, SIGFRAME_GUEST))
        return 0;
    struct sigframe *sf = (struct sigframe *)f;
    sf->size = SIGFRAME_GUEST;
    memcpy(sf->regs, rb, 60);
    sf->regs[15] = usp;
    sf->pc = pc;
    sf->ccr = *(u16 *)fr & 0x1F;
    sf->sig = SIGILL;
    sf->blocked = c->sig_block;
    *(u32 *)(f + SIGFRAME_FIRST) = vec;
    c->sig_block = (c->sig_block | b | (c->sig_mask ? c->sig_mask[SIGILL] : 0)) & ~SIG_UNCATCHABLE;
    set_usp(f);
    rb[0] = SIGILL;
    rb[8] = f;
    rb[13] = c->a5;
    *(u32 *)(fr + 2) = c->sig_entry;
    return 1;
}
#pragma GCC pop_options
