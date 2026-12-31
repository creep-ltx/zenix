/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
#include "mmu.h"
#include "hw.h"
#include "pointer.h"
#define ZENIX_KERNEL_CARD
#include "card.h"

/* DESIGN D38 section 3.4, step 2: a console in graphics mode, handed to a display server (displayd), as Linux gives a
 * console to X. SYS_console's CON_GRAB (root; the console named by a descriptor) gives the caller a new descriptor:
 * while that console is shown, the Copper runs the caller's list, the kernel draws nothing there (gfx_up() is 0),
 * and every key but the console switches (Amiga+F1..F10), and the mouse, are records in a ring the descriptor reads
 * (struct ugevent; poll says POLLIN). The keymap stays in the kernel: a key's record carries its characters.
 *
 * Switching away waits for the server's yes (Linux's VT_PROCESS): Amiga+Fn on the grabbed console puts GEV_RELEASE
 * (a number) in the ring; the server finishes its blit, stops using the blitter and answers CON_GACK with that
 * number; then the kernel shows the text console. No answer within 1 s: the kernel switches anyway and says so in
 * the log (a server that ignores this is a bug, not a hang). Back again: GEV_ACQUIRE, and the server may use the
 * blitter again; its bitplanes were never touched.
 *
 * The pointer is hardware sprite 0, the server's image in its chip RAM (its Copper list points SPR0PT at it each
 * frame). The 100 Hz tick adds the mouse's movement to the pointer's place and latches the buttons' changes; the
 * vertical-blank interrupt writes the image's two control words when the place changed (before sprite DMA reads
 * them, once a frame), so the pointer never freezes while the server or a disk transfer is busy: two words of
 * position, no drawing (the two reviews of 2026-11-04 accepted this in an interrupt, in the vertical blank). Moves
 * and buttons become GEV_POINTER records in kwork (gcon_work), merged while unread; a press and a release between
 * two runs of kwork are both told. The grab ends at the descriptor's last close and when the server ends (its chip
 * RAM goes with it; SYS_memfree refuses the regions the grab uses): the kernel's Copper list, sprites off, the text
 * drawn again.
 *
 * A server that does not answer within 1 s may still be writing the blitter's registers (a user process can be
 * preempted half-way through a blit's set-up), so after a forced switch the kernel draws with the CPU only until the
 * server answers that release (late, CON_GACK still takes it) or ends.
 *
 * Process context: the key path (kbd_work through kwork, CON_INPUT), gcon_work (kwork), con_switch and the system
 * calls; the kernel is not preempted, so the ring has one writer at a time. Interrupts: the tick writes px, py and
 * the button bits, the vertical blank the sprite's control words; process context writes those words only with
 * interrupts masked. */

#define GQN 64                  /* records in the ring (1 KB) */
#define GQ_CTL (2 + NHOLD)       /* slots kept for GEV_RELEASE, GEV_ACQUIRE and each hold's GEV_GONE: input never
                                 * takes them */
#define G_AWAY 0                /* another console is shown */
#define G_SHOWN 1               /* the grabbed console is shown: the server has the screen and the blitter */
#define G_RELEASING 2           /* asked to let go (GEV_RELEASE), until CON_GACK or the deadline */
#define G_HZ 100
#define WHEEL_UP 0x7A           /* D135: the mouse's wheel, a step each: GEV_KEY codes no keyboard sends (NewMouse's), no */
#define WHEEL_DOWN 0x7B         /* character, never "up"; the display server gives them to the window under the pointer */

