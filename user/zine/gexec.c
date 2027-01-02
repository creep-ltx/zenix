/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's exec (DESIGN D57, docs/d57-zine-guest.md 12.4): memory as MemHeaders over arenas from Zenix,
 * the program's tasks as coroutines inside this one process (a user-mode swap, cooperative: a task gives the CPU away
 * when it waits, or when it readies a task of higher priority), signals, ports, semaphores. An idle guest waits in
 * evwait. Written from the RKRM's exec autodocs (behaviour) and the NDK's names and numbers. */
#include "guest.h"
#include "../../display/proto.h"
#include "zscreen.h"

/* ---- memory: arenas (12.4) ---- */
/* The process's 16 regions (NREG): one pool of 15 for the arenas and the big blocks of their own together (17.4: ten
 * arenas and six blocks once took all 16, and LoadSeg's reading of a class file at run time needed one more); the
 * 16th stays free for the loader's moment (guest.c) */
#define NPOOL 15
static struct { u8 *base; u32 size; u8 own; } arena[NPOOL];
struct zlist *zm_list;                  /* bmem.c's headers: ExecBase's MemList (guest.c sets it) */
static u32 fast_step = 65536, chip_step = 32768;
static int nofast;                      /* the machine has no fast RAM (the stock A1200): every arena is chip RAM */
static u8 peak_n, peak_own;             /* the most slots held at once, the most big blocks then (ZINE_GDEBUG) */
static u32 peak_step;

/* CopyMem (-624) and CopyMemQuick: a copy to an address that is a 16-bit number and no memory of the program's is left out
 * (d57 29.6): VTrainer keeps AllocMem's answer in a word and copies there, on an Amiga into low memory or into nothing */
void g_CopyMem(u32 s, u32 d, u32 n)
{
    if (d + 0x8000 < 0x10000 && !c_TypeOfMem(d)) {
        static u8 said;
        if (!said)
            said = 1, gx_say("CopyMem of %u bytes to %x, no memory: left out", n, d);
        return;
    }
    c_CopyMem(s, d, n);
}

static struct zmh *header_add(u8 *mem, u32 size, u32 attrs, int own)
{
    struct zmh *h = (struct zmh *)mem;
    u32 lo = ((u32)mem + sizeof *h + 7) & ~7u, hi = ((u32)mem + size) & ~7u;
    zmemset(h, 0, sizeof *h);
    h->node.type = NT_MEMORY;
    h->node.pri = own ? -10 : 0;
    h->attrs = (unsigned short)(attrs | MEMF_PUBLIC);
    h->lower = lo;
    h->upper = hi;
    if (!own) {
        struct zchunk *c = (struct zchunk *)lo;
        c->next = 0;
        c->bytes = hi - lo;
        h->first = c;
        h->free = hi - lo;
    }
    c_Enqueue(zm_list, &h->node);
    return h;
}

/* the last big block given back stays where it is until memory is asked for or counted (29.21): AMOS's runtime frees its own code
 * and then calls into it once more, which on an Amiga is still there. Its slot counts as taken till then */
static struct zmh *late;
static void late_free(void)
{
    struct zmh *h = late;
    late = 0;
    for (int i = 0; h && i < NPOOL; i++)
        if (arena[i].base == (u8 *)h) {
            arena[i].base = 0;
            sys_memfree(h);
        }
}

static int slots_free(void)
{
    int n = 0;
    late_free();
    for (int i = 0; i < NPOOL; i++)
        n += !arena[i].base;
    return n;
}

/* one more region: attrs MEMF_CHIP or MEMF_FAST; own: one block of its own (size bytes, a multiple of 8, all of it
 * taken: the program may give it back in parts, 22.18) */
static struct zmh *region(u32 size, u32 attrs, int own)
{
    int i, n = 0, o = 0;
    late_free();
    for (i = 0; i < NPOOL && arena[i].base; i++)
        ;
    if (i == NPOOL)
        return 0;
    u32 sz = size + sizeof(struct zmh) + 16;
    u8 *m = (attrs & MEMF_CHIP) || nofast ? sys_memalloc_chip(sz) : sys_memalloc(sz);
    if (!m)
        return 0;
    arena[i].base = m;
    arena[i].size = sz;
    arena[i].own = (u8)own;
    for (int k = 0; k < NPOOL; k++)
        n += arena[k].base != 0, o += arena[k].base && arena[k].own;
    if (n > peak_n)
        peak_n = (u8)n, peak_own = (u8)o;
    if (!own && size > peak_step)
        peak_step = size;
    struct zmh *h = header_add(m, sz, (attrs & MEMF_CHIP) || nofast ? MEMF_CHIP | MEMF_24BITDMA | (nofast ? MEMF_FAST : 0) : MEMF_FAST, own);
    if (own)
        h->upper = h->lower + size;
    return h;
}

/* ZINE_GDEBUG at the guest's end (17.4): the regions it needed */
void gx_mem_report(void)
{
    gx_say("regions: at most %u of %u held at once (%u big blocks of their own), the biggest arena %u KB, %u free now",
           peak_n, NPOOL, peak_own, peak_step >> 10, slots_free());
}

int gx_mem_init(void)
{
    u32 zi[7] = { 0 }, mi[4] = { 0 };   /* zine's ZINE_INFO (struct uzine_info: fast_total at 20); without it meminfo's
                                         * free fast RAM (its first two longs are free chip and free fast RAM) */
    nofast = sys_machine(zi, 7) >= 0 ? zi[UZI_FAST] == 0 : sys_meminfo(mi) >= 0 && mi[1] == 0;
    if (nofast)
        fast_step = 32768;
    return region(fast_step, MEMF_FAST, 0) ? 0 : -ENOMEM;
}

/* (23.46) the machine's memory as two more headers at the list's end, chip and fast: a program that adds the MemList up for the
 * machine's totals (AmyInfo divides by them) finds what is there, not only the arenas it was given. Nothing is allocated from
 * them and no address is looked up in them; their free bytes are what was free at the program's start */
void gx_mem_show(void)
{
    static struct zmh sh[2];
    u32 zi[7] = { 0 }, at = (u32)arena[0].base & ~0xFFFFFu;
    if (sys_machine(zi, 7) < 0)
        return;
    for (int i = 0; i < 2; i++) {
        struct zmh *h = &sh[i];
        u32 all = zi[i ? UZI_CHIP : UZI_FAST] & ~7u;
        if (!all)
            continue;
        h->node.type = NT_MEMORY, h->node.pri = ZM_SHOWN;
        h->node.name = i ? "chip memory" : "expansion memory";
        h->attrs = MEMF_PUBLIC | (i ? MEMF_CHIP | MEMF_24BITDMA : MEMF_FAST);
        h->lower = i || !at ? 0x400 : at, h->upper = i ? all : h->lower + all;
        h->free = zi[i ? UZI_CHIPFREE : UZI_FASTFREE] & ~7u;
        c_AddTail(zm_list, &h->node);
    }
}

