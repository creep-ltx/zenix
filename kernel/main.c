/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
void card_panic_begin(void);            /* D65 (card.c) */
#include "mmu.h"
#include "hw.h"
#include "hwinfo.h"
#include "diag.h"
#include "random.h"

static u32 vector_table[256] __attribute__((aligned(4)));
volatile u32 ticks;
volatile u32 par_acks;
struct wclock wclock;           /* the wall clock (clock.h): the battery clock at boot, date -s; counted by the tick */

void *memset(void *d, int c, unsigned long n)
{
    u8 *p = d;
    if (n >= 8 && !((u32)p & 3)) {
        u32 v = (u32)(u8)c * 0x01010101u, *pl = (u32 *)p;
        for (unsigned long k = n >> 2; k; k--)
            *pl++ = v;
        p = (u8 *)pl;
        n &= 3;
    }
    while (n--)
        *p++ = (u8)c;
    return d;
}

void *memcpy(void *d, const void *s, unsigned long n)
{
    u8 *p = d;
    const u8 *q = s;
    if (n >= 8) {
        while ((u32)p & 3) {            /* the destination aligned; the source may stay unaligned: the 68020-68060 */
            *p++ = *q++;                /* read a long at any address (OS-13: a pipe's ring against a user's buffer) */
            n--;
        }
        u32 *pl = (u32 *)p;
        const u32 *ql = (const u32 *)q;
        for (unsigned long k = n >> 2; k; k--)
            *pl++ = *ql++;
        p = (u8 *)pl;
        q = (const u8 *)ql;
        n &= 3;
    }
    while (n--)
        *p++ = *q++;
    return d;
}

/* gcc at -Os turns a counting loop over a string into a call to strlen (the program loader's), as it does memcpy */
unsigned long strlen(const char *s)
{
    const char *e = s;
    while (*e)
        e++;
    return (unsigned long)(e - s);
}

/* ---- boot stage colours (audit A11, kernel/diag.h) ---- */
u16 diag_colour = DIAG_ORANGE;          /* start.S set stage 5 before kmain */

void diag_stage(int n, u16 colour)
{
    if (colour) {
        diag_colour = colour;
        if (!gfx_up())                  /* once the Copper runs, it owns COLOR00 */
            COLOR00 = colour;
    }
#ifdef DIAG_STOP
    if (n == DIAG_STOP) {
        kprintf("diag: stopped at stage %d (DIAG_STOP test build)\n", n);
        serial_flush();
        for (;;)
            ;
    }
#endif
#ifdef DIAG_PANIC
    static volatile int panic_at = DIAG_PANIC;  /* opaque: with a constant, gcc drops everything after stage N as
                                                 * dead, and D45's check-init then misses mmu_disarm (the full audit) */
    if (n == panic_at) {
        kprintf("diag: test panic at stage %d (DIAG_PANIC test build)\n", n);
        panic("test panic (DIAG_PANIC)");
    }
#endif
    (void)n;
}

/* The start of every kernel stop: interrupts off, the reason kept for the next boot's "previous boot" lines (A12),
 * and the message to the screen too once the display is up (after the boot it only goes to the log). A fault while
 * the panic text is being printed (the terminal itself failing) leaves the screen alone from then on. */
static int panic_printing, panic_noscreen;

#pragma GCC push_options
#pragma GCC optimize("Os")              /* the stop (a panic) and, below, the boot: cold, size first (audit block 2) */
static void panic_begin(void)
{
    ints_off();
    guest_reset4();                     /* D57: no guest's ExecBase at address 4 for the reset that follows */
    serdev_drop();                      /* the panic text goes on the wire also while a program has /dev/ttyS0 (A10) */
    klog_set_reason(KLOG_END_PANIC);
    card_panic_begin();                 /* D65: a card shows the consoles' picture, its blitter reset (once; a panic
                                         * inside the driver leaves the card alone and draws nothing) */
    if (panic_printing) {
        klog_mirror_off();
        panic_noscreen = 1;
    } else if (gfx_present() && !panic_noscreen) {
        gfx_reclaim();                  /* D38: a display server had the screen: the kernel's, to show the panic */
        term_panic();                   /* D20: Topaz and no console rules before the text is drawn */
        klog_mirror_on();
    }
    panic_printing = 1;
}