struct gcon {
    struct file *file;          /* the descriptor CON_GRAB gave */
    int pid;
    u8 con, state, target;
    u16 seq;                    /* the last GEV_RELEASE's number */
    u32 deadline;               /* G_RELEASING: the tick at which the switch happens anyway */
    u32 cop;                    /* the server's Copper list */
    volatile u16 *spr;          /* its sprite 0: the two control words */
    u16 sprh;
    struct umouse m;            /* (D61) CON_MOUSE's setting: the pointer's units and bounds (m.w, m.h), its speed
                                 * and acceleration, the sprite's scale (m.shift) and hot spot; m.x, m.y unused */
    volatile short px, py;        /* the pointer in its units (the vertical blank): fx, fy >> 8 */
    s32 fx, fy;                 /* (D61) the pointer in 1/256ths of its units: the fraction of slow moves kept */
    volatile u16 btn;           /* its buttons, as GQ_*BUTTON bits (the tick) */
    volatile u16 bdown, bup;    /* buttons pressed, released since kwork last looked (the tick latches them) */
    u8 forced;                  /* switched away without the server's answer: the kernel draws with the CPU */
    const volatile u32 *busy;   /* D139 3: not 0 there: the server is writing the blitter's registers itself (0: none named) */
    u8 chk;                     /* D69: a checked grab (no chips' page: CON_BLIT, CON_COPPER; cop is stub 0) */
    short lx, ly;                 /* what the ring was last told */
    u16 lbtn;
    u16 lost;                   /* input records dropped (a full ring): GEV_LOST says how many */
    u16 head, tail;
    slotmask wait;              /* the slots polling or reading the descriptor */
    struct { u32 base, size; int pid; } hold[NHOLD];   /* D55: regions a screen shows; pid 0 and base set: the owner
                                                        * ended, the block is the grab's process's until CON_HOLD 0 */
    u32 hblk[NHOLD];            /* D139 14: the block each lies in: itself, or its owner's data block */
    struct ugevent q[GQN];
};
static struct gcon *gc;
static u8 redraw_to;            /* a close with interrupts off (proc_exit): kwork shows this console as text */

/* A pointer must lie in chip RAM (the Copper and the sprite DMA reach only that): one of the bootinfo's chip regions */
int chip_ok(u32 a, u32 n)
{
    const struct bootinfo *bi = BOOTINFO_K;
    for (int i = 0; i < bi->nregions && i < 8; i++)
        if ((bi->r[i].attrs & MEMF_CHIP) && a >= (bi->r[i].lower & ~0x3Fu) && a + n <= bi->r[i].upper && a + n > a)
            return 1;
    return 0;
}

/* the sprite's two control words for the pointer at (px, py): hires pixels and lines, the hot spot taken off.
 * Sprites are placed in lores pixels: HSTART 0x80 is the first playfield pixel's column (DIWSTRT's 0x81) */
static void sprite_pos(struct gcon *g)
{
    s32 h = (g->px >> (g->m.shift & 3)) - g->m.hotx + 0x100, y = (g->py >> (g->m.shift >> 2)) - g->m.hoty + gfx_diwv(),
        e = y + g->sprh, x;
    if (h < 0) h = 0;
    x = h >> 1;                         /* lores; AGA places it to the hires pixel too (SPRxCTL bit 4, SH1: 70 ns;
                                         * ECS's SHSH1, OCS's unused bit) */
    if (x > 0x1FF) x = 0x1FF;           /* HSTART's 9 bits (a card's units or a hot spot can pass them, D61) */
    if (y < 0) y = 0;
    if (y > 510) y = 510;               /* VSTART below VSTOP, both 9 bits */
    if (e > 511) e = 511;               /* VSTOP has 9 bits: never wrapped above the image */
    g->spr[0] = (u16)((y & 0xFF) << 8 | (x >> 1 & 0xFF));
    g->spr[1] = (u16)((e & 0xFF) << 8 | (h & 1) << 4 | (y >> 8 & 1) << 2 | (e >> 8 & 1) << 1 |
                      (x & 1));
}

static u32 used(const struct gcon *g) { return ((u32)g->head - g->tail) % GQN; }     /* (GQN a power of two) */

/* a record into the ring (process context). Input (ctl 0) leaves GQ_CTL slots free and counts what it drops; a
 * control record always goes in (at worst over the oldest record, counted as lost) */