/* (23.34) the slots run low: the next arena's room beyond the block it is made for, as much as the program holds already, but at
 * most a quarter of what the machine has free: the last FEW slots then hold sixteen times as much again */
#define FEW 4
static u32 room(u32 step, int chip)
{
    u32 held = 0, zi[7] = { 0 };
    for (int i = 0; i < NPOOL; i++)
        held += arena[i].base ? arena[i].size : 0;
    u32 f = sys_machine(zi, 7) < 0 ? 0 : (chip || nofast ? zi[4] : zi[6]) / 4;
    held = (held < f ? held : f) & ~7u;
    return held > step ? held : step;
}
static u8 said_mem;
/* no new arena: what is left in the old ones, chip RAM too for a block that may lie anywhere */
static u32 left(u32 size, u32 attrs)
{
    u32 r = zm_alloc(size, attrs);
    if (!r && !said_mem++)
        gx_say("no memory for %u bytes (%s)", size, attrs & MEMF_CHIP ? "chip" : "any");
    return r;
}
zu32 zx_AllocMem(zu32 size, zu32 attrs)
{
    if (!size || size > 0x7FFFFFF0u)
        return 0;
    if ((attrs & (MEMF_24BITDMA | MEMF_FAST)) == MEMF_24BITDMA)
        attrs |= MEMF_CHIP;             /* (23.45: below 16 MB for old DMA: chip RAM is, always) */
    int chip = (attrs & MEMF_CHIP) != 0;
    /* a block that may lie anywhere: fast RAM as long as Zenix has some, not the room left beside a chip block (23.36) */
    u32 want = chip || nofast ? attrs : attrs | MEMF_FAST, kind = chip ? MEMF_CHIP : MEMF_FAST;
    if (chip && (attrs & MEMF_FAST) && !nofast)
        return 0;                       /* (no memory is both) */
    u32 r = zm_alloc(size, want);
    if (r)
        return r;
    u32 step = chip ? chip_step : fast_step;
    int few = slots_free() <= FEW;
    if (size > step / 2 && few) {       /* an arena big enough for the block and what follows it, rather than a region the
                                         * block alone holds */
        u32 a = (size + 7) & ~7u, m = room(step, chip);
        if (!(a + m > a && region(a + m, kind, 0)) && !(a + step > a && region(a + step, kind, 0)) && !region(a + 64, kind, 0))
            return left(size, attrs);
        return zm_alloc(size, want);
    }
    if (size > step / 2) {              /* a big block: a region of its own */
        struct zmh *h = region((size + 7) & ~7u, kind, 1);
        if (!h)
            return left(size, attrs);
        if (attrs & MEMF_CLEAR)
            zmemset((void *)h->lower, 0, (size + 7) & ~7u);
        return h->lower;
    }
    if (!(few && region(room(step, chip), kind, 0)) && !region(step, kind, 0))
        return left(size, attrs);
    if (chip)
        chip_step = chip_step < 262144 ? chip_step * 2 : chip_step;
    else
        fast_step = fast_step < 524288 ? fast_step * 2 : fast_step;
    return zm_alloc(size, want);
}

void zx_FreeMem(zu32 p, zu32 size)
{
    if (!p || !size)
        return;
    struct zmh *h = zm_header_of(p & ~7u, 1);
    int own = h && h->node.pri == -10, all = own && p == h->lower && size >= h->upper - p && !h->first;
    if (!all && zm_free_in(h, p, size) < 0) {
        static zu8 said;                /* said, and nothing freed: AmigaOS 3.1 goes on as well (measured, D29 16.59) */
        if (said < 8) {
            said++;
            gx_say("FreeMem of %u bytes at %x, which it was never given", size, p);
        }
        return;
    }
    if (own && (all || h->free == h->upper - h->lower)) {      /* a block's own region, all of it free: back to Zenix */
        c_Remove(&h->node);
        late_free();
        late = h;
        if (h->attrs & MEMF_CHIP)       /* (chip RAM is short, and others want it) */
            late_free();
    }
}

u32 gx_alloc(u32 size, u32 attrs) { return zx_AllocMem(size, attrs); }
/* a chip RAM region of its own (20.4: a custom screen's planes, which displayd's CON_HOLD wants as a region): its
 * usable start (8-aligned) and the region's base and size; 0 when there is none (no slot, no chip RAM). Given back
 * with zx_FreeMem(start, size) as every block of its own */
u32 gx_chip_region(u32 size, u32 *base, u32 *rsize)
{
    struct zmh *h = size && size < 0x7FFFFFF0u ? region((size + 7) & ~7u, MEMF_CHIP, 1) : 0;
    if (!h)
        return 0;
    for (int i = 0; i < NPOOL; i++)
        if (arena[i].base == (u8 *)h)
            *base = (u32)h, *rsize = arena[i].size;
    zmemset((void *)h->lower, 0, (size + 7) & ~7u);
    return h->lower;
}

/* AvailMem(attributes d1): the arenas' free bytes and what Zenix's free memory would give (MEMF_LARGEST: the
 * largest of both) */
/* RawPutChar(char d0) (-516): exec's debug output goes to the serial port; here with ZINE_GDEBUG to the error output, a line at a
 * time: a program that stops often says why there (25.6) */
void g_RawPutChar(u32 c)
{
    static char b[100];
    static u8 n;
    static signed char on = -1;
    if (on < 0)
        on = getenv("ZINE_GDEBUG") != 0;
    c &= 0xFF;
    if (!on || !c || c == 13)
        return;
    if (c != 10)
        b[n++] = (char)c;
    if (n && (c == 10 || n == sizeof b - 1))
        b[n] = 0, n = 0, gx_say("debug: %s", b);
}
/* AllocAbs(size d0, location a1) (-204): memory at a fixed address; a guest owns no address of its choosing, so 0 (the
 * autodoc's answer when the memory is taken) */
u32 g_AllocAbs(u32 size, u32 at) { (void)size, (void)at; return 0; }
u32 g_AvailMem(u32 attrs)
{
    if (attrs & MEMF_24BITDMA)
        attrs |= MEMF_CHIP;
    late_free();
    u32 mi[4] = { 0, 0, 0, 0 }, req = attrs & MEMF_REQ, a = 0, big = 0;
    for (struct zmh *h = (struct zmh *)zm_list->head; h->node.succ; h = (struct zmh *)h->node.succ) {
        if ((h->attrs & req) != req || h->node.pri <= ZM_SHOWN)
            continue;
        a += h->free;
        for (struct zchunk *c = h->first; c; c = c->next)
            big = c->bytes > big ? c->bytes : big;
    }
    /* the machine's memory from zine's own call (ZINE_INFO, any process): size, layout, attn, chip total, chip free,
     * fast total, fast free (struct uzine_info); meminfo's first longs are the free chip and fast RAM, not totals
     * (found 2026-12-07 by MUImem's figures: "in use" came out negative) */
    u32 zi[7] = { 0 };
    if (sys_machine(zi, 7) < 0) {
        sys_meminfo(mi);
        zi[3] = zi[4] = mi[0], zi[5] = zi[6] = mi[1];
    }
    u32 z = (attrs & MEMF_CHIP) || nofast ? zi[4] : (attrs & MEMF_FAST) ? zi[6] : zi[4] + zi[6];
    if (attrs & MEMF_TOTAL)
        return (attrs & MEMF_CHIP) || nofast ? zi[3] : (attrs & MEMF_FAST) ? zi[5] : zi[3] + zi[5];
    if (attrs & MEMF_LARGEST)
        return big > z ? big : z;
    return a + z;
}