void panic(const char *why)
{
    panic_begin();
    kprintf("\n*** kernel panic: %s\n", why);
    kprintf("*** stopped. Photo, then Ctrl-Amiga-Amiga: the next boot shows this again\n");
    panic_printing = 0;
    serial_flush();             /* TX ring won't drain with ints off */
#ifdef DIAG_TRIAL
    machine_reset();            /* test builds (tools/update-test.sh): the warm reset an owner would do */
#endif
    if (gfx_present() && !panic_noscreen)
        gfx_panic();            /* the background turns dark red, the text stays */
    else
        diag_halt(diag_colour); /* no display: the stage colour over red */
    for (;;)
        ;
}
#pragma GCC pop_options

/* any exception without its own handler; register block protocol as in
 * start.S. M0: report and stop. */
KCOLD void exc_c(u32 *rb)
{
    u8 *frame = (u8 *)rb + 60;
    u16 sr = *(u16 *)frame;
    u32 pc = *(u32 *)(frame + 2);
    u16 fv = *(u16 *)(frame + 6);
    u16 vec = (u16)((fv & 0xFFF) >> 2);
    u16 fmt = (u16)(fv >> 12);

    u32 faddr = (fmt == 0xA || fmt == 0xB) ? *(u32 *)(frame + 16) : fmt == 7 ? *(u32 *)(frame + 0x14) :
                fmt == 4 && vec == 2 ? *(u32 *)(frame + 8) : 0;    /* 030; 040 and 060 access errors (D41) */

    /* D54 section 8: the trace a step over a group 2 exception (TRAP #0, CHK, a division by zero) can raise in
     * supervisor mode, at the handler's first instruction: harmless, whoever runs */
    if (vec == 9 && (sr & 0x2000) && (pc == (u32)trap0_entry || pc == (u32)exc_common))
        return;
    if (!(sr & 0x2000) && current->pid != 0) {
        /* user-mode fault: kill just this process, free what it owned (an overflowed stack is the likely cause, and
         * then says so first) */
        int bad = stack_bad(current, (u32)rb, get_usp());
        /* D57 K2: a guest's privileged or missing instruction to its own handler (zdb keeps its breakpoints, the
         * ILLEGAL word, and the trace) */
        if (__builtin_expect(current->g4 != 0, 0) && !bad && guest_fault(rb, vec | (u32)fmt << 16))
            return;
        if (bad != STK_KERNEL && ((current->dbgf & DBGF_TRACED) || vec == 9) && dbg_exc_r(rb, vec, pc, faddr))
            return;                     /* D54: a step, a breakpoint (a fault is held first, then ends below); D68:
                                         * the part's, or a stray trace bit cleared (dbg.c) */
        if (bad && !current->killed)
            kprintf("\n[kernel] pid %d (%s) overflowed its %s stack\n", current->pid, current->name,
                    bad == STK_KERNEL ? "kernel" : "user");
        mmu_fault(frame, pc);           /* D41: memory protection says where it went first */
        fpu_fault(fv);                  /* D105 5.5: an FPU fault named, the FPU left as no one's */
        kprintf("\n[kernel] pid %d (%s) killed: vector %u pc=%p addr=%p", current->pid, current->name, vec, pc, faddr);
        if (current->csize && pc - current->code < current->csize)
            kprintf(" (code+%x)", pc - current->code);     /* D13: where in the program, wherever its code is */
        else if (current->xsize ? pc - current->xcode < current->xsize :
                 current->a5 && current->a5 != current->base && pc - current->base < current->span)
            kprintf(" (image+%x)", pc - (current->xsize ? current->xcode : current->base));   /* D72: a ZEXL program's
                                                 * own code (code+: its library); D129: a split program's code block */
        kprintf("\n");
        if (bad != STK_KERNEL)
            dbg_crash(current, rb);     /* D54 section 17: the registers and the frame chain */
        seg_crash(current, pc);         /* shared code: was it damaged? (before proc_exit drops the reference) */
        proc_exit(139);
    }
    panic_begin();                      /* this text, too, must reach the log and the screen before the stop */
    kprintf("\n*** exception in the kernel: vector %u sr=%x pc=%p", vec, sr, pc);
    if (faddr)
        kprintf(" fault-addr=%p", faddr);
    panic_printing = 0;
    panic("unhandled exception");
}

