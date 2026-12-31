/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D65 (docs/d65-native-rtg.md 4-6): a graphics card's driver in the kernel. CON_CARD's requests: the door and
 * the load of a driver file (kernel code: ZEXE with the ZCRD header, relocated here), the consoles moved onto the card
 * and back (term_regrid), the desktop's picture for the display server, and view_now(), which tells the driver what
 * the screen shows (the consoles' picture, the desktop's, or the chipset's). The requests are in the card span
 * (KHWCARD, docs/d45-boot-memory.md's spans): given back to the pool at the end of the boot on a machine where
 * card_board() finds no board a driver may serve, so such a machine keeps only the small hooks below. Cold: -Os. */
#pragma GCC optimize("Os")
#define ZENIX_KERNEL_CARD
#include "kernel.h"
#include "card.h"
#include "cardproto.h"
#include "hwinfo.h"
#include "mmu.h"

#define CARD_FILE_MAX   (64u << 10)

const struct cardops *cardcon;          /* the consoles are on the card (gfx.c's hooks) */
static u16 ccell;                       /* (D66) their cell: cw | ch << 8 */
static const struct cardops *cops;      /* the driver */
static u8 door_shut, srv_shown, desk_live, test_desk, pend;
static u8 aside;                        /* D139 13: the display server shows a chipset screen over its card's desktop */
static int desk_pid;
static u32 desk_lo, desk_hi;            /* the desktop picture's memory, granted to desk_pid under protection */
static u16 dw, dh;
static u8 dbits, dformat;
static u32 dbase, dbpr;
static u32 drv_lo, drv_hi, drv_sum0;    /* D69 11a: the loaded driver's code and constants, their sum at the load (ZINE's
                                         * check, as D68's part); resident: zine_bad calls it */

static u32 drv_sum(void)                /* add and rotate over every long word, as ZINE's kernel check (mmu.c ksum) */
{
    u32 s = 0;
    for (const u32 *a = (const u32 *)drv_lo; a < (const u32 *)drv_hi; a++)
        s = (s << 1 | s >> 31) ^ *a;
    return s;
}
int card_part_bad(void) { return drv_hi && drv_sum() != drv_sum0; }

static int irq_masked(void)
{
    u16 sr;
    __asm__ volatile("move.w %%sr,%0" : "=d"(sr));
    return (sr & 0x0700) >= 0x0300;
}

/* what the screen shows: a display server's screen (the desktop's picture, or the chipset's for a chipset desktop),
 * else a test picture (pidisplay test), else the consoles' (or the chipset's when they are not on the card) */
static void view_now(void)
{
    if (!cops)
        return;
    if (irq_masked()) {                 /* (end_grab from proc_exit, a close: kwork switches) */
        pend = 1;
        kwork_pending = 1;
        return;
    }
    pend = 0;
    int what = srv_shown ? (desk_live && !aside ? CARDV_DESK : CARDV_CHIP) : test_desk && desk_live ? CARDV_DESK :
               cardcon ? CARDV_CON : CARDV_CHIP;
    cops->view(what);
}
void card_hand(int server) { srv_shown = (u8)(server != 0); view_now(); }
void card_work(void) { if (pend) view_now(); }

void card_grab_end(int pid)
{
    if (!cops || pid != desk_pid || !pid)
        return;
    test_desk = 0;
    struct proc *p = proc_by_pid(pid);
    if (p && desk_lo)
        mmu_ungrant(p, desk_lo);
    desk_live = aside = 0;
    desk_pid = 0;
    desk_lo = 0;
    pend = 1;
    kwork_pending = 1;
}

/* a panic inside a driver call (or a second one): the card is left alone and nothing is drawn (the log goes on to the
 * serial port and the kernel log); the terminal keeps calling, the null driver answers */
static void n_cells(int r, int a, int b, const u8 *c, const u8 *t, const u8 *o) { (void)r; (void)a; (void)b; (void)c; (void)t; (void)o; }
static void n_ucell(int r, int c, u16 v, u8 a, u8 o, int p) { (void)r; (void)c; (void)v; (void)a; (void)o; (void)p; }
static void n_rows(int r, int n, u8 c) { (void)r; (void)n; (void)c; }
static void n_move(int d, int s, int n) { (void)d; (void)s; (void)n; }
static int n_jump(int k) { return k; }
static void n_one(u8 c) { (void)c; }
static void n_show(int c) { (void)c; }
static long n_line(u32 l, struct uconline *d) { (void)l; (void)d; return -ENODEV; }
static unsigned short n_size(int w) { (void)w; return 0; }
static const struct cardops nullcon = {
    "", 0, 0, 0, 0, 0, 0, 0, n_cells, n_ucell, n_rows, n_move, n_jump, n_one, n_show, n_line, 0, n_size, 0, 0, 0,
};
static u8 pdepth;
void card_panic_begin(void)
{
    if (!cops)
        return;
    if (pdepth++) {
        if (cardcon)
            cardcon = &nullcon;
        return;
    }
    srv_shown = test_desk = 0;
    if (cardcon)
        cardcon->con_panic();           /* (its blitter reset, every register its own, the panic's colours) */
    cops->view(cardcon ? CARDV_CON : CARDV_CHIP);
}

/* halt (0: the consoles' picture) and reboot (1: the chipset's, where the next boot starts) */
void card_stop(int chip)
{
    if (!cops || pdepth)
        return;
    srv_shown = test_desk = 0;
    cops->view(chip || !cardcon ? CARDV_CHIP : CARDV_CON);
}

void card_zine(int going)
{
    if (!cops)
        return;
    if (going)
        cops->view(CARDV_CHIP);         /* the AmigaOS program draws on the chipset */
    else
        view_now();
}

/* ---- the load ---- */
KHWCARD static int board_named(const struct cardhdr *h)
{
    const struct hwinfo *hw = HWINFO_K;
    if (hw->magic != HWINFO_MAGIC)
        return 0;
    if (h->flags & CARDH_PI4) {
        if ((hw->flags & (HW_DT | HW_BCM2711)) == (HW_DT | HW_BCM2711))
            return 1;
#ifdef CARD_TEST
        const struct hwinfo *lo = (const struct hwinfo *)HWINFO_ADDR;
        if (lo->fb.magic == HWFB_MAGIC && (lo->fb.flags & (HWFB_TEST | HWFB_PI)) == (HWFB_TEST | HWFB_PI))
            return 1;
#endif
    }
    for (u32 i = 0; i < hw->nboards && i < HW_MAXBOARDS; i++)
        for (int k = 0; k < CARD_NMATCH && h->match[k].manufacturer; k++)
            if (!(hw->board[i].type & 0x20) && hw->board[i].addr && !(hw->board[i].cd_flags & 1) &&
                hw->board[i].manufacturer == h->match[k].manufacturer &&
                hw->board[i].product == h->match[k].product)
                return 1;
    return 0;
}

/* a board a driver may serve: a Zorro board that is not RAM, a Pi 4 under Emu68 (a test kernel: also a pretend Pi,
 * which comes after the boot, so a test kernel keeps the span) */
int card_board(void)
{
#ifdef CARD_TEST
    return 1;
#else
    const struct hwinfo *hw = HWINFO_K;
    if (hw->magic != HWINFO_MAGIC)
        return 0;
    if ((hw->flags & (HW_DT | HW_BCM2711)) == (HW_DT | HW_BCM2711))
        return 1;
    for (u32 i = 0; i < hw->nboards && i < HW_MAXBOARDS; i++)
        if (!(hw->board[i].type & 0x20) && hw->board[i].addr && !(hw->board[i].cd_flags & 1))
            return 1;                   /* (not RAM, configured: CDF_SHUTUP 1 clear) */
    return 0;
#endif
}

static struct cardenv envc;

KHWCARD static long load(const struct ucard *u)
{
    if (current->uid != 0)
        return -EPERM;
#ifndef CARD_TEST
    struct proc *pa = proc_by_pid(current->ppid);
    if (door_shut || !pa || pa->ppid != 1)  /* (only init's child, gfxcard, until init closes the door: init is boot's,
                                         * pid 1's, child) */
        return -EPERM;
#endif
    if (cops)
        return -EEXIST;
    if (boot_lmb) {
        kprintf("card: left mouse button held: not used this boot\n");
        return -ENODEV;
    }
    u32 n = u->len;
    if (n < 96 || n > CARD_FILE_MAX)
        return -ENOEXEC;
    if (!user_ok_rd(current, u->data, n))
        return -EFAULT;
    u8 *f = kmalloc(n);                 /* every check on the kernel's copy */
    if (!f)
        return -ENOMEM;
    memcpy(f, (const void *)u->data, n);
    const struct zexe *z = (const struct zexe *)f;
    const struct cardhdr *h = (const struct cardhdr *)(f + CARD_HDR_OFF);
    long r = -ENOEXEC;
    u8 *img = 0;
    if (zexe_bad(z, n) || z->image_size < CARD_HDR_OFF + sizeof *h || z->mem_size > CARD_FILE_MAX ||
        h->magic != CARD_MAGIC || h->layout != CARD_LAYOUT || h->name[15])
        goto out;
    const u32 *rel = (const u32 *)(f + z->reloc_off);
    if (!zexe_relocs_ok(rel, z))
        goto out;
    for (u32 i = 0; i < z->nreloc; i++)
        if (rel[i] + 4 > CARD_HDR_OFF && rel[i] < CARD_HDR_OFF + sizeof *h)
            goto out;                   /* (nothing relocated in the header the kernel reads) */
    r = -ENODEV;
    if (!board_named(h))
        goto out;
    r = -ENOMEM;
    if (!(img = kmalloc(z->mem_size)))
        goto out;
    memcpy(img, f, z->image_size);
    memset(img + z->image_size, 0, z->mem_size - z->image_size);
    zexe_relocate(img, rel, z->nreloc);
    cache_flush_code();
    envc.layout = CARD_LAYOUT;
#ifdef CARD_TEST
    envc.hw = (const struct hwinfo *)HWINFO_ADDR;
#else
    envc.hw = HWINFO_K;
#endif
    envc.hwdisp = (const void *)HWDISP_ADDR;
    envc.hr_time = hr_time;
    envc.eclock_hz = eclock_hz;
    envc.alloc = kmalloc;
    envc.free = kfree;
    envc.log = klog_quiet;
    envc.glyph = gfx_glyph;
    envc.palette = gfx_palette;
    envc.cga = gfx_cga_palette();
    const struct cardops *o = ((card_entry_fn)img)(&envc);
    if (!o) {
        r = -ENODEV;
        kfree(img);
        img = 0;
        goto out;
    }
    cops = o;
    drv_hi = 0;
    if (z->reserved > CARD_HDR_OFF + sizeof *h && z->reserved <= z->image_size) {  /* D69 11a: the code's length
                                         * (mkcarddrv.py, the ZEXE's +28); the headers left out */
        drv_lo = (u32)img + CARD_HDR_OFF + sizeof *h;
        drv_hi = (u32)img + (z->reserved & ~3u);
        drv_sum0 = drv_sum();
    }
    r = 0;
    kprintf("card: driver %s loaded: %s, %u KB\n", h->name, o->name, o->vram >> 10);
    view_now();                         /* (the consoles are still the chipset's: its picture) */
out:
    kfree(f);
    return r;
}

/* ---- the consoles ---- */
KHWCARD static long con_on(struct ucard *u)
{
    int cols, rows, cell = 8 | 8 << 8;  /* (an older caller, size 64: 8 x 8) */
    if (u->size >= UCARD_CELL)          /* D66: the cell asked for (0 x 0: the driver's auto; the driver checks it) */
        cell = u->cellw | u->cellh << 8;
    int g = cell;
    long r = cops->con_geom(u->w, u->h, &g, &cols, &rows);
    if (r < 0)
        return r;
    term_card(1);                       /* D133: no 7 x 7 font on a card: init loads another */
    if (term_regrid(rows, cols, 0) < 0)
        return -ENOMEM;
    if (cardcon)
        cell |= CELL_KEEP;              /* (only the cell changes: the picture's mode stays) */
    if ((r = cops->con_set(u->w, u->h, &cell, &cols, &rows)) < 0) {
        term_regrid_cancel();
        return r;
    }
    u16 s = irq_save();
    trows = rows;
    tcols = cols;
    cardcon = cops;
    ccell = (u16)cell;
    irq_restore(s);
    term_regrid(0, 0, 0);
    view_now();
    term_redraw();
    kprintf("card: the consoles at %ux%u, %dx%d (%ux%u cells)\n", cops->con_size(0), cops->con_size(1), cols, rows,
            cell & 0xFF, (cell >> 8) & 0xFF);
    return 0;
}

KHWCARD static long con_off(void)
{
    if (!cardcon)
        return 0;
    int rows = gfx_rows();
    if (term_regrid(rows, 80, 0) < 0)
        return -ENOMEM;
    u16 s = irq_save();
    cardcon = 0;
    trows = rows;
    tcols = 80;
    irq_restore(s);
    term_regrid(0, 0, 0);
    view_now();
    term_redraw();
    term_card(0);
    kprintf("card: the consoles back on the chipset\n");
    return 0;
}

/* ---- the desktop's picture ---- */
KHWCARD static long desk(struct ucard *u, struct file *g)
{
    if (!g && (current->uid != 0 || gcon_grabbed() || mmu_on))
        return -EPERM;                  /* (no grab: pidisplay test, root's, on a machine without protection) */
    if (!cops->desk_set)
        return -ENODEV;
    long r = cops->desk_set(u->w, u->h, u->bits, u);
    if (r < 0)
        return r;
    u32 lo = u->base & ~4095u, hi = (u->base + u->bpr * u->dh + 4095u) & ~4095u;
    if (desk_lo && desk_pid) {          /* (the old pages out first: the new range may share them) */
        struct proc *p = proc_by_pid(desk_pid);
        if (p)
            mmu_ungrant(p, desk_lo);
        desk_lo = 0;
    }
    if (mmu_grant(current, lo, hi, G_IO) < 0) {        /* D60: the display server draws there */
        desk_live = aside = 0;          /* (no picture it may draw on: the consoles' or the chipset's shown) */
        desk_pid = 0;
        view_now();
        return -ENOMEM;
    }
    desk_lo = lo;
    desk_hi = hi;
    desk_pid = current->pid;
    desk_live = 1;
    dw = u->dw; dh = u->dh; dbits = u->bits; dformat = u->format; dbase = u->base; dbpr = u->bpr;
    view_now();
    return 0;
}

KHWCARD static void info(struct ucard *u)
{
    u->flags = (u16)(UCARDF_LOADED | (cardcon ? UCARDF_CON : 0) | (desk_live ? UCARDF_DESK : 0) |
                     (cops->flags & (CARDF_PI | CARDF_TEST | CARDF_CHIP)) * 8);
    _Static_assert(CARDF_PI * 8 == UCARDF_PI && CARDF_TEST * 8 == UCARDF_TEST && CARDF_CHIP * 8 == UCARDF_CHIP, "UCARDF_*");
    u->w = cardcon ? cops->con_size(0) : 0;
    u->h = cardcon ? cops->con_size(1) : 0;
    u->cols = cardcon ? (u16)tcols : 0;
    u->rows = cardcon ? (u16)trows : 0;
    u->ow = cops->ow;
    u->oh = cops->oh;
    u->vram = cops->vram;
    u->dw = desk_live ? dw : 0;
    u->dh = desk_live ? dh : 0;
    if (desk_live) {
        u->bits = dbits;
        u->format = dformat;
        u->base = dbase;
        u->bpr = dbpr;
    }
    if (u->size >= UCARD_CELL) {        /* D66 */
        u16 c = cardcon ? ccell : 0;
        u->cellw = (u8)c;
        u->cellh = (u8)(c >> 8);
        u->pad3 = 0;
    }
    int i = 0;
    for (; cops->name[i] && i < 19; i++)
        u->name[i] = cops->name[i];
    u->name[i] = 0;
}

KHWCARD long card_req(u32 fd1, u32 a2, u32 a3)
{
    if (a3 == CARD_CLOSE) {
        if (current->uid != 0)
            return -EPERM;
        door_shut = 1;
        return 0;
    }
    if (!user_ok_wr(current, a2, UCARD_FIRST))
        return -EFAULT;
    struct ucard *u = (struct ucard *)a2;
    if (u->size < UCARD_FIRST)
        return -EINVAL;
    if (u->size >= UCARD_CELL && !user_ok_wr(current, a2, UCARD_CELL))
        return -EFAULT;                 /* (D66: the cell's bytes are read and written too) */
    if (a3 == CARD_LOAD)
        return load(u);
    if (!cops)
        return -ENODEV;
    struct file *g = 0;
    if (fd1) {
        g = fd1 - 1 < NFD ? current->fd[fd1 - 1] : 0;
        if (!g || !gcon_is(g))
            return -EBADF;
    }
    switch (a3) {
    case CARD_INFO:
        info(u);
        return 0;
    case CARD_MODES: {
        u32 max = u->len / sizeof(struct ucardmode);
        if (max > UCARD_MAXMODES)
            max = UCARD_MAXMODES;
        if (max && !user_ok_wr(current, u->data, max * sizeof(struct ucardmode)))
            return -EFAULT;
        return cops->modes((struct ucardmode *)u->data, (int)max);
    }
    case CARD_GLASS:
        if (!g || !desk_live || u->w > 1)
            return !g ? -EBADF : -EINVAL;
        aside = (u8)u->w;
        view_now();
        return 0;
    case CARD_CON:
        return current->uid ? -EPERM : con_on(u);
    case CARD_GEOM: {                   /* D66: the text a size and cell would give, nothing changed (any process) */
        if (u->size < UCARD_CELL)
            return -EINVAL;
        int cell = u->cellw | u->cellh << 8, cols, rows;
        long r = cops->con_geom(u->w, u->h, &cell, &cols, &rows);
        if (r < 0)
            return r;
        u->cols = (u16)cols;
        u->rows = (u16)rows;
        u->cellw = (u8)cell;
        u->cellh = (u8)(cell >> 8);
        return 0;
    }
    case CARD_CONOFF:
        return current->uid ? -EPERM : con_off();
    case CARD_DESK:
        return desk(u, g);
    case CARD_PAL:
        if (!g && (current->uid != 0 || gcon_grabbed()))
            return -EPERM;
        if (u->len > 256 || u->first + u->len > 256)
            return -EINVAL;
        if (!user_ok_rd(current, u->data, u->len * 4))
            return -EFAULT;
        cops->desk_pal(u->first, (int)u->len, (const u32 *)u->data);
        return 0;
    case CARD_SHOW:
        if (current->uid != 0)
            return -EPERM;
        if (gcon_grabbed())
            return -EBUSY;
        test_desk = u->w == 1;
        view_now();
        return 0;
    }
    return -EINVAL;
}

/* gfx_conline with the consoles on the card: the caller's struct and its pens checked here */
long card_conline(u32 line, struct uconline *d)
{
    u32 w = cardcon->con_size(0), k = d->npens < w ? d->npens : w;
    if (k && !user_ok_wr(current, d->pens, k))
        return -EFAULT;
    return cardcon->con_line(line, d);
}

/* SYS_console's CON_CARD: the requests are the card span's, kept only where card_board() said yes at the boot */
long card_op(u32 fd1, u32 a2, u32 a3)
{
    if (a3 == CARD_PROBE)
        return card_board();
    if (!card_board())
        return a3 == CARD_CLOSE ? 0 : -ENODEV;
    return card_req(fd1, a2, a3);
}