void c_Alert(zu32 code)
{
    gx_say("Alert %x (the program's memory is damaged or it gave back memory twice)", code);
    sys_exit(3);
}

void *zmemset(void *d, int c, zu32 n) { return memset(d, c, n); }
void *zmemcpy(void *d, const void *s, zu32 n) { memmove(d, s, n); return d; }

/* exec's list calls inside this file, without a call each (23.41) */
static inline void l_remove(struct znode *n) { n->pred->succ = n->succ, n->succ->pred = n->pred; }
static inline u8 *l_remhead(struct zlist *l)
{
    struct znode *n = l->head;
    if (!n->succ)
        return 0;
    l_remove(n);
    return (u8 *)n;
}
static inline void l_addtail(struct zlist *l, struct znode *n)
{
    struct znode *p = l->tailpred;
    n->succ = (struct znode *)&l->tail, n->pred = p, p->succ = n, l->tailpred = n;
}
static inline void l_enqueue(struct zlist *l, struct znode *n)
{
    struct znode *s = l->head;
    while (s->succ && s->pri >= n->pri)
        s = s->succ;
    n->succ = s, n->pred = s->pred, s->pred->succ = n, s->pred = n;
}

/* ---- tasks (12.4) ---- */
#define NTASK 16
struct gt { u8 *tc; u32 sp; u32 stack, stacksize; u8 own; s8 td, id; u32 wake; u32 vwake; u8 vw, moved, lib; u32 fp[19]; };
                                        /* vwake: the vertical-blank count WaitTOF waits for (vw set, 21.1); fp: fp2 to
                                         * fp7 and fpcr while another task runs (23.46) */
static struct gt tasks[NTASK];
u8 zt_fpu;                              /* (bfpu.S's take-over task switch reads it: unused here) */
u8 gx_held;                             /* a switch due while Forbid or Disable held it (gstub.S's Permit, Enable) */
#define THIS ((u8 *)EXEC(ZO_ExecBase_ThisTask))
#define READY ((struct zlist *)(G.exec + ZO_ExecBase_TaskReady))
#define WAITQ ((struct zlist *)(G.exec + ZO_ExecBase_TaskWait))
#define TDN (*(s8 *)(G.exec + ZO_ExecBase_TDNestCnt))
#define IDN (*(s8 *)(G.exec + ZO_ExecBase_IDNestCnt))

static struct gt *gt_cur, *gt_prev;     /* the running task's record and the one's before it: two tasks that take turns
                                         * are not searched for (23.41); checked at each use */
static struct gt *gt_of(u8 *tc)
{
    if (gt_prev && gt_prev->tc == tc)
        return gt_prev;
    if (gt_cur && gt_cur->tc == tc)
        return gt_cur;
    for (int i = 0; i < NTASK; i++)
        if (tasks[i].tc == tc)
            return &tasks[i];
    return 0;
}

/* to task n (already off the lists, state set): the running one's nest counts kept, n's taken (Wait breaks Forbid
 * and Disable: the autodoc), its stack's guard checked */
static u32 since;                       /* the tick the running task got the CPU */
/* tc_Switch and tc_Launch (23.46), called as the CPU leaves a task and comes to one that asks for it, with exec's counters of
 * the quantum (4 frames) as they would be: a meter of the free time reads them */
static void handlers(u8 *cur, u8 *n)
{
    u32 used = (gx_now() - since) / 2;
    P16(G.exec, ZO_ExecBase_Quantum) = 4;
    P16(G.exec, ZO_ExecBase_Elapsed) = (u16)(used < 4 ? 4 - used : 0);
    TDN++;
    if ((P8(cur, 14) & 0x40) && P32(cur, ZO_Task_tc_Switch) && P8(cur, ZO_Task_tc_State) != TS_REMOVED)
        gx_libcall(P32(cur, ZO_Task_tc_Switch), (u32)G.exec, 0, 0, 0, 0);
    if ((P8(n, 14) & 0x80) && P32(n, ZO_Task_tc_Launch))
        gx_libcall(P32(n, ZO_Task_tc_Launch), (u32)G.exec, 0, 0, 0, 0);
    TDN--;
}
/* the stack of a task that ended (gx_task_done), freed by whoever runs next: it may be all of its region, which is then gone at
 * once, from under the code that frees it */
static u32 dead_stk, dead_size;
static void bury(void)
{
    u32 s = dead_stk;
    dead_stk = 0;
    if (s)
        zx_FreeMem(s, dead_size);
}
static void switch_to(u8 *n)
{
    u8 *cur = THIS;
    if (n == cur) {
        P8(n, ZO_Task_tc_State) = TS_RUN;       /* (not left "ready", or its own SetTaskPri lists it a second time: 23.35) */
        return;
    }
    if ((P8(cur, 14) & 0x40) || (P8(n, 14) & 0x80))
        handlers(cur, n);
    since = gx_tick != ~0u ? gx_tick : gx_now();
    struct gt *a = gt_of(cur), *b = gt_of(n);
    gt_prev = a, gt_cur = b;
    a->td = TDN, a->id = IDN;
    EXEC(ZO_ExecBase_ThisTask) = (u32)n;
    TDN = b->td, IDN = b->id;
    P8(n, ZO_Task_tc_State) = TS_RUN;
    if (b->stack && P32(b->stack, 0) != 0x5A475354u && !b->moved) {     /* "ZGST" */
        /* (a program that went over to a stack of its own may use the old one's memory for anything: Messlabor, 23.48) */
        if (b->sp + 2048 < b->stack || b->sp >= b->stack + b->stacksize)
            b->moved = 1;
        else
            gx_die(P32(n, ZO_Node_ln_Name) ? (const char *)P32(n, ZO_Node_ln_Name) : "a task", "overflowed its stack");
    }
    if (G.fpu)
        gx_fpsave(a->fp);
    gx_swap(&a->sp, b->sp);
    bury();
    if (G.fpu)
        gx_fprest(a->fp);
}

/* gx_deferred, when there is anything for it */
static inline void deferred(void)
{
    if (gx_dn || (!gx_asked && gx_blits.fa - 0xDFF0A0u < 0x40))
        gx_deferred();
}
static inline void fold_breaks(void)
{
    u32 b = gx_brk;
    if (b) {
        gx_brk = 0;
        gx_wake(G.main, b);
    }
}

/* the running task gives the CPU to the best ready one, waiting (idle) while none is ready; the running task must be
 * on a list already (ready or waiting) */