/* Audit 2026-12-24 DRV-02 (DESIGN D19 5.4's storm guard): level 2 is a shared, level-triggered line. A device the
 * kernel has no handler for that holds it (a Zorro board AmigaOS left interrupting, until its driver stops it) made
 * the level-2 handler run again the moment it returned, for ever: a machine that hangs at the boot. 64 level-2
 * interrupts in a row without a cause switch PORTS off until the next vertical blank, which switches it on again: the
 * line is looked at once a frame, everything else runs, and the kernel log says so (and when it is quiet again). The
 * tick shares PORTS, so the clock runs slow while it lasts. */
static u8 irq2_none;                    /* level-2 interrupts in a row that nothing explained */
static volatile u8 irq2_storm;          /* 1: PORTS on, watching for a quiet frame; 2: PORTS off until the next frame */
#ifdef DIAG_IRQSTORM                    /* a test build (tools/kern-test.sh storm): a program holds the line */
volatile u8 diag_storm;
#endif

void irq3_c(void)
{
    INTREQ = INTF_VERTB;
    if (__builtin_expect(irq2_storm, 0)) {
        if (irq2_storm == 2) {
            irq2_storm = 1;
            INTENA = INTF_SETCLR | INTF_PORTS;
        } else {
            irq2_storm = 0;             /* a frame without it: over (irq_other_report says so) */
            kwork_pending = 1;
        }
    }
    gfx_vblank();
}

void irq5_c(void)
{
    serial_rx_isr();
}

void irq_other_c(u32 fv);
/* level 1: Paula's transmit buffer empty (audit 2026-12-24 DRV-03: the send ring's drain); any other level-1 request
 * (none is enabled) as before: logged once, its level switched off */
void irq1_c(u32 fv)
{
    if (INTREQR & INTENAR & INTF_TBE)
        serial_tx_isr();
    else
        irq_other_c(fv);
}

/* Vectors 24-31 without a handler of their own (start.S irq_other_entry): a spurious interrupt (24), a level 1, 4 or
 * 6 request although none of their sources is enabled, or the NMI (31). A Paula level is switched off in INTENA so a
 * stuck source cannot keep interrupting (its INTREQ bits are left alone: the floppy and sound drivers poll them),
 * level 6 also reads CIA-B's ICR; then back to whatever ran, which is not touched. kwork logs each vector once (an
 * interrupt only takes note, audit B4). */
static volatile u8 irq_other_seen;      /* bit v - 24 */

KCOLD void irq_other_c(u32 fv)
{
    u32 vec = (fv & 0xFFF) >> 2;
    if (vec < 24 || vec > 31)
        return;
    if (vec == 25)
        INTENA = 0x0007;                /* TBE, DSKBLK, SOFT */
    else if (vec == 28)
        INTENA = 0x0780;                /* AUD0-3 */
    else if (vec == 30) {
        INTENA = 0x2000;                /* EXTER: CIA-B and the expansion bus's INT6 */
        (void)CIAB(CIA_ICR);
    }
    irq_other_seen |= (u8)(1u << (vec - 24));
    kwork_pending = 1;
}

static void irq_other_report(void)
{
    static u8 told, storm_told;
    if (irq2_storm && !storm_told) {
        storm_told = 1;
        kprintf("irq: level 2 is held by a device nobody handles: looked at once a frame, the clock runs slow\n");
    } else if (!irq2_storm && storm_told) {
        storm_told = 0;
        kprintf("irq: level 2 is quiet again\n");
    }
    u8 news = irq_other_seen & (u8)~told;
    if (!news)
        return;
    told |= news;
    for (u32 v = 24; v <= 31; v++)
        if (news & (1u << (v - 24)))
            kprintf("irq: unexpected %s (vector %u), ignored%s\n",
                    v == 24 ? "spurious interrupt" : v == 31 ? "NMI" : "interrupt", v,
                    (v == 25 || v == 28 || v == 30) ? "; its level is switched off" : "");
}