static void push(struct gcon *g, u8 type, u8 code, u16 qual, short x, short y, const u8 *ch, int ctl)
{
    if (!ctl && used(g) >= GQN - 1 - GQ_CTL) {
        g->lost++;
        return;
    }
    if (g->lost && used(g) < GQN - 1 - GQ_CTL) {
        struct ugevent *l = &g->q[g->head];
        memset(l, 0, sizeof *l);
        l->type = GEV_LOST;
        l->x = (short)g->lost;
        l->time = ticks;
        g->head = (u16)((g->head + 1) % GQN);
        g->lost = 0;
    }
    if (used(g) >= GQN - 1) {
        g->tail = (u16)((g->tail + 1) % GQN);
        g->lost++;
    }
    struct ugevent *e = &g->q[g->head];
    e->type = type;
    e->code = code;
    e->qual = qual;
    e->x = x;
    e->y = y;
    for (int i = 0; i < 4; i++)
        e->ch[i] = ch ? ch[i] : 0;
    e->time = ticks;
    g->head = (u16)((g->head + 1) % GQN);
    ev_wake(&g->wait);
}

int gcon_active(void) { return gc && gc->state != G_AWAY; }
int gcon_grabbed(void) { return gc != 0; }
int gcon_is(struct file *f) { return gc && gc->file == f && gc->pid == current->pid; }    /* D65: the grab's own */

/* the grabbed console is shown now (con_switch, or the grab itself): the screen is the server's -> 1 */
int gcon_shown(int con)
{
    struct gcon *g = gc;
    if (!g || g->con != con)
        return 0;
    g->state = G_SHOWN;
    u16 s = irq_save();
    sprite_pos(g);
    irq_restore(s);
    kbd_forget();                       /* no key held in text mode repeats into the ring */
    gfx_hand(g->cop);
    push(g, GEV_ACQUIRE, 0, kbd_qual() | g->btn, g->px, g->py, 0, 1);
    return 1;
}

/* con_switch to console `to` while the grabbed one is shown: ask the server to let go -> 1 (the switch waits for
 * CON_GACK or the deadline), 0 when the grabbed console is not the one shown */
int gcon_away(int to)
{
    struct gcon *g = gc;
    if (!g || g->con != con_cur || g->state == G_AWAY)
        return 0;
    g->target = (u8)to;
    if (g->state == G_RELEASING)
        return 1;                       /* a second Amiga+Fn while it is asked: only the target changes */
    g->state = G_RELEASING;
    g->seq++;
    g->deadline = ticks + G_HZ;
    push(g, GEV_RELEASE, 0, kbd_qual() | g->btn, (short)g->seq, 0, 0, 1);
    return 1;
}

/* the server let go (or the deadline passed): the kernel's screen, then the console asked for */
static void let_go(struct gcon *g)
{
    g->state = G_AWAY;
    kbd_forget();                       /* no key held in the desktop repeats into a text console */
    gfx_hand(0);
    con_show(g->target);
}

/* D88 (docs/d88-zine-desktop.md 3, ZINE_GO): the grabbed console shown, its server is asked to let go as for Amiga+Fn,
 * with no console to switch to (target 0: the grabbed one stays the one shown, under the kernel's Copper list, until
 * gcon_shown gives it back), and its answer waited for (1 s at most: gcon_work's deadline) -> 0, -EBUSY when a server did
 * not answer (now or before): it may be half way through a blit, so ZINE refuses */
long gcon_lend(void)
{
    if (gcon_away(0))                   /* (shown, or a switch under way: asked) */
        while (gcon_active()) {
            sleep_until(ticks + 2);
            schedule();
        }
    return gc && gc->forced ? -EBUSY : 0;
}