static void schedule(void)
{
    for (;;) {
        fold_breaks();
        u8 *n = l_remhead(READY);
        if (n) {
            if (!gx_watching && (((struct zlist *)READY)->head->succ || WAITQ->head->succ))
                gx_watch();             /* (another task may have to take the CPU from this one: 23.46) */
            switch_to(n);
            return;
        }
        gx_idle();
    }
}

/* (23.46) from the alarm: does a ready task want the CPU from the one running, and may it have it? As exec: a better one at
 * once, an equal one after its turn. The program's own code was cut at sp; if a function of the runtime or of a library
 * called that code (a hook, a class's method), its caller is on the stack and is not made for a second task coming in
 * meanwhile: then later */
int gx_wants(u32 sp)
{
    struct znode *h = READY->head;
    u8 *t = THIS;
    struct gt *g = gt_of(t);
    if (!g || !h->succ || h->pri < ((struct znode *)t)->pri || TDN >= 0 || IDN >= 0)
        return 0;
    u32 hi = g->stack + g->stacksize, lo = g->stack;
    if (sp < lo || sp >= hi)            /* (StackSwap) */
        lo = P32(t, ZO_Task_tc_SPLower), hi = P32(t, ZO_Task_tc_SPUpper);
    if (sp < lo + 700 || sp > hi)
        return 0;
    for (u32 p = sp & ~1u; p + 4 <= hi; p += 2)
        if (gx_caller(P32(p, 0)))
            return 0;
    return 1;
}
int gx_better(void)                     /* a better task is ready than the one running */
{
    struct znode *h = READY->head;
    return h && h->succ && P8(THIS, ZO_Task_tc_State) == TS_RUN && h->pri > ((struct znode *)THIS)->pri;
}
/* the task makes way (gstub.S gx_preempt: as if the program had called it where it was cut) */
void gx_yield(void)
{
    struct znode *h = READY->head;
    if (!h->succ || h->pri < ((struct znode *)THIS)->pri)
        return;
    P8(THIS, ZO_Task_tc_State) = TS_READY;
    l_enqueue(READY, (struct znode *)THIS);
    schedule();
}

/* the running task makes way if a ready task is better, unless Forbid or Disable holds it (then gx_held) */
void gx_resched(void)
{
    gx_held = 0;
    struct znode *h = READY->head;
    if (!h->succ || h->pri <= ((struct znode *)THIS)->pri)
        return;
    if (P8(THIS, ZO_Task_tc_State) != TS_RUN)   /* (every task waits, this one's idle loop runs: it finds the ready one itself. On */
        return;                         /* both lists the waiting one would run for ever: AHI's unit process, d141) */
    if (TDN >= 0 || IDN >= 0) {
        gx_held = 1;
        return;
    }
    P8(THIS, ZO_Task_tc_State) = TS_READY;
    l_enqueue(READY, (struct znode *)THIS);
    schedule();
}

/* signals to a task without a switch: a waiting task whose wait they meet becomes ready */
void gx_wake(u8 *t, u32 sigs)
{
    if (!t)
        return;
    P32(t, ZO_Task_tc_SigRecvd) |= sigs;
    if (P8(t, ZO_Task_tc_State) == TS_WAIT && (P32(t, ZO_Task_tc_SigRecvd) & P32(t, ZO_Task_tc_SigWait))) {
        l_remove((struct znode *)t);
        P8(t, ZO_Task_tc_State) = TS_READY;
        l_enqueue(READY, (struct znode *)t);
        if (!gx_watching && P8(THIS, ZO_Task_tc_State) == TS_RUN)
            gx_watch();                 /* (the running one may compute on: 23.46) */
    }
}

/* gx_resched, when a ready task is there at all */
static inline void resched(void)
{
    struct znode *h = READY->head;
    if (h->succ && h->pri > ((struct znode *)THIS)->pri)
        gx_resched();
    else
        gx_held = 0;
}
void c_Signal(u8 *t, u32 sigs)
{
    if (gx_async) {
        gx_defer(0, t, sigs);
        return;
    }
    gx_wake(t, sigs);
    resched();
}

/* task exceptions, as the blob's (btask.c excepts): at SetExcept, SetSignal and Wait */
#define EXCODE(t) P32(t, 42)            /* tc_ExceptCode; tc_ExceptData at 38 (exec/tasks.h) */
static void excepts(u8 *t)
{
    u32 got;
    while (EXCODE(t) && (got = P32(t, ZO_Task_tc_SigRecvd) & P32(t, ZO_Task_tc_SigExcept))) {
        P32(t, ZO_Task_tc_SigRecvd) &= ~got;
        P32(t, ZO_Task_tc_SigExcept) &= ~got;
        P32(t, ZO_Task_tc_SigExcept) |= gx_libcall(EXCODE(t), (u32)G.exec, got, 0, 0, P32(t, 38));
    }
}

u32 c_Wait(u32 mask)
{
    u8 *t = THIS;
    for (;;) {
        if ((gx_vbl.head && gx_vbl.head->succ) || gx_tblate || gx_inputdev || gx_audio_on)
            gx_ints_poll();             /* (a program that never waits long: its interrupts too) */
        deferred();
        fold_breaks();
        u32 ex = EXCODE(t) ? P32(t, ZO_Task_tc_SigExcept) : 0;
        if (ex)
            excepts(t);
        if (P32(t, ZO_Task_tc_SigRecvd) & mask) {
            resched();                  /* (22.6: a better task an interrupt has woken goes first, or one whose signal
                                         * is always there already keeps the CPU: a scope slower than the frames) */
            u32 got = P32(t, ZO_Task_tc_SigRecvd) & mask;
            P32(t, ZO_Task_tc_SigRecvd) &= ~got;
            return got;
        }
        /* what the program drew is shown before it waits (12.5); one that waits for the next frame, when a picture costs
         * more than two of them: after as long as the last one took, the pictures between left out (23.48), so the program keeps its speed */
        if (gx_tof && gx_rest >= 8 && gx_now() - gx_shown < gx_rest / 2)
            gx_watch();
        else
            gx_flush_all();
        gx_tof = 0;
        P32(t, ZO_Task_tc_SigWait) = mask | ex;
        P8(t, ZO_Task_tc_State) = TS_WAIT;
        l_addtail(WAITQ, (struct znode *)t);
        schedule();
    }
}

u32 c_SetSignal(u32 nw, u32 mask)
{
    if (!gx_async) {
        deferred();
        fold_breaks();
        gx_pump();                      /* a program that polls (SetSignal(0, 0), CheckSignal) sees its input too */
        gx_resched();
    }
    u8 *t = THIS;
    u32 old = P32(t, ZO_Task_tc_SigRecvd);
    P32(t, ZO_Task_tc_SigRecvd) = (old & ~mask) | (nw & mask);
    if (P32(t, ZO_Task_tc_SigExcept) && !gx_async)
        excepts(t);
    return old;
}