/* ---- deferred input work (audit B4/B5) ----
 * The keyboard and serial interrupts only queue raw codes and bytes (kbd.c, serial.c) and set kwork_pending; the
 * tick sets it for key repeat. kwork() does the real work - keymap, tty line discipline and echo, Ctrl-C/Ctrl-Z,
 * console switches, scrollback - in process context, with interrupts
 * enabled. It is called from four places only, each a point where no kernel code is half-way through anything:
 *   - the idle loop (pid 0, between schedule() calls),
 *   - the end of every system call (syscall_c, just before the return to user mode),
 *   - the level-2 interrupt (tick or keyboard) when it interrupted *user* mode: the kernel is never preempted, so
 *     then no kernel code is running at all; the mask is lowered to 0 first (it is "return to user mode" work),
 *   - between the 256-byte pieces of a long terminal write (tty_write), where the terminal is consistent and no
 *     check-then-block is pending, so a program printing a lot does not overflow the input rings.
 * An interrupt that cuts into kernel code (a system call, or kwork itself) never runs it, and `busy` keeps it from
 * being re-entered, so tty, terminal, heap and blitter state are only ever changed by one piece of code at a time.
 * This also closes the lost wakeup (B5): a reader that finds no line and then blocks (tty_read; init's proc_wait for a
 * console that wants a login) is kernel code with none of the four points between its check and its block, so kwork -
 * the producer of input and of console requests, with SYS_console's CON_INPUT (D24 6.3), which runs in another
 * process's system call and so cannot run there either - cannot run there; input that arrives meanwhile waits in the ring and
 * its wake-up (ev_wake, D16) comes after the reader blocked. A new call of kwork() must keep it that way. */
volatile int kwork_pending;

void kwork(void)
{
    static int busy;
    if (busy)
        return;
    busy = 1;
    while (kwork_pending) {
        kwork_pending = 0;              /* cleared before the work: input queued during it asks for another round */
        serial_work();
        kbd_work();
        rnd_work();                     /* the entropy samples into the pool (D19) */
        gcon_work();                    /* D38: the pointer's records, a release's deadline */
        audio_work();
        sock_work();
        irq_other_report();
    }
    busy = 0;
}

/* the level-2 interrupt (start.S saves every register: rb is d0-d7, a0-a6, then the CPU's frame, its SR first). When
 * it cut into user code it ends like a system call (D16 section 5): sig_deliver acts on a kill, a stop and a handler
 * on every way back to user mode, so an alarm ends a CPU-bound program and a handler can run in one */
void irq2_c(u32 *rb)
{
    u32 sr = *(u16 *)(rb + 15);
    u8 icr = CIAA(CIA_ICR);             /* read acknowledges the CIA */
    INTREQ = INTF_PORTS;
    if ((icr & 0x1F) || ide_stray_irq())        /* not the CIA: Gayle's IDE latch (it shares level 2) */
        irq2_none = 0;
    else if (++irq2_none >= 64 && (INTENAR & INTF_VERTB)) {     /* DRV-02: nobody's, again and again: off until the
                                         * next frame (only where the vertical blank's interrupt is there to switch
                                         * it on again: not on a machine without a display) */
        irq2_none = 0;
        if (!irq2_storm)
            kwork_pending = 1;
        INTENA = INTF_PORTS;            /* off first, marked after: a vertical blank that comes between the two finds
                                         * the old mark and at worst calls it quiet; the mark below then stands, and
                                         * the next one switches PORTS on (marked first, it switched PORTS on here
                                         * and this line switched it off for good) */
        irq2_storm = 2;
    }
#ifdef DIAG_IRQSTORM
    if (diag_storm)
        INTREQ = INTF_SETCLR | INTF_PORTS;      /* the line held: the request is there again at once */
#endif
    if (icr & 8)
        kbd_isr();                      /* only queues the code */
    if (icr & 0x10)
        par_acks++;                     /* the parallel port's ACK (D39): only counted; the plipbox driver reads it */
    if (icr & 2)
        gtimer_isr();                   /* D57 22: a guest's own timer */
    if (icr & 1) {
        ticks++;
        current->cpu++;                 /* D72: whoever runs at the tick (pid 0: the idle count) */
        wclock_tick(&wclock);
        kbd_tick();
        audio_tick();
        input_tick();
        fd_tick();
        rnd_tick();
        if (ntimer && (s32)(ticks - wake_min) >= 0)
            need_resched = 1;           /* a sleeper or an alarm is due: schedule() (or the next return to user mode) */
    }
    if (!(sr & 0x2000)) {               /* we interrupted user mode: no kernel code is running */
        if (current->pid != 0 && !current->killed) {
            u32 usp = get_usp();        /* the stack guard, every tick: the quick check, then the full one */
            int bad = stack_user_suspect(current, usp) ? stack_bad(current, (u32)__builtin_frame_address(0), usp) : 0;
            if (bad) {
                stack_fail(current, bad);
                irq_restore(0x2000);
                schedule();             /* it dies there (or when it next runs) */
                goto user;
            }
        }
        if (kwork_pending) {
            irq_restore(0x2000);        /* interrupts on: this is return-to-user work, not interrupt work */
            kwork();
            if (current->killed || current->stop_req) {
                schedule();             /* Ctrl-C / Ctrl-Z of the running program: it ends or stops now */
                goto user;
            }
        }
    }
    if (icr & 1)
        sock_tick();                    /* the network watchdog (audit O9): counts, and at worst kills the server */
    sched_tick((u16)sr, icr & 1);       /* the tick counts the slice in any mode; a switch only when user code was cut */
    if (sr & 0x2000)
        return;
user:
    if (SIG_WORK(current)) {
        irq_restore(0x2000);
        sig_deliver(rb, 0);
    }
}