/* SYS_console CON_GRAB: console `con` (term_conop checked the descriptor), a2 the caller's struct ucongrab */
long gcon_grab(int con, u32 a2)
{
    if (current->uid != 0)
        return -EPERM;                  /* the Copper list can write the chips' registers: root's, as the kernel's */
    if (mmu_on && !svc_is("display")) { /* D60 6.3: with full memory protection the chips (whose blitter writes any
                                         * chip RAM) are the display service's alone, never root's for being root */
        static u8 said;
        if (!said++)
            kprintf("display: pid %d (%s) is not the display service\n",
                    current->pid, current->name);
        return -EPERM;
    }
    if (!gfx_up() && !gc)
        return -ENODEV;
    if (gc)
        return -EBUSY;                  /* one display server at a time */
    if (!user_ok_wr(current, a2, UCONGRAB_FIRST))
        return -EFAULT;
    struct ucongrab *u = (struct ucongrab *)a2;
    if (u->size < UCONGRAB_FIRST || u->sprh < 1 || u->sprh > 255 || (u->cop & 1) || (u->sprite & 1))
        return -EINVAL;
    /* D69 (docs/d69-checked-chips.md 5.1, 7): cop 0 asks for a checked grab (full memory protection only): no chips'
     * page, the blits and the Copper lists through the kernel. A grab with a list of its own is an old server's: with
     * protection on (not MMU=D41) it gets the chips' page as before only on a boot that brought an update (the old
     * displayd of a failed root half, D15), until the first checked grab, and never under MMU=STRICT */
    int chk = !u->cop;
    if (mmu_on) {
        long e = mmu_ops->chips(CHIPS_POLICY, (u32)chk, 0);     /* (the rules and their log lines: chips.c) */
        if (e)
            return e;
    } else if (chk)
        return -EINVAL;
    u32 sbytes = 4u * (u->sprh + 2u);
    if (!user_ok_wr(current, u->sprite, sbytes) || !chip_ok(u->sprite, sbytes))
        return -EFAULT;
    int topaz = u->size >= UCONGRAB_TOPAZ && user_ok_rd(current, a2, UCONGRAB_TOPAZ) && u->topaz;
    if (topaz && !user_ok_wr(current, u->topaz, 224 * 8))
        return -EFAULT;
    u32 busy = u->size >= UCONGRAB_BUSY && user_ok_rd(current, a2, UCONGRAB_BUSY) ? u->busy : 0;
    if (busy && ((busy & 3) || busy < current->base || busy - current->base > current->span - 4))
        return -EFAULT;                 /* (in its data block: that lives as long as it does) */
    /* the Copper list: the caller's chip RAM up to its end (0xFFFF 0xFFFE), at most 4,096 instructions */
    u32 n = 0;
    for (; !chk; n++) {
        u32 a = u->cop + 4 * n;
        if (n >= 4096 || !user_ok_rd(current, a, 4) || !chip_ok(a, 4))
            return n >= 4096 ? -EINVAL : -EFAULT;
        const u16 *w = (const u16 *)a;
        if (w[0] == 0xFFFF && w[1] == 0xFFFE)
            break;
    }
    if (!chk && mmu_grant(current, 0xDFF000u, 0xDFF200u, G_IO) < 0)    /* D60 stage 3: an old server's chips' page
                                         * (it drives the blitter and its Copper list itself) */
        return -ENOMEM;
    struct gcon *g = kmalloc(sizeof *g);
    struct file *f = g ? file_new(FT_GCON) : 0;
    long st = f && chk ? mmu_ops->chips(CHIPS_GRAB, (u32)g->hold, u->sprite) : 0;  /* D69: the stubs (cop is stub
                                         * 0); the holds and the sprite for its checks */
    if (!f || st < 0) {
        if (f)
            f->type = FT_NONE;
        kfree(g);
        if (!chk)
            mmu_ungrant(current, 0xDFF000u);
        return !g || st < 0 ? -ENOMEM : -ENFILE;
    }
    memset(g, 0, sizeof *g);
    g->m.mult = 0x100;                  /* no acceleration until CON_MOUSE */
    g->m.gainx = 0x200;                 /* two hires pixels a count across, a line down (D38's, until CON_MOUSE) */
    g->m.gainy = 0x100;
    int fd = fd_install(current, f);
    if (fd < 0) {
        f->type = FT_NONE;
        kfree(g);
        if (chk)
            mmu_ops->chips(CHIPS_END, 0, 0);
        else
            mmu_ungrant(current, 0xDFF000u);
        return fd;
    }
    g->file = f;
    g->pid = current->pid;
    mmu_sysmark(current);               /* (MMU=D41, D60 12: D41 7's system process) */
    g->con = (u8)con;
    g->target = (u8)con;
    g->cop = chk ? (u32)st : u->cop;
    g->chk = (u8)chk;
    g->busy = (const volatile u32 *)busy;
    g->spr = (volatile u16 *)u->sprite;
    g->sprh = u->sprh;
    g->m.hotx = u->hotx;
    g->m.hoty = u->hoty;
    gfx_geom(&g->m.w, &g->m.h);
    g->px = g->lx = (short)(g->m.w / 2);
    g->py = g->ly = (short)(g->m.h / 2);
    g->fx = g->px << 8 | 0x80;
    g->fy = g->py << 8 | 0x80;
    u->width = g->m.w;
    u->height = g->m.h;
    u->depth = (u16)gfx_depth;
    u->chips = gfx_aga() ? GCHIP_AGA : 0;
    if (topaz)
        gfx_topaz((u8 *)u->topaz);      /* step 3: the server draws the console's font, never shipped (D38 5) */
    f->flags = O_RDWR;
    u16 s = irq_save();
    gc = g;
    irq_restore(s);
    kprintf("display: console %d handed to pid %d (%s)\n", con, current->pid, current->name);
    if (con == con_cur)
        gcon_shown(con);
    return fd;
}