u32 c_SetExcept(u32 nw, u32 mask)
{
    u8 *t = THIS;
    u32 old = P32(t, ZO_Task_tc_SigExcept);
    P32(t, ZO_Task_tc_SigExcept) = (old & ~mask) | (nw & mask);
    if (!gx_async)
        excepts(t);
    return old;
}

u32 c_AllocSignal(u32 n)
{
    s32 want = (s8)n;
    u8 *t = THIS;
    u32 alloc = P32(t, ZO_Task_tc_SigAlloc);
    for (s32 i = want < 0 ? 31 : want; i >= (want < 0 ? 16 : want); i--)
        if (!(alloc & (1u << i))) {
            P32(t, ZO_Task_tc_SigAlloc) = alloc | 1u << i;
            P32(t, ZO_Task_tc_SigRecvd) &= ~(1u << i);
            return (u32)i;
        }
    return (u32)-1;
}

void c_FreeSignal(s8 n)
{
    if (n >= 16 && n < 32)
        P32(THIS, ZO_Task_tc_SigAlloc) &= ~(1u << n);
}

u32 c_FindTask(const char *name)
{
    if (!name)
        return (u32)THIS;
    const char *me = (const char *)P32(THIS, ZO_Node_ln_Name);
    if (me && !strcmp(me, name))
        return (u32)THIS;
    u32 r = c_FindName(READY, name);
    return r ? r : c_FindName(WAITQ, name);
}

u32 g_SetTaskPri(u8 *t, s32 pri)
{
    s8 old = ((struct znode *)t)->pri;
    ((struct znode *)t)->pri = (s8)pri;
    if (P8(t, ZO_Task_tc_State) == TS_READY) {
        l_remove((struct znode *)t);
        l_enqueue(READY, (struct znode *)t);
    }
    gx_resched();
    return (u32)(s32)old;
}

/* a task's record and its first stack: t the Task (or Process) the program made (0: one of size bytes is made here),
 * its stack [lo, hi) the program's (stack 0) or made here; the first swap into it lands in gx_task_entry, which jumps
 * to pc with finalpc as its return address */
static u8 *task_add(u8 *t, u32 pc, u32 finalpc)
{
    struct gt *g = 0;
    for (int i = 0; i < NTASK && !g; i++)
        if (!tasks[i].tc)
            g = &tasks[i];
    if (!g) {
        gx_say("more than %d tasks", NTASK);
        return 0;
    }
    extern void gx_task_end(void);
    u32 *sp = (u32 *)(P32(t, ZO_Task_tc_SPReg) & ~3u);
    *--sp = finalpc ? finalpc : (u32)gx_task_end;
    *--sp = pc;
    *--sp = (u32)gx_task_entry;
    for (int k = 0; k < 11; k++)
        *--sp = 0;
    zmemset(g, 0, sizeof *g);
    g->tc = t;
    g->sp = (u32)sp;
    g->lib = gx_in_lib(pc);
    g->td = -1, g->id = -1;
    if (P32(t, ZO_Task_tc_SPLower) && P32(t, ZO_Task_tc_SPLower) + 4 < (u32)sp) {
        g->stack = P32(t, ZO_Task_tc_SPLower);
        if (P32(g->stack, 0) != 0x5A475354u)
            g->stack = 0;               /* the program's own stack: no guard of ours there */
    }
    if (!P32(t, ZO_Task_tc_MemEntry))   /* (a program's own list, of what is freed with its task, stays: the autodoc) */
        zl_new((struct zlist *)(t + ZO_Task_tc_MemEntry), 10);
    P8(t, ZO_Task_tc_State) = TS_READY;
    l_enqueue(READY, (struct znode *)t);
    return t;
}

/* a process not entered yet: d0 and a0 at its entry (its first registers' d2 and a2: gx_task_entry) */
void gx_task_args(u8 *t, u32 args, u32 len)
{
    struct gt *g = gt_of(t);
    if (g)
        P32(g->sp, 0) = len, P32(g->sp, 24) = args;
}

/* a child's stack: above the stack its maker runs on where an arena has the room, as AmigaOS's first fit gives it. SAS/C's
 * stack check holds sp against its main process's stack base in every process of the program (25.4). From the top of the
 * highest free chunk; without one from a region of its own, which Zenix puts into the highest gap it fits in: main_stack left
 * one there. Without that either anywhere */
static u32 stack_above(u32 size)
{
    u32 here = (u32)&size, n = (size + 7) & ~7u, best = 0;
    struct zmh *from = 0;
    for (struct zmh *h = (struct zmh *)zm_list->head; h->node.succ; h = (struct zmh *)h->node.succ) {
        if (h->node.pri || !(h->attrs & MEMF_FAST) || h->upper < here || h->free < n)
            continue;
        for (struct zchunk *c = h->first; c; c = c->next) {
            u32 at = (u32)c + c->bytes - n;
            if (c->bytes >= n && at > here && at > best)
                best = at, from = h;
        }
    }
    if (!best) {
        struct zmh *h = !nofast && slots_free() > FEW ? region(n, MEMF_FAST, 1) : 0;
        if (h && h->lower > here)
            return h->lower;
        if (h)
            zx_FreeMem(h->lower, n);
        return gx_alloc(size, MEMF_PUBLIC);
    }
    for (struct zchunk **pp = &from->first, *c; (c = *pp); pp = &c->next)
        if (best >= (u32)c && best < (u32)c + c->bytes) {
            if (best == (u32)c)
                *pp = c->next;
            else
                c->bytes -= n;
            from->free -= n;
            break;
        }
    return best;
}

/* the main process's stack: with memory protection Zenix hands its memory out from the top down, and every later stack would
 * lie below this one. So it is taken with a gap above it, given back at once: a child's stack finds room there */
static u32 main_stack(u32 size)
{
    void *gap = nofast ? 0 : sys_memalloc(65536);
    u32 s = gx_alloc(size, MEMF_PUBLIC);
    if (gap)
        sys_memfree(gap);
    if (gap && s > (u32)gap) {          /* (from the bottom up: no gap wanted) */
        zx_FreeMem(s, size);
        s = gx_alloc(size, MEMF_PUBLIC);
    }
    return s;
}