/* The E-clock (crystal / 40) of this machine: 709379 Hz on PAL, 715909 on NTSC, from the Agnus/Alice id's NTSC bit
 * (VPOSR bit 12: OCS $10, ECS $30, AGA $32/$33 are NTSC chips). It drives the 100 Hz tick (latch below) and is what
 * hr_time() counts. */
u32 eclock_hz = ECLOCK_PAL;
static u32 tick_latch;                  /* CIA-A timer A's latch: a tick is that + 1 E-clock counts */
/* D96: the E-clock counts since the last tick, from the tick's own timer (it counts down from the latch). Audit
 * 2026-12-24 K-12: every tick read the free-running counter for this (seven CIA reads, each waiting for the E-clock)
 * whether anyone asked or not. Called with interrupts on: a tick that falls due here is taken before the caller's
 * check of the tick count (syscall.c), which then asks again */
u32 tick_since(void)
{
    u8 h, l;
    do {
        h = CIAA(CIA_TAHI);
        l = CIAA(CIA_TALO);
    } while (h != CIAA(CIA_TAHI));
    u32 v = (u32)h << 8 | l;
    return v <= tick_latch ? tick_latch - v : 0;
}

/* Time in E-clock ticks (eclock_hz: 709379 Hz on PAL, 715909 on NTSC), the CIA's own clock, read from hardware only: CIA-B
 * timer A counts E-clock pulses down from 0xFFFF, timer B counts timer A's underflows (CRB INMODE 10), so the two
 * are one free-running 32-bit counter (wraps after about 1.7 hours). It does not depend on the tick interrupt
 * being taken, so it never reads early (the old form, ticks * 7095 + timer A's position, read about 10 ms low
 * in the moment between timer A wrapping and the tick interrupt running - always the case inside irq2 itself).
 * Timer B only moves when timer A wraps (every 92 ms), so re-reading it after timer A catches that moment. */
u32 hr_time(void)
{
    u32 bhi, blo, ahi, alo, ahi2, bhi2, blo2;
    do {
        bhi = CIAB(CIA_TBHI);
        blo = CIAB(CIA_TBLO);
        ahi = CIAB(CIA_TAHI);
        alo = CIAB(CIA_TALO);
        ahi2 = CIAB(CIA_TAHI);          /* alo belongs to ahi only if the high byte did not move around it */
        bhi2 = CIAB(CIA_TBHI);
        blo2 = CIAB(CIA_TBLO);
    } while (ahi != ahi2 || bhi != bhi2 || blo != blo2);
    return ~(((bhi << 8 | blo) << 16) | (ahi << 8 | alo));
}

/* the loop every idle moment returns to (the scheduler's): -O2, apart from kmain's -Os boot code */
static __attribute__((noreturn, noinline)) void idle_loop(void)
{
    mem_boot_release();         /* D45: kmain is done (it called us and is never returned to): its span to the pool */
    for (;;) {
        proc_reap_orphans();
        if (__builtin_expect(rtc_pending, 0))
            rtc_check();        /* DRV-09: the boot's clock, seen to tick? */
        kwork();                /* queued input first: it may wake a reader */
        schedule();             /* run anything ready; returns when idle */
        serial_tx_drain();
        u16 s = irq_save();     /* checked with interrupts masked: STOP enables them and waits in one instruction,
                                 * so input queued after the check still ends the wait at once */
        if (!kwork_pending && !need_resched && !serial_tx_pending())
            cpu_idle();         /* (need_resched: an interrupt after schedule() woke a process: it waited for the next
                                 * interrupt, up to a tick) */
        irq_restore(s);
    }
}