/* CON_GACK (SEQ the release's number) and CON_MOUSE (SEQ the acceleration, or M a struct umouse) on the grab's
 * descriptor */
long gcon_ack(struct file *f, u32 op, u32 seq, u32 m)
{
    struct gcon *g = gc;
    if (f->type != FT_GCON || !g || g->file != f || g->pid != current->pid)
        return -EBADF;
    if (op == CON_MOUSE) {
        struct umouse u = g->m;         /* D61: a3 a whole setting (read once), else a2's acceleration alone */
        u.x = u.y = -1;
        if (m) {
            if (seq || !user_ok_rd(current, m, UMOUSE_FIRST))
                return seq ? -EINVAL : -EFAULT;
            memcpy(&u, (const void *)m, UMOUSE_FIRST);
            if (u.size < UMOUSE_FIRST || (u16)(u.mult - 0x100) > 0x700 || (u16)(u.gainx - 1) >= 0x1000 ||
                (u16)(u.gainy - 1) >= 0x1000 || (u16)(u.w - 1) >= 4096 || (u16)(u.h - 1) >= 4096 || u.shift > 15)
                return -EINVAL;
        } else {
            if (seq - 0x100 > 0x7FF)
                return -EINVAL;         /* a multiplier not 1..8 (the threshold's 127 below) */
            u.thresh = (u8)seq;
            u.mult = (u16)(seq & 0xF00);        /* MULTIPLIER << 8: 256ths */
        }
        if (u.thresh > 127)
            return -EINVAL;
        u16 s = irq_save();             /* the vertical blank sees the old setting or the new, whole */
        s32 x = u.x < 0 ? g->px : u.x, y = u.y < 0 ? g->py : u.y;
        g->m = u;
        g->fx = (x >= u.w ? u.w - 1 : x) << 8 | 0x80;   /* the pixel's middle: as near the next pixel both ways */
        g->fy = (y >= u.h ? u.h - 1 : y) << 8 | 0x80;
        g->px = (short)(g->fx >> 8);
        g->py = (short)(g->fy >> 8);
        sprite_pos(g);
        irq_restore(s);
        kwork_pending = 1;              /* the ring hears of a new place */
        return 0;
    }
    if ((u16)seq != g->seq)
        return -EINVAL;                 /* an answer to an older request */
    if (g->state == G_RELEASING) {
        let_go(g);
        return 0;
    }
    if (g->forced) {                    /* the late answer to a forced switch: the blitter is the kernel's again */
        g->forced = 0;
        gfx_blit_cpu(0);
        return 0;
    }
    return -EINVAL;                     /* nothing asked */
}

/* hold i ends: a dead owner's block, handed to the server, is freed with the last hold in it */
static __attribute__((noinline)) void hold_end(struct gcon *g, int i)
{
    g->hold[i].base = 0;
    if (g->hold[i].pid)
        return;
    for (int k = 0; k < NHOLD; k++)
        if (g->hold[k].base && g->hblk[k] == g->hblk[i])
            return;
    mem_free((void *)g->hblk[i]);
}

/* the last close of the grab's descriptor (the server's end too, then with interrupts off: proc_exit): the console
 * is the kernel's again; drawing it waits for kwork */