#define TASKSTK 8192                    /* the runtime's own part of a task's stack (22.6, below) */
u8 *gx_task_new(u32 size, const char *name, s32 pri, u32 stack, u32 pc, u32 finalpc, u8 type)
{
    bury();
    u8 *t = (u8 *)gx_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
    u32 room = pc ? TASKSTK : 0;        /* (a process a program makes: room for the runtime's own code, as AddTask's; its
                                         * tc_SPLower is where its own stack ends. The main one has 32 KB at least) */
    u8 *s = (u8 *)(pc ? stack_above(stack + room) : main_stack(stack));
    if (!t || !s) {
        if (t)
            zx_FreeMem((u32)t, size);
        if (s)
            zx_FreeMem((u32)s, stack + room);
        return 0;
    }
    P32(s, 0) = 0x5A475354u;            /* the guard at its bottom */
    P8(t, ZO_Node_ln_Type) = type;
    P8(t, ZO_Node_ln_Pri) = (u8)pri;
    P32(t, ZO_Node_ln_Name) = (u32)name;
    P32(t, ZO_Task_tc_SPLower) = (u32)s + room;
    P32(t, ZO_Task_tc_SPUpper) = (u32)s + room + stack;
    P32(t, ZO_Task_tc_SPReg) = (u32)s + room + stack;
    P32(t, ZO_Task_tc_SigAlloc) = 0xFFFF;
    if (!pc) {                          /* the main task: its record only (gx_run enters it) */
        struct gt *g = &tasks[0];
        g->tc = t, g->stack = (u32)s, g->stacksize = stack, g->own = 1, g->td = -1, g->id = -1;
        zl_new((struct zlist *)(t + ZO_Task_tc_MemEntry), 10);
        P8(t, ZO_Task_tc_State) = TS_RUN;
        EXEC(ZO_ExecBase_ThisTask) = (u32)t;
        return t;
    }
    if (type == NT_PROCESS) {           /* 4(sp) at its entry: the stack's size, as for the main program (23.19) */
        u32 top = (u32)s + room + stack - 4;
        P32(top, 0) = stack;
        P32(t, ZO_Task_tc_SPReg) = P32(t, ZO_Process_pr_ReturnAddr) = top;
    }
    if (!task_add(t, pc, finalpc))
        return 0;
    struct gt *g = gt_of(t);
    g->stack = (u32)s, g->stacksize = stack + room, g->own = 1;
    return t;
}

/* AddTask(task a1, initialPC a2, finalPC a3): the program's Task with its stack in tc_SPReg. The runtime's own code runs
 * on the task's stack, where AmigaOS's display and file work is done by other tasks: a stack of 3000 bytes, plenty
 * there, overflows here (HippoPlayer's scopes). So the task runs on a stack of ours, TASKSTK bytes bigger and with the
 * guard at its bottom, what the program had put on its own copied; tc_SPLower and tc_SPUpper stay the program's (it may
 * free its memory by them) (22.6) */
u32 g_AddTask(u8 *t, u32 pc, u32 finalpc)
{
    if (!t)
        return 0;
    u32 lo = P32(t, ZO_Task_tc_SPLower), hi = P32(t, ZO_Task_tc_SPUpper), sp = P32(t, ZO_Task_tc_SPReg), stk = 0, size = 0;
    if (lo < sp && sp <= hi) {
        size = ((hi - lo + 7) & ~7u) + TASKSTK;
        if (!(stk = stack_above(size)))
            return 0;
        P32(stk, 0) = 0x5A475354u;
        u32 top = stk + size - ((hi - sp + 3) & ~3u);
        memcpy((void *)top, (void *)sp, hi - sp);
        P32(t, ZO_Task_tc_SPReg) = top;
    }
    if (!task_add(t, pc, finalpc)) {
        if (stk)
            zx_FreeMem(stk, size);
        return 0;
    }
    if (stk) {
        struct gt *g = gt_of(t);
        g->stack = stk, g->stacksize = size, g->own = 1;
    }
    gx_watch();
    gx_resched();
    return (u32)t;
}

/* a task ends (RemTask, its code returned, Exit in a process that is not the main one): off every list, its memory
 * (the stack we made, its tc_MemEntry lists) freed, the CPU to another. The main task's end ends the guest. */
static int main_gone;                   /* the main task ended while others lived (14.5, review 5): its return code */
static u32 main_rc;
/* a library's own helper (its code in the library: MUI's classes start such, and they wait for ever) does not keep the
 * guest: what it serves is the program (23.49). While a window is open it does: it may be the helper's */
static int others(void)
{
    int helper = 0;
    for (int k = 0; k < 2; k++)
        for (struct znode *n = (k ? WAITQ : READY)->head; n->succ; n = n->succ) {
            struct gt *g = gt_of((u8 *)n);
            if (!g || !g->lib)
                return 1;
            helper = 1;
        }
    return helper && gx_any_win();
}
void gx_task_done(u32 rc)
{
    u8 *t = THIS;
    bury();
    if ((t == G.main || main_gone) && !others())
        gx_exit(main_gone ? main_rc : rc);
    if (t == G.main) {                  /* a detached task lives on: the guest ends with the last one, and the shell
                                         * that started it gets its prompt back (zine ends) */
        main_gone = 1, main_rc = rc;
        if (gx_zine_pid > 0) {          /* its return code for zine first (15.2: zine ends with it), then the signal */
            char f[300];                /* (T:'s folder, checked to be the user's own and no link; a new file) */
            snprintf(f, sizeof f, "%s/detach.%d", gx_tdir(), gx_zine_pid);
            sys_unlink(f);
            int fd = sys_open(f, O_WRONLY | O_CREAT | O_EXCL);
            if (fd >= 0) {
                u8 b = (u8)rc;
                sys_write(fd, &b, 1);
                sys_close(fd);
            }
            sys_killsig(gx_zine_pid, SIGUSR1);
        }
    }
    struct gt *g = gt_of(t);
    P8(t, ZO_Task_tc_State) = TS_REMOVED;
    struct zlist *me = (struct zlist *)(t + ZO_Task_tc_MemEntry);
    for (u8 *ml; (ml = l_remhead(me));) {     /* MemList: 14 node, 2 count, then {addr, length} */
        u32 n = P16(ml, 14);
        for (u32 k = 0; k < n && k < 64; k++)
            zx_FreeMem(P32(ml, 16 + 8 * k), P32(ml, 20 + 8 * k));
        zx_FreeMem((u32)ml, 16 + 8 * n);        /* (the list too, as FreeEntry) */
    }
    u32 stk = g && g->own ? g->stack : 0, ss = g ? g->stacksize : 0;
    if (g)
        g->tc = 0;
    /* the stack this code runs on is freed after the switch away (bury) */
    u8 *n;
    for (;;) {
        fold_breaks();
        if ((n = l_remhead(READY)))
            break;
        if (main_gone && !others())
            gx_exit(main_rc);
        gx_idle();
    }
    dead_stk = stk, dead_size = ss;
    struct gt *b = gt_of(n);
    EXEC(ZO_ExecBase_ThisTask) = (u32)n;
    TDN = b->td, IDN = b->id;
    P8(n, ZO_Task_tc_State) = TS_RUN;
    u32 dummy;
    gx_swap(&dummy, b->sp);
    for (;;)
        ;
}

void g_RemTask(u8 *t)
{
    if (!t || t == THIS)
        gx_task_done(0);
    struct gt *g = gt_of(t);
    if (!g)
        return;
    l_remove((struct znode *)t);
    P8(t, ZO_Task_tc_State) = TS_REMOVED;
    if (g->own)
        zx_FreeMem(g->stack, g->stacksize);
    g->tc = 0;
}

/* ---- the idle wait (12.4): the display's events and Delay's sleepers until a task is ready ---- */
void gx_sleeper(u8 *t, u32 at)
{
    struct gt *g = gt_of(t);
    if (g)
        g->wake = at ? at : 1;
}