#pragma GCC push_options
#pragma GCC optimize("Os")              /* the boot (vectors_init to kmain): run once, size first (audit block 2) */
KINIT static void vectors_init(void)
{
    for (int i = 0; i < 256; i++)
        vector_table[i] = (u32)exc_common;
    for (int i = 24; i <= 31; i++)
        vector_table[i] = (u32)irq_other_entry;     /* spurious, levels 1-7: logged once and returned from */
    vector_table[25] = (u32)irq1_entry;     /* level 1: serial transmit (DRV-03) */
    vector_table[26] = (u32)irq2_entry;     /* level 2: CIA-A tick */
    vector_table[27] = (u32)irq3_entry;     /* level 3: vertical blank */
    vector_table[29] = (u32)irq5_entry;     /* level 5: serial receive */
    vector_table[32] = (u32)trap0_entry;    /* TRAP #0: system calls */
    set_vbr(vector_table);
}

/* CIA-B timers A and B chained as the free-running E-clock counter behind hr_time(): started early in kmain, because
 * gfx_init times its frame measurement with it */
KINIT static void eclock_init(void)
{
    eclock_hz = (VPOSR & 0x1000) ? ECLOCK_NTSC : ECLOCK_PAL;
    CIAB(CIA_CRA) = 0x00;
    CIAB(CIA_CRB) = 0x00;
    CIAB(CIA_ICR) = 0x7F;               /* no CIA-B interrupts */
    (void)CIAB(CIA_ICR);
    CIAB(CIA_TALO) = 0xFF;
    CIAB(CIA_TAHI) = 0xFF;
    CIAB(CIA_TBLO) = 0xFF;
    CIAB(CIA_TBHI) = 0xFF;
    CIAB(CIA_CRB) = 0x51;               /* timer B: count timer A underflows, continuous, force load, start */
    CIAB(CIA_CRA) = 0x11;               /* timer A: E-clock, continuous, force load, start */
}

/* the 100 Hz tick: CIA-A timer A. Its period is latch + 1 E-clock counts: the latch nearest to eclock_hz / 100 */
KINIT static void timer_init(void)
{
    u32 latch = (eclock_hz + 50) / 100 - 1;     /* 7093 PAL (99.997 Hz), 7158 NTSC (100.001 Hz) */
    kprintf("clock: E-clock %u Hz (%s), tick latch %u\n", eclock_hz, eclock_hz == ECLOCK_NTSC ? "NTSC" : "PAL", latch);
    CIAA(CIA_CRA) = 0x00;
    CIAA(CIA_ICR) = 0x7F;
    (void)CIAA(CIA_ICR);
    tick_latch = latch;
    wclock.period = latch + 1;          /* DRV-10: the wall clock counts E-clock time, not "100 ticks" */
    wclock.hz = eclock_hz;
    CIAA(CIA_TALO) = (u8)(latch & 0xFF);
    CIAA(CIA_TAHI) = (u8)(latch >> 8);
    CIAA(CIA_ICR) = 0x89;               /* timer A and the serial port (the keyboard: its byte is taken at once, not
                                         * at the next tick - hand-off item K5) */
    INTREQ = INTF_PORTS;
    INTENA = INTF_SETCLR | INTF_INTEN | INTF_PORTS | INTF_RBF | INTF_TBE;
    CIAA(CIA_CRA) = 0x11;               /* start, continuous */
    kbd_init();                         /* one handshake: the keyboard may still wait for one (K2) */
}