static void end_grab(struct gcon *g)
{
    u16 s = irq_save();
    gc = 0;
    irq_restore(s);
    if (g->state != G_AWAY) {
        kbd_forget();
        gfx_hand(0);
        redraw_to = g->state == G_RELEASING ? g->target : g->con;
        kwork_pending = 1;
    }
    for (int i = 0; i < NHOLD; i++)     /* D55: a dead owner's planes the server was handed go with the grab, once the
                                         * Copper runs the kernel's list (gfx_hand above) */
        if (g->hold[i].base)
            hold_end(g, i);
    if (g->forced)
        gfx_blit_cpu(0);                /* the server is gone: nobody else writes the blitter */
    ev_wake(&g->wait);
    card_grab_end(g->pid);              /* D65: its desktop picture's grant out; kwork switches the card */
    kprintf("display: console %d given back by pid %d\n", g->con, g->pid);
    struct proc *gp = proc_by_pid(g->pid);
    if (g->chk)
        mmu_ops->chips(CHIPS_END, 0, 0);        /* D69: the arenas and stubs (the kernel's list runs: gfx_hand(0)) */
    else if (gp)
        mmu_ungrant(gp, 0xDFF000u);     /* D60 stage 3: the chips' page out of its tree */
    kfree(g);
}

void gcon_close(struct file *f)
{
    if (gc && gc->file == f)
        end_grab(gc);
}

/* the server ends (proc_exit, interrupts off): the grab with it, whoever else holds the descriptor (a child given it
 * as 0-2), since the Copper list and the sprite are its memory */
void gcon_proc_exit(int pid)
{
    struct gcon *g = gc;
    if (!g)
        return;
    if (g->pid == pid) {
        end_grab(g);
        return;
    }
    /* D55 6: a region a screen shows outlives its owner until the server has taken it off the glass: the block is
     * the server's from now on (and no longer the dying process's region, so nothing else frees it) */
    struct proc *p = proc_by_pid(pid);
    for (int i = 0; i < NHOLD; i++) {
        u32 b = g->hold[i].base;
        if (!b || g->hold[i].pid != pid)
            continue;
        mem_set_owner((void *)g->hblk[i], (u32)g->pid);
        int k = p ? reg_user(p, b) : -1;
        if (k >= 0)
            reg_del(p, k);
        g->hold[i].pid = 0;
        push(g, GEV_GONE, 0, 0, (short)i, 0, (const u8 *)&b, 1);
    }
}

/* CON_HOLD (D55 6): the server holds a client's chip RAM region while a screen shows it (pid 0: lets go) */
long gcon_hold(struct file *f, u32 pid, u32 base)
{
    struct gcon *g = gc;
    if (f->type != FT_GCON || !g || g->file != f || g->pid != current->pid)
        return -EBADF;
    int free_at = -1;
    for (int i = 0; i < NHOLD; i++) {
        if (g->hold[i].base == base && base) {
            if (pid)
                return -EBUSY;
            for (u16 k = g->tail; k != g->head; k = (u16)((k + 1) % GQN))
                if (g->q[k].type == GEV_GONE && g->q[k].x == (short)i)
                    g->q[k].type = 0;           /* its owner ended and its GEV_GONE was not read yet: nothing now (a
                                                 * later hold of the same base must not be taken for it) */
            hold_end(g, i);             /* (its owner ended: the block was handed to us, and is freed) */
            return 0;
        }
        if (!g->hold[i].base && free_at < 0)
            free_at = i;
    }
    if (!pid)
        return -EINVAL;
    struct proc *p = proc_by_pid((int)pid);
    if (!p || p->exiting || p->state == P_ZOMBIE)
        return -ESRCH;
    int k = reg_user(p, base);
    u32 blk = base, n = 0;              /* (0: chip_ok refuses it) */
    if (k >= 0)
        n = p->reg[k].size;
    else if (base - p->base < p->span) {        /* D139 14: a place in its data block, up to that block's end */
        blk = p->base;
        n = blk + p->span - base;
    }
    if (!chip_ok(base, n))
        return -EINVAL;
    if (free_at < 0)
        return -EBUSY;
    g->hold[free_at].base = base;
    g->hold[free_at].size = n;
    g->hblk[free_at] = blk;
    g->hold[free_at].pid = (int)pid;
    return (long)n;
}

