/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's pretend interrupts (DESIGN D57, docs/d57-zine-guest.md 3.2, 22): exec's vertical blank servers
 * (AddIntServer), Cause, OpenResource with the two CIA resources and their timer interrupts. No interrupt is real: the
 * runtime calls the code when its time has come, by SIGALRM and at its switch points, with task switching held off.
 * Written from the RKRM (Hardware: interrupts, cia.resource's autodoc) and the NDK's names and numbers. */
#include "guest.h"
#include "../sndlib.h"

#define INTB_VERTB 5
#define VB_TICKS 2                      /* the vertical blank servers' step, in ticks of 10 ms (50 a second) */
#define LATE_MAX 10                     /* (a program that ran this long without a wait: the lost ones are not caught up) */
extern void gs_AddICRVector(void), gs_RemICRVector(void), gs_AbleICR(void), gs_SetICR(void);

static struct zlist vbl;                /* the servers, by priority */
static u32 vbnext;                      /* when they are due, in ticks */
static u8 *cia[2];                      /* ciaa.resource, ciab.resource: made when first opened */
static u8 *icr[2][5];                   /* the interrupt a program put on a bit (its struct Interrupt) */
static u32 tbper;                       /* CIA-A timer B's period as told to the kernel (1: the program's own timer runs) */
u8 gx_tblate;                           /* ... an interrupt of it that came while the program held them off */
static u32 held;                        /* (the log's: how many were held off) */
static u32 tbn, tbt, tblo, tbhi;        /* the log's: how many, when the last, the shortest and longest between two */
#define TB_50HZ 14188                   /* 709,379 / 50 */
#define CIAA(r) (*(volatile u8 *)(0xBFE001 + (r)))

/* the period the program wrote into timer B's latch, told to the kernel, which has the real timer: with memory
 * protection these addresses are a page of the guest's own (kernel/proc.c guest_call), and what it wrote is there.
 * Without protection the program has set the timer itself */
static int tb_period(void)
{
    u32 p = 1;
    if (prot_full()) {
        p = ((u32)CIAA(0x700) << 8 | CIAA(0x600)) + 1;
        if (!(CIAA(0xF00) & 1) || p < 1000)     /* (not started yet; faster than 700 a second: refused) */
            p = TB_50HZ;
    }
    if (p == tbper)
        return 0;
    tbper = p;
    return sys3(103, GUEST_TIMER_OP, p, 0);
}
static u8 busy;                         /* inside one: never nested */

/* CIA-A's counter of the vertical blanks (0xBFE801, 901, A01), which programs time themselves by: in the guest's own page
 * nothing counts, so it is written there while the program has a vertical blank server or a timer (22.11) */
static void tod(u32 t)
{
    if (prot_full()) {
        t /= VB_TICKS;
        CIAA(0xA00) = (u8)(t >> 16), CIAA(0x900) = (u8)(t >> 8), CIAA(0x800) = (u8)t;
    }
}

/* the left mouse button in CIA-A's port ($BFE001, bit 6: 0 held), which games wait for in a loop: from the events of
 * the program's own windows and screens, in the guest's own page (23.21). Let go: a tenth of a second later, so a short
 * click is seen by a loop that looks between two alarms */
#define HOLD 10
static u32 bup;                         /* the tick it is let go at, 0: it is up, or held */
static void button(u32 now)
{
    if (bup && (s32)(now - bup) >= 0)
        bup = 0, CIAA(0) |= 0x40;
}
void gx_button(int up)
{
    if (!prot_full())
        return;
    if (up)
        bup = (gx_now() + HOLD) | 1;
    else
        bup = 0, CIAA(0) &= 0xBF;
}

static const char *const cname[2] = { "ciaa.resource", "ciab.resource" };

/* a struct Interrupt's code as exec calls it: a1 is_Data, a0 the chips, a6 ExecBase; no task switch meanwhile */
static void call(u8 *is)
{
    P8(G.exec, ZO_ExecBase_IDNestCnt)++;
    gx_libcall(P32(is, 18), (u32)G.exec, 0, 0xDFF000, 0, P32(is, 14));
    P8(G.exec, ZO_ExecBase_IDNestCnt)--;
}

static void tb_int(void)
{
    u32 e = sys_hrtime(), d = e - tbt;
    if (tbn++) {
        tblo = d < tblo ? d : tblo;
        tbhi = d > tbhi ? d : tbhi;
    }
    tbt = e;
    call(icr[0][1]);
    if (icr[0][1])
        tb_period();                    /* (the program may have changed the tempo) */
}

/* what is due now, called; -> the ticks to the next, -1 none installed */
s32 gx_ints(u32 now)
{
    int v = vbl.head && vbl.head->succ;
    if ((!v && !gx_tblate && !gx_inputdev) || busy)
        return -1;
    busy = 1;
    s32 in = gx_inputdev ? gx_input_tick(now) : -1;
    if (gx_tblate) {
        gx_tblate = 0;
        if (icr[0][1])
            tb_int();
    }
    if (v && (s32)(now - vbnext) >= 0) {
        vbnext = (s32)(now - vbnext) > LATE_MAX ? now + VB_TICKS : vbnext + VB_TICKS;
        for (struct znode *n = vbl.head, *x; (x = n->succ); n = x)
            call((u8 *)n);
    }
    busy = 0;
    s32 a = v ? (s32)(vbnext - now) : -1;
    if (v && a < 0)
        a = 0;
    return a < 0 || (in >= 0 && in < a) ? in : a;
}
int gx_ints_hold(int d)
{
    int was = busy;
    busy = (u8)d;
    return was;
}

/* ---- on time: two signals (D16) cut the program, or the runtime, wherever it is, and the interrupts due run at once on
 * a stack of their own: SIGALRM (the vertical blank's servers) and SIGVTALRM, which is the CIA's timer itself (the
 * kernel's GUEST_TIMER). The kernel lets both in while the program waits for the display server's or the file server's
 * answer too (signal.c sig_upcall; such a handler may then ask the kernel for nothing but the time). The runtime's lists may be half changed then, so a
 * Signal, PutMsg or ReplyMsg from such an interrupt is kept and done at the runtime's next look (gx_deferred); Disable
 * holds it off */
#define ISTK 6144
#define NDEFER 32
u8 gx_async;
static u8 *istk;
static struct { u8 what; u8 *a; u32 b; } dq[NDEFER];
static volatile u8 dn;
static s32 anext;

void gx_defer(u32 what, u8 *a, u32 b)
{
    for (u32 i = 0; i < dn; i++)
        if (!what && !dq[i].what && dq[i].a == a) {     /* (one task's signals together) */
            dq[i].b |= b;
            return;
        }
    if (dn < NDEFER)
        dq[dn].what = (u8)what, dq[dn].a = a, dq[dn].b = b, dn++;
}
void gx_deferred(void)
{
    if (tbn > 90 && !gx_async && getenv("ZINE_GDEBUG")) {
        gx_say("CIA-A timer B: %u interrupts, period %u, %u to %u E-clocks between two, %u held off", tbn, tbper, tblo, tbhi, held);
        held = tbn = tbhi = 0, tblo = ~0u;
    }
    if (!dn || gx_async)
        return;
    u32 old, n;
    static u8 what[NDEFER];
    static u8 *a[NDEFER];
    static u32 b[NDEFER];
    sys_sigprocmask(SIG_BLOCK, 1u << SIGALRM | 1u << SIGVTALRM, &old);
    for (n = 0; n < dn; n++)
        what[n] = dq[n].what, a[n] = dq[n].a, b[n] = dq[n].b;
    dn = 0;
    sys_sigprocmask(SIG_SETMASK, old, 0);
    for (u32 i = 0; i < n; i++)
        if (what[i] == 0)
            gx_wake(a[i], b[i]);
        else if (what[i] == 1)
            c_PutMsg(a[i], (u8 *)b[i]);
        else
            c_ReplyMsg(a[i]);
}
static u32 anow;                        /* the tick the signal came with */
static void alarm_ints(void) { anext = gx_ints(anow); }
static void timer_int(void)
{
    busy = 1;
    tb_int();
    busy = 0;
}
/* a timer interrupt held off (Disable, another interrupt): at once when that ends (gs_Enable; below) */
void gx_late(void)
{
    if (busy || gx_async)
        return;
    anow = gx_now();
    gx_async = 1;
    gx_onstack(alarm_ints, istk + ISTK);
    gx_async = 0;
}
#define WATCH 25                        /* ticks between two pictures */
#define LOOK 10                         /* ... and two looks at the events */
/* what a program that calls nothing misses: the desktop's events (a click it waits for in CIA-A's port, 23.21), and what it
 * drew shown. Its own code was cut, so the runtime's lists are whole and messages go straight to their ports; no other
 * interrupt and no task switch meanwhile */
static void look(void)
{
    gx_async = 0, busy = 1;
    P8(G.exec, ZO_ExecBase_TDNestCnt)++;
    if ((s32)(gx_now() - gx_shown) >= WATCH)
        gx_flush_all();
    gx_pump();
    P8(G.exec, ZO_ExecBase_TDNestCnt)--;
    busy = 0, gx_async = 1;
}
/* (23.19) A program that waits in a loop of its own (for the mouse button in CIA-A's port, say) calls nothing, so nothing
 * would show what it drew. While gx_watching the alarm comes at least every LOOK ticks, and when it cuts the program's own code
 * and nothing was shown for that long, the changes are shown from there. Set at the first change, cleared when every task
 * waits: a program that waits as it should has at most one alarm a wait */
u8 gx_watching;
static u8 armed;                        /* an alarm is on its way */
static int clock_on(void);
void gx_watch(void)
{
    if (!clock_on())
        return;
    gx_watching = 1;
    if (!armed)
        armed = 1, sys_alarm(LOOK);
}
static int in_program(u32 pc)           /* in one of the program's own hunks: not in the runtime or a library of ZINE's */
{
    for (u32 s = G.seglist << 2; s; s = P32(s, 0) << 2)
        if (pc >= s && pc < s - 4 + P32(s - 4, 0))
            return 1;
    return 0;
}
static u32 vec0[6];                     /* page 0's vectors of levels 1 to 6 when the program began: an earlier one's may be left */
void gx_vecs(void)
{
    for (int i = 0; i < 6; i++)
        vec0[i] = *(volatile u32 *)(0x64u + 4u * (u32)i);
}
void gx_alarm(int timer, u32 now, u32 pc)
{
    if (gx_watching)                    /* its own interrupt handlers there: it waits for them for ever */
        for (int i = 0; i < 6; i++) {
            u32 h = *(volatile u32 *)(0x64u + 4u * (u32)i);
            if (h != vec0[i] && in_program(h))
                gx_need("its own interrupt handlers", h);
        }
    tod(anow = now);
    button(now);
    int ok = !busy && !gx_async && (s8)P8(G.exec, ZO_ExecBase_IDNestCnt) < 0;
    if (timer && !icr[0][1])
        return;
    if (!timer)
        armed = 0;
    anext = 1;                          /* (held off: a tick later again) */
    if (ok) {
        gx_async = 1;
        gx_onstack(timer ? timer_int : alarm_ints, istk + ISTK);
        if (gx_watching && !timer && in_program(pc))
            gx_onstack(look, istk + ISTK);
        gx_async = 0;
        if (gx_tblate)
            gx_late();
    } else if (timer)
        gx_tblate = 1, held++;
    if (gx_watching && !timer && (anext < 0 || anext > LOOK))
        anext = LOOK;
    if (timer ? !ok : anext >= 0)
        armed = 1, sys_alarm(anext < 1 ? 1 : (u32)anext);
}
static int clock_on(void)
{
    if (!istk) {
        if (!(istk = (u8 *)gx_alloc(ISTK, MEMF_PUBLIC | MEMF_CLEAR)))
            return 0;                           /* (then at the switch points only) */
        struct usigaction a = { sizeof a, 2, 1u << SIGALRM | 1u << SIGVTALRM, SA_RESTART, (u32)gx_sigentry };
        sys_sigaction(SIGALRM, &a);
        sys_sigaction(SIGVTALRM, &a);
    }
    return 1;
}

void gx_clock_go(void)
{
    if (clock_on())
        armed = 1, sys_alarm(1);
}
/* AddIntServer(intNumber d0, interrupt a1) (-168): the vertical blank's only; the others are said once, never called */
void g_AddIntServer(u32 num, u8 *is)
{
    static u8 said;
    if (!is)
        return;
    if (num != INTB_VERTB) {
        if (!said++)
            gx_say("an interrupt server on interrupt %u, which guest mode does not call (the vertical blank's only)", num);
        P32(is, 0) = P32(is, 4) = 0;
        return;
    }
    if (!vbl.head)
        zl_new(&vbl, 2);
    if (!vbl.head->succ)
        vbnext = gx_now() + VB_TICKS;
    busy = 1;                           /* (the alarm never sees the list half linked) */
    c_Enqueue(&vbl, (struct znode *)is);
    busy = 0;
    gx_clock_go();
}
void g_RemIntServer(u32 num, u8 *is)
{
    if (num == INTB_VERTB && is && P32(is, 0) && P32(is, 4)) {
        u8 was = busy;                  /* (a server may take itself off) */
        busy = 1;
        c_Remove((struct znode *)is);
        busy = was;
    }
}

/* Cause(interrupt a1) (-180): a software interrupt, run at once */
void g_Cause(u8 *is)
{
    if (is)
        call(is);
}

/* battclock.resource: ReadBattClock() (-12), the seconds since 1978 (Zenix's clock); ResetBattClock (-6) and
 * WriteBattClock (-18) do nothing: the machine's clock is not a program's to set */
u32 g_ReadBattClock(void)
{
    u32 tv[2];
    gx_systime(tv);
    return tv[0];
}
static u32 battclock(void)
{
    extern void gs_ReadBattClock(void), gs_lnop(void);
    static const u16 lvo[] = { 6, 12, 18 };
    static void (*const fn[])(void) = { gs_lnop, gs_ReadBattClock, gs_lnop };
    static u8 *b;
    if (!b)
        b = gx_base_new("battclock.resource", NT_RESOURCE, 3, 64, lvo, fn, 3);
    return (u32)b;
}

/* keymap.resource (devices/keymap.h): a Node and the List of the keymaps loaded. AmigaOS 3.2's ROM has "usa" and "usa1"
 * (Input asks for the second when nothing is set); both are the USA keymap here */
static u32 keymapres(void)
{
    static u8 *b;
    u32 km;
    if (!b && (km = gx_keymap()) && (b = (u8 *)gx_alloc(14 + 14 + 2 * 46, MEMF_PUBLIC | MEMF_CLEAR))) {
        static const char *const nm[] = { "usa", "usa1" };
        u8 *l = b + 14, *last = l;
        b[8] = NT_RESOURCE, *(u32 *)(b + 10) = (u32)"keymap.resource";
        for (int k = 0; k < 2; k++) {
            u8 *n = b + 28 + 46 * k;    /* struct KeyMapNode: a Node, the KeyMap */
            *(u32 *)last = (u32)n, *(u32 *)(n + 4) = (u32)last, *(u32 *)(n + 10) = (u32)nm[k];
            memcpy(n + 14, (const void *)km, 32);
            last = n;
        }
        *(u32 *)last = (u32)(l + 4), *(u32 *)(l + 8) = (u32)last;
    }
    return (u32)b;
}

/* OpenResource(resName a1, version d0) (-498) */
u32 g_OpenResource(const char *name)
{
    for (int i = 0; name && i < 2; i++) {
        if (strcmp(name, cname[i]))
            continue;
        if (!cia[i]) {
            static const u16 lvo[] = { 6, 12, 18, 24 };
            static void (*const fn[])(void) = { gs_AddICRVector, gs_RemICRVector, gs_AbleICR, gs_SetICR };
            cia[i] = gx_base_new(cname[i], NT_RESOURCE, 4, 64, lvo, fn, 4);
        }
        return (u32)cia[i];
    }
    return !name ? 0 : !strcmp(name, "battclock.resource") ? battclock() : !strcmp(name, "keymap.resource") ? keymapres() : 0;
}

/* AddICRVector(iCRBit d0, interrupt a1) (-6): 0, or the interrupt that has the bit. Only CIA-A's timer B can be had: the
 * other timers are Zenix's clocks (kernel/main.c), and are answered as taken */
static u8 taken[22];
u32 g_AddICRVector(u8 *res, u32 bit, u8 *is)
{
    if (res != cia[0] || bit != 1 || !is)
        return (u32)taken;
    if (icr[0][1])
        return (u32)icr[0][1];
    if (!clock_on())
        return (u32)taken;
    icr[0][1] = is;
    tbper = tbn = tbhi = 0;
    tblo = ~0u;
    if (tb_period() < 0) {              /* (another guest has the timer) */
        icr[0][1] = 0;
        return (u32)taken;
    }
    return 0;
}
void g_RemICRVector(u8 *res, u32 bit, u8 *is)
{
    if (res == cia[0] && bit == 1 && icr[0][1] == is) {
        icr[0][1] = 0;
        sys3(103, GUEST_TIMER_OP, 0, 0);
    }
}
u32 g_AbleICR(void) { return icr[0][1] ? 2 : 0; }
u32 g_SetICR(void) { return 0; }

/* ---- audio.device (22): the channels, no sound of its own. A program that opens it with a channel map has Paula's four
 * channels from Zenix's sound server (a frames stream that is never given a frame, so the server leaves the chip alone)
 * and writes Paula's registers itself, as players do. The device's own playing (CMD_WRITE) is not here yet. */
#define ADIOERR_ALLOCFAILED (-11)
u8 *gx_audio;
static int snd = -1;
static u16 aopen;
s32 gx_audio_open(u8 *io)
{
    if (!gx_audio) {
        extern void gs_ABeginIO(void), gs_lnop(void);
        static const u16 lvo[] = { 30, 36 };
        static void (*const fn[])(void) = { gs_ABeginIO, gs_lnop };
        gx_audio = gx_base_new("audio.device", NT_DEVICE, 6, 64, lvo, fn, 2);
    }
    const u8 *map = (const u8 *)P32(io, 34);
    u32 n = P32(io, 38);
    P32(io, 24) = 0;
    if (n && map) {
        if (snd >= 0)
            return ADIOERR_ALLOCFAILED;         /* (one opener has them all) */
        snd = snd_open(0, SNDF_FRAMES, 64, 0);
        if (snd < 0) {
            gx_say("audio.device: %s", snd_why(snd));
            return ADIOERR_ALLOCFAILED;
        }
        s32 e = sys3(103, GUEST_CHIPS_OP, 1, 0);
        if (e < 0) {
            gx_say("the sound chip is not for this program: %s", e == -EPERM ?
                   "with memory protection on, only root and the group zine may (and never with MMU=STRICT)" :
                   zstrerror(e));
            snd_close(snd);
            snd = -1;
            return ADIOERR_ALLOCFAILED;
        }
        P32(io, 24) = map[0] & 15;              /* io_Unit: the channels */
        P16(io, 32) = 1;                        /* ioa_AllocKey */
    }
    aopen++;
    P32(io, 20) = (u32)gx_audio;
    return 0;
}
void gx_audio_close(u8 *io)
{
    if (P32(io, 24) && snd >= 0) {
        sys3(103, GUEST_CHIPS_OP, 0, 0);
        snd_close(snd);                         /* (it turns the channels off) */
        snd = -1;
    }
    P32(io, 20) = 0;
    if (aopen)
        aopen--;
}
/* its BeginIO (-30): the channels' bookkeeping answers 0, playing is refused */
void g_AudioBeginIO(u8 *io)
{
    u32 c = P16(io, 28);
    P8(io, 31) = c == 9 || c == 10 || c == 32 || c == 1 || c == 5 || c == 8 ? 0 : (u8)-3;   /* ADCMD_FREE, SETPREC,
                                                 * ALLOCATE; CMD_RESET, CLEAR, FLUSH. IOERR_NOCMD */
    if (!(P8(io, 30) & 1))
        c_ReplyMsg(io);
}

/* OwnBlitter() (-456): the blit that runs has ended (DisownBlitter: nothing) */
void g_OwnBlitter(void)
{
    if (!prot_full())
        for (u32 t = sys_hrtime(); (*(volatile u16 *)0xDFF002 & 0x4000) && sys_hrtime() - t < 70000;)
            ;
}