KINIT static void mem_selftest(void)
{
    u32 c0, f0, c1, f1;
    mem_stats(&c0, &f0);
    kprintf("mem: %u KB chip, %u KB fast free\n", c0 / 1024, f0 / 1024);
    void *a = mem_alloc(100, 0, 1), *b = mem_alloc(40000, 0, 1);
    void *c = mem_alloc(5000, MEM_CHIP, 2), *d = mem_alloc(300, 0, 1);
    if (!a || !b || !c || !d)
        panic("mem selftest: alloc failed");
    if ((u32)c >= 0x200000 || (f0 && (u32)a < 0x200000))
        panic("mem selftest: wrong pool");
    mem_free(b);
    mem_free(a);
    u32 got = mem_free_owner(1);        /* d only */
    mem_free(c);
    mem_stats(&c1, &f1);
    if (got < 300 || c1 != c0 || f1 != f0)
        panic("mem selftest: memory not fully returned");
    kprintf("mem: self-test ok (alloc, free, merge, owner free)\n");
}

KINIT static const char *cpu_name(u16 attn)
{
    if (attn & 0x80)  return "68060";
    if (attn & 0x08)  return "68040";
    if (attn & 0x04)  return "68030";
    if (attn & 0x02)  return "68020";
    return "68000/68010";
}

struct bootinfo kboot;
struct hwinfo khw;

KINIT void kmain(struct bootinfo *low)
{
    memcpy(&kboot, low, sizeof kboot);          /* D60 6.3: the kernel's copies, before anything reads them */
    memcpy(&khw, (const void *)HWINFO_ADDR, sizeof khw);
    struct bootinfo *bi = &kboot;
#ifdef DIAG_TICKS0
    ticks = DIAG_TICKS0;                /* test builds (tools/time-test.sh): the tick count starts near its wrap */
    wclock.secs = DIAG_TICKS0 / WCLOCK_HZ;      /* and the seconds since boot with it: a machine up that long (F9) */
    wclock.sub = DIAG_TICKS0 % WCLOCK_HZ;
#endif
    klog_init(bi);                      /* before anything prints: the previous boot's log is read from there */
    diag_stage(6, DIAG_GREEN);
    serial_init();
    kprintf("\nZenix - 68020+\n");     /* (memory protection: mmu.c's own line says on or off, and why) */
    kprintf("cpu: %s (attnflags %x)\n", cpu_name(bi->attn), bi->attn);
    kprintf("kernel: %u bytes at %p\n", bi->kernel_size, bi->kernel_pa);
    for (int i = 0; i < bi->nregions && i < 8; i++) {
        struct bootregion *r = &bi->r[i];
        kprintf("  ram %p..%p %s\n", r->lower, r->upper,
                (r->attrs & MEMF_FAST) ? "fast" :
                (r->attrs & MEMF_CHIP) ? "chip" : "?");
    }

    const struct hwinfo *hwi = HWINFO_K;
    if (hwi->magic != HWINFO_MAGIC)
        kprintf("pi: no hardware table (old bootblock)\n");
    else if (!(hwi->flags & HW_DT))
        kprintf("pi: not running under Emu68 (no device tree)\n");
    else {
        kprintf("pi: Emu68%s%s, peripherals at %p\n", (hwi->flags & HW_BCM2711) ? ", BCM2711 (Pi 4/CM4)" : "",
                (hwi->flags & HW_RANGEOPS) ? ", cache range opcodes" : "", hwi->soc_base);
        kprintf("pi: emmc %p mailbox %p gpio %p genet %p gic %p/%p\n", hwi->emmc, hwi->mailbox, hwi->gpio,
                hwi->genet, hwi->gic_dist, hwi->gic_cpu);
        if (hwi->genet_stop & (GSTOP_RX | GSTOP_TX | GSTOP_SLOW | GSTOP_NOTV5))   /* stage0's stop (D19 14, step 9) */
            kprintf("pi: genet: %s%s%s%s\n", (hwi->genet_stop & GSTOP_NOTV5) ? "not a GENET v5, left alone" :
                    "stopped the DMA a previous owner left running:", (hwi->genet_stop & GSTOP_RX) ? " receive" : "",
                    (hwi->genet_stop & GSTOP_TX) ? " send" : "", (hwi->genet_stop & GSTOP_SLOW) ? " (slow to stop)" : "");
    }

    if (hwi->magic == HWINFO_MAGIC)
        for (u32 i = 0; i < hwi->nboards && i < HW_MAXBOARDS; i++) {
            const struct hwboard *b = &hwi->board[i];
            kprintf("zorro: %u: manufacturer %x product %u at %p, %u KB%s%s\n", i, b->manufacturer, b->product,
                    b->addr, b->size / 1024, (b->type & 0x20) ? ", RAM" : "", (b->type & 0xC0) == 0x80 ? ", Zorro III" : "");
        }

    int font_ok = gfx_font_init(bi->font) == 0;     /* before mem_init: OS leftovers */
    diag_stage(7, DIAG_BROWN);
    vectors_init();
    mem_init(bi, bi->kernel_pa, *(u32 *)(bi->kernel_pa + 12));
    mem_selftest();
    proc_alloc(bi);                             /* the process table, sized by memory (mmu_setup sizes by it) */
    diag_stage(8, DIAG_PINK);
    cache_setup(bi);                            /* D37: the data cache on a real 68040/68060, the line says what */
    low->attn = bi->attn;                       /* (its AFF_68060 for ZINE's blob, which reads the low table) */
    mmu_setup(bi);                              /* D41: memory protection, when asked for and the MMU works */
    diag_stage(9, DIAG_WHITE);
    eclock_init();                              /* hr_time() from here on (gfx_init measures the frame with it) */
    rnd_init(bi);                               /* the entropy pool (D19): chip RAM is still as the cold start left it */
    if (font_ok && gfx_init() == 0) {
        klog_to_screen();                       /* the boot messages so far, then the rest as they come */
        kprintf("display: 640x%d, %d bitplane%s, %dx%d text, ROM Topaz 8\n", trows * 8, gfx_depth,
                gfx_depth > 1 ? "s" : "", COLS, trows);
    } else {
        diag_stage(0, DIAG_GREY);
        kprintf("display: not available (%s), serial only\n",
                font_ok ? "out of chip RAM" : "no ROM font");
    }
    klog_show_prev();                           /* how the previous boot ended (A12), on the screen if it is up */
    diag_stage(DIAG_DISPLAY_UP, 0);

    { u32 t = rtc_read(); if (t) { wclock_set(&wclock, t); wclock.trust = CLOCK_RTC; } }  /* interrupts are still off here */
    if (blk_init() && !bi->ram_size)
        panic("no disk and no ramdisk");
    proc_init();
    tty_init();
    /* only the starter is started here (D11): boot registers the disk and root filesystem servers (built into the
     * kernel, svc.c), and its first calls start them; then it starts /bin/init */
    extern const char boot_blob[], boot_blob_end[];
    char *bargv[] = { "boot", 0 };
    if (proc_spawn_image(boot_blob, (u32)(boot_blob_end - boot_blob), bargv, 1, 1, 1) < 0)
        panic("cannot start boot");

    input_init();
    /* the log stays mirrored on the screen until the root filesystem server opened its port (svc.c): the start-up
     * lines of diskd and the root server, and why they failed, are on the screen of a machine with no cable */
    diag_stage(DIAG_BOOTED, 0);
    timer_init();
    ints_on();
    idle_loop();
}
#pragma GCC pop_options