/* SYS_memfree: a region holding the grab's Copper list or sprite is not given back while the grab lasts, nor a
 * region a screen shows (D55) */
int gcon_uses(u32 base, u32 size)
{
    struct gcon *g = gc;
    if (!g)
        return 0;
    for (int i = 0; i < NHOLD; i++)
        if (g->hold[i].base == base && g->hold[i].pid == current->pid)
            return 1;
    return g->pid == current->pid &&
           ((g->cop >= base && g->cop < base + size) || ((u32)g->spr >= base && (u32)g->spr < base + size));
}

/* D69: CON_BLIT and CON_COPPER on the grab's descriptor, by the grab's process, in a checked grab (chips.c) */
long gcon_chips(struct file *f, u32 op, u32 a2, u32 a3)
{
    struct gcon *g = gc;
    if (f->type != FT_GCON || !g || g->file != f || g->pid != current->pid)
        return -EBADF;
    if (op == CON_JOY)
        return g->state == G_AWAY ? 0 : (long)input_joy();
    if (!g->chk)
        return mmu_on ? -EBADF : -EOPNOTSUPP;
    if (op == CON_BLIT)
        return cblit(a2, a3, 1);
    return mmu_ops->chips(op, a2, a3);
}

/* D139 3: may an ordinary program's blit start now (process context, the last look before it: nothing else runs until
 * the registers are written)? 0 yes; 1 the display server is in the middle of writing them itself: wait a tick; -errno: a
 * server that does not say when it does, one that never let go, or a guest of ZINE's that may write them */
int gcon_blits(void)
{
    const struct gcon *g = gc;
    if (!mmu_on && nguest)
        return -EBUSY;
    if (!g || g->chk)
        return 0;
    if (mmu_on || !g->busy)
        return -EOPNOTSUPP;
    return g->forced ? -EBUSY : *g->busy != 0;
}

/* read: whole records (a buffer under one record: -EINVAL); waits for one unless O_NONBLOCK */
long gcon_read(struct file *f, void *buf, u32 n)
{
    if (n < sizeof(struct ugevent))
        return -EINVAL;
    for (;;) {
        struct gcon *g = gc;
        if (!g || g->file != f || g->pid != current->pid)
            return -EBADF;
        if (current->killed)
            return -EINTR;
        ev_arm(&g->wait);
        u32 k = 0, max = n / sizeof(struct ugevent);
        struct ugevent *d = buf;
        while (k < max && g->tail != g->head) {
            d[k++] = g->q[g->tail];
            g->tail = (u16)((g->tail + 1) % GQN);
        }
        if (k)
            return (long)(k * sizeof(struct ugevent));
        if (f->flags & O_NONBLOCK)
            return -EAGAIN;
        long e = ev_block(EV_IO, 0, 0, 1);
        if (e)
            return e;
    }
}

u16 gcon_poll(struct file *f)
{
    struct gcon *g = gc;
    if (!g || g->file != f)
        return POLLNVAL;
    ev_arm(&g->wait);
    return g->tail != g->head ? POLLIN : 0;
}

/* CON_INPUT's keys wait for their reader, unlike a hand's: a long text sent faster than the desktop reads lost all after
 * its first 28 characters (8: a key down and up with its modifiers, and those kbd_inject lets go) */
int gcon_full(void) { return gcon_active() && used(gc) >= GQN - 1 - GQ_CTL - 8; }

/* a key for the ring (kbd.c, process context): the raw code (bit 7 up), the qualifiers, its characters */
void gcon_key(u8 code, u16 qual, const u8 *ch)
{
    struct gcon *g = gc;
    if (g && g->state != G_AWAY)
        push(g, GEV_KEY, code, qual | g->btn, g->px, g->py, ch, 0);
}

static __attribute__((noinline)) s32 axis(s32 p, s32 d, const struct gcon *g, u32 gain, s32 lim)
{
    return ptr_step(p, d, g->m.thresh, g->m.mult, gain, lim);
}