void gx_no_sleeper(u8 *t) { struct gt *g = gt_of(t); if (g) g->wake = 0; }
int gx_alive(u8 *t) { return gt_of(t) != 0; }
#define NPF 32                          /* items one SYS_evwait takes */
void gx_net_look(void)
{
    static u32 last = ~0u;
    u32 now = gx_now();
    if (!gx_bs || now == last)
        return;
    last = now;
    struct pollfd pf[NPF];
    int n = gx_bs->fds(pf, NPF);
    if (n && sys_evwait(pf, (u32)n, 0) > 0)
        gx_bs->after(pf, n);
}

/* WaitTOF's wait (21.1): SIGF_SINGLE to task t when the vertical-blank count reaches vc */
u8 gx_tof;                              /* the next Wait is WaitTOF's (23.48) */
void gx_vsleeper(u8 *t, u32 vc)         /* (vc ~0: the wait cancelled) */
{
    struct gt *g = gt_of(t);
    if (g)
        g->vwake = vc, g->vw = vc != ~0u;
}
/* the earliest vertical-blank count something waits for (a task's WaitTOF, a screen buffer's messages): 1 and *vc,
 * else 0; with now (the count, or -1 not asked yet) the tasks whose count came are woken */
static int vdue(u32 *vc, s32 now)
{
    int any = 0;
    u32 best = 0;
    for (int i = 0; i < NTASK; i++) {
        struct gt *g = &tasks[i];
        if (!g->tc || !g->vw)
            continue;
        if (now >= 0 && (s32)(((u32)now - g->vwake) << 1) >= 0) {
            g->vw = 0;
            gx_wake(g->tc, SIGF_SINGLE);
            continue;
        }
        if (!any || (s32)((g->vwake - best) << 1) < 0)
            best = g->vwake;
        any = 1;
    }
    u32 z;
    if (gx_zs && gx_zs->vnext(&z)) {
        if (now >= 0 && (s32)(((u32)now - z) << 1) >= 0) {
            gx_zs->vdue((u32)now);
            if (gx_zs->vnext(&z) && (!any || (s32)((z - best) << 1) < 0))
                best = z, any = 1;
        } else if (!any || (s32)((z - best) << 1) < 0)
            best = z, any = 1;
    }
    *vc = best;
    return any;
}
static void vgone(void)                 /* the display gone: WaitTOF's tasks woken, the buffers' messages replied */
{
    for (int i = 0; i < NTASK; i++)
        if (tasks[i].tc && tasks[i].vw)
            tasks[i].vw = 0, gx_wake(tasks[i].tc, SIGF_SINGLE);
    if (gx_zs)
        gx_zs->vdue(~0u);
}
static u32 sleepers(u32 now)            /* Delay's tasks whose time came are woken; the next one's time, or 0 */
{
    u32 soon = 0;
    for (int i = 0; i < NTASK; i++) {
        struct gt *g = &tasks[i];
        if (!g->tc || !g->wake)
            continue;
        if ((s32)(now - g->wake) >= 0) {
            g->wake = 0;
            gx_wake(g->tc, SIGF_SINGLE);
        } else if (!soon || (s32)(g->wake - soon) < 0)
            soon = g->wake;
    }
    return soon;
}
void gx_wakes(void)                     /* what the idle loop wakes, while a task computes (23.46; gres.c's look) */
{
    u32 vc;
    sleepers(gx_now());
    if (vdue(&vc, -1)) {
        s32 now = sys_vblank(CONV_ASK);
        if (now >= 0)
            vdue(&vc, now);
    }
}
void gx_idle(void)
{
    gx_watching = 0;                    /* (23.19) */
    for (;;) {
        gx_deferred();
        gx_pump_now();
        u32 vc;
        if (vdue(&vc, -1)) {            /* (21.1: a vertical blank awaited: the count's tasks and messages first) */
            s32 now = sys_vblank(CONV_ASK);
            if (now < 0)
                vgone();                /* (no display any more: every wait ends now) */
            else
                vdue(&vc, now);
        }
        u32 now = gx_now(), soon = sleepers(now);
        if (gx_zc)
            gx_zc->drain();             /* console windows' keys: their echo, Ctrl-C (19.4) */
        gx_reads_due();                 /* reads by packet (23.44) */
        gx_notify_due(now);             /* files watched (23.44) */
        s32 t4 = gx_ints(now);
        fold_breaks();
        if (READY->head->succ) {
            if (gx_zs)                  /* (it may draw on its screen from here on without a call: AS-Quadrille) */
                gx_watch();
            return;
        }
        /* at most 20 ticks: a Ctrl-C that came between the look above and the wait is seen within 0.2 s (a signal
         * that arrives during the wait ends it at once, -EINTR) */
        s32 ticks = soon ? (s32)(soon - now) : 20, t2 = gx_timer_soon(now), t3 = gx_intui_soon(now);
        if (t2 >= 0 && t2 < ticks)
            ticks = t2;
        if (t3 >= 0 && t3 < ticks)
            ticks = t3;
        if (t4 >= 0 && t4 < ticks)
            ticks = t4;
        if (ticks > 20)
            ticks = 20;
        if (ticks < 1)
            ticks = 1;
        if (vdue(&vc, -1)) {            /* the next thing due is a vertical blank (at most 100 ms on): its wait */
            if (sys_vblank(vc & 0x7FFFFFFFu) == -ENODEV)
                vgone();
            continue;
        }
        struct pollfd pf[NPF] = { { gx_dpy_port(), POLLPORT | POLLRDBAND, 0 } };   /* (a descriptor -1: ignored) */
        int n = 1 + (gx_zc ? gx_zc->fds(pf + 1, 4) : 0);
        int ns = gx_bs ? gx_bs->fds(pf + n, NPF - n) : 0;        /* sockets that calls wait for (25) */
        if (sys_evwait(pf, (u32)(n + ns), ticks) > 0 && ns)
            gx_bs->after(pf + n, ns);
    }
}

/* ---- ports (12.4): PA_SIGNAL, PA_IGNORE and (17.12) PA_SOFTINT ---- */
void gx_port_init(u8 *p, u8 *task, u32 sig)
{
    P8(p, ZO_Node_ln_Type) = NT_MSGPORT;
    P8(p, ZO_MsgPort_mp_Flags) = 0;
    P8(p, ZO_MsgPort_mp_SigBit) = (u8)sig;
    P32(p, ZO_MsgPort_mp_SigTask) = (u32)task;
    zl_new((struct zlist *)(p + ZO_MsgPort_mp_MsgList), NT_MESSAGE);
}

/* (the type is set before the message is queued: a PA_SOFTINT port's code runs inside the put and must see
 * NT_REPLYMSG on a reply, as exec's ReplyMsg sets it first) */