/* Overlapping copies (the console's grid on every scroll: three moves of 31 rows of 80 bytes). Both ends 4-aligned
 * (the distance then a multiple of 4): long words, a quarter of the bus accesses of a byte loop, which on a machine
 * without fast RAM is most of a scroll's time (D20 section 6's As built); otherwise bytes */
void *memmove(void *d, const void *s, unsigned long n)
{
    u8 *p = d;
    const u8 *q = s;
    int lw = n >= 8 && !(((u32)p | (u32)q) & 3);
    if (p < q) {
        if (lw) {
            u32 *pl = (u32 *)p;
            const u32 *ql = (const u32 *)q;
            for (unsigned long k = n >> 2; k; k--)
                *pl++ = *ql++;
            p = (u8 *)pl;
            q = (const u8 *)ql;
            n &= 3;
        }
        while (n--)
            *p++ = *q++;
    } else if (p != q) {
        p += n;
        q += n;
        if (lw) {
            for (unsigned long k = n & 3; k; k--)       /* the tail first: both ends have the same offset in a long */
                *--p = *--q;
            u32 *pl = (u32 *)p;
            const u32 *ql = (const u32 *)q;
            for (unsigned long k = n >> 2; k; k--)
                *--pl = *--ql;
            return d;
        }
        while (n--)
            *--p = *--q;
    }
    return d;
}