/* the vertical-blank interrupt: the mouse read now (its counters and buttons), the pointer moved and its control
 * words written before sprite DMA reads them - so the picture never waits for the tick, a server or a window
 * manager; kwork tells the ring */
void gcon_vblank(void)
{
    struct gcon *g = gc;
    if (!g || g->state == G_AWAY) {
        input_wheel_ask(gtimer_busy());         /* (the text consoles have the wheel, and no pointer) */
        return;
    }
    s32 dx, dy;
    u32 b;
    input_poll();                       /* (the counters' read is atomic: the tick reads them too) */
    input_take(&dx, &dy, &b);
    u16 bq = (u16)((b & 1 ? GQ_LBUTTON : 0) | (b & 2 ? GQ_RBUTTON : 0) | (b & 4 ? GQ_MBUTTON : 0));
    if (dx || dy) {
        g->fx = axis(g->fx, dx, g, g->m.gainx, g->m.w);       /* D61: kernel/pointer.h */
        g->fy = axis(g->fy, dy, g, g->m.gainy, g->m.h);
        g->px = (short)(g->fx >> 8);
        g->py = (short)(g->fy >> 8);
        sprite_pos(g);
    }
    input_wheel_ask(gtimer_busy());
    g->bdown |= (u16)(bq & ~g->btn);
    g->bup |= (u16)(g->btn & ~bq);
    if (dx || dy || bq != g->btn || (g->state == G_RELEASING && (s32)(ticks - g->deadline) >= 0)) {
        g->btn = bq;                    /* (and a release's deadline passed: kwork switches) */
        kwork_pending = 1;
    }
}

/* kwork (process context): the pointer's news into the ring, the release's deadline, a console given back */
void gcon_work(void)
{
    gfx_vwake();                        /* D55: the vertical blank's waiters (the interrupt only counted) */
    card_work();                        /* D65: a card's switch noted with the interrupts off */
    if (redraw_to) {
        int to = redraw_to;
        redraw_to = 0;
        if (to == con_cur)
            term_redraw();
        else
            con_show(to);
    }
    struct gcon *g = gc;
    if (!g || g->state == G_AWAY) {
        kbd_wheel(input_wheel());
        return;
    }
    if (g->state == G_RELEASING && (s32)(ticks - g->deadline) >= 0) {
        kprintf("display: pid %d did not let go of console %d within 1 s: switched anyway\n", g->pid, g->con);
        g->forced = 1;
        gfx_blit_cpu(1);
        let_go(g);
        return;
    }
    u16 s = irq_save();
    short x = g->px, y = g->py;
    u16 b = g->btn, dn = g->bdown, up = g->bup;
    g->bdown = g->bup = 0;
    irq_restore(s);
    u16 b1 = (u16)(g->lbtn | dn), b2 = (u16)(b1 & ~up);    /* a press and a release since: both told */
    if (b1 != g->lbtn && b1 != b) {
        push(g, GEV_POINTER, 0, kbd_qual() | b1, x, y, 0, 0);
        g->lbtn = b1;
    }
    if (b2 != g->lbtn && b2 != b) {
        push(g, GEV_POINTER, 0, kbd_qual() | b2, x, y, 0, 0);
        g->lbtn = b2;
    }
    u16 q = kbd_qual() | b;
    for (int n = input_wheel(); n; n += n > 0 ? -1 : 1)        /* D135: a key without a character, as NewMouse's */
        push(g, GEV_KEY, n > 0 ? WHEEL_UP : WHEEL_DOWN, q, x, y, 0, 0);
    if (x == g->lx && y == g->ly && b == g->lbtn)
        return;
    if (g->head != g->tail) {           /* merged into the newest unread record when nothing else changed */
        struct ugevent *e = &g->q[(g->head + GQN - 1) % GQN];
        if (e->type == GEV_POINTER && e->qual == q) {
            e->x = x;
            e->y = y;
            e->time = ticks;
            g->lx = x;
            g->ly = y;
            g->lbtn = b;
            return;
        }
    }
    push(g, GEV_POINTER, 0, q, x, y, 0, 0);
    g->lx = x;
    g->ly = y;
    g->lbtn = b;
}
