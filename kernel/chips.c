/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D69 (docs/d69-checked-chips.md; D60 stage 7): the checked blitter and Copper. With memory protection on, the
 * display server holds no register page: it hands the kernel each blit (CON_BLIT), whose whole reach is checked
 * against its own chip RAM, and its Copper lists live in kernel-owned chip RAM ("arenas") it changes only through
 * CON_COPPER, which checks every instruction (section 5.3's rules). The Copper's part is in the memory protection span
 * (KMMU, D45 13), reached through mmu_ops->chips: a machine without an MMU gives it back at the boot and its display
 * server writes the chips itself, as before. The blits are resident: since DESIGN D139 (docs/d139-chips-for-programs.md)
 * every process may ask for one in its own chip RAM, on every machine. */
#include "kernel.h"
#include "hw.h"
#include "mmu.h"

#define CUST16(o) (*(volatile u16 *)(0xDFF000u + (o)))
#define CUST32(o) (*(volatile u32 *)(0xDFF000u + (o)))
#define BUSY 0x4000u                    /* DMACONR's BBUSY */

/* ---- the blitter (section 4): each checked record started by the kernel when the blitter is free ---- */

/* (mem.c's and gfx.c's hooks read them): a record may be running (the last one started), its reach and whose it is;
 * cbl_usr: it is an ordinary program's (syscall_c looks) */
u8 cbl_on, cbl_usr;
static u32 cbl_lo, cbl_hi;
static int cbl_pid;
static u32 bl_seq;                      /* the records started */
static u8 bl_stuck;

/* until the blitter is free: -> 0, or -ETIMEDOUT after 500 ms (said once), or with t (the wait's start, 0 at first) 1
 * when another process may be due: the caller lets it run and comes back. With interrupts masked if the caller had
 * them so; the E-clock read only every 64 looks (it costs as much as many of them) */
static int bfree(u32 *t)
{
    u32 t0 = t ? *t : 0, n = 0;
    while ((CUST16(0x002), CUST16(0x002) & BUSY)) {
        if (t && need_resched)
            return 1;
        if (!(++n & 63)) {
            if (!t0) {
                t0 = hr_time() | 1;
                if (t)
                    *t = t0;
            } else if ((s32)(hr_time() - t0) > (s32)(eclock_hz / 2)) {
                if (!bl_stuck++)
                    kprintf("display: the blitter did not finish in 500 ms (DMACONR %x)\n", (u32)CUST16(0x002));
                return -ETIMEDOUT;
            }
        }
    }
    cbl_on = cbl_usr = 0;
    return 0;
}

/* mem.c, gfx.c, proc_exit (resident): the block [lo, hi) is freed or handed to another process (or the kernel draws
 * itself) while the last blit started here may run: if it may touch it, it ends first, so a blit never writes into
 * (or reads from) memory that changed hands. May run with interrupts masked; bounded */
void cblit_freed(u32 lo, u32 hi)
{
    if (cbl_on && (hi == ~0u || (cbl_lo < hi && lo < cbl_hi)))
        bfree(0);
}

/* D139 3: the caller's own last blit ends first: at its end, and before every other system call of a program's, so
 * nothing it hands to the kernel or to a server (its arguments, a list of orders) changes under them, and what it sends
 * is whole */
void cblit_own(void)
{
    if (cbl_on && cbl_pid == current->pid)
        bfree(0);
}

#define NOK 4                           /* reach()'s last blocks (D69 9: a copy's source and target are two bitmaps) */
static int okpid;                       /* the process they are of */
static struct { int i; u32 b, e; } ok[NOK];      /* -1 its block or a region's index, its span (e 0: none) */
static u8 okn;

/* a channel's reach (section 4): with W words a line, H lines and the modulo M, a line's step is S = 2W + M; ascending
 * line r covers [P + rS, P + rS + 2W), descending (P the last word) [P - rS - 2W + 2, P - rS + 2): the ends of the first
 * and the last line bound it all. It must lie in one block of the caller's own memory (readable, or writable for D)
 * and in chip RAM -> 0 and the span in *lo, *hi, or -EINVAL, -EFAULT */
static int reach(u32 p, short mod, u32 w, u32 h, int desc, int wr, u32 *lo, u32 *hi)
{
    if ((p | (u32)(u16)mod) & 1)
        return -EINVAL;
    s32 s = (s32)(2 * w) + mod, last = (s32)(h - 1) * s;      /* (|last| < 1024 * 32,896: no overflow) */
    s32 a = desc ? 2 - (s32)(2 * w) : 0, b = desc ? 2 : (s32)(2 * w);
    if (desc)
        last = -last;
    a += last < 0 ? last : 0;
    b += last > 0 ? last : 0;
    if (a < 0 && p < (u32)-a)
        return -EFAULT;
    u32 x = p + (u32)a, n = (u32)(b - a);
    if (x + n < x)
        return -EFAULT;
    /* the blocks of the last checks (most blits go to and from the same few bitmaps): still the caller's, unchanged */
    const struct proc *c = current;
    int hit = 0;
    if (okpid != c->pid) {
        okpid = c->pid;
        for (int j = 0; j < NOK; j++)
            ok[j].e = 0;
    }
    for (int t = 0, j = okn; t < NOK && !hit; t++, j = (j + 1) % NOK) {    /* (the last found first) */
        int i = ok[j].i;
        hit = x >= ok[j].b && x + n <= ok[j].e &&
              (i < 0 ? c->base == ok[j].b && c->base + c->span == ok[j].e
                     : i < c->nreg && c->reg[i].base == ok[j].b && c->reg[i].base + c->reg[i].size == ok[j].e);
        if (hit)
            okn = (u8)j;
    }
    if (!hit) {
        if (!(wr ? user_ok_wr(c, x, n) : user_ok_rd(c, x, n)) || !chip_ok(x, n))
            return -EFAULT;
        for (int i = -1; i < c->nreg; i++) {            /* (remembered: the one block or region that holds it) */
            u32 lo = i < 0 ? c->base : c->reg[i].base, hi = i < 0 ? c->base + c->span : lo + c->reg[i].size;
            if (lo && x >= lo && x + n <= hi && chip_ok(lo, hi - lo)) {
                okn = (u8)((okn + 1) % NOK);
                ok[okn].i = i;
                ok[okn].b = lo;
                ok[okn].e = hi;
                break;
            }
        }
    }
    *lo = x;
    *hi = x + n;
    return 0;
}

/* CON_BLIT: a2 the records, a3 their count | CONB_WAIT. Each record is read once into the kernel's copy, checked, and
 * started from it when the blitter is free (D69 9, as the server did itself before: no queue, no interrupt); the
 * last one runs on after the call (cbl_on, its reach: memory that changes hands waits for it).
 * srv 0 (D139 3): any process, without a descriptor: records of UBLIT_USER words at most, so that no one waits long for
 * the blitter; -> the records started when one after the first is refused. While it waits others run: the record is
 * checked again after every switch */
long cblit(u32 a2, u32 a3, int srv)
{
    u32 n = a3 & 0xFF;
    if (!srv && (!gfx_present() || bl_stuck))
        return -ENODEV;                 /* (no display: the blitter's DMA is off; or it hung once) */
    if ((a3 & ~(0xFFu | CONB_WAIT)) || n > UBLIT_MAX)
        return -EINVAL;
    if (n && !user_ok_rd(current, a2, n * (u32)sizeof(struct ublit)))
        return -EFAULT;
    long r = 0;
    u32 i = 0, t = 0, sq = bl_seq, held = 0;
#define BAD(e) return !srv && i ? (long)i : (long)(e)
    while (i < n) {                     /* (in order; a refused one ends the call, those before it ran) */
        if (need_resched)
            resched();                  /* (a better process first, before the check: what it finds holds until the
                                         * start: any switch comes back here) */
        if (current->killed)
            return -EINTR;
        if (!srv && (r = gcon_blits()) != 0) {  /* (a server without the kernel's checks is writing the registers) */
            if (r < 0 || ++held > 50)
                BAD(r < 0 ? r : -ETIMEDOUT);
            sleep_until(ticks + 1);
            schedule();
            continue;
        }
        struct ublit k;
        memcpy(&k, (const void *)(a2 + i * sizeof k), sizeof k);
        if (k.con1 & 1)
            BAD(-EINVAL);               /* line mode: the pointers and modulos are slope terms */
        u32 w = (k.size & 63) ? (u32)(k.size & 63) : 64, h = (k.size >> 6) ? (u32)(k.size >> 6) : 1024;
        if (w * h > (srv ? UBLIT_AREA : UBLIT_USER))
            BAD(-EINVAL);               /* (a blitter starved by the display ends well within the timeouts) */
        u32 lo = ~0u, hi = 0;           /* (the record's reach, all channels) */
        for (int c = 0; c < 4; c++)
            if ((k.con0 & (0x800u >> c)) && !(c == 2 && (k.con0 & 0x100) && k.cpt == k.dpt && k.cmod == k.dmod)) {
                /* (C the same as D, as most drawing has it: D's check, writable, covers it) */
                u32 l, e;
                int x = reach((&k.apt)[c], (&k.amod)[c], w, h, k.con1 & 2, c == 3, &l, &e);
                if (x)
                    BAD(x);
                lo = l < lo ? l : lo;
                hi = e > hi ? e : hi;
            }
        u16 sr;
        if (sq != bl_seq)               /* (another's record ran since: the blitter is not stuck) */
            sq = bl_seq, t = 0;
        do {                            /* (waited for with interrupts open; started with them masked) */
            if ((r = bfree(&t)) < 0)
                BAD(r);
            if (r)
                break;
            sr = irq_save();
        } while ((CUST16(0x002) & BUSY) && (irq_restore(sr), 1));      /* (long after any start: one read) */
        if (r)
            continue;
        cbl_lo = lo;
        cbl_hi = hi;
        cbl_pid = current->pid;
        cbl_on = 1;
        cbl_usr = !srv;
        sq = ++bl_seq;
        t = held = 0;
        i++;
        CUST16(0x040) = k.con0;         /* (a channel on: its pointer and modulo; off: its data register, the
                                         * constant it gives: each chip write is a bus cycle) */
        CUST16(0x042) = k.con1;
        CUST16(0x044) = k.afwm;
        CUST16(0x046) = k.alwm;
        if (k.con0 & 0x200) {
            CUST32(0x048) = k.cpt;
            CUST16(0x060) = (u16)k.cmod;
        } else
            CUST16(0x070) = k.cdat;
        if (k.con0 & 0x400) {
            CUST32(0x04C) = k.bpt;
            CUST16(0x062) = (u16)k.bmod;
        } else
            CUST16(0x072) = k.bdat;
        if (k.con0 & 0x800) {
            CUST32(0x050) = k.apt;
            CUST16(0x064) = (u16)k.amod;
        } else
            CUST16(0x074) = k.adat;
        if (k.con0 & 0x100) {
            CUST32(0x054) = k.dpt;
            CUST16(0x066) = (u16)k.dmod;
        }
        CUST16(0x058) = k.size;         /* it starts */
        irq_restore(sr);
    }
    if (a3 & CONB_WAIT || !n) {
        sq = bl_seq;                    /* (another's started since: the caller's had ended) */
        for (t = 0; (r = bfree(&t)) == 1 && sq == bl_seq; ) {
            resched();
            if (current->killed)
                return -EINTR;
        }
        r = r > 0 ? 0 : r;
    }
    return r;
#undef BAD
}

/* ---- the Copper (section 5): stubs, arenas, the rules, writes at once or in the stubs' window ---- */

#define GCON_OWNER 0x80000200u          /* an arena's owner: never a pid, so in nobody's tree (as DRV_OWNER) */
#define XLINE 14                        /* the stubs' WAIT line: from line 1 to it the Copper runs no list of the server's */
#define ARENA_ALL (288u << 10)          /* every arena of a grab together */
#define COP_END0 0xFFFF
#define COP_END1 0xFFFE

struct ghold { u32 base, size; int pid; };       /* gcon.c's holds (D55 CON_HOLD), as its struct gcon has them */
static struct ck {
    const struct ghold *hold;           /* the grab's NHOLD holds */
    u32 spr;                            /* its sprite (the vertical blank writes its control words) */
    void *sblk;                         /* the stubs' block (kernel chip RAM) */
    u32 stub[2], blank;                 /* stub 0 (the long field's), stub 1, the blank list */
    struct { u32 base, size; u8 lit; } a[NARENA];   /* lit: a stub or a jump pair has named it (D69 9) */
    u32 turn;                           /* the frame a jump or a list's end last changed (cwrite, stubs_to) */
    u16 *cbuf;                          /* COPA_WRITE's sources copied here first (UCOPW_WORDS): checked and written
                                         * from the kernel's copy (code review of revision 3: a shared region's other
                                         * holder could change them between the check and the write) */
} *ck;                                  /* the checked grab's (one grab at a time, gcon.c) */
static u8 ck_said, chk_seen, pol_said;

KMMU static u32 beam(void)               /* VPOSR (LOF left out) << 16 | VHPOSR, read consistently */
{
    u16 a, b, c;
    do {
        a = CUST16(0x004);
        b = CUST16(0x006);
        c = CUST16(0x004);
    } while ((a ^ c) & 1);
    return (u32)(a & 0x7FFF) << 16 | b;
}
KMMU static int beam_line(void) { return (int)(beam() >> 8 & 0x1FF); }

KMMU static int arena_of(u32 x)         /* the arena holding byte x, or -1 */
{
    for (int i = 0; i < NARENA; i++)
        if (ck->a[i].size && x >= ck->a[i].base && x < ck->a[i].base + ck->a[i].size)
            return i;
    return -1;
}

enum { T_OK, T_JH, T_JL, T_PH, T_PL, T_BAD, T_J2 };
/* an instruction's kind by itself (5.3): T_BAD refused, T_OK valid alone, the halves of a jump or pointer pair */
KMMU static int kind(u16 w0, u16 w1)
{
    if (w0 & 1)
        return (w1 & 1) ? T_BAD : T_OK; /* SKIP refused; WAIT always */
    if (w0 & 0xFE00)
        return T_BAD;
    u16 r = w0 & 0x1FE;
    if (r >= 0x180 && r <= 0x1BE)
        return T_OK;                    /* (the colours first: most of a list; D69 17. Inside the 0x140-0x1BE range
                                         * below, apart from every other case) */
    if (r == 0x080)
        return w1 == (u16)(ck->stub[0] >> 16) ? T_OK : T_BAD;   /* (both stubs share their high word) */
    if (r == 0x082)
        return w1 == (u16)ck->stub[0] || w1 == (u16)ck->stub[1] ? T_OK : T_BAD;
    if (r == 0x084)
        return T_JH;
    if (r == 0x086)
        return T_JL;
    if ((r >= 0x0E0 && r <= 0x0FE) || (r >= 0x120 && r <= 0x13E))
        return (r & 2) ? T_PL : T_PH;
    if (r == 0x100)
        return (w1 & 0x8A) ? T_BAD : T_OK;      /* BPLCON0's ERSY (the beam stopped), LPEN (the beam's position
                                         * latched: the window never seen), UHRES (its own unset pointers) */
    if (r == 0x08A)
        return T_J2;
    if (r == 0x088 || (r >= 0x08E && r <= 0x094) || (r >= 0x102 && r <= 0x10C) ||
        (r >= 0x110 && r <= 0x11E) || (r >= 0x140 && r <= 0x1BE) || r == 0x1E4 || r == 0x1FC || r == 0x1FE)
        return T_OK;
    return T_BAD;                       /* the blitter, DMACON, INTENA, INTREQ, ADKCON, Paula, the disk, the beam's timing */
}

/* the word at arena address x after a COPA_WRITE's segments (checked, disjoint; w 0: as it is) */
KMMU static u16 nw(const struct ucopw *w, u32 x)
{
    for (u32 i = 0; w && i < w->n; i++)
        if (x >= w->seg[i].dst && x < w->seg[i].dst + 2 * w->seg[i].words)
            return ((const u16 *)w->seg[i].src)[(x - w->seg[i].dst) >> 1];
    return *(volatile u16 *)x;
}

/* a pointer pair's address: the caller's own chip RAM, or a region the grab holds for a screen (CON_HOLD) */
KMMU static int ptr_ok(u32 a)
{
    for (int i = 0; i < NHOLD; i++)     /* (the holds first: a screen's planes, flipped every frame; D69 17) */
        if (ck->hold[i].base && a >= ck->hold[i].base && a + 2 <= ck->hold[i].base + ck->hold[i].size)
            return 1;
    return user_ok_rd(current, a, 2) && chip_ok(a, 2);
}

/* instruction x (an address in arena i) valid in the state nw() gives (5.3) */
KMMU static int valid(const struct ucopw *w, int i, u32 x)
{
    u32 b = ck->a[i].base, e = b + ck->a[i].size - 8;   /* (the last 8 bytes: the end, for good) */
    u16 w0 = nw(w, x), w1 = nw(w, x + 2);
    int t = kind(w0, w1);
    if (t == T_OK)
        return 1;
    if (t == T_BAD)
        return 0;
    if (t == T_J2)                      /* COPJMP2 only right after a jump pair (defence: COP2LC is whole anyway) */
        return x > b && kind(nw(w, x - 4), nw(w, x - 2)) == T_JL;
    if (t == T_PL || t == T_JL) {       /* a second half: right after its first */
        if (x == b)
            return 0;
        u16 p0 = nw(w, x - 4);
        return kind(p0, nw(w, x - 2)) == t - 1 && (p0 & 0x1FE) + 2 == (w0 & 0x1FE) && (t != T_JL || ((x - b) & 7) == 4);
    }
    if (x + 4 >= e + 8)
        return 0;
    u16 n0 = nw(w, x + 4), n1 = nw(w, x + 6);
    if (kind(n0, n1) != t + 1 || (n0 & 0x1FE) != (w0 & 0x1FE) + 2)
        return 0;
    u32 a = (u32)w1 << 16 | n1;
    if (t == T_PH)
        return ptr_ok(a);
    int j = arena_of(a);                /* a jump pair: at a multiple of 8, to one in an arena */
    return ((x - b) & 7) == 0 && j >= 0 && ((a - ck->a[j].base) & 7) == 0 && a < ck->a[j].base + ck->a[j].size;
}

/* the stubs' window (5.4): sleep until a frame's start, then, with interrupts masked and the beam between line 1 and
 * XLINE - 2, send the Copper to its stub (COPJMP1: COP1LC is always one), where its WAIT holds it until line XLINE:
 * -> 0, interrupts masked (*sr), the strobe's time in *t0. After two frames missed in a row (a busy machine: the
 * woken caller came too late) it watches the beam for the next frame's start itself (at most a frame: no other process
 * runs meanwhile). Missed three times so too, the Copper is stopped instead (COPEN off; a MOVE under way lands before the dummy read ends) -> 1,
 * and wclose starts it again at its stub (one frame shows the lists from their start mid-frame). A grab not on show
 * runs the kernel's list, never the server's: -> 0 at once, no strobe. Or -EINTR, -ENODEV */
KMMU static long window(u16 *sr, u32 *t0, u32 *tries)
{
    for (;;) {
        u16 s = irq_save();
        int l = beam_line();
        *t0 = 0;
        *sr = s;
        if (!gcon_active() || !gfx_server_shown())
            return 0;                   /* (the kernel's list runs, or the chipset is not up: a card's desktop) */
        if (l >= 1 && l < XLINE - 3) {
            *tries = 0;                 /* (a window caught: a long write goes on in the next frames, never stopped) */
            CUST16(0x088) = 0;          /* COPJMP1 */
            *t0 = (u32)gfx_vwait(CONV_ASK) | 0x80000000u;      /* (the frame of the strobe) */
            return 0;
        }
        if (*tries >= 5) {
            CUST16(0x096) = 0x0080;     /* DMACON: COPEN off */
            (void)CUST16(0x002);
            return 1;
        }
        irq_restore(s);
        if (++*tries > 2) {             /* (stopped at once before 2026-12-27: a drag's picture torn for a frame) */
            u32 t = ticks;
            while ((l = beam_line(), l < 1 || l >= XLINE - 6) && ticks - t < 5)
                ;
            continue;
        }
        long n = gfx_vwait(CONV_ASK);
        if (n < 0)
            return n;
        gfx_vwait((u32)n + 1);
        if (current->killed)
            return -EINTR;
    }
}
KMMU static void wclose(long mode, u16 sr)
{
    if (mode == 1) {                    /* (strobe, on, strobe: whichever loads the program counter, it is a stub;
                                         * an instruction run between finds COP2LC rewritten by the stub before any
                                         * jump through it) */
        CUST16(0x088) = 0;
        CUST16(0x096) = 0x8080;
        CUST16(0x088) = 0;
    }
    irq_restore(sr);
}
/* still in the frame of the window opened at t0? (the caller looks at the line) interrupts masked */
KMMU static int in_window(u32 t0) { return t0 == ((u32)gfx_vwait(CONV_ASK) | 0x80000000u); }   /* (D69 9: by the
                                         * frame count, not the clock, whose reading costs as much as a group) */

KMMU static int changed(const struct ucopw *w, u32 x) { return *(volatile u16 *)x != nw(w, x); }

KMMU __attribute__((always_inline)) static inline int pairfirst(const struct ucopw *w, u32 x)        /* old or new: the first half of a pair (never split from its second) */
{
    int a = kind(*(volatile u16 *)x, *(volatile u16 *)(x + 2)), b = kind(nw(w, x), nw(w, x + 2));
    return a == T_PH || a == T_JH || b == T_PH || b == T_JH;
}
/* the words to write in one group for the changed instruction at x (list from b on): its pair's other half with it. (Its own
 * function: in cwrite gcc kept a span function's address in the frame, which check-init.py refuses) */
KMMU __attribute__((noinline)) static u32 pairspan(const struct ucopw *w, u32 x, u32 b, u32 *y1)
{
    *y1 = pairfirst(w, x) ? x + 8 : x + 4;
    return x > b && pairfirst(w, x - 4) ? x - 4 : x;
}

/* arena j becomes reachable (a stub names it, or a jump in a lit arena): so do the arenas its own jump pairs name
 * (D69 9: a dark arena, never reachable yet, is written at once) */
KMMU static void lscan(int j);
KMMU static void light(int j)
{
    if (j < 0 || ck->a[j].lit)
        return;
    ck->a[j].lit = 1;
    lscan(j);
}
KMMU static void lscan(int j)           /* the arenas lit arena j's jump pairs name, lit (as it holds them now) */
{
    for (u32 x = ck->a[j].base; x + 8 <= ck->a[j].base + ck->a[j].size; x += 8) {
        const volatile u16 *w = (const volatile u16 *)x;
        if (w[0] == 0x084 && w[2] == 0x086)
            light(arena_of((u32)w[1] << 16 | w[3]));    /* (NARENA deep at most: each arena lit once) */
    }
}

/* where the Copper can be once it has started at a stub (D69 18): from each stub's entry instruction by instruction to the
 * jump (through COP2LC as the list has just set it), on from there, to a list's end or a jump to a stub: SKIP is refused, so
 * there is no other way. -> how many ranges in v, or -1 (more than NLIVE, or out of the arenas: everything counts) */
#define NLIVE 16
KMMU static u32 stub_entry(int f);
struct live { u32 a, e; };
KMMU static int flow(struct live *v)
{
    int n = 0;
    for (int f = 0; f < 2; f++) {
        u32 x = stub_entry(f), t = x;
        for (int go = 1; go; x = t) {
            int j = arena_of(x), k = 0;
            while (k < n && v[k].a != x)
                k++;
            if (k < n)                  /* (been there: the way on is the same, COP2LC being x after a jump to x) */
                break;
            if (j < 0 || n == NLIVE)
                return -1;
            v[n].a = x;
            for (u32 e = ck->a[j].base + ck->a[j].size; ; ) {
                if (x >= e)
                    return -1;          /* (never: an arena's last words are its end) */
                u16 w0 = ((volatile u16 *)x)[0], w1 = ((volatile u16 *)x)[1];
                x += 4;
                if (!(x & 0xFC) && need_resched)
                    resched();
                if (w0 == 0x084)
                    t = (u32)w1 << 16 | (u16)t;
                else if (w0 == 0x086)
                    t = (t & 0xFFFF0000u) | w1;
                else if (w0 == 0x08A)
                    break;
                else if (w0 == 0x088 || (w0 == COP_END0 && w1 == COP_END1)) {
                    go = 0;
                    break;
                }
            }
            v[n++].e = x;
        }
    }
    return n;
}
KMMU __attribute__((noinline)) static u32 colds(const struct ucopw *w)     /* the segments the Copper cannot be in */
{
    struct live v[NLIVE];
    int nv = flow(v);
    u32 cold = 0;
    for (u32 i = 0; nv >= 0 && i < w->n; i++) {
        u32 d = w->seg[i].dst, hit = 0;
        for (int k = 0; k < nv; k++)
            hit |= d < v[k].e && v[k].a < d + 2 * w->seg[i].words;
        if (!hit)
            cold |= 1u << i;
    }
    return cold;
}
KMMU static int turns(u16 w0) { return w0 == COP_END0 || (w0 >= 0x084 && w0 <= 0x08A); }  /* an instruction flow() follows */

/* COPA_WRITE */
KMMU static long cwrite(u32 a3)
{
    struct ucopw w;
    if (!user_ok_rd(current, a3, 4))
        return -EFAULT;
    w.n = *(const u32 *)a3;
    if (w.n < 1 || w.n > UCOPW_MAX || !user_ok_rd(current, a3, 4 + 12 * w.n))
        return -EINVAL;
    memcpy(w.seg, (const void *)(a3 + 4), 12 * w.n);
    u32 total = 0;
    for (u32 i = 0; i < w.n; i++) {
        const struct ucopseg *g = &w.seg[i];
        int j = arena_of(g->dst);
        if (!g->words || g->words > UCOPW_WORDS || (g->dst & 1) || (g->src & 1) || j < 0 ||
            g->dst + 2 * g->words > ck->a[j].base + ck->a[j].size - 8 || g->dst + 2 * g->words < g->dst)
            return -EINVAL;
        for (u32 k = 0; k < i; k++)     /* disjoint (written in the caller's order: a flip after its build) */
            if (g->dst < w.seg[k].dst + 2 * w.seg[k].words && w.seg[k].dst < g->dst + 2 * g->words)
                return -EINVAL;
        if (!user_ok_rd(current, g->src, 2 * g->words) ||
            (g->src < ck->spr + 4 * (255 + 2) && ck->spr < g->src + 2 * g->words))
            return -EFAULT;             /* (own memory only, never the pointer's sprite, whose control words the
                                         * vertical blank writes: nobody changes them between the check and the use) */
        total += g->words;
    }
    if (total > UCOPW_WORDS)
        return -EINVAL;
    int bw = 0;                         /* no blit of the caller's may run into its words while they are copied: one
                                         * whose reach meets them ends first (D69 9: the shadows are in other memory) */
    for (u32 i = 0; i < w.n; i++)
        if (cbl_on && w.seg[i].src < cbl_hi && cbl_lo < w.seg[i].src + 2 * w.seg[i].words)
            bw = 1;
    if (bw && bfree(0))
        return -ETIMEDOUT;
    for (u32 i = 0, at = 0; i < w.n; i++) {     /* (read once: from here on only the copy) */
        memcpy(ck->cbuf + at, (const void *)w.seg[i].src, 2 * w.seg[i].words);
        w.seg[i].src = (u32)(ck->cbuf + at);
        at += w.seg[i].words;
    }
    long r = 0;
    /* one pass over the instructions the segments touch: what changes, and every changed instruction and its two
     * neighbours valid as the arena will be (an unchanged one between unchanged neighbours stays as valid as it was).
     * Then at once when every changed instruction changes in one word only and keeps its kind: valid alone before and
     * after (a colour, a modulo, a WAIT's place, the next field's stub), a pointer half's value (the screen's reach
     * only: a frame may show the pair half old, half new, section 10), or a jump half's value with its other half
     * unchanged (old and new both checked targets): one 16-bit write each, so every state between is checked. This
     * keeps colours every frame (D55's SS_COLOURS), a screen's flip and a drag's step off the window */
    u32 turned = 0;                     /* the segments with a change in an instruction flow() follows */
    u32 nq = 0;                         /* the segments not to be written at once so */
    u32 nch = 0, dk = 0;                /* dk: the segments in arenas the Copper cannot reach yet (D69 9), no stub nor
                                         * jump pair of a lit arena having named them before this call */
    for (u32 i = 0; i < w.n; i++)
        if (!ck->a[arena_of(w.seg[i].dst)].lit)
            dk |= 1u << i;
    u32 lastv = 0;                      /* (the last instruction checked: never twice in a row) */
    for (u32 i = 0; i < w.n; i++) {
        int j = arena_of(w.seg[i].dst), lq = !(dk >> i & 1);
        u32 b = ck->a[j].base, e = b + ck->a[j].size - 8, d = w.seg[i].dst, de = d + 2 * w.seg[i].words;
        const u16 *src = (const u16 *)w.seg[i].src;
        for (u32 x = b + ((d - b) & ~3u); x < de; x += 4) {
            u16 o0 = *(volatile u16 *)x, o1 = *(volatile u16 *)(x + 2);
            u16 n0 = x >= d ? src[(x - d) >> 1] : nw(&w, x), n1 = x + 2 < de ? src[(x + 2 - d) >> 1] : nw(&w, x + 2);
            if (o0 == n0 && o1 == n1)
                continue;
            int ko = kind(o0, o1), kn = kind(n0, n1), c1 = o1 != n1;
            turned |= (u32)(turns(o0) | turns(n0)) << i;
            if (ko == T_OK && kn == T_OK) {     /* (valid alone before and after: its neighbours do not depend on it,
                                                 * nor it on them: nothing more to check) */
                if (o0 != n0 && c1 && lq)
                    nq |= 1u << i;
                if (!(++nch & 63) && need_resched)
                    resched();
                continue;
            }
            if (lq && !(nq >> i & 1)) { /* (one word of the instruction, its kind kept: see above) */
                if ((o0 != n0 && c1) ||
                    !((ko == T_OK && kn == T_OK) || (c1 && ko == kn && (ko == T_PH || ko == T_PL)) ||
                      (c1 && ko == kn && ko == T_JL && !changed(&w, x - 4) && !changed(&w, x - 2)) ||
                      (c1 && ko == kn && ko == T_JH && !changed(&w, x + 4) && !changed(&w, x + 6))))
                    nq |= 1u << i;
            }
            if ((kn == T_JH || kn == T_JL) && ck->a[j].lit) {  /* (from a lit arena: its target's arena lit
                                         * too, the Copper may go there now) */
                u32 y = kn == T_JH ? x : x - 4;
                light(arena_of((u32)nw(&w, y + 2) << 16 | nw(&w, y + 6)));
            }
            /* (D69 17: an instruction whose first word and kind stay, only its data word changing, leaves its
             * neighbours' checks as they were: they look at its kind and register only, which depend on the first
             * word alone for every kind but the T_OK ones (COP1LC, BPLCON0, WAIT/SKIP: valid alone, never part of a
             * neighbour's check). Only a pair's first half reads its second's data word (the address), and its check
             * covers the pair (the second half right after it, the registers in order, a jump at a multiple of 8): so
             * a first half's change checks it, a second half's the first half before it, and an instruction checked
             * just before is not again) */
            u32 y0 = x > b ? x - 4 : x, y1 = x + 4;
            if (o0 == n0 && ko == kn) {
                y0 = y1 = ((1u << kn) & (1u << T_PL | 1u << T_JL)) && x > b ? x - 4 : x;   /* (no switch:
                                         * check-init.py) */
            }
            if (y0 == lastv)
                y0 += 4;
            for (u32 y = y0; y <= y1 && y < e; y += 4) {
                if (!valid(&w, j, y)) {
                    if (!ck_said++)
                        kprintf("display: pid %d: a Copper instruction refused (%x %x at %p)\n", current->pid,
                                (u32)nw(&w, y), (u32)nw(&w, y + 2), y);
                    return -EINVAL;
                }
                lastv = y;
            }
            if (!(++nch & 63) && need_resched)
                resched();              /* (a long list checked: a better process runs; nothing here changes meanwhile) */
        }
    }
    u32 tries = 0, t0 = 0, dark = dk;   /* dark: dk before the cold ones join it */
    if (nq) {                           /* D69 18: a list in a lit arena that the Copper does not come to from the stubs (a
                                         * screen's other buffer) is as good as dark once the Copper has been in a stub
                                         * since the last turn changed: two frames later, or in a window */
        u32 cold = colds(&w);
        if (cold & nq) {
            long now = gfx_vwait(CONV_ASK);
            if (now < 0 || (((u32)now - ck->turn) & 0x7FFFFFFFu) < 2) {
                u16 sr;
                long mode = window(&sr, &t0, &tries);
                if (mode < 0)
                    return mode;
                wclose(mode, sr);
            }
            dk |= cold;
        }
    }
    int quick = !(nq & ~dk);
    for (u32 pass = 0; pass < 2; pass++) {      /* (the dark segments first, at once: nothing reaches them before a
                                         * jump written after them; then the rest at once if quick) */
        if (pass == 1)                  /* (an arena dark at the call's start but lit by it, its jump pairs now as
                                         * written: what they name lit too - code review of revision 3: lit while
                                         * still holding its old words, its new pairs were missed) */
            for (u32 i = 0; i < w.n; i++)
                if ((dark >> i & 1) && ck->a[arena_of(w.seg[i].dst)].lit)
                    lscan(arena_of(w.seg[i].dst));
        if (pass && !quick)
            break;
        for (u32 i = 0; i < w.n; i++) {
            if ((dk >> i & 1) == pass)
                continue;
            const u16 *src = (const u16 *)w.seg[i].src;
            for (u32 k = 0; k < w.seg[i].words; k++) {
                ((volatile u16 *)w.seg[i].dst)[k] = src[k];    /* (an unchanged word gets its own value: no
                                         * second read of chip RAM) */
            }
        }
    }
    if (quick)
        goto out;
    /* in the window, in the caller's order; a pair (old or new) always whole in one group, so a frame that comes
     * between two groups sees only whole, checked groups. The groups are worked out first, GCH at a time, with
     * interrupts open; then written, each with interrupts masked and the beam looked at first (code review 1: a group
     * never begins after line XLINE - 3), as many as the window holds (D69 9). A grab not on show: its lists do not
     * run (the kernel's list does), written at once */
#define GCH 32
    struct { u32 y0; u16 n, v[6]; } g[GCH];
    u32 ng = 0;
    for (u32 i = 0, x = 0, started = 0; !r; ) {
        /* gather up to GCH groups from where the last chunk ended */
        ng = 0;
        for (; i < w.n && ng < GCH; i++, started = 0) {
            if (dk >> i & 1)
                continue;               /* (written above) */
            int j = arena_of(w.seg[i].dst);
            u32 b = ck->a[j].base, hi = w.seg[i].dst + 2 * w.seg[i].words, d = w.seg[i].dst;
            const u16 *src = (const u16 *)w.seg[i].src;
            if (!started)
                x = b + ((d - b) & ~3u), started = 1;
            for (; x < hi && ng < GCH; x += 4) {
                if (*(volatile u16 *)x == (x >= d ? src[(x - d) >> 1] : nw(&w, x)) &&
                    *(volatile u16 *)(x + 2) == (x + 2 < hi ? src[(x + 2 - d) >> 1] : nw(&w, x + 2)))
                    continue;           /* (unchanged: nothing to write; a pair's other half is written with it) */
                u32 y1, y0 = pairspan(&w, x, b, &y1);
                g[ng].y0 = y0;
                g[ng].n = (u16)((y1 - y0) / 2);
                for (u32 y = y0, k = 0; y < y1; y += 2)
                    g[ng].v[k++] = nw(&w, y);
                ng++;
            }
            if (x < hi) {
                started = 1;            /* (the chunk is full inside this segment: go on from x next time) */
                break;
            }
        }
        if (!ng)
            break;
        /* write them: each in the window (or with the Copper stopped, 32 a stop, or at once when not on show) */
        for (u32 k = 0; k < ng; ) {
            u16 sr;
            long mode;
            if (!gcon_active() || !gfx_server_shown()) {
                sr = irq_save();
                mode = 0;
            } else {
                sr = irq_save();
                int l = beam_line();
                if (t0 && in_window(t0) && l >= 1 && l < XLINE - 3)
                    mode = 0;           /* (still the window opened before: no strobe needed) */
                else {
                    irq_restore(sr);
                    if ((mode = window(&sr, &t0, &tries)) < 0) {
                        r = mode;
                        break;
                    }
                }
            }
            u32 lim = mode == 1 ? k + 32 : k + 1;
            for (; k < ng && k < lim; k++) {
                volatile u16 *y = (volatile u16 *)g[k].y0;
                for (u32 q = 0; q < g[k].n; q++)
                    y[q] = g[k].v[q];   /* (a word written twice gets the same value) */
            }
            wclose(mode, sr);           /* (interrupts open between groups; a stopped Copper started again) */
        }
    }
out:
    if (turned & ~dk)                   /* (where the Copper can be: elsewhere its way stays the same) */
        ck->turn = (u32)gfx_vwait(CONV_ASK);
    return r;
}

/* COPA_POKE (D69 9): sparse data words, as a screen's colours every frame. Each the second word of an instruction valid
 * alone with it (the instruction's kind by its first word and the new value; as the arena holds only checked words,
 * its old state was valid alone too): one 16-bit write, so the Copper sees the old or the new, both checked */
KMMU __attribute__((noinline)) static long cpoke(u32 a3)
{
    if (!user_ok_rd(current, a3, 4))
        return -EFAULT;
    u32 n = *(const u32 *)a3;
    if (n < 1 || n > UCOPP_MAX || !user_ok_rd(current, a3 + 4, 8 * n))
        return -EINVAL;
    const u32 *p = (const u32 *)(a3 + 4), *pe = p + 2 * n;
    u32 lo = 1, span = 0;               /* (the arena of the last one: [lo, lo + span) the places a data word may be,
                                         * lo an instruction's second word) */
    for (; p < pe; p += 2) {
        u32 x = p[0], d = x - lo;
        u16 v = (u16)(p[1] >> 16);      /* (read once: the check and the write use these) */
        if (d >= span) {
            int j = arena_of(x - 2);
            if (j < 0)
                return -EINVAL;
            lo = ck->a[j].base + 2;
            span = ck->a[j].size - 10;  /* (an arena's last 8 bytes: its end, for good) */
            if ((d = x - lo) >= span)
                return -EINVAL;
        }
        u16 w0 = ((volatile u16 *)x)[-1];
        if ((d & 3) || ((w0 & 0xFFC1) != 0x0180 && kind(w0, v) != T_OK))
            return -EINVAL;             /* (a colour's MOVE by its register alone, the rest by its kind) */
        *(volatile u16 *)x = v;
        if (w0 == COP_END0)             /* (it may be a list's end now, or no longer: cwrite's flow() sees that) */
            ck->turn = (u32)gfx_vwait(CONV_ASK);
    }
    return 0;
}

/* a stub's jump (its COP2LC halves) to entry e, written in the window (the Copper is then held at the stub's WAIT) */
KMMU static long stubs_to(u32 e0, u32 e1)
{
    u32 tries = 0, t0;
    u16 sr;
    long r = window(&sr, &t0, &tries);
    if (r < 0)
        return r;
    const u32 e[2] = { e0, e1 };
    light(arena_of(e0));                /* (entries: checked in an arena by the caller) */
    light(arena_of(e1));
    for (int f = 0; f < 2; f++) {
        volatile u16 *s = (volatile u16 *)ck->stub[f];
        s[3] = (u16)(e[f] >> 16);
        s[5] = (u16)e[f];
    }
    wclose(r, sr);
    ck->turn = (u32)gfx_vwait(CONV_ASK);
    return 0;
}

KMMU static int entry_ok(u32 e)         /* a list's start: in an arena, a multiple of 8 from its start */
{
    int j = arena_of(e);
    return j >= 0 && !((e - ck->a[j].base) & 7);
}

KMMU static u32 stub_entry(int f)
{
    volatile u16 *s = (volatile u16 *)ck->stub[f];
    return (u32)s[3] << 16 | s[5];
}

/* COPA_FREE: refused while a stub or a jump pair of another arena names it; then freed in the window (the Copper is in
 * a stub, and nothing leads into this arena any more) */
KMMU static long cfree(u32 a)
{
    int j = -1;
    for (int i = 0; i < NARENA; i++)
        if (ck->a[i].size && ck->a[i].base == a)
            j = i;
    if (j < 0)
        return -EINVAL;
    u32 lo = a, hi = a + ck->a[j].size;
    for (int f = 0; f < 2; f++)
        if (stub_entry(f) >= lo && stub_entry(f) < hi)
            return -EBUSY;
    for (int i = 0; i < NARENA; i++) {
        if (i == j || !ck->a[i].size)
            continue;
        for (u32 x = ck->a[i].base; x + 8 <= ck->a[i].base + ck->a[i].size; x += 8) {
            const volatile u16 *w = (const volatile u16 *)x;
            if (w[0] == 0x084 && w[2] == 0x086) {
                u32 t = (u32)w[1] << 16 | w[3];
                if (t >= lo && t < hi)
                    return -EBUSY;
            }
        }
    }
    u32 tries = 0, t0;
    u16 sr;
    long r = window(&sr, &t0, &tries);
    if (r < 0)
        return r;
    wclose(r, sr);
    mem_free((void *)a);
    ck->a[j].base = ck->a[j].size = 0;
    return 0;
}

/* COPA_NEW */
KMMU static long cnew(u32 bytes)
{
    if (!bytes || bytes > COPA_MAXBYTES)
        return -EINVAL;
    u32 n = (bytes + 8 + MMU_PG - 1) & ~(MMU_PG - 1), all = n;     /* (8 more: the end that stays) */
    int j = -1;
    for (int i = 0; i < NARENA; i++) {
        all += ck->a[i].size;
        if (!ck->a[i].size && j < 0)
            j = i;
    }
    if (j < 0)
        return -EBUSY;
    if (all > ARENA_ALL)
        return -ENOMEM;
    u16 *p = mem_alloc(n, MEM_CHIP | MEM_USER, GCON_OWNER);    /* whole pages, in nobody's tree */
    if (!p)
        return -ENOMEM;
    for (u32 i = 0; i < n / 2; i += 2) {
        p[i] = COP_END0;
        p[i + 1] = COP_END1;
    }
    ck->a[j].base = (u32)p;
    ck->a[j].size = n;
    ck->a[j].lit = 0;
    return (long)p;
}

/* CON_GRAB in checked mode (gcon.c): the stubs, COPCON clear -> stub 0's address (the grab's Copper list) or -ENOMEM */
KMMU static long cgrab(u32 hold, u32 spr)
{
    struct ck *k = kmalloc(sizeof *k);
    u16 *cb = k ? kmalloc(2 * UCOPW_WORDS) : 0;
    u8 *b = cb ? mem_alloc(128, MEM_CHIP, 0) : 0;       /* the stubs: 40 bytes in one 64 KB unit (one high word) */
    if (!b) {
        kfree(cb);
        kfree(k);
        return -ENOMEM;
    }
    memset(k, 0, sizeof *k);
    k->cbuf = cb;
    k->hold = (const struct ghold *)hold;
    k->turn = (u32)gfx_vwait(CONV_ASK);
    k->spr = spr;
    u32 s = ((u32)b + 15) & ~15u;
    if ((s & 0xFFFF) + 48 > 0x10000)
        s = (s + 0xFFFF) & ~0xFFFFu;    /* (in 128 bytes one side of a boundary has 48) */
    k->sblk = b;
    k->blank = s + 32;
    for (int f = 0; f < 2; f++) {
        u16 *w = (u16 *)(s + 16 * f);
        k->stub[f] = (u32)w;
        w[0] = (u16)(XLINE << 8 | 1);   /* WAIT line XLINE: before it the Copper runs nothing of the server's */
        w[1] = 0xFFFE;
        w[2] = 0x084;
        w[3] = (u16)(k->blank >> 16);
        w[4] = 0x086;
        w[5] = (u16)k->blank;
        w[6] = 0x08A;                   /* COPJMP2 */
        w[7] = 0;
    }
    u16 *z = (u16 *)k->blank;
    z[0] = 0x100;                       /* the blank list: no planes, then the end */
    z[1] = 0x0200;
    z[2] = COP_END0;
    z[3] = COP_END1;
    CUST16(0x02E) = 0;                  /* COPCON: the danger bit clear (the rules hold either way) */
    ck = k;
    return (long)k->stub[0];
}

/* the grab ends (gcon.c, also with interrupts masked): the Copper already runs the kernel's list (gfx_hand(0)'s
 * COPJMP1, or a switch away before), which never jumps through COP2LC: the arenas and the stubs go */
KMMU static void cend(void)
{
    struct ck *k = ck;
    if (!k)
        return;
    cblit_freed(0, ~0u);                /* (its last blit ended, also with interrupts masked) */
    ck = 0;
    for (int i = 0; i < NARENA; i++)
        if (k->a[i].size)
            mem_free((void *)k->a[i].base);
    mem_free(k->sblk);
    kfree(k->cbuf);
    kfree(k);
}

/* mmu_ops->chips: CON_COPPER (a2 the request), and gcon.c's CHIPS_GRAB, CHIPS_END; the caller is the
 * checked grab's own process (gcon.c) */
KMMU long chips_span_(u32 op, u32 a2, u32 a3)
{
    if (op == CHIPS_GRAB) {
        long r = cgrab(a2, a3);
        if (r > 0)
            chk_seen = 1;
        return r;
    }
    if (op == CHIPS_POLICY) {           /* D69 7: an old grab (a2 0) only on a boot that brought an update, before its
                                         * first checked grab, never under MMU=STRICT; MMU=D41: the old one only */
        if (a2)
            return mmu_d41 ? -EINVAL : 0;
        if (mmu_d41)
            return 0;
        if (mmu_strict || chk_seen || !BOOTINFO_K->upd_size) {
            if (!pol_said++)
                kprintf("display: pid %d (%s): an old display server, the chips not checked: refused\n",
                        current->pid, current->name);
            return -EPERM;
        }
        kprintf("display: pid %d (%s): an old display server holds the chips: chip RAM unprotected\n", current->pid,
                current->name);
        return 0;
    }
    if (op == CHIPS_END) {
        cend();
        return 0;
    }
    if (!ck)
        return -EBADF;
    if (a2 == COPA_INFO) {               /* (no switch: a jump table's computed jump in the span, check-init.py) */
        if (!user_ok_wr(current, a3, sizeof(struct ucopinfo)))
            return -EFAULT;
        struct ucopinfo *u = (struct ucopinfo *)a3;
        if (u->size < sizeof *u)
            return -EINVAL;
        u->stub0 = ck->stub[0];
        u->stub1 = ck->stub[1];
        u->line = XLINE;
        return 0;
    }
    if (a2 == COPA_NEW)
        return cnew(a3);
    if (a2 == COPA_FREE)
        return cfree(a3);
    if (a2 == COPA_WRITE)
        return cwrite(a3);
    if (a2 == COPA_ENTRY) {
        if (!user_ok_rd(current, a3, sizeof(struct ucopent)))
            return -EFAULT;
        struct ucopent e = *(const struct ucopent *)a3;
        if (!entry_ok(e.entry0) || !entry_ok(e.entry1))
            return -EINVAL;
        return stubs_to(e.entry0, e.entry1);
    }
    if (a2 == COPA_BEAM)
        return (long)beam();          /* (never negative: LOF left out) */
    if (a2 == COPA_POKE)
        return cpoke(a3);
    return -EINVAL;
}