static int is_soft(const u8 *p) { return p && (P8(p, ZO_MsgPort_mp_Flags) & 3) == 1; }
static void put(u8 *p, u8 *m, u8 type)
{
    if (p == gx_hport || p == gx_cport || p == gx_vport || p == gx_fport) {   /* the console's port (23.7), the volume's (23.9), the files' (25.3): answered at once; a reply to it ends there */
        if (type == NT_MESSAGE)
            gx_packet(p, m);
        return;
    }
    P8(m, ZO_Node_ln_Type) = type;
    int soft = is_soft(p), was = soft ? gx_ints_hold(1) : 0;    /* (an interrupt may put to it: one soft interrupt at a time) */
    l_addtail((struct zlist *)(p + ZO_MsgPort_mp_MsgList), (struct znode *)m);
    if (soft) {
        gx_softint(p);
        gx_ints_hold(was);
        if (gx_held && !was && !gx_async)
            resched();                  /* (whom it signalled may be the better task) */
    } else if ((P8(p, ZO_MsgPort_mp_Flags) & 3) == 0)
        c_Signal((u8 *)P32(p, ZO_MsgPort_mp_SigTask), 1u << (P8(p, ZO_MsgPort_mp_SigBit) & 31));
}
void c_PutMsg(u8 *p, u8 *m)
{
    if (gx_async && !is_soft(p))        /* (a soft interrupt's port at once: a player feeds audio.device from it, d141) */
        gx_defer(1, p, (u32)m);
    else
        put(p, m, NT_MESSAGE);
}
/* PA_SOFTINT (17.12 finding 1): the port's soft interrupt's code at once (a1 is_Data, a6 ExecBase), on whichever task
 * put the message, as exec runs it after the PutMsg; it may put and reply messages, never wait. Other ports: nothing */
void gx_softint(u8 *p)
{
    if ((P8(p, ZO_MsgPort_mp_Flags) & 3) == 1 && P32(p, ZO_MsgPort_mp_SigTask)) {
        u8 *is = (u8 *)P32(p, ZO_MsgPort_mp_SigTask);   /* (mp_SoftInt shares mp_SigTask's place) */
        IDN++;                          /* (an interrupt: no task switch meanwhile) */
        gx_libcall(P32(is, 18), (u32)G.exec, 0, 0, 0, P32(is, 14));
        IDN--;
    }
}

u32 c_GetMsg(u8 *p)
{
    struct zlist *l = (struct zlist *)(p + ZO_MsgPort_mp_MsgList);
    if (!l->head->succ && !gx_async) {
        deferred();                     /* (22.6: what its interrupts have sent too) */
        fold_breaks();
        gx_pump();                      /* a program that polls its window's port gets its input (3.2) */
        resched();
    }
    if (!is_soft(p))
        return (u32)l_remhead(l);
    int was = gx_ints_hold(1);          /* (an interrupt puts to it at once: not in the middle of this) */
    u32 m = (u32)l_remhead(l);
    gx_ints_hold(was);
    return m;
}

void c_ReplyMsg(u8 *m)
{
    if (m && gx_async && !is_soft((u8 *)P32(m, ZO_Message_mn_ReplyPort))) {
        gx_defer(2, m, 0);
        return;
    }
    if (!m || gx_imsg_reply(m))
        return;
    u8 *rp = (u8 *)P32(m, ZO_Message_mn_ReplyPort);
    if (!rp) {
        P8(m, ZO_Node_ln_Type) = NT_FREEMSG;
        return;
    }
    put(rp, m, NT_REPLYMSG);
}

u32 c_WaitPort(u8 *p)
{
    struct zlist *l = (struct zlist *)(p + ZO_MsgPort_mp_MsgList);
    while (!l->head->succ) {
        gx_pump();
        if (l->head->succ)
            break;
        c_Wait(1u << (P8(p, ZO_MsgPort_mp_SigBit) & 31));
    }
    return (u32)l->head;
}

u32 c_CreateMsgPort(void)
{
    u8 *p = (u8 *)gx_alloc(ZO_MsgPort_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);
    if (!p)
        return 0;
    u32 s = c_AllocSignal((u32)-1);
    if (s == (u32)-1) {
        zx_FreeMem((u32)p, ZO_MsgPort_SIZEOF);
        return 0;
    }
    gx_port_init(p, THIS, s);
    return (u32)p;
}

void c_DeleteMsgPort(u8 *p)
{
    if (!p)
        return;
    c_FreeSignal(P8(p, ZO_MsgPort_mp_SigBit));
    zx_FreeMem((u32)p, ZO_MsgPort_SIZEOF);
}

#define PORTS ((struct zlist *)(G.exec + ZO_ExecBase_PortList))
u32 g_AddPort(u8 *p)                    /* (d0: bmore.c c_AddPort) */
{
    struct zlist *l = (struct zlist *)(p + ZO_MsgPort_mp_MsgList);
    zl_new(l, l->type);                 /* the list's type byte stays: FileMaster keeps its port in 32 bytes, a name after it */
    P8(p, ZO_Node_ln_Type) = NT_MSGPORT;
    l_enqueue(PORTS, (struct znode *)p);
    return (u32)PORTS;
}
void g_RemPort(u8 *p) { if (p) l_remove((struct znode *)p); }
u32 g_FindPort(const char *n) { return n ? c_FindName(PORTS, n) : 0; }

/* ---- semaphores: one owner (nested), others wait their turn (exclusive only in this milestone) ---- */
#define SS_NestCount 14
#define SS_Owner 40
#define SS_QueueCount 44
void g_InitSemaphore(u8 *s)
{
    zmemset(s, 0, ZO_SignalSemaphore_SIZEOF);
    P8(s, ZO_Node_ln_Type) = 15;        /* NT_SIGNALSEM */
    P16(s, SS_QueueCount) = 0xFFFF;
}
u32 g_AttemptSemaphore(u8 *s)
{
    if (P32(s, SS_Owner) && P32(s, SS_Owner) != (u32)THIS)
        return 0;
    P32(s, SS_Owner) = (u32)THIS;
    P16(s, SS_NestCount)++;
    return 1;
}
void g_ObtainSemaphore(u8 *s)
{
    while (!g_AttemptSemaphore(s)) {    /* the owner runs on when this task waits a moment */
        gx_sleeper(THIS, gx_now() + 1);
        c_Wait(SIGF_SINGLE);
    }
}
void g_ReleaseSemaphore(u8 *s)
{
    if (P32(s, SS_Owner) == (u32)THIS && P16(s, SS_NestCount) && !--P16(s, SS_NestCount))
        P32(s, SS_Owner) = 0;
}

/* ---- caches: after code was written (a loaded program, a library), the kernel flushes them (12.3, GUEST_CACHE) ---- */
void g_CacheClearU(void) { sys3(103, 2, 0, 0); }
void zx_CacheClearU(void) { g_CacheClearU(); }    /* (bres.c's MakeFunctions) */
/* the caches are Zenix's: flushed, never switched; the answer is what the CPU has on (a 68040 or 68060: both caches,
 * copyback; the 68020 and 68030: the instruction cache) */
u32 g_CacheControl(u32 bits, u32 mask)
{
    (void)bits, (void)mask;
    sys3(103, 2, 0, 0);
    return G.attn & 0x88 ? 0x80000101u : 1;
}

