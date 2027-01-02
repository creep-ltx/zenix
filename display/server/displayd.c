/* SPDX-License-Identifier: GPL-2.0-only */
/* displayd, the display server (DESIGN D38, docs/d38-desktop.md; docs/man/displayd.txt). A service (D11: port
 * "display" in /etc/svctab), started by the first program that calls it. It takes the console of that first client
 * (SYS_peer PEER_CTTY) from the kernel (SYS_console CON_GRAB: its Copper list, the pointer as sprite 0, the keys and
 * the mouse in a ring), and from then on owns the screen and the blitter while that console is shown: it draws
 * everything - windows, frames from the window manager's style, the programs' drawing orders - and sends events into
 * each client's ring. It ends when its last client has gone (-persist: never; dlogin's) and the console is text
 * again.
 *
 * The messages (display/proto.h) are answered at once; the server never waits for a client. Every pointer a client
 * gives is checked with SYS_peer before it is read or written, every order's lengths and places before use; events
 * reach a client only through SYS_post, which the kernel checks against the client's memory at every write. */
#include "dpyd.h"
#ifdef ZENITH
#include "deep.h"
#endif
#include "../screenfile.h"
#include "../penmap.h"
#include "fb.h"
#include "../../kernel/cardproto.h"
#include "../../kernel/hwinfo.h"
#include "../../kernel/netproto.h"          /* DRV_HWINFO (D60 stage 3) */
#include "../../kernel/chipsproto.h"        /* D69: the checked grab's Copper arenas */

int aga;
int wm_cl = -1;
static int port, confd = -1, persist, grabbed, grabbed_con;
/* D24 parity (DPY_REMOTE) */
static int shown_on;                    /* the grabbed console is on the display (GEV_ACQUIRE .. GEV_RELEASE) */
static u16 rq;                          /* RM_POINTER's qualifiers, added to the pointer's events until rq_until */
static u32 rq_until;
int gfd = -1;
u32 ndraws;
/* the Copper list (chip RAM): its fixed part twice, one a field of an interlaced screen (the long field's, the short
 * field's: D38 "Screen modes"; without interlace the first alone runs), each jumping to its field's changing part */
u16 *copl[2];
static int cop_col, cop_col2;           /* the index of COLOR00's value in them; of playfield 2's first (AGA) */
static u16 *dyn[2][2], *cop_jmp[2];     /* the changing part: two buffers, each a list a field; COP2LCL's values */
static int dyn_cur;                     /* the buffer the Copper is told to use */
int lace;                               /* the screen is interlaced: a field shows every other line */
int shres;                              /* D62: super-hires, 1280 pixels across (AGA): a hires pixel is two */
int frame_l = 312;                      /* a frame's lines: 312 PAL, 262 NTSC (a long field one more) */
int base_w, base_h;                     /* the console's size (640 x 256 PAL, 640 x 200 NTSC): a field's */
u16 *scr_tramp;                         /* D55: the screens' trampolines (in the changing part's block) */
u32 cop1[2];
int trampw = 6;
int cop_wline;                          /* D69: the stubs' WAIT line (0: no checked grab): D55's check counts from it */

/* ---- D69: the Copper lists in the kernel's arenas (a checked grab), written through shadows ---- */
static struct { u16 *base, *sh; u32 size; } ar[NARENA];
static struct { u16 *p; u32 n; } dty[UCOPW_MAX];        /* what changed since the last cw_flush (list words) */
static int ndty;
static int arena_i(const u16 *p);
u16 *SH(u16 *p)
{
    int i = chk_chips ? arena_i(p) : -1;
    return i < 0 ? p : ar[i].sh + (p - ar[i].base);     /* (-1 with a checked grab: not a list, never) */
}
static int arena_last;                  /* (the arena of the last look: most writes stay in one) */
static int arena_i(const u16 *p)        /* the arena holding p, or -1 */
{
    int l = arena_last;
    if (ar[l].base && p >= ar[l].base && p < ar[l].base + ar[l].size / 2)
        return l;
    for (int i = 0; i < NARENA; i++)
        if (ar[i].base && p >= ar[i].base && p < ar[i].base + ar[i].size / 2)
            return arena_last = i;
    return -1;
}
static int dty_bar;                     /* ranges before it are sent before any after it (cbarrier) */
/* what is written from now on goes to the kernel after everything written so far (a flip after its build) */
static void cbarrier(void) { dty_bar = ndty; }
void cdirty(u16 *p, u32 n)
{
    if (!chk_chips || !n)
        return;
    int ai = arena_i(p);
    for (int i = 0; i < ndty; i++) {    /* (an overlap with a range before the barrier: what is pending sent first) */
        if (i < dty_bar && p < dty[i].p + dty[i].n && dty[i].p < p + n) {
            cw_flush();
            break;
        }
    }
    /* joined with the ranges after the barrier it is near (64 words: a pointer pair's halves, a screen's colours on
     * every line), in one arena only, again until no two overlap; the kernel writes the segments in their order */
    for (int i = dty_bar; i < ndty; i++) {
        u16 *a = dty[i].p, *e = a + dty[i].n;
        if (arena_i(a) != ai || p > e + 64 || p + n + 64 < a)
            continue;
        u16 *lo = p < a ? p : a, *hi = p + n > e ? p + n : e;
        if ((u32)(hi - lo) > UCOPW_WORDS)
            continue;
        for (int k = i; k < ndty - 1; k++)      /* (taken out, the order of the others kept) */
            dty[k] = dty[k + 1];
        ndty--;
        p = lo;
        n = (u32)(hi - lo);
        i = dty_bar - 1;
    }
    if (ndty == UCOPW_MAX)
        cw_flush();
    dty[ndty].p = p;
    dty[ndty++].n = n;
}
void cw(u16 *p, u16 v)
{
    if (!chk_chips) {
        *p = v;
        return;
    }
    int ai = arena_i(p);
    if (ai < 0)
        return;                         /* (not a list: never) */
    u16 *q = ar[ai].sh + (p - ar[ai].base);
    if (*q == v)
        return;                         /* (unchanged: nothing to send) */
    *q = v;
    for (int i = ndty - 1; i >= dty_bar; i--)   /* (the common case: inside or just after a range of this arena) */
        if (p >= dty[i].p && p <= dty[i].p + dty[i].n && arena_i(dty[i].p) == ai) {
            if (p == dty[i].p + dty[i].n) {
                if (dty[i].n >= UCOPW_WORDS)
                    break;
                dty[i].n++;
                for (int k = i + 1; k < ndty; k++)
                    if (dty[k].p == p + 1 || (p >= dty[k].p && p < dty[k].p + dty[k].n))
                        goto slow;      /* (it now meets the next: the slow way joins them) */
            }
            return;
        }
slow:
    cdirty(p, 1);
}
void cw_flush(void)
{
    if (!ndty)
        return;
    extern u32 ncopw;
    ncopw++;
    struct ucopw w;
    w.n = 0;
    u32 words = 0;
    for (int i = 0; i < ndty; i++) {
        if (words + dty[i].n > UCOPW_WORDS) {   /* (a list at most 8,058 words: never split) */
            int r = sys_concopper(gfd, COPA_WRITE, (u32)&w);
            if (r < 0)
                dprintf(2, "displayd: the kernel refused a Copper list (%s)\n", zwhy("refused"));
            w.n = 0;
            words = 0;
        }
        w.seg[w.n].dst = (u32)dty[i].p;
        w.seg[w.n].src = (u32)SH(dty[i].p);
        w.seg[w.n++].words = dty[i].n;
        words += dty[i].n;
    }
    ndty = 0;
    dty_bar = 0;
    int r = sys_concopper(gfd, COPA_WRITE, (u32)&w);
    static int said;
    if (r < 0 && !said++)
        dprintf(2, "displayd: the kernel refused a Copper list (%s)\n", zwhy("refused"));
}
u16 *cop_new(u32 bytes)
{
    if (!chk_chips)
        return sys_memalloc_chip(bytes);
    int i = 0;
    while (i < NARENA && ar[i].base)
        i++;
    u16 *sh = i < NARENA ? malloc(bytes) : 0;
    long a = sh ? sys_concopper(gfd, COPA_NEW, bytes) : -ENOMEM;
    if (a < 0 && a > -4096) {
        free(sh);
        return 0;
    }
    for (u32 k = 0; k < bytes / 2; k += 2) {    /* as the kernel filled it: the Copper's end */
        sh[k] = 0xFFFF;
        sh[k + 1] = 0xFFFE;
    }
    ar[i].base = (u16 *)a;
    ar[i].sh = sh;
    ar[i].size = bytes;
    return ar[i].base;
}
/* the lists written, then the kernel's stubs pointed at the fixed lists (a checked grab) */
static void cop_entries(void)
{
    cw_flush();
    struct ucopent e = { (u32)copl[0], (u32)copl[1] };
    if (chk_chips && sys_concopper(gfd, COPA_ENTRY, (u32)&e) < 0)
        dprintf(2, "displayd: the kernel refused the Copper lists' start (%s)\n", zwhy("refused"));
}
void cop_free(u16 *p)
{
    if (!chk_chips) {
        sys_memfree(p);
        return;
    }
    cw_flush();
    for (int i = 0; i < NARENA; i++)
        if (ar[i].base == p) {
            if (sys_concopper(gfd, COPA_FREE, (u32)p) < 0) {    /* (kept: the kernel still holds it) */
                dprintf(2, "displayd: a Copper arena not given back (%s)\n", zwhy("refused"));
                return;
            }
            free(ar[i].sh);
            ar[i].base = 0;
        }
}
/* the grab ended or failed: the kernel freed the arenas; ours forgotten */
static void cop_reset(void)
{
    for (int i = 0; i < NARENA; i++)
        if (ar[i].base) {
            free(ar[i].sh);
            ar[i].base = 0;
        }
    ndty = 0;
    dty_bar = 0;
    chk_chips = 0;
    cop_wline = 0;
    trampw = 6;
}
u8 *scr_zero;                           /* ... and an empty line of 96 bytes (8-aligned): an empty sprite, a short screen's end */
u16 *ptr_spr;                               /* the pointer: sprite 0 (screen.c: DPYSF_POINTER) */
static int ptx, pty;                    /* the pointer, from the kernel */
static u16 btns;                        /* its buttons (GQ_*BUTTON) */
static int grab_w = -1;                 /* the window a held button belongs to */
static int grab_id;                     /* its id: a window closed or replaced meanwhile is not it */
static int session_uid = -1;
static int pgrab_w = -1, pgrab_id;      /* DPY_WM_PGRAB: the manager's window that gets the pointer */
/* the last press on a frame (EV_WM_FRAME): a manager's DPY_WM_DRAG may come after the button is let go (a slow
 * manager, a quick drag): the drag then runs from the press to where it was let go */
static struct press { int win, x, y, up, ux, uy; } fpress;
static struct press gpress;             /* D57: the same for the left button in a guest's window (WS_FRAME comes as late) */
static int gfront;                      /* D57: the pressed guest window was the front one of its layer at the press */

/* ---- clients ---- */
#define NCL 32
#define NPEND 32
struct client {
    int used, pid, port, uid, dead;     /* dead: a post failed; dropped from the main loop, never mid-paint */
    int pslot;                          /* its process's slot in the table (sys_procinfo), -1 not looked up yet */
    u32 ring, nrec, head;               /* the ring in the client's memory; the next record we write */
    char name[DPY_NAME];
    u32 imgbytes;                       /* its images' chip RAM (at most IMG_BUDGET) */
#ifdef ZENITH
    u32 argbbytes;                      /* D70: its IMG_ARGB images' fast RAM (at most IMG_ARGBMAX) */
    u32 theme_at;                       /* D70 stage 11: its ring's count just past the last DPYS_THEME record */
    u8 theme_wait;                      /* that record not read by the client yet (its draws are the old theme's) */
#endif
    struct dpyev pend[NPEND];
    int npend, lost;
};
/* (audit 2026-12-24, desktop-12) a client's record is made when its program says hello and freed when it leaves: a
 * small machine pays for the programs it runs (a record is about a kilobyte; sixteen of them stood in the BSS), and
 * the ceiling is 32 programs, the width of the masks that hold a bit a client. An unused slot points at one empty
 * record, never written, so every "cls[i]->used" reads 0 there. */
static struct client nocl;
static struct client *cls[NCL] = { [0 ... NCL - 1] = &nocl };

/* ---- images ---- */
#ifdef ZENITH
#define IMG_WM 288                      /* D70: a theme's parts and icons (D73: 41 icons at two sizes and 59 parts,
                                         * twice while a theme replaces another): the window manager's, kept for it */
#define IMG_PERCL 128                   /* a program's own images at once (zenith-pdf: 64 thumbnails and a band; a
                                         * Markdown page: 32 strips a picture; Files: a view of thumbnails) */
#define NIMG (IMG_WM + 256)             /* ... and all the programs' together: 256 (audit 2026-12-24, desktop-11: one
                                         * program could take all 320 slots, and the session's next theme switch then
                                         * left the frames flat and the icons missing for everyone) */
#else
#define NIMG 48
#endif
#define IMG_BUDGET (64u << 10)          /* a program's images in chip RAM: icons and gadgets, never a screenful */
struct image { u16 id; u8 cl; struct bm bm; u8 *mask; };
static struct image imgs[NIMG];
static u16 next_img = 1;

/* a free slot for an image of client cl's -> its index, or -ENOSPC: none, or (Zenith's server) the program has
 * IMG_PERCL already, or the programs together have all that is not kept for the window manager's theme */
static int img_slot(int cl)
{
    int k = -1;
#ifdef ZENITH
    int mine = 0, progs = 0;
#endif
    for (int i = NIMG - 1; i >= 0; i--) {
        if (!imgs[i].id) { k = i; continue; }
#ifdef ZENITH
        mine += imgs[i].cl == cl;
        progs += imgs[i].cl != wm_cl;
#endif
    }
#ifdef ZENITH
    if (cl != wm_cl && (mine >= IMG_PERCL || progs >= NIMG - IMG_WM))
        return -ENOSPC;
#endif
    (void)cl;
    return k < 0 ? -ENOSPC : k;
}
const u8 *dpy_image(int id, int cl, struct bm **img)
{
    for (int i = 0; i < NIMG; i++)
        if (imgs[i].id && imgs[i].id == id && (cl < 0 || imgs[i].cl == cl)) {
            *img = &imgs[i].bm;
            return imgs[i].mask;
        }
    *img = 0;
    return 0;
}

#ifdef ZENITH
/* ---- D70 stage 4: shared images (DPY_IMAGE_NAME, DPY_IMAGE_FIND): the manager's images by name. An id once named is
 * never given again while the server runs (shbits), so a program's stale id draws nothing, never another image ---- */
#ifdef ZENITH
#define NSHARED 192                     /* (D73: the theme's 59 parts, 41 icons at two sizes, the pointer and the
                                         * wallpaper's: 145 names, room for a theme's growth) */
#else
#define NSHARED 128
#endif
static struct { u16 id; char name[DPYIMG_NAME]; } shn[NSHARED];
static u8 shbits[8192];
static int shared_was(u32 id) { return id < 65536 && (shbits[id >> 3] >> (id & 7) & 1); }
static int shared_named(int id)
{
    for (int i = 0; i < NSHARED; i++)
        if (shn[i].id && shn[i].id == id)
            return 1;
    return 0;
}
const u8 *dpy_image_draw(int id, int cl, struct bm **img, int *stale)
{
    const u8 *m = dpy_image(id, cl, img);
    *stale = 0;
    if (*img || !shared_was((u32)id))
        return m;
    if (shared_named(id))
        return dpy_image(id, -1, img);
    *stale = 1;
    return 0;
}
/* a number no image has now and none was ever named, im's -> 0, or -ENOSPC (every number taken) */
static int img_newid1(struct bm *b, u16 *id);
static int img_newid(struct bm *b, u16 *id)
{
    for (int pass = 0; pass < 2; pass++) {
        if (pass) {                     /* every number used: the ones once named and named no more are given again
                                         * (after some 1,200 theme switches; a program still drawing such a stale id
                                         * would draw another image: said in the log) */
            memset(shbits, 0, sizeof shbits);
            for (int i = 0; i < NSHARED; i++)
                if (shn[i].id)
                    shbits[shn[i].id >> 3] |= (u8)(1 << (shn[i].id & 7));
            dprintf(2, "displayd: every image number used: the stale shared ones given again\n");
        }
        if (img_newid1(b, id) == 0)
            return 0;
    }
    return -ENOSPC;
}
static int img_newid1(struct bm *b, u16 *id)
{
    for (u32 n = 0; n < 65536; n++) {
        struct bm *other;
        u16 v = next_img++;
        if (!next_img) next_img = 1;
        dpy_image(v, -1, &other);
        if ((!other || other == b) && !shared_was(v)) {
            *id = v;
            return 0;
        }
    }
    return -ENOSPC;
}
#define IMG_ARGBMAX (4u << 20)          /* D70: a client's IMG_ARGB images (dpycaps.imgmax) */
#define IMG_ARGBALL (8u << 20)          /* ... and every client's together */
static u32 argb_all;                    /* every client's IMG_ARGB bytes together */
#endif
static void img_free(int i)
{
#ifdef ZENITH
    for (int k = 0; k < NSHARED; k++)   /* its names go with it */
        if (imgs[i].id && shn[k].id == imgs[i].id)
            shn[k].id = 0;
    int restyle = 0;                    /* a picture of the frames goes: they are drawn again (flat where it was) */
    for (int k = 0; st2on && imgs[i].id && k < 15; k++)
        restyle |= (k < 9 && st2.gad[k] == imgs[i].id) || st2.gad2[k] == imgs[i].id ||
                   (k < 2 && (st2.frame[k] == imgs[i].id || st2.shadow[k] == imgs[i].id));
    if (DEEP_BM(&imgs[i].bm)) {
        argb_all -= imgs[i].bm.stride * imgs[i].bm.h;
        if (imgs[i].cl < NCL)
            cls[imgs[i].cl]->argbbytes -= imgs[i].bm.stride * imgs[i].bm.h;
        bm_free(&imgs[i].bm);
        imgs[i].id = 0;
        if (restyle && wm_cl >= 0)
            win_redraw_all();
        return;
    }
#endif
    if (imgs[i].cl < NCL)
        cls[imgs[i].cl]->imgbytes -= imgs[i].bm.stride * imgs[i].bm.h;
    bm_free(&imgs[i].bm);
    free(imgs[i].mask);
    imgs[i].mask = 0;
    imgs[i].id = 0;
}

/* ---- events ---- */
static void flush(int cl);
void ev_to(int cl, struct dpyev *e)
{
    struct client *c = cls[cl];
    if (!c->used)
        return;
    if (c->npend >= NPEND) {
        flush(cl);                      /* a burst (keys typed fast): into the ring now; only a full ring loses any */
        if (!c->used || c->dead || c->npend >= NPEND) {
            c->lost = 1;
            return;
        }
    }
    if (e->type == EV_MOTION && c->npend) {     /* motion merged first (D38 4.1) */
        struct dpyev *l = &c->pend[c->npend - 1];
        if (l->type == EV_MOTION && l->win == e->win && l->qual == e->qual) {
            *l = *e;
            return;
        }
    }
    c->pend[c->npend++] = *e;
}
/* a whole drag's exposes not answered yet (a bit a client) and since when: what is drawn off the screen is shown when
 * they have drawn (their next DPY_DRAW), or after 60 ms, so a frame never shows the part cleared and not yet drawn */
static u32 expose_wait, expose_t;
#ifdef ZENITH
/* D70 stage 7: a theme switch's show held until every window it exposed has been drawn again (its program's next
 * DPY_DRAW for it), at most HOLD_MAX: the screen pushed to the card once, not once for the frames and again for each
 * window as its program draws (a theme switch pushed 3.4 screens on FS-UAE's 68020, docs/d70-zenith.md 23) */
static u32 hold_win[NWIN_MAX / 32];     /* the windows (slots) still to draw: a bit each */
#define HOLD_ANY (hold_win[0] | hold_win[1])
#define HOLD_SET(i) (hold_win[(i) >> 5] |= 1u << ((i) & 31))
#define HOLD_CLR(i) (hold_win[(i) >> 5] &= ~(1u << ((i) & 31)))
static u32 hold_t0;                     /* since when */
static u8 hold_on;                      /* 1: a theme switch; 2: any other expose (below) */
#define HOLD_MAX 5600000u               /* E-clock ticks: about 8 s (a program that does not draw is not waited
                                         * longer; the session on FS-UAE's 14 MHz 68020 takes 4-6 s to draw its own
                                         * windows again after a theme it decoded first) */
/* 2 (docs/d136-bench.md 9): a window that opened or came free is not shown empty and then again with its inside: what
 * a program was asked to draw is waited for, at most this long, and the card gets the screen once. (On a 68060 of 50 MHz
 * a large window was two pushes of 0.4 s.) */
#define HOLD_SHORT 85000u               /* E-clock ticks: 120 ms */
_Static_assert(NWIN_MAX == 64, "hold_win: two words of bits");
static int held(void)
{
    if (!hold_on)
        return 0;
    for (int i = 0; i < NWIN; i++)
        if (!wins[i].id)
            HOLD_CLR(i);                /* (closed meanwhile) */
    if (HOLD_ANY && (u32)(sys_hrtime() - hold_t0) < (hold_on == 2 ? HOLD_SHORT : HOLD_MAX))
        return 1;
#ifdef ZT_PROFILE
    dprintf(1, "displayd: prof hold %u windows left 0x%x%08x\n", (u32)(sys_hrtime() - hold_t0), hold_win[1], hold_win[0]);
#endif
    hold_on = 0;
    hold_win[0] = hold_win[1] = 0;
    return 0;
}
/* D70 stage 11: has client cl read its DPYS_THEME record? A program's draw before it has (an expose it was answering
 * when the theme changed, in the old theme's colours) is not its window's redraw: counted as one, it ended the hold
 * before the session drew its panel in the new theme (zsession-test saw the old panel, docs/d70-zenith.md 27.1) */
static int theme_read(int cl)
{
    struct client *c = cls[cl];
    if (!c->theme_wait)
        return 1;
    u32 tail;
    if (prot_full()) {
        struct upost q = { 4, (u32)&tail, 4 };
        if (sys_post(POST_READ, c->port, &q) < 0)
            return 1;                   /* (its ring is gone: nothing to wait for) */
    } else
        tail = ((volatile const struct dpyring *)c->ring)->tail;
    if ((int)(tail - c->theme_at) < 0)
        return 0;
    c->theme_wait = 0;
    return 1;
}
#endif
void ev_win(int s, int type, int code, int arg, int x, int y, int w, int h)
{
    struct win *wi = &wins[s];
    struct dpyev e;
    memset(&e, 0, sizeof e);
    e.type = (u8)type; e.code = (u8)code; e.win = wi->id; e.arg = (u16)arg;
    e.x = (s16)x; e.y = (s16)y; e.w = (u16)w; e.h = (u16)h;
    e.qual = btns;
    ev_to(wi->cl, &e);
    if (type == EV_EXPOSE && shadowing) {       /* a whole drag uncovered a part its program draws: shown with it */
        if (!expose_wait)
            expose_t = sys_hrtime();
        expose_wait |= 1u << wi->cl;
    }
#ifdef ZENITH
    if (type == EV_EXPOSE && rtg && !shadowing && !hold_on) {
        hold_on = 2;
        hold_win[0] = hold_win[1] = 0;
        hold_t0 = sys_hrtime();
    }
    if (type == EV_EXPOSE && hold_on)
        HOLD_SET(s);
#endif
}
void ev_wm(int type, int win, int code, int arg, int x, int y, int w, int h)
{
    if (wm_cl < 0)
        return;
    struct dpyev e;
    memset(&e, 0, sizeof e);
    e.type = (u8)type; e.code = (u8)code; e.win = (u16)win; e.arg = (u16)arg;
    e.x = (s16)x; e.y = (s16)y; e.w = (u16)w; e.h = (u16)h;
    e.qual = btns;
    ev_to(wm_cl, &e);
}
static void drop(int cl);
static int post(struct client *c, u32 off, const void *src, u32 len)
{
    struct upost p = { off, (u32)src, len };
    return sys_post(POST_WRITE, c->port, &p);
}
/* the queued events into the client's ring: as many as fit (the client's tail read from its memory), then the head;
 * the rest dropped and DPYR_LOST set */
static void flush(int cl)
{
    struct client *c = cls[cl];
    if (!c->used || c->dead || (!c->npend && !c->lost))
        return;
    volatile const struct dpyring *r = (const struct dpyring *)c->ring;
    u32 tail;
    if (prot_full()) {                  /* D60 5.5: the client's memory is not ours to read: the tail through its window */
        struct upost q = { 4, (u32)&tail, 4 };
        if (sys_post(POST_READ, c->port, &q) < 0) {
            c->dead = 1;
            return;
        }
    } else
        tail = r->tail;
    u32 used = c->head - tail;
    if (used > c->nrec)                 /* the client's tail is nonsense: nothing fits, the client is told */
        used = c->nrec;
    int put = 0, rc = 0;
    while (put < c->npend && used < c->nrec) {
        u32 at = c->head % c->nrec, run = c->nrec - at;
        u32 n = (u32)(c->npend - put);
        if (n > run) n = run;
        if (n > c->nrec - used) n = c->nrec - used;
        rc = post(c, sizeof(struct dpyring) + at * sizeof(struct dpyev), &c->pend[put], n * sizeof(struct dpyev));
        if (rc < 0)
            break;
        put += (int)n;
        used += n;
        c->head += n;
    }
    if (put < c->npend) {
        c->lost = 1;
#ifdef ZENITH
        if ((int)(c->theme_at - c->head) > 0)
            c->theme_wait = 0;          /* (the theme's record lost: it draws everything again at DPYR_LOST) */
#endif
    }
    c->npend = 0;
    if (rc >= 0 && c->lost) {
        u32 f = DPYR_LOST;
        rc = post(c, 8, &f, 4);
        c->lost = 0;
    }
    if (rc >= 0)
        rc = post(c, 0, &c->head, 4);
    if (rc < 0)
        c->dead = 1;                    /* its port or its ring is gone: so is the client (dropped in the loop) */
}

/* ---- the screen ---- */
static const u16 def_pal[16] = {       /* look (a), "flat with a hint of depth" (docs/desktop-looks) */
    0x344, 0x112, 0xEEE, 0x223, 0x47B, 0xBBC, 0x455, 0xFFF,
    0xCCD, 0xD54, 0x7C5, 0xEB4, 0x69E, 0xB7C, 0x5BC, 0x567,
};
static void default_style(void)
{
    memset(&style, 0, sizeof style);
    style.size = sizeof style;
    memcpy(style.palette, def_pal, sizeof def_pal);
    style.left = style.right = style.bottom = 1;
    style.top = 12;
    style.title = 11;
    int fh = font_h(font_id(DPYF_UI));  /* a taller desktop font: the title bar as much taller (as zdesk's themes) */
    if (fh > 8) {
        style.top = (u8)(style.top + fh - 8);
        style.title = (u8)(style.title + fh - 8);
    }
    style.shadow = 1;
    style.border[0] = style.border[1] = 1;
    style.bar[0] = 5; style.bar[1] = 4;
    style.text[0] = 6; style.text[1] = 7;
    style.shadowc = 3;
    style.gadx[0] = 128 + 10;           /* the close gadget at the right, an x (no manager: the built-in style) */
    /* drags: the outline on a 68020/68030, the whole window on a 68040/68060 (and Emu68, which says 68040): D38
     * question 3's default, from the CPU AmigaOS found (exec's AttnFlags, through ZINE_INFO) */
    u32 zi[7];
    int fast = sys_machine(zi, 7) == 0 && (zi[UZI_ATTN] & UZA_FASTCPU);
    style.drag = fast ? 0 : DRAG_OUTLINE;
#ifdef ZENITH
    dp_fast16 = fast;
#endif
}
static int pf2_pen = -1;                /* a lifted window's stand-in for pen 0 (D38 "Dragging with the chips") */
static int cop_ptr;                     /* the pointer's colours 17-19 in the Copper lists (D61) */
static u16 ptrcol[3] = { 0x000, 0xFFF, 0x888 };         /* the pointer's: sprite 0's colours 17-19 (DPY_MOUSE) */
#ifndef NO_RTG
static void drv_palette(void);
#endif
#ifdef ZENITH
static int pal_quiet;                   /* set_palette's caller draws every window again itself (screen_resized) */
static u32 restyle_at;                  /* D70 stage 6: a DPY_WM_STYLE's redraw, due at this tick (0 none) */
#endif
static void set_palette(void)
{
#ifdef ZENITH
    if (rtg && DEEP_BM(&scr)) {         /* D70 4.4: the pens' colours are drawn into the deep screen: a change of them
                                         * means every window drawn again (themes change rarely); the pointer's only
                                         * a show */
        dpx was[16];
        memcpy(was, pen_rgb, sizeof was);
        deep_pens(style.palette, ptrcol);
        cw(&copl[0][cop_col + 1], style.palette[0] & 0xFFF);
        cw_flush();
        fb_pens(&card, style.palette, 16, ptrcol);
        drv_palette();                  /* stage 7: an 8-bit picture's palette (the pens, the cube, the greys) */
        fb_strip(&card);                /* D66: the pixels no logical one covers, in pen 0's colour */
        if (memcmp(was, pen_rgb, sizeof was)) {
            if (grabbed && !pal_quiet)
                win_screen();
            fb_all();
        } else                          /* D70 29: the pens as they were (a pointer's new picture): the pointer alone,
                                         * not the whole screen pushed again (7.7 MB at 1600 x 1200) */
            fb_ptr_damage();
        return;
    }
#endif
    if (rtg) {                          /* D43: the card's pens, all shown again; the chipset's colour 0 */
        cw(&copl[0][cop_col + 1], style.palette[0] & 0xFFF);
        cw_flush();
        fb_pens(&card, style.palette, 16, ptrcol);
#ifndef NO_RTG
        drv_palette();                  /* D65: an 8-bit picture's colours are the card's palette */
        fb_strip(&card);                /* D66: the pixels no logical one covers, in pen 0's colour */
#endif
        fb_all();
        return;
    }
    for (int f = 0; f < 2; f++) {
        for (int i = 0; i < 16; i++)    /* (D62: all 16, so a deeper screen later finds its colours set) */
            cw(&copl[f][cop_col + 2 * i + 1], style.palette[i] & 0xFFF);
        if (cop_col2)
            for (int i = 0; i < 16; i++)
                cw(&copl[f][cop_col2 + 2 * i + 1], style.palette[i == pf2_pen ? 0 : i] & 0xFFF);
    }
    cw_flush();
}

/* ---- the Copper list's changing part (D38 "Dragging with the chips") ----
 * dyn_build writes the list for the screen alone (lift 0) or with a lifted window in playfield 2: its bitmap's first
 * line of plane 0 at lift->p, a plane's line lift->bpr bytes (the window's bytes, then 88 zero bytes), placed with
 * its column 0 at screen column hx (a multiple of 8) and its line 0 at hy, lift->h lines; zero: 88 zero bytes. */
static const struct bm *lift;
static int hx, hy;
static const u8 *zero88;
static void dyn_build(u16 *c0, int on, int f)   /* f: the field (0 long: lines 0, 2...; 1 short: 1, 3...) */
{
    u16 *c = SH(c0);                    /* (D69: its shadow with a checked grab) */
    if (rtg)
        on = -1;                        /* (D139 13: the desktop is a card's: no planes, colour 0 alone) */
#define MOVE(r, v) do { *c++ = (u16)(r); *c++ = (u16)(v); } while (0)
    int depth = scr.depth, f3 = aga, wrapped = 0;
    u32 fo = lace && f ? scr.stride : 0;    /* the short field's planes start a line further in */
    u16 lm = (u16)(lace ? scr.stride : 0);  /* and each field passes over the other's lines */
    if (on < 0) {
        MOVE(0x100, 0x0200);
        MOVE(0x102, 0);
    } else if (!on) {
        MOVE(0x100, (shres ? 0x0240 : 0x8200) | depth << 12 | lace << 2);  /* BPLCON0: hires or (D62) super-hires,
                                                                             * LACE: interlaced */
        MOVE(0x102, 0);
        MOVE(0x104, 0x0024);                /* BPLCON2: the sprites in front of the planes */
        MOVE(0x108, scr.stride - scr.bpr + lm);
        MOVE(0x10A, scr.stride - scr.bpr + lm);
        MOVE(0x092, f3 ? 0x38 : 0x3C);      /* the console's fetch window (kernel/gfx.c); D62: super-hires fetches a
                                             * unit of 64 pixels every 8 colour clocks, so 20 units to 0xD0 */
        MOVE(0x094, shres ? 0xD0 : f3 ? 0xC0 : 0xD4);
        for (int k = 0; k < depth; k++) {
            u32 p = (u32)scr.p + (u32)k * scr.bpr + fo;
            MOVE(0x0E0 + 4 * k, p >> 16);
            MOVE(0x0E2 + 4 * k, p);
        }
    } else {
        /* playfield 2 placed: the pointer in 64-pixel steps (8-byte aligned for the 64-bit fetch), BPLCON1's delay the
         * rest. One more fetch unit on the left (DDFSTRT $28): the first unit lies left of the display window */
        int sft = hx & 63;
        const u8 *p2 = lift->p - 8 * (((hx - sft) >> 6) + 1);
        int d = sft * 2;                    /* the delay in 35 ns steps: bits 2-5 to 4-7, 0-1 to 12-13, 6-7 to 14-15 */
        MOVE(0x100, 0x8610 | lace << 2);    /* BPLCON0: hires, dual playfield, 8 planes */
        MOVE(0x102, (d & 0x3C) << 2 | (d & 3) << 12 | (d & 0xC0) << 8);
        MOVE(0x104, 0x0064);                /* BPLCON2: playfield 2 in front, the sprites in front of both */
        MOVE(0x108, scr.stride - 88 + lm);
        MOVE(0x10A, (u16)-88);
        MOVE(0x092, 0x28);
        MOVE(0x094, 0xC0);
        for (int k = 0; k < 4; k++) {
            u32 p = (u32)scr.p + (u32)k * scr.bpr - 8 + fo, z = (u32)zero88;
            MOVE(0x0E0 + 8 * k, p >> 16);   /* playfield 1: planes 1, 3, 5, 7 */
            MOVE(0x0E2 + 8 * k, p);
            MOVE(0x0E4 + 8 * k, z >> 16);   /* playfield 2: 2, 4, 6, 8, the zero line until the window */
            MOVE(0x0E6 + 8 * k, z);
        }
        for (int e = 0; e < 2; e++) {
            int y = e ? hy + lift->h : hy;
            if (lace && (y & 1) != f)
                y++;                        /* the field's first line at or below it */
            if (y >= scr.h)
                break;
            int v = DIW_V + (y >> lace) - 1;    /* the line above: after its fetch, before the next one's */
            if (v >= 256 && !wrapped) {
                *c++ = 0xFFDF; *c++ = 0xFFFE;
                wrapped = 1;
            }
            *c++ = (u16)((v & 0xFF) << 8 | 0xD9);
            *c++ = 0xFFFE;
            for (int k = 0; k < 4; k++) {
                u32 p = e ? (u32)zero88 : (u32)p2 + (u32)k * lift->bpr + (u32)(y - hy) * lift->stride;
                MOVE(0x0E4 + 8 * k, p >> 16);
                MOVE(0x0E6 + 8 * k, p);
            }
            MOVE(0x10A, e ? (u16)-88 : (u16)(lift->stride - 88 + (lace ? lift->stride : 0)));
        }
    }
    if (lace) {
        /* the next field's list, kept right by the Copper: the long field's after a short one; only a long field has
         * line frame_l (312 PAL, 262 NTSC), and there the short field's is named instead */
        MOVE(0x080, cop1[0] >> 16);
        MOVE(0x082, cop1[0]);
        if (!wrapped) {
            *c++ = 0xFFDF; *c++ = 0xFFFE;
        }
        *c++ = (u16)((frame_l & 0xFF) << 8 | 0x01);
        *c++ = 0xFFFE;
        MOVE(0x080, cop1[1] >> 16);
        MOVE(0x082, cop1[1]);
    } else {                            /* D55: after an interlaced screen alternated the fields, the one list again */
        MOVE(0x080, cop1[0] >> 16);
        MOVE(0x082, cop1[0]);
    }
    *c++ = 0xFFFF;
    *c++ = 0xFFFE;
    if (chk_chips) {                    /* D69: the rest of the buffer ends too (a lone half left by a longer list
                                         * would be refused, reachable or not) */
        while (c < SH(c0) + 128) {
            *c++ = 0xFFFF;
            *c++ = 0xFFFE;
        }
    }
    cdirty(c0, (u32)(c - SH(c0)));
#undef MOVE
}
/* the other buffer's lists written, then the words that name them (both fields'): the Copper takes them at the top
 * of the next frame (in interlace a field). Before writing again the frame after the last change must have begun
 * (the Copper may still run the old lists until then) */
static u32 flip_t;
static int flip_line = -1;
static int flip_late;                   /* the last flip was written well below its frame's jump, so nothing of it shows before the next */
static void dyn_settle(void)
{
    if (flip_line < 0)
        return;
    u32 need = (u32)(frame_l - flip_line + 3) * 46u;   /* lines of 64 us in E-clock ticks (709,379 Hz PAL, 715,909 NTSC) */
    while ((u32)(sys_hrtime() - flip_t) < need)
        ;
    flip_line = -1;
}
#define JUMP_BY 24                      /* the fixed lists' jump is made before this line: they begin at line 14 at the latest (the
                                         * kernel's stubs) and are at most 64 moves, two lines */
/* the jump words written: the beam and the time read only after them (a reading delayed by a preemption then only
 * makes the settle longer; read before, it could end early and let a running list be rewritten: the D55 reviews) */
static void flip_mark(int was)          /* was: the beam's line before they were written */
{
    flip_line = dpy_beam() + DIW_V;
    flip_t = sys_hrtime();
    flip_late = was >= JUMP_BY && flip_line >= was;     /* (a whole frame between the two: seen as late too, and then it is) */
}
static void dyn_flip(int on)
{
    dyn_settle();
    int b = dyn_cur ^ 1;
    for (int f = 0; f < 2; f++)
        dyn_build(dyn[b][f], on, f);
    dyn_cur = b;
    if (scr_shown()) {                  /* D55: a screen is in front; the desktop's lists wait for its return */
        cw_flush();
        return;
    }
    int was = dpy_beam() + DIW_V;
    cbarrier();                         /* (D69: the build and then the flip, in that order, in one call) */
    for (int f = 0; f < 2; f++)
        cw(cop_jmp[f], (u16)(u32)dyn[b][f]);
    cw_flush();
    flip_mark(was);
}
/* D55: show a screen's trampolines (t0, t1: the fields'), or the desktop's changing part again (0) */
void cop_show(const u16 *t0, const u16 *t1)
{
    dyn_settle();
    int was = dpy_beam() + DIW_V;
    cbarrier();                         /* (D69: what was built before, sent before the jump words) */
    for (int f = 0; f < 2; f++)
        cw(cop_jmp[f], (u16)(u32)(t0 ? (f ? t1 : t0) : dyn[dyn_cur][f]));
    cw_flush();
    flip_mark(was);
}
void cop_settle(void) { dyn_settle(); }
/* D139 16: what the last flip named is not on view yet and will not be for t E-clock ticks more: it may still be changed */
int cop_pending(u32 t)
{
    s32 left = (frame_l - flip_line) * 45;      /* (a line is 45.4 or 45.5 ticks) */
    return flip_line >= 0 && flip_late && left > 0 && sys_hrtime() - flip_t + t < (u32)left;
}
int hw_ok(void) { return aga && use_blit && cop_col2 && scr.depth == 4 && !shres; }    /* (D62: hires only) */
void hw_show(const struct bm *b, const u8 *zero, int x, int y, int pen)
{
    if (pen != pf2_pen) {
        pf2_pen = pen;
        set_palette();
    }
    lift = b;
    zero88 = zero;
    hx = x;
    hy = y;
    dyn_flip(1);
}
void hw_off(void)
{
    dyn_flip(0);
    dyn_settle();                       /* in use now: the window's bitmap may go */
    lift = 0;
}
void hw_wait(void) { dyn_settle(); }

/* the pointer, 16 x 16 lores pixels: o the outline (colour 17), w the fill (18) */
static const char *const arrow[16] = {
    "o...............", "oo..............", "owo.............", "owwo............", "owwwo...........",
    "owwwwo..........", "owwwwwo.........", "owwwwwwo........", "owwwwwwwo.......", "owwwwwoooo......",
    "owwowwo.........", "owo.owwo........", "oo..owwo........", "o....owwo.......", ".....owwo.......",
    "......oo........",
};

/* ---- D61 (docs/d61-mouse.md 5): the mouse's setting, DPY_MOUSE ---- */
static struct dpymouse ms;              /* in effect */
static const struct dpyptr *ptr_cur;    /* D57 21.3: a client's pointer shown instead of ms's picture, or 0 */
static int ptr_col;                     /* ... with its own colours (a screen's) */
#ifdef ZENITH
static int p2on, p2w, p2h, p2hx, p2hy;  /* D70: DPY_POINTER2's picture (copied) is the desktop's pointer */
static u32 p2buf[32 * 32];
static void theme_event(void);
static u8 drag_was;                     /* DPY_WM_STYLE's drag while DPY_WM_STYLE2's is in effect */
#define PHX (ptr_cur ? ptr_cur->hotx : p2on && DEEP_BM(&scr) && !scr_shown() ? p2hx : ms.hotx)
#define PHY (ptr_cur ? ptr_cur->hoty : p2on && DEEP_BM(&scr) && !scr_shown() ? p2hy : ms.hoty)
#else
#define PHX (ptr_cur ? ptr_cur->hotx : ms.hotx)     /* the hot spot shown */
#define PHY (ptr_cur ? ptr_cur->hoty : ms.hoty)
#endif
_Static_assert(sizeof(struct dpyptr) == DPYPTR_FIRST, "struct dpyptr");
static u16 ptr_pa[16], ptr_pb[16];      /* a card's pointer: its picture's two planes */
static u8 pend;                         /* a card: the pointer moved and is not on the glass yet */
static u32 pend_t;                      /* the tick of the record that moved it */
static u32 nptr, tptr, mptr;            /* DPY_STAT's: card pointer shows, their ticks from the kernel's record, the most */
static void kernel_events(void);
#ifndef NO_RTG
static void band_hook(void);
#endif
static void mouse_defaults(void)
{
    if (ms.size)
        return;
    ms.size = sizeof ms;
    ms.speed = 100;
    ms.mult = 200;                      /* "low": beyond 4 counts a frame doubled, as D38's default */
    ms.thresh = 4;
    ms.dclick = 50;
    memcpy(ms.colour, ptrcol, sizeof ms.colour);
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            if (arrow[y][x] == 'o') ms.image[2 * y] |= (u16)(0x8000 >> x);
            if (arrow[y][x] == 'w') ms.image[2 * y + 1] |= (u16)(0x8000 >> x);
        }
}
/* the picture and colours in effect (ptr_cur: a client's own, D57 21.3; else ms) onto the sprite (the chipset) or the
 * card's pointer */
static void mouse_image(void)
{
    const u16 *img = ptr_cur ? ptr_cur->image : ms.image;
    memcpy(ptrcol, ptr_cur && ptr_col ? ptr_cur->colour : ms.colour, sizeof ptrcol);
    if (rtg && !scr_shown()) {
        for (int y = 0; y < 16; y++) {
            ptr_pa[y] = img[2 * y];
            ptr_pb[y] = img[2 * y + 1];
        }
        fb_pointer_image(ptr_pa, ptr_pb);
#ifdef ZENITH
        fb_pointer_argb(p2on && !ptr_cur && DEEP_BM(&scr) ? p2buf : 0, p2w, p2h);
#endif
        if (grabbed) {                  /* (at the start the card's set-up draws it) */
            fb_pointer(ptx - PHX, pty - PHY);
            set_palette();
        }
        return;
    }
    memcpy(ptr_spr + 2, img, sizeof ms.image);              /* sprite DMA reads it next frame */
    for (int f = 0; f < 2; f++)
        for (int i = 0; i < 3; i++)
            cw(&copl[f][cop_ptr + 2 * i + 1], ptrcol[i]);
    cw_flush();
}
static void mouse_apply(int x, int y);
static int shx, shy;                    /* the hot spot the kernel has */
/* D57 21.3: the pointer to show now: the front screen's own (SS_POINTER), else, with the desktop in front, the focused
 * guest window's (WS_POINTER), else the desktop's; shown when it changed */
void ptr_update(void)
{
    const struct dpyptr *p = scr_shown() ? scr_ptr() : focus >= 0 && wins[focus].id && (wins[focus].kind == WK_GUEST || wins[focus].kind == WK_OVERLAY) ?
                                                        (const struct dpyptr *)wins[focus].ptr : 0;
    int col = p && scr_shown();
    if (p == ptr_cur && col == ptr_col && !p)
        return;                         /* (a client's own is copied again: it may have been replaced in place) */
    ptr_cur = p;
    ptr_col = col;
    if (!grabbed && !rtg)
        return;                         /* (shown at the grab) */
    mouse_image();
    if (shx != PHX || shy != PHY)
        mouse_apply(-1, -1);            /* (the kernel's hot spot) */
}
/* a client's struct dpyptr read once and checked (SS_POINTER, WS_POINTER): 0, -EFAULT or -EINVAL */
int ptr_read(struct umsg *m, u32 addr, struct dpyptr *out)
{
    if ((addr & 1) || dpy_peer(m, PEER_RD, addr, DPYPTR_FIRST) < 0)
        return -EFAULT;
    memcpy(out, (const void *)addr, DPYPTR_FIRST);
    if (out->size < DPYPTR_FIRST || (u8)out->hotx > 15 || (u8)out->hoty > 15)
        return -EINVAL;
    out->size = DPYPTR_FIRST;
    return 0;
}
/* the kernel's pointer (CON_MOUSE's struct umouse) for the screen shown, at X, Y (negative: where it is) */
static void mouse_apply(int x, int y)
{
    struct umouse u;
    memset(&u, 0, sizeof u);
    u.size = sizeof u;
    int oncard = rtg && !scr_shown();   /* (D139 13: a screen in front of a card's desktop: the chipset's units) */
    u32 W = oncard ? card.w : (u32)base_w << shres, H = oncard ? card.h : (u32)base_h << lace;
    u32 gx = (u32)ms.speed * 256 / 100, gy = gx * H * (u32)base_w / (2 * W * (u32)base_h);  /* the same distance on
                                         * the glass down: a hires pixel is about half a line's height */
    u.gainx = (u16)(gx < 1 ? 1 : gx > 0x1000 ? 0x1000 : gx);
    u.gainy = (u16)(gy < 1 ? 1 : gy > 0x1000 ? 0x1000 : gy);
    u.mult = (u16)((u32)ms.mult * 256 / 100);
    u.thresh = (u8)(base_h <= 200 ? ms.thresh * 5 / 6 : ms.thresh);    /* NTSC: 60 frames a second, not 50 */
    int sx = 0, sy = 0;                 /* the sprite in the chipset's frame (on a card unseen, kept in range) */
    while (sx < 3 && (W >> sx) > (u32)base_w)
        sx++;
    while (sy < 3 && (H >> sy) > (u32)base_h)
        sy++;
    u.shift = (u8)(sx | sy << 2);
    u.w = (u16)W;
    u.h = (u16)H;
    u.x = (short)x;
    u.y = (short)y;
    shx = PHX, shy = PHY;
    u.hotx = (signed char)(2 * PHX);             /* the sprite's pixels are lores: two hires pixels */
    u.hoty = PHY;
    sys_conmouseset(gfd, &u);
}
/* DPY_MOUSE's checks: 0, or -EINVAL */
static int mouse_ok(const struct dpymouse *m)
{
    return m->size < DPYMOUSE_FIRST || m->speed < 10 || m->speed > 800 || m->mult < 100 || m->mult > 800 ||
           m->thresh > 127 || m->dclick < 10 || m->dclick > 300 || (u8)m->hotx > 15 || (u8)m->hoty > 15 ? -EINVAL : 0;
}
static u16 swapq(u16 q)                 /* DPYMF_SWAP: the left and right buttons swapped where they come in */
{
    if (!(ms.flags & DPYMF_SWAP) || !(q & GQ_LBUTTON) == !(q & GQ_RBUTTON))
        return q;
    return q ^ (GQ_LBUTTON | GQ_RBUTTON);
}
/* a press of button WHICH at tick T: 2 when it doubles the last press, else 1 (a third counts as a first) */
static int lastb, lastx, lasty, lastn;
static u32 lastt;
static u16 clicks(int which, u32 t)
{
    int d = which == lastb && lastn == 1 && t - lastt < ms.dclick && ptx - lastx <= 4 && lastx - ptx <= 4 &&
            pty - lasty <= 4 && lasty - pty <= 4;
    lastb = which;
    lastt = t;
    lastx = ptx;
    lasty = pty;
    lastn = d ? 2 : 1;
    return (u16)lastn;
}
/* a record in the chipset's units (hires pixels, frame lines) for D55's screens, which take those */
static const struct ugevent *canon(const struct ugevent *e)
{
    static struct ugevent c;
    c = *e;
    c.x = (short)(c.x >> shres);
    c.y = (short)(c.y >> lace);
    return &c;
}

/* ---- screen modes (D38 "Screen modes", D62): hires or super-hires, interlaced or not, PAL or NTSC as the console
 * is (the video standard is the system's, CON_MODE) ---- */
#define LACE_SPARE (512u << 10)         /* chip RAM left after a screen bigger than hires: drags, copies, sound, disks */
/* the desktop's lines of /etc/screen (D62), else (none there) of the older /etc/zdesk/screen (display/lib/screenfile.c):
 * its mode (no file, no line, auto: hires) and depth (0: the machine's); its font (docs/d38-desktop.md "Fonts") into
 * font_name and font_size (none: "", 0) */
static char font_name[32];
static int font_size, file_depth, font_def;     /* font_def: no font line (SCREEN_DEFFONT on the chipset) */
static int want_q;                      /* D66: the desktop's scale asked for (0 auto, else halves): /etc/screen's, then
                                         * DPY_SCALE's (docs/d66-ui-scaling.md 3) */
static int file_dc, file_dw, file_dh, file_dbits, file_zc;
static int mode_file(void)
{
    struct dpyscreen sf;
    int r = dpy_screenfile(SCREEN_SYS, &sf, "displayd");
    file_dc = sf.dc;                    /* D65: the desktop-card line (/etc/screen's only); else D63's pi line, its */
    file_dw = sf.dcw;                   /* older spelling on a Pi ("pi off": the chipset) */
    file_dh = sf.dch;
    file_dbits = sf.dcbits;
    file_zc = sf.zc;                    /* D65 12.1: zdesk-card */
    want_q = sf.dscale;                 /* D66 (0: auto) */
    if (!(sf.found & SF_DCARD) && (sf.found & SF_PI)) {
        file_dc = sf.pw ? 1 : -1;
        file_dw = sf.pw, file_dh = sf.ph, file_dbits = sf.pbits;
    }
    if (r < 0 || !(sf.found & SF_DESKTOP))
        dpy_screenfile(SCREEN_OLD_SYS, &sf, "displayd");
    strcpy(font_name, sf.font);
    font_size = sf.size;
    font_def = sf.fdef;
    file_depth = sf.depth;
    return sf.mode;
}
/* a mode's facts: interlaced, super-hires */
static int m_lace(int m) { return m == DPYM_LACE || m == DPYM_SHRES_LACE; }
static int m_shres(int m) { return m == DPYM_SHRES || m == DPYM_SHRES_LACE; }
static int cur_mode(void) { return shres ? DPYM_SHRES + lace : lace; }
/* the depths the chips take in hires (D38 6.1; the partner 2026-12-23: 4 colours too, 2 planes on every chipset): AGA 3 or 4 at the 64-bit fetch, OCS/ECS 3 (4 at the 16-bit fetch
 * would take every bus slot of the picture's lines); super-hires (D62) is AGA's, 3 or 4 at the 64-bit fetch */
static int depth_ok(int d) { return d == 2 || d == 3 || (d == 4 && aga); }
/* the screen's bitmap for a mode: 0, -ENOMEM (no chip RAM; a screen bigger than hires also when less than LACE_SPARE
 * would be left) */
static int mode_alloc(struct bm *b, int m, int depth)
{
    int w = base_w << m_shres(m), h = base_h << m_lace(m);
    u32 need = (u32)h * (u32)(w / 8) * (u32)depth, mi[4];
    if ((m_lace(m) || m_shres(m)) && sys_meminfo(mi) == 0 && mi[0] < need + LACE_SPARE) {
        dprintf(2, "displayd: %ux%u needs %u KB of chip RAM, %u KB free: hires\n", w, h, (need + LACE_SPARE) >> 10,
                mi[0] >> 10);
        return -ENOMEM;
    }
    u32 was = chip_used;
    if (bm_alloc(b, w, h, depth) < 0)
        return -ENOMEM;
    b->kept = 0;                        /* the screen is not a kept copy */
    chip_used = was;
    return 0;
}

/* ---- D43: a graphics card's screen (docs/d43-rtg.md 3-5): the one zenixboot RTG took over from AmigaOS ---- */
#ifndef NO_RTG
static struct hwfb *test_card;          /* a test's pretend card's record: cleared when we end (the card is ours) */
static u32 hvs_reg, hvs_on, hvs_off;    /* the Pi's SCALER_DISPLIST1 and its two values (HWFB_HVS), 0: none */
static void hvs_show(int on)            /* the HDMI shows the card's picture (1) or the chipset's (0) */
{
    if (hvs_reg)
        *(volatile u32 *)hvs_reg = __builtin_bswap32(on ? hvs_on : hvs_off);  /* the Pi's registers: little-endian */
}
/* ---- D66 (docs/d66-ui-scaling.md 3): the desktop's scale on a card: the pens at the card's size divided by it ---- */
/* auto: the largest whole scale up to 4 that leaves at least 640 x 400 (in halves) */
static int scale_auto(unsigned w, unsigned h)
{
    for (int k = 4; k > 1; k--)
        if (w / (unsigned)k >= 640 && h / (unsigned)k >= 400)
            return 2 * k;
    return 2;
}
static int scale_fits(unsigned pw, unsigned ph, int q)
{
    unsigned w = pw * 2 / (unsigned)q;
    return fb_size_ok(w, ph * 2 / (unsigned)q, 1, w);
}
/* the scale for a picture of pw x ph: the one asked for (0 auto), or the next smaller one whose logical size the
 * server draws on (at least 320 x 200), said */
static int scale_for(unsigned pw, unsigned ph, int want)
{
    static const u8 down[5] = { 8, 6, 4, 3, 2 };   /* (the scales, largest first) */
    int q = want ? want : scale_auto(pw, ph);
    for (int i = 0; i < 5 && q > 2 && !scale_fits(pw, ph, q); i++)
        if (down[i] < q)
            q = down[i];
    if (want && q != want)
        dprintf(2, "displayd: a scale of %d/2 leaves %ux%u under 320x200: %d/2\n", want, pw * 2 / (unsigned)want,
                ph * 2 / (unsigned)want, q);
    return q;
}
/* the pens' bitmap for pw x ph at q (and the row buffer a scale needs) -> 0, -ENOMEM (nothing kept) */
#ifdef ZENITH
int deep_next;
#endif
static int pens_new(struct bm *nb, u8 **row, unsigned pw, unsigned ph, int q)
{
    *row = 0;
#ifdef ZENITH
    if (deep_next) {                    /* D70: the deep screen, and a row buffer for the pointer (and the scale) */
        unsigned lw = pw * 2 / (unsigned)q;
        if (!(*row = malloc((pw > lw ? pw : lw) * 4)))
            return -ENOMEM;
        if (bm_alloc(nb, (int)lw, (int)(ph * 2 / (unsigned)q), DEEP) < 0) {
            free(*row);
            *row = 0;
            return -ENOMEM;
        }
        nb->kept = 0;
        chip_used -= nb->stride * nb->h;
        return 0;
    }
#endif
    if (q > 2 && !(*row = malloc(pw)))
        return -ENOMEM;
    if (bm_alloc(nb, (int)(pw * 2 / (unsigned)q), (int)(ph * 2 / (unsigned)q), CHUNKY) < 0) {
        free(*row);
        *row = 0;
        return -ENOMEM;
    }
    nb->kept = 0;                       /* the screen is not a kept copy */
    return 0;
}
/* the card's sizes at q (base, bpr, format already set): the logical size is what every other part uses */
static void card_scale(u8 *row, unsigned pw, unsigned ph, int q)
{
    free(card.row);
    card.row = row;
    card.q = (u8)q;
    card.pw = (u16)pw;
    card.ph = (u16)ph;
    card.w = (u16)(pw * 2 / (unsigned)q);
    card.h = (u16)(ph * 2 / (unsigned)q);
}
static int scale_now(void) { return rtg && card.q ? card.q : 2; }
static void screen_resized(int ow, int oh);

/* the record in the boot's hardware table (with full protection the kernel's copy, DRV_HWINFO), checked; 1: the screen
 * is the card's from now on (scr the pens' bitmap in fast RAM) */
static struct hwinfo hwcopy;
static void test_record(const struct hwfb *f)   /* the kernel's record of a test's pretend card is f now */
{
    struct hwfb r = *f;                 /* (a copy: without protection f lies in the low table, no memory of ours, and
                                         * the kernel reads a caller's own memory only) */
    int e = sys_drv(DRV_TESTFB, (u32)&r, TESTFB_SET);
    if (e < 0)
        dprintf(2, "displayd: the pretend card's record: %s\n", zstrerror(e) ? zstrerror(e) : "refused");
}
static int card_take(void)
{
    const struct hwinfo *h = (const struct hwinfo *)HWINFO_ADDR;
    if (prot_full()) {                  /* D60 stage 3: low chip RAM is not ours to read: the kernel's copy */
        if (sys_drv(DRV_HWINFO, (u32)&hwcopy, sizeof hwcopy) < (int)sizeof hwcopy)
            return 0;
        h = &hwcopy;
    }
    if (h->magic != HWINFO_MAGIC || h->fb.magic != HWFB_MAGIC)
        return 0;
    struct hwfb *f = (struct hwfb *)&h->fb;
    if (f->flags & HWFB_PI)
        return 0;                       /* D63: a pretend Pi is no card of its own (the kernel's driver takes it, D65) */
    if (f->format == 1
#ifdef ZENITH
        && !(f->flags & HWFB_TEST)      /* D70 stage 7: a test's pretend 8-bit card: the deep screen dithered (the
                                         * palette is the server's own, dp_pal8: a pretend card shows none) */
#endif
        ) {                             /* (CLUT: fb.c takes it for the Pi's picture only, whose palette we write) */
        dprintf(2, "displayd: the boot's RTG screen is a palette screen: the chipset's screen\n");
        return 0;
    }
    if (prot_full() && !(f->flags & HWFB_TEST)) {
        dprintf(2, "displayd: a graphics card's memory is not granted under full memory protection yet (D60 stage 4): "
                "the chipset's screen\n");
        return 0;
    }
    if ((f->flags & HWFB_TEST) && !f->base && fb_size_ok(f->width, f->height, f->bpp, f->bpr) &&
        (f->base = (u32)sys_memalloc(f->bpr * f->height)) != 0) {
        memset((void *)f->base, 0x5A, f->bpr * f->height);     /* a test's pretend card (dpytest -fb): ours, so it
                                         * lives exactly as long as we draw on it; a pixel never drawn shows */
        test_card = f;
        /* its address into the kernel's record (DRV_TESTFB: the test reads it there), the card shown read only to
         * the test that asked for it (dl_chip: its pid; with protection off SYS_shm changes nothing) */
        u32 asker = f->dl_chip;
        test_record(f);
        if (asker)
            sys_shm(SHM_OFFER, (void *)f->base, asker | SHMF_RO);
    }
    if (!fb_format_ok(f->format, f->bpp) || !fb_size_ok(f->width, f->height, f->bpp, f->bpr) || !f->base ||
        f->base + f->bpr * f->height < f->base) {
        dprintf(2, "displayd: the boot's RTG screen (%ux%u, format %u, %u bytes a pixel, %u a row) is not one I can "
                "draw on: the chipset's screen\n", f->width, f->height, f->format, f->bpp, f->bpr);
        return 0;
    }
    int q = scale_for(f->width, f->height, want_q);     /* D66 */
    u8 *row;
#ifdef ZENITH
    deep_next = 1;                      /* D70: a card of 15-32 bits gets the deep screen (stage 7: 8 bits too) */
#endif
    if (pens_new(&scr, &row, f->width, f->height, q) < 0) {
        dprintf(2, "displayd: no fast RAM for the RTG screen's pens (%u KB): the chipset's screen\n",
                ((u32)f->width * f->height * 4 / (u32)(q * q)) >> 10);
        return 0;
    }
    card.base = (u8 *)f->base;
    card.bpr = f->bpr;
    card_scale(row, f->width, f->height, q);
    card.format = f->format;
    card.bpp = f->bpp;
    if ((f->flags & HWFB_HVS) && f->hvs) {
        hvs_reg = f->hvs;
        hvs_on = f->dl_rtg;
        hvs_off = f->dl_chip;
    }
    rtg = 1;
    chip_budget = 2u << 20;             /* the kept copies are fast RAM now, a byte a pixel (D43 4) */
#ifdef ZENITH
    if (DEEP_BM(&scr))
        chip_budget = 4u << 20;         /* D70: the deep screen's kept copies, 4 bytes a pixel */
#endif
    dprintf(1, "displayd: RTG screen %ux%u, format %u, %u bytes a pixel, at 0x%x, %u bytes a row%s%s\n", card.pw,
            card.ph, card.format, card.bpp, (u32)card.base, card.bpr, hvs_reg ? ", the Pi's HDMI switched" : "",
            f->flags & HWFB_TEST ? " (a test's pretend card)" : "");
    if (card.q > 2)
        dprintf(1, "displayd: the desktop at scale %d/2: %ux%u\n", card.q, card.w, card.h);
    return 1;
}

/* ---- D65 (docs/d65-native-rtg.md 8): the desktop's picture on a card with a Zenix driver in the kernel. The kernel
 * owns the card: it makes the picture (CON_CARD's CARD_DESK on the grab's descriptor), sets its pens (CARD_PAL) and
 * shows it whenever this console is in front; drawing is D43's (the pens in fast RAM, converted into the picture) ---- */
static u8 drv_on, drv_pi;               /* the desktop is a driver's picture; on the Pi's */
static u16 drv_ow, drv_oh;              /* the output's own size (the HDMI's), 0 not fixed */
static int card_call(u32 req, struct ucard *u, int grab)
{
    u->size = sizeof *u;
    return sys3(89, CON_CARD | (grab ? CON_CARD_FD(gfd) : 0), (u32)u, req);
}
/* a driver is loaded (and, with full memory protection, the picture's pages are granted at CARD_DESK) */
static int drv_here(struct ucard *u)
{
    memset(u, 0, sizeof *u);
    return card_call(CARD_INFO, u, 0) == 0;
}
/* the picture of w x h x bits (0: the driver's default) in place of the screen (nothing changed on a failure) */
static int drv_set(unsigned w, unsigned h, unsigned bits)
{
    struct ucard u;
    if (!w) {                           /* the driver's default: its size known first (the pens' bitmap before the card) */
        struct ucardmode m[UCARD_MAXMODES];
        memset(&u, 0, sizeof u);
        u.data = (u32)m;
        u.len = sizeof m;
        int n = card_call(CARD_MODES, &u, 0);
#ifdef ZENITH
        unsigned nw = 0, nh = 0, nbits = 0;
#endif
        for (int i = 0; i < n; i++) {
            if (m[i].flags & UCMF_DESK) {
                w = m[i].w, h = m[i].h, bits = 8;
#ifdef ZENITH
                bits = m[i].bits & UCMB_32 ? 32 : m[i].bits & UCMB_16 ? 16 : 8;   /* D70 stage 7: the deepest */
#endif
            }
#ifdef ZENITH
            if (m[i].flags & UCMF_NATIVE) {
                nw = m[i].w, nh = m[i].h;
                nbits = m[i].bits & UCMB_32 ? 32 : m[i].bits & UCMB_16 ? 16 : 8;
            }
#endif
        }
#ifdef ZENITH
        /* D70 stage 12 (docs/d70-zenith.md 28.0): the output's own size first (the PiStorm's HDMI): any other is
         * stretched by the HVS at a factor that is seldom whole, and smooth text and icons look smudged. Only when the
         * deep screen leaves fast RAM to spare (4 bytes a pixel and 3 MB); else, or refused, the driver's default */
        u32 mi[4];
        if (nw && nbits >= 15 && (nw != w || nh != h || nbits != bits) && sys_meminfo(mi) == 0 &&
            mi[1] / 4 > nw * nh + (768u << 10)) {
            int r = drv_set(nw, nh, nbits);
            if (r >= 0)
                return r;
            dprintf(1, "displayd: the output's own size %ux%u: %s; the driver's default\n", nw, nh,
                    zstrerror(r) ? zstrerror(r) : "refused");
        }
#endif
        if (!w)
            return -ENODEV;
    }
    struct bm nb, old = scr;            /* (fast RAM first: nothing of the card changes when there is none) */
    int q = scale_for(w, h, want_q);    /* D66: the pens at the logical size */
    u8 *row;
#ifdef ZENITH
    deep_next = 1;                      /* D70: the deep screen, also at 8 bits (stage 7: dithered, d70-zenith.md 23) */
#endif
    if (pens_new(&nb, &row, w, h, q) < 0) {
#ifdef ZENITH
        deep_next = bits >= 15;         /* stage 7 (review): no fast RAM for the deep screen at 8 bits: the pens' */
        if (deep_next || pens_new(&nb, &row, w, h, q) < 0)
#endif
            return -ENOMEM;
    }
    memset(&u, 0, sizeof u);
    u.w = (u16)w;
    u.h = (u16)h;
    u.bits = (u8)bits;
    int r = card_call(CARD_DESK, &u, 1);
    if (r >= 0 && (u.dw != w || u.dh != h || !fb_format_ok(u.format, u.bits / 8) ||
                   !fb_size_ok(u.dw, u.dh, u.bits / 8, u.bpr))) {
        r = -EINVAL;                    /* (not what was asked: the picture before put back) */
        if (drv_on) {
            struct ucard b;
            memset(&b, 0, sizeof b);
            b.w = card.pw, b.h = card.ph, b.bits = (u8)(card.bpp * 8);
            if (card_call(CARD_DESK, &b, 1) == 0) {
                fb_strip(&card);        /* (the picture made again is blank: all of it drawn again) */
                fb_all();
            }
        }
    }
    if (r < 0) {
        bm_free(&nb);
        free(row);
        return r;
    }
    scr = nb;
    if (rtg)
        bm_free(&old);
    card.base = (u8 *)u.base;
    card.bpr = u.bpr;
    card_scale(row, u.dw, u.dh, q);
    card.format = u.format;
    card.bpp = (u8)(u.bits / 8);
    drv_on = 1;
    rtg = 1;
    chip_budget = 2u << 20;
#ifdef ZENITH
    if (DEEP_BM(&scr))
        chip_budget = 4u << 20;         /* D70: the deep screen's kept copies, 4 bytes a pixel */
#endif
    clear_damage();
    dprintf(1, "displayd: the card's desktop %ux%u, %u bits, at 0x%x, %u bytes a row\n", card.pw, card.ph, u.bits,
            u.base, u.bpr);
    if (q > 2)
        dprintf(1, "displayd: the desktop at scale %d/2: %ux%u\n", q, card.w, card.h);
    return 0;
}
static u8 drv_chip;                     /* the driver can show the chipset's picture (UCARDF_CHIP) */
/* at the start: a driver is loaded and the desktop is not set to the chipset -> 1, the screen is the card's */
static int drv_take(int dc, int w, int h, int bits)
{
    struct ucard u;
    if (dc < 0 || !drv_here(&u))
        return 0;
    drv_pi = (u.flags & UCARDF_PI) != 0;
    drv_chip = (u.flags & UCARDF_CHIP) != 0;
    drv_ow = u.ow;
    drv_oh = u.oh;
    int r = drv_set(dc > 0 ? (unsigned)w : 0, dc > 0 ? (unsigned)h : 0, dc > 0 ? (unsigned)bits : 0);
    if (r < 0 && dc > 0)                /* (the size in /etc/screen refused: the driver's default) */
        r = drv_set(0, 0, 0);
    if (r < 0) {
        dprintf(2, "displayd: the card's desktop: %s: the chipset's screen\n", zstrerror(r) ? zstrerror(r) : "refused");
        return 0;
    }
    return 1;
}
/* D139 13: a program's screen (chipset) in front of a card's desktop. The driver's card shows the chipset's picture for the
 * kernel (CARD_GLASS), D43's Pi record for us (hvs_show); a test's pretend card has no monitor. The pointer moves in the
 * units of the picture shown, at the same place on the glass */
static u8 glass_no;                     /* no lists for a program's screen (no chip RAM at the start) */
int glass_can(void) { return !glass_no && (drv_on ? drv_chip : hvs_reg || test_card); }
static u8 glass_new;                    /* records from before the change may still come ... */
static u32 glass_t;                     /* ... of this tick or older */
void glass(int chip)
{
    if (drv_on) {
        struct ucard u;
        memset(&u, 0, sizeof u);
        u.w = (u16)chip;
        int r = card_call(CARD_GLASS, &u, 1);
        if (r < 0)
            dprintf(2, "displayd: the card's monitor stays as it is: %s\n", zstrerror(r) ? zstrerror(r) : "refused");
    } else if (shown_on)
        hvs_show(!chip);
    int cw_ = (int)card.w, ch_ = (int)card.h;
    ptx = chip ? ptx * base_w / cw_ : ptx * cw_ / base_w;
    pty = chip ? pty * base_h / ch_ : pty * ch_ / base_h;
    mouse_image();                      /* (the sprite's picture, or the card's pointer's) */
    if (!chip)
        memset(ptr_spr + 2, 0, sizeof ms.image);        /* the desktop is the card's: the sprite blank */
    mouse_apply(ptx, pty);
    glass_new = 1;
    glass_t = sys_ticks();
    if (!chip) {
        fb_pointer(ptx - PHX, pty - PHY);
#ifdef ZENITH
        hover_again();
#endif
    }
}
/* DPY_CARD's SET: another size, live -> 0, -errno */
static int drv_switch(unsigned w, unsigned h, unsigned bits)
{
    if (!drv_on)
        return -ENODEV;
    if (bits && bits != 8 && bits != 16 && bits != 32)
        return -EINVAL;
    if (w == card.pw && h == card.ph && (bits ? bits : 8) == card.bpp * 8u)
        return 0;
    if (dragging || shadowing)
        return -EBUSY;
    kernel_events();                    /* (D61: the records in the ring are in the old size's units) */
    if (dragging || shadowing)
        return -EBUSY;
    scr_back();                         /* (D139 13: a program's screen goes behind: the new size is to be seen) */
    int ow = card.w, oh = card.h;
    int r = drv_set(w, h, bits);
    if (r < 0)
        return r;
    screen_resized(ow, oh);
    return 0;
}
/* the screen's (logical) size changed from ow x oh (D63's live size, D66's scale): the pointer at the same place on
 * the glass, every client told, the windows kept on the screen and drawn again */
static void screen_resized(int ow, int oh)
{
#ifdef ZENITH
    if (st2on && !DEEP_BM(&scr)) {      /* D70: frames from pictures need the deep screen (an 8-bit picture now) */
        theme_event();
        font_gamma(0);
        style.drag = drag_was;
        win_style2(0);
    }
#endif
    ptx = ptx * (int)card.w / ow;
    pty = pty * (int)card.h / oh;
    if (ptx >= (int)card.w) ptx = (int)card.w - 1;
    if (pty >= (int)card.h) pty = (int)card.h - 1;
    mouse_apply(ptx, pty);              /* the pointer in the new size's pixels, at the same place on the glass */
    struct dpyev e;
    memset(&e, 0, sizeof e);
    e.type = EV_SCREEN;
    e.arg = DPYM_RTG;
    e.x = 4;
    e.y = (short)card.q;                /* D66: the scale */
    e.w = card.w;
    e.h = card.h;
    for (int i = 0; i < NCL; i++)
        if (cls[i]->used)
            ev_to(i, &e);
#ifdef ZENITH
    pal_quiet = 1;                      /* (win_screen just below draws every window again) */
#endif
    set_palette();                      /* the pens' table for the new depth (and the card's pens at 8 bits) */
#ifdef ZENITH
    pal_quiet = 0;
#endif
    win_screen();
    fb_pointer(ptx - PHX, pty - PHY);
}
/* DPY_SCALE (docs/d66-ui-scaling.md 3.1): a[0] 0 asks, DPYSC_AUTO, or a scale in halves -> the scale in effect |
 * DPYSCF_AUTO, -ENODEV (the chipset's screen), -EINVAL, -E2BIG, -ENOMEM, -EBUSY */
static int scale_switch(u32 a)
{
    if (!rtg)
        return -ENODEV;
    if (a && a != DPYSC_AUTO && a != 2 && a != 3 && a != 4 && a != 6 && a != 8)
        return -EINVAL;
    if (a) {
        int want = a == DPYSC_AUTO ? 0 : (int)a, q = want ? want : scale_auto(card.pw, card.ph);
        if (!scale_fits(card.pw, card.ph, q))
            return -E2BIG;
        if (q != card.q) {
            if (dragging || shadowing)
                return -EBUSY;
            kernel_events();
            if (dragging || shadowing)
                return -EBUSY;
            scr_back();                 /* (D139 13) */
            struct bm nb;
            u8 *row;
            if (pens_new(&nb, &row, card.pw, card.ph, q) < 0)
                return -ENOMEM;
            int ow = card.w, oh = card.h;
            bm_free(&scr);
            scr = nb;
            card_scale(row, card.pw, card.ph, q);
            clear_damage();
            screen_resized(ow, oh);
            dprintf(1, "displayd: the desktop at scale %d/2: %ux%u\n", q, card.w, card.h);
        }
        want_q = want;
    }
    return scale_now() | (want_q ? 0 : DPYSCF_AUTO);
}
#ifdef ZENITH
/* D70 stage 8: a theme's ramps for the 8-bit push (dp_pal8set); shown at once on an 8-bit picture */
static void pal8_set(const dpx *tab, int n, int limit)
{
    dp_pal8set(tab, n, limit);
    if (rtg && DEEP_BM(&scr) && card.bpp == 1) {
        drv_palette();
        fb_all();
    }
}
#endif
/* an 8-bit picture's 16 pens and the pointer's three colours are the card's palette (the kernel's driver writes it) */
static void drv_palette(void)
{
    if (!drv_on || card.bpp != 1)
        return;
#ifdef ZENITH
    if (DEEP_BM(&scr)) {                /* D70 stage 7: the deep screen dithered: the pens and the fixed palette */
        static u32 pal[256];            /* (not on the 8 KB stack) */
        dp_pal8(pal, pen_rgb);
        struct ucard u;
        memset(&u, 0, sizeof u);
        u.data = (u32)pal;
        u.len = 256;
        card_call(CARD_PAL, &u, 1);
        return;
    }
#endif
    u32 rgb[FB_PENS + 3];
    for (u32 i = 0; i < FB_PENS + 3; i++) {
        u32 c = i < FB_PENS ? style.palette[i] : ptrcol[i - FB_PENS];
        rgb[i] = ((c >> 8 & 15) * 17) << 16 | ((c >> 4 & 15) * 17) << 8 | (c & 15) * 17;
    }
    struct ucard u;
    memset(&u, 0, sizeof u);
    u.data = (u32)rgb;
    u.len = FB_PENS + 3;
    u.first = 0;
    card_call(CARD_PAL, &u, 1);
}
#else
static void hvs_show(int on) { (void)on; }
static int card_take(void) { return 0; }   /* the demo floppy's displayd: the chipset's screen always */
static int drv_take(int dc, int w, int h, int bits) { (void)dc; (void)w; (void)h; (void)bits; return 0; }
static int scale_now(void) { return 2; }
static int scale_switch(u32 a) { (void)a; return -ENODEV; }
#endif

/* the Copper lists of a grab: copl's fixed parts and the changing part's -> 0, or -ENOMEM (nothing taken) */
static int lists_up(u16 *nul)
{
    /* the fixed part of the Copper list; the part that changes (the planes, and playfield 2 while a window is dragged
     * by the chips) is one of two buffers of a list a field in dynmem, jumped to with COP2LC and COPJMP2 (D38
     * "Dragging with the chips", "Screen modes") */
#ifdef NO_SCREEN
#define DYNBLOCK 1024                   /* the changing part's lists only */
#else
#define DYNBLOCK 1312                   /* and D55's trampolines (192 bytes) and empty line (96) */
#endif
    u16 *dm = chk_chips ? copl[0] : sys_memalloc_chip(2 * DYNBLOCK);    /* (D69: in the arena, after the fixed lists) */
    if (!dm)
        return -ENOMEM;
    /* the block (DYNBLOCK bytes) must cross no 64 KB boundary (one word flips): in twice its size, a boundary leaves
     * one side at least that big (an arena is whole pages: never crosses one) */
    u32 a0 = ((u32)dm + 7) & ~7u;
    if ((a0 & 0xFFFF) + DYNBLOCK > 0x10000)
        a0 = (a0 + 0xFFFF) & ~0xFFFFu;
    u16 *d0 = chk_chips ? copl[0] + 256 : (u16 *)a0;
#ifndef NO_SCREEN
    scr_tramp = d0 + 512;
    if (!chk_chips) {
        scr_zero = (u8 *)(d0 + 512 + 96);
        memset(scr_tramp, 0, 192 + 96);
    }
#endif
    for (int b = 0; b < 2; b++)
        for (int f = 0; f < 2; f++)
            dyn[b][f] = d0 + 128 * (2 * b + f);
    for (int f = 0; f < 2; f++) {
        u16 *c = SH(copl[f]), *c0 = c;    /* (D69: the shadow; the offsets are the list's) */
        int f3 = aga;
#define MOVE(r, v) do { *c++ = (u16)(r); *c++ = (u16)(v); } while (0)
        if (aga) {
            MOVE(0x1FC, f3 ? 3 : 0);    /* FMODE: 64-bit bitplane fetch, 16-pixel sprites (gcon.c's contract) */
            MOVE(0x106, 0x1400);        /* BPLCON3: bank 0, playfield 2's colours from 32 (PF2OF) */
            MOVE(0x10C, 0x0011);        /* BPLCON4: the sprites' colours 16-31 */
        }
        cop_col = (int)(c - c0);
        for (int i = 0; i < 16; i++)    /* D62: every depth's colours (a depth chosen later finds them) */
            MOVE(0x180 + 2 * i, 0);
        cop_ptr = (int)(c - c0);
        MOVE(0x1A2, ptrcol[0]);         /* the pointer: black outline, white face (DPY_MOUSE's colours) */
        MOVE(0x1A4, ptrcol[1]);
        MOVE(0x1A6, ptrcol[2]);
        if (aga) {                      /* playfield 2's colours (32-47): bank 1 */
            MOVE(0x106, 0x3400);
            cop_col2 = (int)(c - c0);
            for (int i = 0; i < 16; i++)
                MOVE(0x180 + 2 * i, 0);
            MOVE(0x106, 0x1400);
        }
        MOVE(0x120, (u32)ptr_spr >> 16);
        MOVE(0x122, (u32)ptr_spr);
        for (int i = 1; i < 8; i++) {
            MOVE(0x120 + 4 * i, (u32)nul >> 16);
            MOVE(0x122 + 4 * i, (u32)nul);
        }
        if (chk_chips && ((c - c0) & 3))
            MOVE(0x1FE, 0);             /* D69: a jump pair starts at a multiple of 8 */
        MOVE(0x084, (u32)dyn[0][f] >> 16);  /* COP2LC: the field's list in use; the low word is the one a change writes */
        cop_jmp[f] = copl[f] + (c - c0) + 1;
        MOVE(0x086, (u32)dyn[0][f]);
        MOVE(0x08A, 0);                 /* COPJMP2 */
        cdirty(copl[f], (u32)(c - c0));
#undef MOVE
        dyn_build(dyn[0][f], 0, f);
    }
    return 0;
}

/* D65 12.1: who is the first client says whose output it is: zdesk's own setting; Zenith takes a card always */
static int screen_up(int con, const char *who)
{
    cop_reset();                        /* (D69: nothing of an earlier grab's arenas) */
    char dev[12] = "/dev/tty";
    if (con >= 10) { dev[8] = '1'; dev[9] = '0'; dev[10] = 0; } else { dev[8] = (char)('0' + con); dev[9] = 0; }
    confd = sys_open(dev, O_RDWR);
    if (confd < 0)
        return confd;
    static u8 topaz[224 * 8];
    u16 *mem = sys_memalloc_chip(1024);
    if (!mem)
        return -ENOMEM;
    ptr_spr = mem;
    u16 *nul = mem + 2 * 16 + 4;
    copl[0] = mem + 64;                 /* the fixed part: at most 64 moves each */
    copl[1] = copl[0] + 128;
    memset(mem, 0, 1024);
    mouse_defaults();
    memcpy(ptr_spr + 2, ms.image, sizeof ms.image);
    /* a first grab with no screen yet only to learn the machine: the kernel's answer has the chips and the size */
    struct ucongrab g;
    memset(&g, 0, sizeof g);
    g.size = sizeof g;
    g.topaz = (u32)topaz;
    g.busy = (u32)&blit_busy;
    g.sprite = (u32)ptr_spr;
    g.cop = (u32)copl[0];
    g.sprh = 16;
    /* the Copper list is built for the screen's size; the size is the console's: 640 x 256 PAL, 640 x 200 NTSC
     * (doubled in interlace) - asked with a list that is only its end, then the real one written in place before the
     * hand-over takes effect (the Copper reads it from the next frame) */
    copl[0][0] = 0xFFFF; copl[0][1] = 0xFFFE;
    chk_chips = prot_full();            /* D69: with full protection the checked grab (cop 0): the kernel's arenas */
    if (chk_chips)
        g.cop = 0;
    gfd = sys_congrab(confd, &g);
    if (gfd < 0 && chk_chips) {         /* (a kernel without it: the old grab) */
        chk_chips = 0;
        g.cop = (u32)copl[0];
        gfd = sys_congrab(confd, &g);
    }
    if (gfd < 0) {
        sys_close(confd);
        sys_memfree(mem);
        return gfd;
    }
    cop1[0] = (u32)copl[0];
    cop1[1] = (u32)copl[1];
    if (chk_chips) {                    /* the fixed lists, the changing part's four and the trampolines in one arena;
                                         * the zero line in our chip RAM, where the fixed lists were */
        struct ucopinfo ci = { sizeof ci, 0, 0, 0 };
        u16 *a = sys_concopper(gfd, COPA_INFO, (u32)&ci) < 0 ? 0 : cop_new(2048);
        if (!a) {
            sys_close(gfd);
            gfd = -1;
            sys_close(confd);
            sys_memfree(mem);
            return -ENOMEM;
        }
        scr_zero = (u8 *)(mem + 64);
        memset(scr_zero, 0, 96);        /* (the probe's end words were written there) */
        copl[0] = a;
        copl[1] = a + 128;
        cop1[0] = ci.stub0;
        cop1[1] = ci.stub1;
        cop_wline = (int)ci.line;
        trampw = 8;
    }
    aga = g.chips & GCHIP_AGA;
    int depth = aga ? 4 : 3, m;
    base_w = g.width;
    base_h = g.height;
    frame_l = base_h > 200 ? 312 : 262;
    int file_mode = mode_file();        /* (D65: its desktop-card line first) */
    int chip = !strcmp(who, "zdesk") && file_zc < 0;
    if (!strcmp(who, "zenith") && file_dc < 0)
        file_dc = 0;
    struct ucard cu;
    int drv = 0;
#ifndef NO_RTG
    drv = drv_here(&cu);                /* (a driver's card: D43's record is not used, its memory may be in use) */
#endif
    (void)cu;
    if (!chip && (drv_take(file_dc, file_dw, file_dh, file_dbits) || (!drv && card_take()))) {   /* D65: a driver's card; D43: the card
                                         * zenixboot RTG handed over; the chipset shows colour 0, the sprite blank */
        memset(ptr_spr + 2, 0, sizeof ms.image);
        mouse_image();
        /* (mode_file read above: its font line; the mode line is the chipset's) */
        chip_used = 0;
        grabbed = 1;
        font_init(topaz);
        if (font_name[0])
            font_ui_load(font_name, font_size);
        if (lists_up(nul) < 0) {   /* (no chip RAM for the whole of it: no program's screen beside the card) */
            glass_no = 1;
            u16 *c = SH(copl[0]);
            *c++ = 0x100; *c++ = 0x0200;    /* BPLCON0: no planes, colour 0 alone */
            cop_col = (int)(c - SH(copl[0]));
            *c++ = 0x180; *c++ = 0;
            for (int i = 0; i < 8; i++) {
                u32 a = i ? (u32)nul : (u32)ptr_spr;
                *c++ = (u16)(0x120 + 4 * i); *c++ = (u16)(a >> 16);
                *c++ = (u16)(0x122 + 4 * i); *c++ = (u16)a;
            }
            *c++ = 0xFFFF; *c++ = 0xFFFE;
            cdirty(copl[0], (u32)(c - SH(copl[0])));
        }
        cop_entries();
        set_palette();
        ptx = card.w / 2;
        pty = card.h / 2;
        mouse_apply(ptx, pty);          /* D61: the kernel's pointer in the card's own pixels */
#ifndef NO_RTG
        fb_band_hook = band_hook;
#endif
        fb_pointer(ptx - PHX, pty - PHY);
        return 0;
    }
    m = file_mode;
    if (m_shres(m) && !aga) {
        dprintf(2, "displayd: super-hires needs AGA: hires\n");
        m = m_lace(m);
    }
    if (file_depth && depth_ok(file_depth))
        depth = file_depth;
    else if (file_depth)
        dprintf(2, "displayd: a depth of %d is not one this machine's desktop takes: %d\n", file_depth, depth);
    if (m != DPYM_HIRES && mode_alloc(&scr, m, depth) < 0)
        m = DPYM_HIRES;
    lace = m_lace(m);
    shres = m_shres(m);
    if (m == DPYM_HIRES && mode_alloc(&scr, m, depth) < 0) {  /* no chip RAM: the console given back, nothing kept */
        sys_close(gfd);
        gfd = -1;
        sys_close(confd);
        sys_memfree(mem);
        return -ENOMEM;
    }
    chip_used = 0;
    grabbed = 1;
    font_init(topaz);
    struct ustat fs;
    if (font_name[0])
        font_ui_load(font_name, font_size);
    else if (font_def && sys_stat("/usr/share/fonts/amiga/" SCREEN_DEFFONT ".font", &fs) == 0)
        font_ui_load(SCREEN_DEFFONT, SCREEN_DEFSIZE);
    if (lists_up(nul) < 0) {
        sys_close(gfd);
        gfd = -1;
        sys_close(confd);
        sys_memfree(mem);
        bm_free(&scr);
        return -ENOMEM;
    }
    cop_entries();
    set_palette();
    ptx = scr.w / 2;
    pty = scr.h / 2;
    mouse_apply(ptx, pty);              /* D61: the kernel's pointer in the screen's own pixels */
    return 0;
}

/* DPY_MODE: the screen in another mode now (a preferences program's Test, Use and Cancel; D38 "Screen modes"): a new
 * screen allocated, every window kept on it and drawn again there (the kept copies given up: the programs draw again,
 * EV_EXPOSE; the desktop's window the new size, EV_RESIZE), the Copper pointed at it, the old one freed, every
 * client told (EV_SCREEN) -> the mode now, or -EBUSY (a drag under way), -ENOMEM (no chip RAM for it: as it was) */
static int mode_switch(int want, int depth)
{
    if (!depth)
        depth = scr.depth;
    if (want == cur_mode() && depth == scr.depth)
        return want;
    if ((m_shres(want) && !aga) || !depth_ok(depth))
        return -EINVAL;
    if (dragging || shadowing || !use_blit)
        return -EBUSY;
    kernel_events();                    /* D61: the records still in the ring are in the old mode's units */
    if (dragging || shadowing || !use_blit)
        return -EBUSY;                  /* (one of them began a drag) */
    struct bm nb, old = scr;
    if (mode_alloc(&nb, want, depth) < 0)
        return -ENOMEM;
    blit_idle();
    int was = lace, wass = shres;
    scr = nb;
    lace = m_lace(want);
    shres = m_shres(want);
    pty = pty >> was << lace;
    ptx = ptx >> wass << shres;
    mouse_apply(ptx, pty);              /* the pointer in the new mode's lines, at the same place on the glass */
    struct dpyev e;                     /* told first: their resizes and exposes after it see the new size */
    memset(&e, 0, sizeof e);
    e.type = EV_SCREEN;
    e.arg = (u16)cur_mode();
    e.x = (short)scr.depth;             /* D62: the depth (a client's dpy_depth follows it) */
    e.y = 2;                            /* D66: the chipset's screen is 1x */
    e.w = scr.w;
    e.h = scr.h;
    for (int i = 0; i < NCL; i++)
        if (cls[i]->used)
            ev_to(i, &e);
    win_screen();                       /* drawn into the new screen while the old one is shown */
    blit_idle();
    dyn_flip(0);
    dyn_settle();                       /* the Copper shows the new one: the old may go */
    bm_free(&old);
    dprintf(1, "displayd: screen %ux%u%s, %d planes\n", scr.w, scr.h, lace ? " interlaced" : "", scr.depth);
    return cur_mode();
}

/* DPY_FONT_SET: the desktop's font changed now (a preferences program's Test, Use and Cancel; D38 "Preferences"):
 * loaded (a font that cannot be read: said, the one in use stays), the server's own style's title bar its height
 * when no window manager runs, every client told (EV_SCREEN with DPYS_FONT: zdesk takes the new height for its bar
 * and its style), every window drawn again -> 0, or -EBUSY (a drag under way), -ENOENT, -EINVAL, -ENOMEM */
static int font_switch(const char *name, int size)
{
    if (dragging || shadowing)
        return -EBUSY;
    int r = 0;
    if (name[0])
        r = font_ui_load(name, size);
    else
        font_ui_drop();
    if (r < 0)
        return r;
    if (wm_cl < 0)
        default_style();
    struct dpyev e;
    memset(&e, 0, sizeof e);
    e.type = EV_SCREEN;
    e.code = DPYS_FONT;
    e.arg = (u16)cur_mode();
    e.x = (short)(rtg ? 4 : scr.depth);
    e.y = (short)scale_now();           /* D66 */
    e.w = scr.w;
    e.h = scr.h;
    for (int i = 0; i < NCL; i++)
        if (cls[i]->used)
            ev_to(i, &e);
    blit_idle();
    win_screen();
    if (!name[0])
        dprintf(1, "displayd: font 8x8\n");     /* a font that was read said so itself (font_ui_load) */
    return 0;
}

/* ---- input from the kernel's ring ---- */
static struct dpykey grabs[DPY_MAXGRAB];
static int ngrabs;
/* DPYK_HOLD: after such a grabbed key the keys wait here until the manager's next DPY_WM_GRAB (Amiga+Space: the menu's
 * keys), at most HOLD_TICKS, so that keys typed right after it reach the menu, not the window (d70-zenith.md's race) */
#define HOLD_N     16
#define HOLD_TICKS 300                  /* a manager that hangs; one that ends gives them back at once (wm_gone) */
static struct ugevent kheld[HOLD_N];
static u8 nheld, holding;
static u32 hold_until;
static void key_route(const struct ugevent *e);
static void hold_release(void)          /* the held keys, in order, through the grabs now (one may hold again) */
{
    struct ugevent q[HOLD_N];
    u8 n = nheld;
    memcpy(q, kheld, n * sizeof *q);
    holding = nheld = 0;
    for (u8 i = 0; i < n; i++)
        key_route(&q[i]);
}
#ifdef ZENITH
static int dnd_key(const struct ugevent *e);
static void dnd_end(int drop);
#endif
static void key(const struct ugevent *e)
{
#ifdef ZENITH
    if (dnd_key(e))                     /* D70 stage 9: every key is a drag's while it runs; Esc cancels it */
        return;
#endif
    if (scr_key(canon(e)))              /* D55: Left Amiga+N, and every key while a screen is in front */
        return;
    key_route(e);
}
static void key_route(const struct ugevent *e)  /* a grab's, or the focused window's (held while a manager answers) */
{
    if (holding && nheld == HOLD_N)
        hold_release();                 /* (full: the oldest go their way; this one after them) */
    if (holding) {
        kheld[nheld++] = *e;
        return;
    }
    int up = e->code & 0x80, code = e->code & 0x7F;
    if (wm_cl >= 0)
        for (int i = 0; i < ngrabs; i++)
            if (grabs[i].code == code && (e->qual & grabs[i].mask) == grabs[i].qual) {
                if (!up) {
                    ev_wm(EV_WM_KEY, focus >= 0 ? wins[focus].id : 0, code, grabs[i].id, ptx, pty, 0, 0);
                    if (grabs[i].flags & DPYK_HOLD) {
                        holding = 1;
                        hold_until = sys_ticks() + HOLD_TICKS;
                    }
                }
                return;
            }
    int part, s = code == 0x7A || code == 0x7B ? win_at(ptx, pty, &part) : focus;
    if (s < 0)                          /* (0x7A, 0x7B: the wheel, the window under the pointer's, whoever has the keys: D135) */
        return;
    struct dpyev v;
    struct rect in;
    win_inside(&wins[s], &in);
    memset(&v, 0, sizeof v);
    v.type = EV_KEY;
    v.code = e->code;
    v.qual = e->qual;
    v.win = wins[s].id;
    v.x = (s16)(ptx - in.x0);
    v.y = (s16)(pty - in.y0);
    memcpy(v.ch, e->ch, 4);
    ev_to(wins[s].cl, &v);
}
static void grab_check(void)
{
    if (grab_w >= 0 && (wins[grab_w].id != grab_id || !(wins[grab_w].state & WST_SHOWN)))
        grab_w = -1;
}
static u16 click_n;                     /* D61: the press's count (clicks()), its EV_BUTTON's arg */
static void button(int which, int down, u16 qual)
{
    grab_check();
    int part, s = grab_w >= 0 && !down ? grab_w : win_at(ptx, pty, &part);
    if (grab_w >= 0 && !down)
        part = 0;
    if (!down && which == 1 && fpress.win && !fpress.up) {
        fpress.up = 1;
        fpress.ux = ptx;
        fpress.uy = pty;
    }
    if (which == 1 && down)
        gpress.win = 0;
    else if (which == 1 && gpress.win && !gpress.up) {
        gpress.up = 1;
        gpress.ux = ptx;
        gpress.uy = pty;
    }
    if (dragging) {
        if (!down && which == 1) {
            drag_moved = 0;
            win_drag_event(ptx, pty, 1);
        }
        return;
    }
    if (s < 0)
        return;
    struct win *w = &wins[s];
    struct rect in;
    win_inside(w, &in);
    if (down && part) {                 /* a frame: the manager's, or the built-in rules */
        if (wm_cl >= 0) {
            if (which == 1)
                fpress = (struct press){ w->id, ptx, pty, 0, 0, 0 };
            ev_wm(EV_WM_FRAME, w->id, part, which, ptx, pty, 0, 0);
            return;
        }
        win_stack(s, 0);
        win_focus(s);
        if (which == 1 && (part == FP_TITLE || part == FP_SIZE))
            win_drag(s, (part == FP_TITLE ? DRAG_MOVE : DRAG_RESIZE) | style.drag, ptx, pty);
        else if (which == 1 && part == FP_CLOSE)
            ev_win(s, EV_CLOSE, 0, 0, 0, 0, 0, 0);
        return;
    }
    if (part)
        return;
    if (down) {
        grab_w = s;
        grab_id = w->id;
        if (which == 1 && w->kind == WK_GUEST) {
            gfront = win_front(s);      /* D57: was it in front before the manager raises it (FP_DEPTH)? */
            gpress = (struct press){ w->id, ptx, pty, 0, 0, 0 };
        }
        if (wm_cl >= 0 && w->kind != WK_OVERLAY) {     /* (D72: an overlay is no manager's business) */
            if (which != 2 || !(w->flags & WF_RMB))     /* D57: the program's own right button */
                ev_wm(EV_WM_CLICK, w->id, which, 0, ptx, pty, 0, 0);
        }
        else if (w->kind != WK_DESKTOP && w->kind != WK_BAR) {
            win_stack(s, 0);
            win_focus(s);
        }
    } else
        grab_w = -1;
    struct dpyev v;
    memset(&v, 0, sizeof v);
    v.type = EV_BUTTON;
    v.code = (u8)(which | (down ? 0 : 0x80));
    v.qual = qual;
    v.arg = down && click_n > 1 ? click_n : 0;
    v.win = w->id;
    v.x = (s16)(ptx - in.x0);
    v.y = (s16)(pty - in.y0);
    ev_to(w->cl, &v);
}
static const u16 bit[3] = { GQ_LBUTTON, GQ_RBUTTON, GQ_MBUTTON };
static void pgrab_event(u16 old, u16 now, u16 qual, int moved)
{
    struct win *w = &wins[pgrab_w];
    struct rect in;
    win_inside(w, &in);
    struct dpyev v;
    memset(&v, 0, sizeof v);
    v.win = w->id;
    v.qual = qual;
    v.x = (s16)(ptx - in.x0);
    v.y = (s16)(pty - in.y0);
    if (moved) {
        v.type = EV_MOTION;
        ev_to(w->cl, &v);
    }
    for (int i = 0; i < 3; i++)
        if ((old ^ now) & bit[i]) {
            v.type = EV_BUTTON;
            v.code = (u8)((i + 1) | (now & bit[i] ? 0 : 0x80));
            ev_to(w->cl, &v);
        }
    if (!now)
        pgrab_w = -1;
}
#ifdef ZENITH
/* D70 stage 4-5: EV_ENTER (the pointer into or out of a window's inside) and a frame's gadgets under the pointer or
 * pressed, on the deep screen */
static int ent_s = -1, ent_id;
static void hover(u16 now)
{
    if (!rtg || !DEEP_BM(&scr) || scr_shown())
        return;
    int part = 0, s = dragging ? -1 : win_at(ptx, pty, &part), in = s >= 0 && !part ? s : -1;
    struct rect r;
    if (ent_s >= 0 && wins[ent_s].id != ent_id)
        ent_s = -1;
    if (in != ent_s) {
        if (ent_s >= 0) {
            win_inside(&wins[ent_s], &r);
            ev_win(ent_s, EV_ENTER, 0, 0, ptx - r.x0, pty - r.y0, 0, 0);
        }
        ent_s = in;
        ent_id = in >= 0 ? wins[in].id : 0;
        if (in >= 0) {
            win_inside(&wins[in], &r);
            ev_win(in, EV_ENTER, 0, 1, ptx - r.x0, pty - r.y0, 0, 0);
        }
    }
    int g = s >= 0 && part ? win_gadget_at(s, ptx, pty) : -1;
    win_gadget(g >= 0 ? s : -1, g, g < 0 ? 0 : now & GQ_LBUTTON ? 2 : 1);
    if (part == FP_MENU && pgrab_w < 0 && win_menurow_other(s, ptx))
        ev_wm(EV_WM_FRAME, wins[s].id, FP_MENU, 0, ptx, pty, 0, 0);
}
#endif
#ifdef ZENITH
void hover_again(void) { hover(btns); }
/* ---- D70 stage 9 (docs/d70-zenith.md 25.2): drag and drop. A client starts a drag from its window's left press
 * (DND_START); its data is copied here, its picture drawn with the pointer; the window under the pointer with WF_DROP
 * hears DROP_OVER (once a pass) and DROP_LEAVE; at the release over one it gets DROP_DROP and may read the data
 * (DND_GET); the source hears DROP_END. Esc, the right button, DND_CANCEL or the source's end cancel it ---- */
static struct {
    u8 on, moved, cl;                   /* a drag under way; moved since the last pass; the source's client */
    signed char dropcl;                 /* the client of the window the last drag was dropped on (-1 none) */
    u16 handle, src_id, flags, count;   /* the last drag's handle, the window it began in */
    int over_s, over_id;                /* the WF_DROP window it is over now (-1 none) */
    u16 qual;                           /* the qualifiers of the last pointer record */
    char type[DND_TYPE];
    u8 *data;                           /* the last drag's data (kept for DND_GET until the next drag) */
    u32 len;
    u8 valid;                           /* its source is still there */
} dnd = { .over_s = -1, .dropcl = -1 };
static u32 *dndpic;                     /* the pointer with the drag's picture under it (DP_PTRMAX squared; only
                                         * while a drag is under way) */
static u32 mul255(u32 x, u32 k) { u32 t = x * k + 128; return (t + (t >> 8)) >> 8; }    /* x k / 255, rounded */
static u32 dnd_over(u32 s, u32 d, u32 k)    /* premultiplied s at opacity k over d */
{
    u32 o = 0, sa = mul255(s >> 24, k);
    for (int sh = 0; sh < 32; sh += 8) {
        u32 sc = mul255(s >> sh & 255, k), dc = d >> sh & 255;
        u32 v = sc + mul255(dc, 255 - sa);
        o |= (v > 255 ? 255 : v) << sh;
    }
    return o;
}
static void dnd_blit(const struct bm *b, int x0, int y0, u32 k)
{
    for (int y = 0; y < b->h; y++)
        for (int x = 0; x < b->w; x++) {
            int X = x0 + x, Y = y0 + y;
            if (X >= 0 && Y >= 0 && X < DP_PTRMAX && Y < DP_PTRMAX)
                dndpic[Y * DP_PTRMAX + X] = dnd_over(((const u32 *)(b->p + (u32)y * b->stride))[x],
                                                     dndpic[Y * DP_PTRMAX + X], k);
        }
}
/* the drag's picture under the theme's pointer (only with DPY_POINTER2's picture: its hot spot stays) */
static void dnd_picture(const struct bm *b, int dx, int dy, int many)
{
    if (!p2on || !b || (!dndpic && !(dndpic = malloc(DP_PTRMAX * DP_PTRMAX * 4)))) {
        mouse_image();
        return;
    }
    memset(dndpic, 0, DP_PTRMAX * DP_PTRMAX * 4);
    int x = p2hx + dx, y = p2hy + dy;
    if (many)
        dnd_blit(b, x + 4, y + 4, 150);
    dnd_blit(b, x, y, 215);
    struct bm pb;
    memset(&pb, 0, sizeof pb);
    pb.p = (u8 *)p2buf;
    pb.w = (u16)p2w;
    pb.h = (u16)p2h;
    pb.stride = (u32)p2w * 4;
    dnd_blit(&pb, 0, 0, 255);
    fb_pointer_argb(dndpic, DP_PTRMAX, DP_PTRMAX);
    fb_pointer(ptx - PHX, pty - PHY);
}
static void dnd_ev(int cl, int id, int code, int x, int y, int w, int h)
{
    struct dpyev v;
    memset(&v, 0, sizeof v);
    v.type = EV_DROP;
    v.code = (u8)code;
    v.qual = dnd.qual;
    v.win = (u16)id;
    v.arg = dnd.handle;
    v.x = (s16)x;
    v.y = (s16)y;
    v.w = (u16)w;
    v.h = (u16)h;
    ev_to(cl, &v);
}
/* the WF_DROP window under the pointer (its inside), -1 none */
static int dnd_target(void)
{
    int part, s = win_at(ptx, pty, &part);
    return s >= 0 && !part && (wins[s].flags & WF_DROP) && (wins[s].state & WST_SHOWN) ? s : -1;
}
static void dnd_follow(void)            /* (once a pass, and at the end) */
{
    if (dnd.over_s >= 0 && wins[dnd.over_s].id != dnd.over_id)
        dnd.over_s = -1;                /* (closed meanwhile) */
    int s = dnd_target();
    if (dnd.over_s >= 0 && dnd.over_s != s)
        dnd_ev(wins[dnd.over_s].cl, wins[dnd.over_s].id, DROP_LEAVE, 0, 0, 0, 0);
    dnd.over_s = s;
    dnd.over_id = s >= 0 ? wins[s].id : 0;
    if (s >= 0) {
        struct rect in;
        win_inside(&wins[s], &in);
        dnd_ev(wins[s].cl, wins[s].id, DROP_OVER, ptx - in.x0, pty - in.y0, 0, 0);
    }
}
/* the drag ends: dropped on the window under the pointer when drop, else cancelled */
static void dnd_end(int drop)
{
    if (!dnd.on)
        return;
    dnd.moved = 0;
    int s = drop ? dnd_target() : -1;
    if (dnd.over_s >= 0 && wins[dnd.over_s].id == dnd.over_id && dnd.over_s != s)
        dnd_ev(wins[dnd.over_s].cl, wins[dnd.over_s].id, DROP_LEAVE, 0, 0, 0, 0);
    dnd.over_s = -1;
    dnd.on = 0;
    dnd.dropcl = -1;
    if (s >= 0) {
        struct rect in;
        win_inside(&wins[s], &in);
        dnd.dropcl = (signed char)wins[s].cl;
        dnd_ev(wins[s].cl, wins[s].id, DROP_DROP, ptx - in.x0, pty - in.y0, 0, 0);
    }
    if (cls[dnd.cl]->used)
        dnd_ev(dnd.cl, dnd.src_id, DROP_END, 0, 0, s >= 0 ? wins[s].id : 0, s >= 0);
    mouse_image();                      /* (the theme's pointer again) */
    free(dndpic);
    dndpic = 0;
    hover(btns);
}
/* a pointer record while a drag is under way */
static void dnd_pointer(u16 old, u16 now, int moved)
{
    if (moved)
        dnd.moved = 1;
    if ((now & GQ_RBUTTON) && !(old & GQ_RBUTTON))
        dnd_end(0);
    else if (!(now & GQ_LBUTTON))
        dnd_end(1);
}
static int dnd_key(const struct ugevent *e)
{
    dnd.qual = e->qual;
    if (!dnd.on)
        return 0;
    if ((e->code & 0x7F) == 0x45 && !(e->code & 0x80))
        dnd_end(0);
    return 1;                           /* (no screen switch, no other key during a drag) */
}
static void dnd_drop_client(int cl)     /* a client left */
{
    if (dnd.on && dnd.cl == cl)
        dnd_end(0);
    if (dnd.cl == cl) {
        dnd.valid = 0;
        free(dnd.data);                 /* (no one may read it now) */
        dnd.data = 0;
        dnd.len = 0;
    }
    if (dnd.dropcl == cl)
        dnd.dropcl = -1;
}
static int peer(struct umsg *m, int op, u32 addr, u32 len);
static int dnd_req(struct umsg *m, int cl, u32 *a)
{
    if (!rtg || !DEEP_BM(&scr))
        return -ENODEV;
    if (a[0] == DND_START) {
        struct dpydnd d;
        if ((a[1] & 1) || peer(m, PEER_RD, a[1], DPYDND_FIRST) < 0)
            return -EFAULT;
        memcpy(&d, (const void *)a[1], DPYDND_FIRST);
        grab_check();
        if (dnd.on || dragging || pgrab_w >= 0 || grab_w < 0 || wins[grab_w].cl != cl || !(btns & GQ_LBUTTON))
            return -EBUSY;
        int tl = 0;
        while (tl < DND_TYPE && d.type[tl])
            tl++;
        if (d.size < DPYDND_FIRST || (d.flags & ~DNDF_MANY) || d.dx < -32 || d.dx > 32 || d.dy < -32 || d.dy > 32 ||
            !tl || tl == DND_TYPE)
            return -EINVAL;
        for (int i = 0; i < tl; i++)
            if (d.type[i] < 0x21 || d.type[i] > 0x7E)
                return -EINVAL;
        if (d.len > DPY_DNDMAX)
            return -E2BIG;
        if (d.len && peer(m, PEER_RD, d.data, d.len) < 0)
            return -EFAULT;
        struct bm *b = 0;
        if (d.image) {
            int stale;
            dpy_image_draw(d.image, cl, &b, &stale);
            if (!b || !DEEP_BM(b) || b->w > 32 || b->h > 32)
                return -ENOENT;
        }
        u8 *nd = d.len ? malloc(d.len) : 0;
        if (d.len && !nd)
            return -ENOMEM;
        if (d.len)
            memcpy(nd, (const void *)d.data, d.len);
        free(dnd.data);
        dnd.data = nd;
        dnd.len = d.len;
        memset(dnd.type, 0, sizeof dnd.type);
        memcpy(dnd.type, d.type, (u32)tl);
        dnd.flags = d.flags;
        dnd.count = d.count;
        dnd.cl = (u8)cl;
        dnd.src_id = wins[grab_w].id;
        dnd.handle = (u16)(dnd.handle == 0xFFFF ? 1 : dnd.handle + 1);
        dnd.on = dnd.valid = 1;
        dnd.dropcl = -1;
        dnd.over_s = -1;
        grab_w = -1;                    /* (the press is the drag's now: no release goes to the window) */
        dnd_picture(b, d.dx, d.dy, d.flags & DNDF_MANY);
        dnd.moved = 1;
        return dnd.handle;
    }
    if (a[0] == DND_GET) {
        struct dpydnd *u = (struct dpydnd *)a[2];
        if ((a[2] & 1) || peer(m, PEER_WR, a[2], DPYDND_FIRST) < 0)
            return -EFAULT;
        if (!dnd.valid || a[1] != dnd.handle || !dnd.handle)
            return -ENOENT;
        if (cl != dnd.cl && cl != dnd.dropcl)
            return -EPERM;
        u32 room = u->len < dnd.len ? u->len : dnd.len, to = u->data;
        if (room && peer(m, PEER_WR, to, room) < 0)
            return -EFAULT;
        memcpy(u->type, dnd.type, DND_TYPE);
        u->flags = dnd.flags;
        u->count = dnd.count;
        u->len = dnd.len;
        if (room)
            memcpy((void *)to, dnd.data, room);
        return (int)dnd.len;
    }
    if (a[0] == DND_CANCEL) {
        if (!dnd.on || a[1] != dnd.handle || cl != dnd.cl)
            return -ENOENT;
        dnd_end(0);
        return 0;
    }
    return -EINVAL;
}
/* D70 stage 11: the clipboard (DPY_CLIP), one for every client: a type and at most DPY_CLIPBIG bytes (D72; was
 * DPY_CLIPMAX) in fast RAM */
static struct { u8 *data; u32 len, serial; char type[16]; } clip;
static int clip_req(struct umsg *m, u32 *a)
{
    struct dpyclip *u = (struct dpyclip *)a[1];
    if (!rtg || !DEEP_BM(&scr))
        return -ENODEV;                 /* (as every DPYCAP_SHARED request) */
    if ((a[1] & 1) || peer(m, a[0] == CLIP_GET ? PEER_WR : PEER_RD, a[1], DPYCLIP_FIRST) < 0)
        return -EFAULT;
    if (a[0] == CLIP_SET) {
        struct dpyclip d;
        memcpy(&d, u, DPYCLIP_FIRST);
        int tl = 0;
        while (tl < 16 && d.type[tl])
            tl++;
        if (d.size < DPYCLIP_FIRST || !tl || tl == 16)
            return -EINVAL;
        for (int i = 0; i < tl; i++)
            if (d.type[i] < 0x21 || d.type[i] > 0x7E)
                return -EINVAL;
        if (d.len > DPY_CLIPBIG)
            return -E2BIG;              /* (D72: 1 MB, was DPY_CLIPMAX's 64 KB; the old one kept when it does not fit) */
        if (d.len && peer(m, PEER_RD, d.data, d.len) < 0)
            return -EFAULT;
        u8 *nd = malloc(d.len ? d.len : 1);
        if (!nd)
            return -ENOMEM;             /* (the old one kept) */
        if (d.len)
            memcpy(nd, (const void *)d.data, d.len);
        free(clip.data);
        clip.data = nd;
        clip.len = d.len;
        memset(clip.type, 0, sizeof clip.type);
        memcpy(clip.type, d.type, (u32)tl);
        if (!++clip.serial)
            clip.serial = 1;
        return (int)clip.serial;
    }
    if (a[0] == CLIP_GET) {
        if (u->size < DPYCLIP_FIRST)
            return -EINVAL;
        if (!clip.serial)
            return -ENOENT;
        u32 room = u->len < clip.len ? u->len : clip.len, to = u->data;
        if (room && peer(m, PEER_WR, to, room) < 0)
            return -EFAULT;
        memcpy(u->type, clip.type, sizeof clip.type);
        u->len = clip.len;
        u->serial = clip.serial;
        if (room)
            memcpy((void *)to, clip.data, room);
        return (int)room;
    }
    return -EINVAL;
}
#endif
static void pointer(const struct ugevent *e)
{
    u16 old = btns, now = e->qual & (GQ_LBUTTON | GQ_RBUTTON | GQ_MBUTTON);
    int x = e->x, y = e->y;             /* D61: the kernel's pointer is in the screen's own pixels (mouse_apply) */
    int moved = x != ptx || y != pty;
    ptx = x;
    pty = y;
    if (moved && rtg && !scr_shown()) {
        fb_pointer(ptx - PHX, pty - PHY);
        if (!pend) {                    /* on the glass at the pass's next look (ptr_show), not at its end */
            pend = 1;
            pend_t = e->time;
        }
    }
    btns = now;
    if (scr_pointer(canon(e), old, now, moved))  /* D55: a screen in front has the mouse */
        return;
    if (pgrab_w >= 0 && (wins[pgrab_w].id != pgrab_id || !(wins[pgrab_w].state & WST_SHOWN)))
        pgrab_w = -1;
    if (pgrab_w >= 0) {                 /* the manager's menu has the pointer until the buttons are up */
        pgrab_event(old, now, e->qual, moved);
        return;
    }
#ifdef ZENITH
    dnd.qual = e->qual;
    if (dnd.on) {                       /* D70 stage 9: a drag has the pointer until it ends */
        dnd_pointer(old, now, moved);
        return;
    }
#endif
    if (moved) {
        grab_check();
        if (dragging)
            drag_moved = 1;             /* one move a pass of the main loop, to where the pointer is by then */
        else {
            int part, s = grab_w >= 0 ? grab_w : win_at(ptx, pty, &part);
            if (s >= 0 && (grab_w >= 0 || (wins[s].flags & WF_MOTION))) {
                struct rect in;
                win_inside(&wins[s], &in);
                struct dpyev v;
                memset(&v, 0, sizeof v);
                v.type = EV_MOTION;
                v.qual = e->qual;
                v.win = wins[s].id;
                v.x = (s16)(ptx - in.x0);
                v.y = (s16)(pty - in.y0);
                ev_to(wins[s].cl, &v);
            }
        }
    }
    for (int i = 0; i < 3; i++)
        if ((old ^ now) & bit[i]) {
            click_n = now & bit[i] ? clicks(i + 1, e->time) : 0;
            button(i + 1, (now & bit[i]) != 0, e->qual);
        }
#ifdef ZENITH
    if (moved || old != now)
        hover(now);
#endif
}
/* a card: the pointer's move onto the glass now: only its old and new place (what else changed waits for the pass's
 * show); FULL: the pass's whole show with it */
static void ptr_show(int full)
{
    if (!pend)
        return;
    if (full)
        fb_show();
    else
        fb_ptr_show();
    u32 d = sys_ticks() - pend_t;
    nptr++;
    tptr += d;
    if (d > mptr)
        mptr = d;
    pend = 0;
}
#ifndef NO_RTG
/* between a big show's bands (fb_band_hook): once a tick, the kernel's records read and a moved pointer shown */
static void band_hook(void)
{
    static u32 kt;
    static int in;
    if (in || gfd < 0 || sys_ticks() == kt)
        return;
    in = 1;                             /* (a record's reaction may show again: not from inside) */
    kt = sys_ticks();
    kernel_events();
    ptr_show(0);
    in = 0;
}
#endif
static int has_clients(void);
/* D139 13: a record from before the monitor changed pictures has its place in the other picture's units: the pointer's place
 * now; and never outside the chipset's picture while that is shown */
static void glass_units(struct ugevent *e)
{
    if (glass_new && (s32)(e->time - glass_t) <= 0) {
        e->x = (s16)ptx;
        e->y = (s16)pty;
    } else
        glass_new = 0;
    if (scr_shown()) {
        e->x = (s16)(e->x < base_w ? e->x : base_w - 1);
        e->y = (s16)(e->y < base_h ? e->y : base_h - 1);
    }
}
static void kernel_events(void)
{
    struct ugevent ev[16];
    for (;;) {
        struct pollfd p = { gfd, POLLIN, 0 };
        if (sys_evwait(&p, 1, 0) <= 0)  /* the ring's read waits when it is empty: only what is there */
            return;
        int n = sys_read(gfd, ev, sizeof ev);
        if (n <= 0)
            return;
        for (int i = 0; i < n / (int)sizeof ev[0]; i++) {
            struct ugevent *e = &ev[i];
            e->qual = swapq(e->qual);   /* D61: the buttons as the person set them */
            if (rtg && (e->type == GEV_KEY || e->type == GEV_POINTER || e->type == GEV_ACQUIRE))
                glass_units(e);
            switch (e->type) {
            case GEV_RELEASE:           /* the blit in progress ends, the blitter is the kernel's: then the answer */
                shown_on = 0;
                shadow_end();           /* (a drag goes on drawing on the screen itself) */
                blit_idle();
                use_blit = 0;
                hvs_show(0);            /* D43: the Pi's HDMI shows the chipset's picture (the text console) */
                scr_focus(0);
                sys_congack(gfd, (u16)e->x);
                break;
            case GEV_ACQUIRE:           /* every key counts as up; the screen was never touched */
                shown_on = 1;
                use_blit = !rtg;        /* (the blitter reaches no card) */
                fill_measure();         /* (once: the CPU's fills or the blitter's) */
                ptx = e->x;             /* (D61: the screen's own pixels) */
                pty = e->y;
                if (rtg && !scr_shown())
                    fb_pointer(ptx - PHX, pty - PHY);
                hvs_show(!scr_shown());
                scr_focus(1);
                break;
            case GEV_GONE:              /* D55: a screen's owner ended; the kernel handed us its planes */
                scr_gone((u32)e->ch[0] << 24 | (u32)e->ch[1] << 16 | (u32)e->ch[2] << 8 | e->ch[3]);
                break;
            case GEV_KEY:
                key(e);
                break;
            case GEV_POINTER:
                if (rq && (s32)(sys_ticks() - rq_until) < 0)
                    e->qual |= rq;      /* D24 parity: RM_POINTER's qualifiers (a remote Shift+click) */
                pointer(e);
                break;
            }
        }
    }
}
void kick(void) { kernel_events(); }
int drag_moved;

/* ---- the requests ---- */
static int peer(struct umsg *m, int op, u32 addr, u32 len)
{
    struct upeermem pm = { addr, len };
    return sys_peer(m, op, &pm);
}
int dpy_peer(struct umsg *m, int op, u32 addr, u32 len) { return peer(m, op, addr, len); }
/* D55: a screen came in front: no held button's window, menu grab or frame press survives it */
void input_reset(void)
{
#ifdef ZENITH
    dnd_end(0);                         /* D70 stage 9: a drag never survives a screen in front */
#endif
    grab_w = -1;
    pgrab_w = -1;
    fpress.win = 0;
}
static int client_of(struct umsg *m)
{
    for (int i = 0; i < NCL; i++)
        if (cls[i]->used && cls[i]->pid == m->from)
            return i;
    return -1;
}
static int has_clients(void)
{
    for (int i = 0; i < NCL; i++)
        if (cls[i]->used)
            return 1;
    return 0;
}
static void wm_gone(void)              /* the manager gone: the server places and shows by itself (D38 3.3) */
{
    int cl = wm_cl;
    wm_cl = -1;
    if (holding)
        hold_release();                 /* (to the windows: no grab is left) */
#ifdef ZENITH
    if (dp_pal8n())
        pal8_set(0, 0, 0);              /* D70 stage 8: the theme's 8-bit palette was the manager's */
    p2on = 0;                           /* D70: the theme's pointer and frames were the manager's */
    if (rtg)
        mouse_image();
    if (st2on) {
        theme_event();
        font_gamma(0);
        style.drag = drag_was;
        win_style2(0);
    }
#endif
    for (int k = 0; k < NWIN; k++)
        if (wins[k].id && wins[k].cl != cl && !(wins[k].state & WST_SHOWN))
            win_show(k, 1, 0);
}
/* does client c's program still run? One that ended (a zombie whose parent has not waited counts as ended): its own
 * slot of the table asked, the whole table only to find it once (D125: 64 calls every second for each client were a
 * 10 ms job on a stock A1200, the idle desktop's biggest) */
static int cl_live(struct client *c)
{
    struct uproc pr;
    if (c->pslot >= 0 && sys_procinfo((u32)c->pslot, &pr) == 0 && pr.state && pr.pid == (u32)c->pid)
        return pr.state != 5;
    for (u32 k = 0; k < 64; k++)
        if (sys_procinfo(k, &pr) == 0 && pr.state && pr.pid == (u32)c->pid) {
            c->pslot = (int)k;
            return pr.state != 5;
        }
    return 0;
}
static void drop(int cl)
{
    struct client *c = cls[cl];
    if (!c->used)
        return;
    expose_wait &= ~(1u << cl);
    scr_drop(cl);                       /* D55: its screen, off the glass first */
    c->used = 0;
    if (wm_cl == cl)
        wm_gone();
    for (int i = 0; i < NWIN; i++)
        if (wins[i].id && wins[i].cl == cl) {
            int id = wins[i].id;
            win_close(i);
            ev_wm(EV_WM_GONE, id, 0, 0, 0, 0, 0, 0);
        }
    for (int i = 0; i < NIMG; i++)
        if (imgs[i].id && imgs[i].cl == cl)
            img_free(i);
#ifdef ZENITH
    font_tdrop(cl);                     /* D70: the table's fonts it held */
    dnd_drop_client(cl);                /* D70 stage 9: its drag, its data */
#endif
    cls[cl] = &nocl;                    /* (its record given back; nothing holds a pointer to it past here) */
    free(c);
}
/* A program still running is dropped (another user's session begins; its ring can no longer be written): it is
 * told, SIGHUP, which ends a program that does not handle it. Without this it ran on unseen, with its memory and its
 * unsaved work, until someone killed it from a console (audit 2026-12-24, desktop-15). */
static void drop_hup(int cl)
{
    int pid = cls[cl]->used ? cls[cl]->pid : 0;
    drop(cl);
    if (pid > 1 && pid != sys_getpid())
        sys_killsig(pid, SIGHUP);
}
/* Another user's session: nothing the last one copied or dragged is kept (audit 2026-12-24, desktop-01: the next
 * user's programs could paste it, a password from the keyring's page too). The serial moves on, so a program of
 * root's that is still here sees the clipboard change. */
static void session_forget(void)
{
#ifdef ZENITH
    if (dnd.on)
        dnd_end(0);
    free(dnd.data);
    dnd.data = 0;
    dnd.len = 0;
    dnd.valid = 0;
    free(clip.data);
    clip.data = 0;
    clip.len = 0;
    clip.type[0] = 0;
    if (clip.serial && !++clip.serial)
        clip.serial = 1;
#endif
}
static int hello(struct umsg *m)
{
    struct dpyhello *h = (struct dpyhello *)m->a[0];
    if (peer(m, PEER_WR, (u32)h, DPYHELLO_FIRST) < 0 || h->size < DPYHELLO_FIRST)
        return -EFAULT;
    if (h->version < 1)
        return -EINVAL;
    if (client_of(m) >= 0)
        return -EBUSY;
    if (session_uid >= 0 && m->uid != session_uid && m->uid != 0)
        return -EACCES;                 /* another user's program on this desktop: no */
    u32 nrec = h->ringsize > sizeof(struct dpyring) ? (h->ringsize - sizeof(struct dpyring)) / sizeof(struct dpyev) : 0;
    if (nrec < 8 || peer(m, PEER_WR, h->ring, h->ringsize) < 0)
        return -EINVAL;
    if (sys_peer(m, PEER_PORT, (void *)h->port) < 0)
        return -EPERM;                  /* events go only into the asking program's own ring */
    int cl = -1;
    for (int i = 0; i < NCL; i++)
        if (!cls[i]->used) { cl = i; break; }
    if (cl < 0)
        return -EMFILE;                 /* (32 programs: "too many open files" is the nearest word; it said "no space
                                         * left on device") */
    struct client *c = malloc(sizeof *c);
    if (!c)
        return -ENOMEM;
    if (!grabbed) {                     /* the first client: the console it is on is the desktop's */
        int con = sys_peer(m, PEER_CTTY, 0);
        if (con < 1 || con > 10) {
            free(c);
            return -ENOTTY;             /* a pseudo-terminal, a service: not a console */
        }
        char who[DPY_NAME];
        memcpy(who, h->name, DPY_NAME);
        who[DPY_NAME - 1] = 0;
        int e = screen_up(con, who);
        grabbed_con = con;
        if (e < 0) {
            dprintf(2, "displayd: the console %d could not be taken: %d\n", con, e);
            free(c);
            return e;
        }
        session_uid = m->uid;
        default_style();
        set_palette();
        use_blit = 0;                   /* until GEV_ACQUIRE (the console may not be shown) */
        win_redraw_all();
    }
    cls[cl] = c;
    memset(c, 0, sizeof *c);
    c->used = 1;
    c->pid = m->from;
    c->pslot = -1;
    c->uid = m->uid;
    c->port = h->port;
    c->ring = h->ring;
    c->nrec = nrec;
    memcpy(c->name, h->name, DPY_NAME);
    c->name[DPY_NAME - 1] = 0;
    struct dpyring hd = { 0, 0, 0, nrec };
    if (post(c, 0, &hd, sizeof hd) < 0) {       /* the client's own post window (POST_BUF) must be there */
        cls[cl] = &nocl;
        free(c);
        return -EPERM;
    }
    h->width = scr.w;
    h->height = scr.h;
    h->depth = rtg ? 4 : scr.depth;    /* D43: a card's screen has the same 16 pens */
    h->id = (u16)(cl + 1);
    if (h->size >= DPYHELLO_SCALE && peer(m, PEER_WR, (u32)h, DPYHELLO_SCALE) == 0) {
        h->scale = (u16)scale_now();    /* D66 */
        h->pad = 0;
    }
    return DPY_VERSION;
}
#ifdef ZENITH
_Static_assert(NCL == NCL_MAX, "font.c's holders: NCL clients");
/* D70: an IMG_ARGB image (proto.h): rows of w premultiplied longs, copied into fast RAM, each gun at most its alpha */
/* D73: a client's IMG_ARGB room grows with the screen: a picture of the screen's whole size and a quarter more (a
 * viewer's window-sized picture on 1600 x 1200 x 32 is 7.3 MB; IMG_ARGBMAX's 4 MB made zenith-view decode it smaller
 * and stretch it, nearest pixel); all clients together twice that. The fast RAM a client may take is still its own
 * business (zenith-view asks for no more than half what is free) */
static u32 argb_max(void)
{
    u32 s = (u32)scr.w * (u32)scr.h * 4u;
    s += s / 4;
    return s > IMG_ARGBMAX ? s : IMG_ARGBMAX;
}
static u32 argb_allmax(void) { return 2u * argb_max() > IMG_ARGBALL ? 2u * argb_max() : IMG_ARGBALL; }
static int img_argb(struct umsg *m, int cl, const struct dpyimage *d)
{
    if (!rtg || !DEEP_BM(&scr) || (d->flags & IMG_MASK) || d->depth != 32 || !d->w || !d->h || d->w > 2048 ||
        d->h > 2048)
        return -EINVAL;
    u32 bytes = (u32)d->w * d->h * 4;
    if (cls[cl]->argbbytes + bytes > argb_max() || argb_all + bytes > argb_allmax())
        return -ENOMEM;
    if (peer(m, PEER_RD, d->data, bytes) < 0)
        return -EFAULT;
    int k = img_slot(cl);
    if (k < 0)
        return k;
    struct image *im = &imgs[k];
    if (bm_alloc(&im->bm, d->w, d->h, DEEP) < 0)
        return -ENOMEM;
    im->bm.kept = 0;
    chip_used -= bytes;
    const u32 *src = (const u32 *)d->data;
    u32 *dst = (u32 *)im->bm.p;
    for (u32 i = 0; i < bytes / 4; i++) {
        u32 v = src[i], al = v >> 24, r = v >> 16 & 255, g = v >> 8 & 255, b = v & 255;
        dst[i] = al << 24 | (r > al ? al : r) << 16 | (g > al ? al : g) << 8 | (b > al ? al : b);
    }
    cls[cl]->argbbytes += bytes;
    argb_all += bytes;
    im->mask = 0;
    im->cl = (u8)cl;
    if (img_newid(&im->bm, &im->id) < 0) {
        im->id = 0;
        img_free(k);
        return -ENOSPC;
    }
    return im->id;
}
/* a name from the client's memory (DPY_IMAGE_NAME, DPY_IMAGE_FIND): 1-31 bytes of 0x21-0x7E and a 0 -> 0, -EINVAL,
 * -EFAULT */
static int name_in(struct umsg *m, u32 a, char *nm)
{
    u32 k = 0;
    if (peer(m, PEER_RD, a, 1) < 0)
        return -EFAULT;
    int whole = peer(m, PEER_RD, a, DPYIMG_NAME) == 0;  /* (stage 7: one check for the room a name may take, not one
                                         * a byte: 52 names at a theme switch; near the end of its memory, a byte) */
    for (; k < DPYIMG_NAME; k++) {
        if (!whole && peer(m, PEER_RD, a + k, 1) < 0)
            return -EFAULT;             /* (a name running into memory not the client's) */
        char c = ((const char *)a)[k];
        nm[k] = c;
        if (!c)
            break;
        if (c < 0x21 || c > 0x7E)
            return -EINVAL;
    }
    return k && k < DPYIMG_NAME && !nm[k] ? 0 : -EINVAL;
}
static int name_slot(const char *nm)
{
    for (int i = 0; i < NSHARED; i++)
        if (shn[i].id && !strcmp(shn[i].name, nm))
            return i;
    return -1;
}
/* EV_SCREEN with DPYS_THEME to every client (before the windows' exposes) */
static void theme_event(void)
{
    struct dpyev e;
    memset(&e, 0, sizeof e);
    e.type = EV_SCREEN;
    e.code = DPYS_THEME;
    e.arg = DPYM_RTG;
    e.x = 4;
    e.y = (short)scale_now();
    e.w = scr.w;
    e.h = scr.h;
    for (int i = 0; i < NCL; i++)
        if (cls[i]->used) {
            u32 n = cls[i]->head + (u32)cls[i]->npend;
            ev_to(i, &e);
            /* (stage 11: the ring's count just past this record; not queued (a full ring): nothing to wait for) */
            cls[i]->theme_at = cls[i]->head + (u32)cls[i]->npend;
            cls[i]->theme_wait = cls[i]->theme_at == n + 1;
        }
}
#endif

/* ---- D24 parity: DPY_REMOTE, wasabid's view of the desktop (docs/d24-remote.md "Parity with the AmigaOS Wasabi") ---- */
static u32 rgb_of(u16 c) { return (u32)((c >> 8) & 15) * 0x110000u | (u32)((c >> 4) & 15) * 0x1100u | (u32)(c & 15) * 0x11u; }
static void rm_pixels(const struct rect *r, u32 *o)
{
#ifdef ZENITH
    if (DEEP_BM(&scr)) {
        u32 was = npix;                 /* (a read is no drawing: RM_INFO's change counter stays) */
        deep_read(r, o);
        npix = was;
        return;
    }
#endif
    u32 pal[16];
    for (int i = 0; i < 16; i++)
        pal[i] = rgb_of(style.palette[i]);
    if (use_blit)
        blit_idle();                    /* (the chipset's screen: the last blit's pixels there) */
    for (int y = r->y0; y < r->y1; y++) {
        const u8 *l = scr.p + (u32)y * scr.stride;
        for (int x = r->x0; x < r->x1; x++) {
            int pen = 0;
            if (CHUNKY_BM(&scr))
                pen = l[x];
            else
                for (int k = scr.depth - 1; k >= 0; k--)
                    pen = pen << 1 | (l[(u32)k * scr.bpr + ((u32)x >> 3)] >> (7 - (x & 7)) & 1);
            *o++ = pal[pen & 15];
        }
    }
}
static int remote(struct umsg *m)
{
    u32 *a = m->a;
#ifdef ZENITH
    /* D72 (docs/d72-zenith-kit.md 5): the desktop's own user may read it - its picture, its windows, the server's
     * state - as root may (a screenshot without a set-user-id helper); every other op stays root's. Only that user's
     * and root's programs are clients here (hello's rule), and before a session (dlogin's greeter: root's) nobody else */
    int own = session_uid > 0 && m->uid == (unsigned)session_uid && (a[0] == RM_INFO || a[0] == RM_PIXELS ||
                                                                      a[0] == RM_WINS);
#else
    int own = session_uid > 0 && m->uid == (unsigned)session_uid && a[0] == RM_WINS;     /* (zdesk after lost events) */
#endif
    if (m->uid != 0 && !own)
        return -EPERM;
    struct win *w = (a[0] == RM_MENUGET || a[0] == RM_MENUPICK || a[0] == RM_FRONT || a[0] == RM_UIASK ||
                     a[0] == RM_UIGET) ? win_get((int)a[1]) : 0;
    int s = w ? (int)(w - wins) : -1;
    if (!w && (a[0] == RM_MENUGET || a[0] == RM_MENUPICK || a[0] == RM_FRONT || a[0] == RM_UIASK || a[0] == RM_UIGET))
        return -ENOENT;
    switch (a[0]) {
    case RM_INFO: {
        struct dpyrinfo *d = (struct dpyrinfo *)a[1];
        if (peer(m, PEER_WR, a[1], DPYRINFO_FIRST) < 0 || d->size < DPYRINFO_FIRST)
            return -EFAULT;
        memset(d, 0, DPYRINFO_FIRST);
        d->size = DPYRINFO_FIRST;
        d->flags = (u16)((grabbed && shown_on ? RMI_SHOWN : 0) | (scr_shown() ? RMI_SCREEN : 0) |
                         (DEEP_BM(&scr) ? RMI_DEEP : 0));
        d->con = (u16)(grabbed ? grabbed_con : 0);
        d->w = scr.w;
        d->h = scr.h;
        d->depth = (u8)scr.depth;
        d->scale = (u8)(rtg ? scale_now() : 2);
        d->x = (s16)ptx;
        d->y = (s16)pty;
        d->buttons = btns;
        d->focus = focus >= 0 ? wins[focus].id : 0;
        for (int i = 0; i < NWIN; i++)
            d->nwin += wins[i].id != 0;
        d->changes = npix + nglyphs + ncopies + npaints + ndraws;
        d->wm = wm_cl >= 0 ? cls[wm_cl]->pid : 0;
        return 0;
    }
    case RM_PIXELS: {
        struct dpyrpix *d = (struct dpyrpix *)a[1], q;
        if (peer(m, PEER_RD, a[1], DPYRPIX_FIRST) < 0)
            return -EFAULT;
        memcpy(&q, d, DPYRPIX_FIRST);
        if (q.size < DPYRPIX_FIRST)
            return -EFAULT;
        if (!scr.p)
            return -ENODEV;
        if (!q.w || !q.h || q.x < 0 || q.y < 0 || q.x + q.w > scr.w || q.y + q.h > scr.h)
            return -EINVAL;
        u32 n = (u32)q.w * q.h;
        if (n * 4 > q.len || n * 4 > DPYR_PIXMAX)
            return -E2BIG;
        if ((q.data & 3) || peer(m, PEER_WR, q.data, n * 4) < 0)
            return -EFAULT;
        struct rect r = { q.x, q.y, (s16)(q.x + q.w), (s16)(q.y + q.h) };
        rm_pixels(&r, (u32 *)q.data);
        return (int)n;
    }
    case RM_WINS: {
        u32 room = a[2], n = 0;
        if (room > (u32)NWIN)
            room = (u32)NWIN;
        if (room && peer(m, PEER_WR, a[1], room * DPYRWIN_SIZE) < 0)
            return -EFAULT;
        struct dpyrwin *o = (struct dpyrwin *)a[1];
        for (int k = norder - 1; k >= 0 && n < room; k--) {
            struct win *x = &wins[order[k]];
            if (!x->id)
                continue;
            struct rect f, in;
            win_frame_rect(x, &f);
            win_inside(x, &in);
            memset(o, 0, DPYRWIN_SIZE);
            o->id = x->id; o->kind = x->kind; o->flags = x->flags;
            o->state = (u16)(x->state | (order[k] == focus ? WST_FOCUS : 0));
            o->fx = f.x0; o->fy = f.y0; o->fw = (u16)(f.x1 - f.x0); o->fh = (u16)(f.y1 - f.y0);
            o->ix = in.x0; o->iy = in.y0; o->iw = x->iw; o->ih = x->ih;
            o->pid = cls[x->cl]->pid;
            memcpy(o->name, cls[x->cl]->name, DPY_NAME);
            memcpy(o->title, x->title, DPY_TITLE);
            o++;
            n++;
        }
        return (int)n;
    }
    case RM_MENUGET: {
        u32 n = w->nmenu < a[3] ? w->nmenu : a[3];
        if (n && peer(m, PEER_WR, a[2], n) < 0)
            return -EFAULT;
        if (n)
            memcpy((void *)a[2], w->menu, n);
        return (int)n;
    }
    case RM_MENUPICK:
        if ((a[2] >> 16) > 254)
            return -EINVAL;
        ev_win(s, EV_MENU, (int)(a[2] >> 16), (int)(a[2] & 0xFFFF), 0, 0, 0, 0);
        return 0;
    case RM_POINTER: {
        if (!grabbed || !shown_on)
            return -ENODEV;
        if (a[3] & RMP_MOVE) {
            int x = (s32)a[1], y = (s32)a[2];
            int chip = rtg && scr_shown(), w = chip ? base_w : scr.w, h = chip ? base_h : scr.h;  /* (D139 13) */
            x = x < 0 ? 0 : x >= w ? w - 1 : x;
            y = y < 0 ? 0 : y >= h ? h - 1 : y;
            mouse_apply(x, y);
        }
        u16 b = (u16)(a[3] & (GQ_LBUTTON | GQ_RBUTTON | GQ_MBUTTON));
        if (ms.flags & DPYMF_SWAP)      /* (pointer() swaps what comes in: the buttons as the person set them) */
            b = swapq(b);
        u8 rec[3] = { 0, 0, (u8)((b & GQ_LBUTTON ? 1 : 0) | (b & GQ_RBUTTON ? 2 : 0) | (b & GQ_MBUTTON ? 4 : 0)) };
        int e = sys_coninput(confd, CONI_MOUSE, rec, 3);
        rq = (u16)(a[3] & 0xFF);
        rq_until = sys_ticks() + 100;
        return e < 0 ? e : 0;
    }
    case RM_FRONT:
        if (wm_cl >= 0)
            ev_wm(EV_WM_CLICK, w->id, 1, 0, ptx, pty, 0, 0);
        else if (w->kind != WK_DESKTOP && w->kind != WK_BAR) {
            win_stack(s, 0);
            win_focus(s);
        }
        return 0;
    case RM_UIASK:
        if (!(w->flags & WF_UI))
            return -EOPNOTSUPP;
        free(w->ui);
        w->ui = 0;
        w->nui = 0;
        w->uiask = 1;
        ev_win(s, EV_UI, 0, 0, 0, 0, 0, 0);
        return 0;
    case RM_UIGET: {
        if (!w->ui)
            return -EAGAIN;
        u32 n = w->nui < a[3] ? w->nui : a[3];
        if (n && peer(m, PEER_WR, a[2], n) < 0)
            return -EFAULT;
        if (n)
            memcpy((void *)a[2], w->ui, n);
        free(w->ui);
        w->ui = 0;
        w->nui = 0;
        return (int)n;
    }
#ifdef ZENITH
    case RM_GADGETS: {                  /* D70 29: the frame's gadgets, as WS_UI lines from the frame's top left */
        struct win *g = win_get((int)a[1]);
        if (!g)
            return -ENOENT;
        char t[320];
        int n = win_gadgets_ui((int)(g - wins), t, sizeof t);
        if (n > (int)a[3])
            n = (int)a[3];
        if (n > 0 && peer(m, PEER_WR, a[2], (u32)n) < 0)
            return -EFAULT;
        if (n > 0)
            memcpy((void *)a[2], t, (u32)n);
        return n;
    }
#endif
    }
    return -EINVAL;
}
static struct win *mine(int cl, u32 id)
{
    struct win *w = win_get((int)id);
    return w && (w->cl == cl || cl == wm_cl) ? w : 0;
}
#ifdef ZT_PROFILE
u32 prof[9], oprof[16], tprofx[6];
static int req1(struct umsg *m);
static int req(struct umsg *m)
{
    u32 t0 = sys_hrtime();
    int r = req1(m);
    t0 = sys_hrtime() - t0;
    prof[4] += t0;
    if (m->type == DPY_DRAW)
        prof[8] += t0;
    return r;
}
static int req1(struct umsg *m)
#else
static int req(struct umsg *m)
#endif
{
    if (m->type == DPY_HELLO)
        return hello(m);
    if (m->type == DPY_REMOTE)
        return remote(m);
    int cl = client_of(m);
    if (cl < 0)
        return -ENOTCONN;
    u32 *a = m->a;
    struct win *w;
    switch (m->type) {
    case DPY_WIN_NEW: {
        struct dpywin *d = (struct dpywin *)a[0], q;
        if (peer(m, PEER_WR, a[0], DPYWIN_FIRST) < 0)
            return -EFAULT;
        memcpy(&q, d, DPYWIN_FIRST);    /* checked and used once (audit 2026-11-14 D2): a second read of kind after
                                         * the check gave a client the manager's kinds */
        if (q.size < DPYWIN_FIRST)
            return -EFAULT;
        if ((q.kind == WK_BAR || q.kind == WK_DESKTOP) && cl != wm_cl)
            return -EPERM;              /* the manager's kinds */
        int s = win_new(cl, &q);
        if (s < 0)
            return s;
        w = &wins[s];
        if (q.flags & WF_BACK)          /* (from its start: asked for afterwards, the manager's own raising could come last) */
            win_stack(s, 1);
        if (wm_cl >= 0 && cl != wm_cl && w->kind != WK_OVERLAY)
            ev_wm(EV_WM_NEW, w->id, 0, w->kind | ((q.flags & WF_NOFOCUS) && focus >= 0 && wins[focus].cl == cl ? 0x200 : 0) |
                                         (q.flags & WF_BACK ? 0x400 : 0) | (q.flags & WF_PART ? 0x800 : 0), q.x, q.y, w->iw, w->ih);
        else
            win_show(s, 1, 0);
        if (w->kind == WK_OVERLAY) {    /* D72: the region picker has the keys (Esc) while it is there */
            w->ofocus = focus >= 0 ? wins[focus].id : 0;
            win_focus(s);
        }
        d->x = w->fx; d->y = w->fy; d->w = w->iw; d->h = w->ih;
        return w->id;
    }
    case DPY_WIN_SET:
        if (!(w = mine(cl, a[0])))
            return -ENOENT;
        if (a[1] == WS_TITLE) {
            int whole = peer(m, PEER_RD, a[2], DPY_TITLE - 1) == 0, i = 0;    /* else byte by byte (its memory's end) */
            u32 lim = DPY_TITLE - 1, pg = 4096 - (a[2] & 4095);
            if (!whole && pg < lim && peer(m, PEER_RD, a[2], pg) == 0) {
                whole = 1;              /* D60: to its page's end (memory with protection on is whole pages; asking
                                         * byte by byte would use up the request's windows) */
                lim = pg;
            }
            for (; i < (int)lim; i++) {
                if (!whole && peer(m, PEER_RD, a[2] + (u32)i, 1) < 0)
                    return -EFAULT;
                char ch = ((const char *)a[2])[i];
                if (!ch)
                    break;
                w->title[i] = ch;
            }
            if (i == (int)lim && lim < DPY_TITLE - 1)
                return -EFAULT;         /* (past its memory's end, as byte by byte said) */
            w->title[i] = 0;
            win_title((int)(w - wins));
            ev_wm(EV_WM_TITLE, w->id, 0, 0, 0, 0, 0, 0);
            return 0;
        }
        if (a[1] == WS_FRAME) {         /* D57: a guest's own frame, pressed: the drag runs from the press, however late this comes */
            int s2 = (int)(w - wins);
            struct press gp = gpress;
            grab_check();
            if (w->kind != WK_GUEST || gp.win != w->id || (!gp.up && (grab_w != s2 || !(btns & GQ_LBUTTON))) || dragging)
                return -EINVAL;
            if (a[2] == FP_DEPTH) {     /* decided by the order at the press: a manager may have raised it since */
                win_stack(s2, gfront);
                gfront = 0;
                gpress.win = 0;
                return gp.up;
            }
            if (a[2] != FP_TITLE && a[2] != FP_SIZE)
                return -EINVAL;
            gpress.win = 0;
            if (!gp.up)
                grab_w = -1;            /* the release goes to the drag, never to the client */
            if (wm_cl >= 0) {
                fpress = gp;
                ev_wm(EV_WM_FRAME, w->id, (int)a[2], 1, gp.x, gp.y, 0, 0);
            } else {
                win_stack(s2, 0);
                win_focus(s2);
                win_drag(s2, (a[2] == FP_TITLE ? DRAG_MOVE : DRAG_RESIZE) | style.drag, gp.x, gp.y);
                win_drag_event(gp.up ? gp.ux : ptx, gp.up ? gp.uy : pty, gp.up);
            }
            return gp.up;               /* 1: let go already, and the client has that release or gets it */
        }
        if (a[1] == WS_POINTER) {       /* D57 21.3: a guest window's own pointer picture; 22.8: an overlay's */
            if (w->kind != WK_GUEST && w->kind != WK_OVERLAY)
                return -EINVAL;
            struct dpyptr q;
            if (a[2]) {
                int r = ptr_read(m, a[2], &q);
                if (r < 0)
                    return r;
                if (!w->ptr && !(w->ptr = malloc(sizeof q)))
                    return -ENOMEM;
                memcpy(w->ptr, &q, sizeof q);
            } else if (w->ptr) {
                void *p = w->ptr;
                w->ptr = 0;
                ptr_update();
                free(p);
            }
            ptr_update();
            return 0;
        }
        if (a[1] == WS_OVER) {          /* (D57 23.28) a requester on its program's window */
            struct win *o = a[2] ? mine(cl, a[2]) : 0;
            if (w->kind != WK_GUEST || o == w || (a[2] && (!o || o->over)))
                return -EINVAL;
            w->over = (u16)a[2];
            return 0;
        }
        if (a[1] == WS_UI) {            /* D24 parity: the window's widgets, for wasabid (an answer to EV_UI) */
            if (a[3] > DPY_UIMAX || !w->uiask)
                return -EINVAL;         /* (unasked: no client pins the server's memory with them) */
            if (a[3] && peer(m, PEER_RD, a[2], a[3]) < 0)
                return -EFAULT;
            char *t = malloc(a[3] ? a[3] : 1);
            if (!t)
                return -ENOMEM;
            memcpy(t, (const void *)a[2], a[3]);
            free(w->ui);
            w->ui = t;
            w->nui = (u16)a[3];
            w->uiask = 0;
            return 0;
        }
        if (a[1] == WS_FLAGS) {
#ifdef ZENITH
            w->flags = (u16)((w->flags & ~(WF_MOTION | WF_RMB | WF_DROP | WF_UI)) | (a[2] & (WF_MOTION | WF_RMB | WF_DROP | WF_UI)));
#else
            w->flags = (u16)((w->flags & ~(WF_MOTION | WF_RMB | WF_UI)) | (a[2] & (WF_MOTION | WF_RMB | WF_UI)));
#endif
            return 0;
        }
        if (a[1] == WS_PLACE || a[1] == WS_STACK) {     /* D57 (c): a guest's MoveWindow, ChangeWindowBox, depth */
            int s2 = (int)(w - wins);
            if (w->kind != WK_GUEST)
                return -EINVAL;
            if (a[1] == WS_STACK) {
                if (a[2] > 1)
                    return -EINVAL;
                win_stack(s2, (int)a[2]);
                return 0;
            }
            int nx = (s16)(a[2] >> 16), ny = (s16)(a[2] & 0xFFFF);
            int nw = a[3] ? (int)(a[3] >> 16) : w->iw, nh = a[3] ? (int)(a[3] & 0xFFFF) : w->ih;
            win_allow(w, nw, nh);
            if (wm_cl >= 0 && cl != wm_cl)
                ev_wm(EV_WM_SIZE, w->id, 0, 0, nx, ny, nw, nh);
            else
                win_place(s2, nx, ny, nw, nh);
            return 0;
        }
        if (a[1] == WS_SIZE) {
            if (w->kind == WK_GUEST)
                win_allow(w, (int)(a[2] >> 16), (int)(a[2] & 0xFFFF));
            if (wm_cl >= 0 && cl != wm_cl)
                ev_wm(EV_WM_SIZE, w->id, 0, 0, w->fx, w->fy, (int)(a[2] >> 16), (int)(a[2] & 0xFFFF));
            else
                win_place((int)(w - wins), w->fx, w->fy, (int)(a[2] >> 16), (int)(a[2] & 0xFFFF));
            return 0;
        }
        return -EINVAL;
    case DPY_WIN_CLOSE: {
        if (!(w = mine(cl, a[0])))
            return -ENOENT;
        int id = w->id, back = w->kind == WK_OVERLAY && focus == (int)(w - wins) ? w->ofocus : 0;
        win_close((int)(w - wins));
        ev_wm(EV_WM_GONE, id, 0, 0, 0, 0, 0, 0);
        struct win *bw = back ? win_get(back) : 0;  /* (D78: an overlay gives the keys back to the window that had
                                         * them, if it is still there and shown: a full-screen picture left by Esc) */
        if (bw && (bw->state & WST_SHOWN))
            win_focus((int)(bw - wins));
        return 0;
    }
    case DPY_DRAW: {
        if (!(w = win_get((int)a[0])) || w->cl != cl)
            return -ENOENT;
        ndraws++;
        if ((a[1] & 1) || (a[2] & 1) || a[2] > 65536 || peer(m, PEER_RD, a[1], a[2]) < 0)
            return -EFAULT;
        u32 bad = ~0u;
        expose_wait &= ~(1u << cl);
#ifdef ZENITH
        if (hold_on == 2 || (hold_on && theme_read(cl)))  /* (stage 11: a draw from before the theme's event does not count) */
            HOLD_CLR(w - wins);
#endif
        drag_hide();
        win_draw((int)(w - wins), (const u16 *)a[1], a[2] / 2, &bad);
        drag_show();
        if (bad != ~0u) {
            a[3] = bad;
            return -EINVAL;
        }
        return 0;
    }
    case DPY_CANVAS: {                  /* D57 12.5: a band of an AmigaOS window's canvas, copied, drawn as an image */
        static struct bm cv;            /* the copy (chip RAM; grown to the largest band, outside the kept copies' budget) */
        struct dpycanvas c;
        if (!(w = win_get((int)a[0])) || w->cl != cl)
            return -ENOENT;
#ifdef ZENITH
        if (hold_on == 2)
            HOLD_CLR(w - wins);
#endif
        memset(&c, 0, sizeof c);
        if ((a[1] & 1) || peer(m, PEER_RD, a[1], DPYCANVAS_FIRST) < 0)
            return -EFAULT;
        memcpy(&c, (const void *)a[1], DPYCANVAS_FIRST);
        if (c.size >= DPYCANVAS_MAP) {
            if (peer(m, PEER_RD, a[1], DPYCANVAS_MAP) < 0)
                return -EFAULT;
            memcpy(&c, (const void *)a[1], DPYCANVAS_MAP);
        }
        if (c.size < DPYCANVAS_FIRST || c.depth < 1 || c.depth > 4 || c.x < 0 || c.y < 0 || !c.w || !c.h ||
            c.x + c.w > w->iw || c.y + c.h > w->ih || c.bpr < (w->iw + 15) / 16 * 2 || (c.bpr & 1) || (c.data & 1) ||
            (c.depth > 1 && c.pstride < (u32)c.bpr * w->ih))
            return -EINVAL;
        int x0 = c.x & ~15, x1 = (c.x + c.w + 15) & ~15;
        u32 wb = (u32)(x1 - x0) / 8, need = wb * c.h * c.depth;
        if (need > DPYCANVAS_BAND)
            return -E2BIG;
        for (int k = 0; k < c.depth; k++)
            if (peer(m, PEER_RD, c.data + (u32)k * c.pstride + (u32)c.y * c.bpr, (u32)c.h * c.bpr) < 0)
                return -EFAULT;
        if (!cv.p || cv.w < x1 - x0 || cv.h < c.h || cv.depth != c.depth) {
            int nw = x1 - x0 > (cv.depth == c.depth ? cv.w : 0) ? x1 - x0 : cv.w, nh = c.h > cv.h ? c.h : cv.h;
            if ((u32)(nw / 8) * nh * c.depth > DPYCANVAS_BAND)
                nw = x1 - x0, nh = c.h;
            bm_free(&cv);
            if (bm_alloc(&cv, nw, nh, c.depth) < 0)
                return -ENOMEM;
            chip_used -= cv.stride * cv.h;
            cv.kept = 0;
        }
        blit_idle();                    /* (a blit of the last band may still read it) */
        if (c.map[0] | c.map[1]) {      /* in the program's own pens */
            struct penmap pm;
            const u8 *ln[4];
            pens_set(&pm, c.depth, c.depth, c.map);
            for (int y = 0; y < c.h; y++) {
                for (int k = 0; k < c.depth; k++)
                    ln[k] = (const u8 *)c.data + (u32)k * c.pstride + (u32)(c.y + y) * c.bpr + (u32)x0 / 8;
                pens_line(&pm, cv.p + (u32)y * cv.stride, cv.bpr, ln, wb);
            }
        } else for (int k = 0; k < c.depth; k++)
            for (int y = 0; y < c.h; y++)
                memcpy(cv.p + (u32)y * cv.stride + (u32)k * cv.bpr,
                       (const u8 *)c.data + (u32)k * c.pstride + (u32)(c.y + y) * c.bpr + (u32)x0 / 8, wb);
        drag_hide();
        win_canvas((int)(w - wins), &cv, c.x - x0, c.x, c.y, c.w, c.h);
        drag_show();
        return 0;
    }
    case DPY_PIXELS: {                  /* D78 (docs/d78-media.md 5): a client's picture, read where it is; D113: 32-bit
                                         * frames (PIXF_ARGB32) and the chip screen (through the blitter) */
        _Static_assert(sizeof(struct dpypixels) == DPYPIXELS_D111, "struct dpypixels: 28 bytes, grown to 40 (D113)");
        static u32 pp[256];             /* (the palette copied: the top bytes cleared, read once) */
        struct dpypixels q;
        if (!(w = win_get((int)a[0])) || w->cl != cl)
            return -ENOENT;
#ifdef ZENITH
        if (hold_on == 2)
            HOLD_CLR(w - wins);
#endif
        if (peer(m, PEER_RD, a[1], DPYPIXELS_FIRST) < 0)
            return -EFAULT;
        memset(&q, 0, sizeof q);
        memcpy(&q, (const void *)a[1], DPYPIXELS_FIRST);
        if (q.size >= DPYPIXELS_D111) { /* (D113: the drawn size and the clip; an older client's 28 bytes: zeros) */
            if (peer(m, PEER_RD, a[1], DPYPIXELS_D111) < 0)
                return -EFAULT;
            memcpy(&q, (const void *)a[1], DPYPIXELS_D111);
        }
        int argb = q.format == PIXF_ARGB32, cardf = q.format >= PIXF_RGB32 && q.format <= PIXF_LUT8, dw, dh;
        u32 pb = q.format == PIXF_LUT8 ? 1 : q.format == PIXF_RGB16 ? 2 : 4;    /* (bytes a pixel) */
        if (argb || cardf) {             /* D113 (docs/d111-canvas-frames.md 2): a canvas frame; D137: a card's screen */
            dw = q.dw ? q.dw : q.w, dh = q.dh ? q.dh : q.h;
            if (q.size < DPYPIXELS_D111 || q.scale != 1 || (q.pal && pb != 1) || !q.w || !q.h ||
                ((q.data | q.bpr) & (pb - 1)) || q.bpr < pb * q.w || (cardf && !DEEP_BM(&scr)) || dw > 4096 || dh > 4096 ||
                (!q.dw) != (!q.dh) || q.dx < -4096 || q.dx > 4095 || q.dy < -4096 || q.dy > 4095 || (q.cw && (!q.ch || q.cx < 0 || q.cy < 0)) || (!q.cw && (q.ch || q.cx || q.cy)))
                return -EINVAL;
            if ((u32)q.w * q.h > DPYPIX_MAX)
                return -E2BIG;
            if (peer(m, PEER_RD, q.data, (u32)(q.h - 1) * q.bpr + pb * q.w) < 0)
                return -EFAULT;
        } else {
            dw = q.w * q.scale, dh = q.h * q.scale;
            if (q.format != PIXF_PAL8 || q.scale < 1 || q.scale > 4 || !q.w || !q.h ||
                q.dw || q.dh || q.cx || q.cy || q.cw || q.ch ||
                q.bpr < q.w || q.dx < -2048 || q.dx > 4095 || q.dy < -2048 || q.dy > 4095)
                return -EINVAL;
            if ((u32)q.w * q.h > DPYPIX_MAX)
                return -E2BIG;
            if (peer(m, PEER_RD, q.data, (u32)(q.h - 1) * q.bpr + q.w) < 0)
                return -EFAULT;
        }
        if (pb == 1 || q.format == PIXF_PAL8) {
            if (peer(m, PEER_RD, q.pal, 1024) < 0)
                return -EFAULT;
            const u32 *pl = (const u32 *)q.pal;    /* (a long a colour; a 68020 reads one at any address) */
            for (int i = 0; i < 256; i++)
                pp[i] = pl[i] & 0xFFFFFFu;
        }
        if (!DEEP_BM(&scr)) {           /* D113: a planar screen in chip RAM: the pens, the CPU's planes, the blitter */
            if (!scr.p || CHUNKY_BM(&scr) || scr.depth > 4)
                return -EINVAL;
            drag_hide();
            int r = win_pixels_planar((int)(w - wins), (const u8 *)q.data, q.bpr, argb, q.w, q.h, argb ? 0 : pp, q.dx,
                                      q.dy, dw, dh, q.cx, q.cy, q.cw, q.ch);
            drag_show();
            return r;
        }
#ifdef ZENITH
        drag_hide();
        if (argb || cardf)
            win_pixels32((int)(w - wins), (const void *)q.data, q.bpr, q.format, pp, q.w, q.h, q.dx,
                         q.dy, dw, dh, q.cx, q.cy, q.cw, q.ch);
        else {
            pix_direct = rtg && !hold_on && !expose_wait;  /* (12.5: the card written in the same pass, as a show would) */
            win_pixels((int)(w - wins), (const u8 *)q.data, q.bpr, q.w, q.h, q.dx, q.dy, q.scale, pp);
            pix_direct = 0;
        }
        drag_show();
        return 0;
#else
        return -EINVAL;
#endif
    }
    case DPY_FONT: {                    /* a[0] 0: the desktop's font; any name: the 8 x 8 (the terminals') */
        struct dpyfont fi;
#ifdef ZENITH
        if (!a[0] && (a[2] & DPYFN_LOAD))
            return -EINVAL;
        if (a[0] && (a[2] & DPYFN_LOAD)) {  /* D70: a font of the table, by name and size */
            char nm[32];
            if (peer(m, PEER_RD, a[0], 1) < 0)
                return -EFAULT;
            u32 k = 0;
            for (; k < sizeof nm - 1 && peer(m, PEER_RD, a[0] + k, 1) == 0 && ((const char *)a[0])[k]; k++)
                nm[k] = ((const char *)a[0])[k];
            nm[k] = 0;
            if (k == sizeof nm - 1 || a[1] < 1 || a[1] > 255)
                return -EINVAL;             /* (a name of at most 30 bytes: font_tload takes 25) */
            int f = font_tload(nm, (int)a[1], (a[2] & DPYFN_SMOOTH) != 0, cl);
            if (f < 0 || font_tinfo(f, &fi) < 0)
                return f < 0 ? f : -EINVAL;
            return (int)((u32)f << 16 | (u32)(fi.xsize > 255 ? 255 : fi.xsize) << 8 | (fi.height > 255 ? 255 : fi.height));
        }
#endif
        font_info(a[0] ? 0 : DPYF_UI, &fi);
        return (int)((u32)fi.id << 16 | (u32)(fi.xsize & 0xFF) << 8 | fi.height);
    }
    case DPY_FONT_INFO: {
        _Static_assert(sizeof(struct dpyfont) == DPYFONT_FIRST, "struct dpyfont is frozen at 304 bytes");
        struct dpyfont *d = (struct dpyfont *)a[1];
        int cell = a[0] == DPYF_CELL;
        if (cell && !cell_load())           /* D133: the 8 x 8, as an older server's answer */
            return -EINVAL;
#ifdef ZENITH
        if (a[0] > DPYF_UI && !cell) {               /* D70: a table id in use */
            struct dpyfont ti;
            if (a[0] > 0xFFFF || font_tinfo((int)a[0], &ti) < 0)
                return -EINVAL;
            if (peer(m, PEER_WR, a[1], DPYFONT_FIRST) < 0 || d->size < DPYFONT_FIRST)
                return -EFAULT;
            ti.size = d->size;
            memcpy(d, &ti, DPYFONT_FIRST);
            return 0;
        }
#endif
        if (a[0] > DPYF_UI && !cell)
            return -EINVAL;
        if (peer(m, PEER_WR, a[1], DPYFONT_FIRST) < 0 || d->size < DPYFONT_FIRST)
            return -EFAULT;
        struct dpyfont fi;
        if (cell)
            cell_info(&fi);
        else
            font_info((int)a[0], &fi);
        fi.size = d->size;
        memcpy(d, &fi, DPYFONT_FIRST);
        return 0;
    }
    case DPY_IMAGE: {
        struct dpyimage q, *d = &q;     /* read once (audit 2026-11-14 D1): the client's memory may change while we
                                         * copy, and a second read of h or depth past the checks wrote outside */
        if (peer(m, PEER_RD, a[0], DPYIMAGE_FIRST) < 0)
            return -EFAULT;
        memcpy(&q, (const void *)a[0], DPYIMAGE_FIRST);
        if (q.size < DPYIMAGE_FIRST)
            return -EFAULT;
#ifdef ZENITH
        if (d->flags & IMG_ARGB)            /* D70: premultiplied ARGB in fast RAM */
            return img_argb(m, cl, d);
#endif
        int planes = d->depth + (d->flags & IMG_MASK ? 1 : 0);
        u32 wpr = (u32)(d->w + 15) / 16 * 2;
        if (!d->w || !d->h || d->w > 640 || d->h > 256 || d->depth < 1 || d->depth > 4)
            return -EINVAL;
        if (peer(m, PEER_RD, d->data, wpr * d->h * (u32)planes) < 0)
            return -EFAULT;
        int k = img_slot(cl);
        if (k < 0)
            return k;
        u32 bytes = wpr * d->h * d->depth;
        if (cls[cl]->imgbytes + bytes > IMG_BUDGET)
            return -ENOSPC;             /* past its images' budget */
        struct image *im = &imgs[k];
        if (bm_alloc(&im->bm, d->w, d->h, d->depth) < 0)
            return -ENOMEM;
        im->bm.kept = 0;                /* not the kept copies' budget: its own */
        chip_used -= bytes;
        cls[cl]->imgbytes += bytes;
        const u8 *src = (const u8 *)d->data;
        for (int p = 0; p < d->depth; p++)
            for (int y = 0; y < d->h; y++)
                memcpy(im->bm.p + (u32)y * im->bm.stride + (u32)p * im->bm.bpr, src + ((u32)p * d->h + y) * wpr, wpr);
        im->mask = 0;
        if (d->flags & IMG_MASK) {
            im->mask = malloc(wpr * d->h);
            if (!im->mask) {
                bm_free(&im->bm);
                cls[cl]->imgbytes -= bytes;  /* the budget back (audit 2026-11-14 D4) */
                return -ENOMEM;
            }
            memcpy(im->mask, src + (u32)d->depth * d->h * wpr, wpr * d->h);
        }
#ifdef ZENITH
        if (img_newid(&im->bm, &im->id) < 0) {
            im->id = 0;                 /* (img_free's accounting needs the slot's bitmap counted as now) */
            im->cl = (u8)cl;
            img_free(k);
            return -ENOSPC;
        }
#else
        struct bm *dummy;
        do {                            /* a number no image has now */
            im->id = next_img++;
            if (!next_img) next_img = 1;
            dpy_image(im->id, -1, &dummy);
        } while (dummy && dummy != &im->bm);
#endif
        im->cl = (u8)cl;
        return im->id;
    }
    case DPY_IMAGE_FREE:
        for (int i = 0; a[0] && i < NIMG; i++)
            if (imgs[i].id == a[0] && imgs[i].cl == cl) {
                img_free(i);
                return 0;
            }
        return -ENOENT;
#ifdef ZENITH
    case DPY_CAPS: {                    /* D70: what this server draws */
        _Static_assert(sizeof(struct dpycaps) == DPYCAPS_FIRST, "struct dpycaps is frozen at 24 bytes");
        struct dpycaps *d = (struct dpycaps *)a[0], c;
        if (peer(m, PEER_WR, a[0], 2) < 0)
            return -EFAULT;
        u32 n = d->size < sizeof c ? d->size : sizeof c;
        if (n < DPYCAPS_FIRST || peer(m, PEER_WR, a[0], n) < 0)
            return -EFAULT;
        memset(&c, 0, sizeof c);
        c.size = (u16)n;
        int deep = rtg && DEEP_BM(&scr);
        c.flags = (u16)(deep ? DPYCAP_RGB | DPYCAP_ALPHA | DPYCAP_AAFONT | DPYCAP_SHARED | DPYCAP_PIXELS |
                               DPYCAP_TURN | DPYCAP_FRAC | DPYCAP_PIXELS32 | DPYCAP_PIXFMT : 0);
        if (!DEEP_BM(&scr) && !CHUNKY_BM(&scr) && scr.depth <= 4)
            c.flags |= DPYCAP_PIXELS | DPYCAP_PIXELS32;     /* (D113: the chip screen's pens, through the blitter) */
        c.bits = (u8)(!rtg ? 0 : card.format == RGBFB_R5G5B5 || card.format == RGBFB_R5G5B5PC ||
                      card.format == RGBFB_B5G5R5PC ? 15 : card.bpp * 8);
        c.scale = (u8)scale_now();
        c.w = scr.w;
        c.h = scr.h;
        c.fonts = (u16)font_tcount();
        c.fontsfree = (u16)font_tfree_n();
        u32 am = argb_allmax(), others = argb_all - cls[cl]->argbbytes;  /* (the smaller of its own and all's; a
                                         * smaller screen since: none) */
        u32 room = am > others ? am - others : 0;
        c.imgmax = !deep ? 0 : room < argb_max() ? room : argb_max();
        c.imgused = cls[cl]->argbbytes;
        memcpy(d, &c, n);
        return 0;
    }
    case DPY_FONT_FREE:
        return font_tfree((int)a[0], cl);
    case DPY_TEXTW: {
        if (a[2] > DPY_TEXTMAX || (a[2] && peer(m, PEER_RD, a[1], a[2]) < 0))
            return a[2] > DPY_TEXTMAX ? -EINVAL : -EFAULT;
        if (a[0] > 0xFFFF || (a[0] > DPYF_UI && !font_rok((int)a[0])))
            return -EINVAL;
        return font_rw(font_rok((int)a[0]), (const u8 *)a[1], a[2]);
    }
    case DPY_FONT_FRAC: {               /* (D107) a smooth font's advances' fractions */
        u8 fr[256];
        if (a[0] > 0xFFFF || !font_rok((int)a[0]) || a[0] <= DPYF_UI || font_frac((int)a[0], fr) < 0)
            return -EINVAL;
        if (peer(m, PEER_WR, a[1], 256) < 0)
            return -EFAULT;
        memcpy((void *)a[1], fr, 256);
        return 0;
    }
    case DPY_IMAGE_NAME: {              /* D70 stage 4: the manager names one of its images for every client */
        char nm[DPYIMG_NAME];
        if (cl != wm_cl)
            return -EPERM;
        int r = name_in(m, a[1], nm), k = r < 0 ? -1 : name_slot(nm);
        if (r < 0)
            return r;
        if (!a[0]) {
            if (k < 0)
                return -ENOENT;
            shn[k].id = 0;
            return 0;
        }
        struct bm *b;
        dpy_image((int)a[0], cl, &b);
        if (a[0] > 0xFFFF || !b)
            return -ENOENT;
        for (int i = 0; i < NSHARED && k < 0; i++)
            if (!shn[i].id)
                k = i;
        if (k < 0)
            return -ENOSPC;
        memcpy(shn[k].name, nm, sizeof nm);
        shn[k].id = (u16)a[0];
        shbits[a[0] >> 3] |= (u8)(1 << (a[0] & 7));
        return 0;
    }
    case DPY_IMAGE_FIND: {
        char nm[DPYIMG_NAME];
        int r = name_in(m, a[0], nm), k = r < 0 ? -1 : name_slot(nm);
        return r < 0 ? r : k < 0 ? -ENOENT : shn[k].id;
    }
    case DPY_WM_STYLE2: {               /* D70 stage 4: frames from pictures, the theme's */
        struct dpystyle2 st;
        _Static_assert(sizeof st == DPYSTYLE2_MROW && __builtin_offsetof(struct dpystyle2, mrow) == DPYSTYLE2_D122,
                       "struct dpystyle2: frozen, only grown at its end");
        if (cl != wm_cl)
            return -EPERM;
        if (a[0] && (!rtg || !DEEP_BM(&scr)))
            return -ENODEV;
        if (dragging || shadowing)
            return -EBUSY;
        if (a[0]) {
            if ((a[0] & 1) || peer(m, PEER_RD, a[0], DPYSTYLE2_FIRST) < 0)
                return -EFAULT;
            u32 sz = *(const unsigned short *)a[0];     /* (D122: an older manager's 76 bytes, the rest 0) */
            sz = sz >= sizeof st ? sizeof st : sz >= DPYSTYLE2_D122 ? DPYSTYLE2_D122 : DPYSTYLE2_FIRST;
            if (sz > DPYSTYLE2_FIRST && peer(m, PEER_RD, a[0], sz) < 0)
                return -EFAULT;
            memset(&st, 0, sizeof st);
            memcpy(&st, (const void *)a[0], sz);
            if (st.size < DPYSTYLE2_FIRST || st.left > 64 || st.right > 64 || st.top > 64 || st.bottom > 64 ||
                st.title > st.top || st.rtop > 32 || st.rbot > 32 || st.rtop > st.top || st.rbot > st.bottom ||
                (st.gamma && (st.gamma < 10 || st.gamma > 30)) || st.sext[0] > 64 || st.sext[1] > 64 ||
                st.sext[2] > 64 || st.sext[3] > 64 || st.mrow > 64 || (st.drag & ~DRAG_OUTLINE))
                return -EINVAL;
            st.size = sizeof st;
            if (st.font != DPYF_UI && !font_rok(st.font))
                st.font = DPYF_UI;
            if (st.mfont != DPYF_UI && !font_rok(st.mfont))
                st.mfont = DPYF_UI;
            /* its pictures: the manager's own or named ones; each id kept from being given to another image while
             * the server runs (so a picture freed later draws as nothing, the flat colour, never another's) */
            u16 ids[28] = { st.frame[0], st.frame[1], st.shadow[0], st.shadow[1] };
            for (int i = 0; i < 9; i++)
                ids[4 + i] = st.gad[i];
            for (int i = 0; i < 15; i++)
                ids[13 + i] = st.gad2[i];
            for (int i = 0; i < 4; i++)
                if (st.gadx2[i] && !st.gad2[3 * i])
                    st.gadx2[i] = 0;
            for (int i = 0; i < 28; i++) {
                struct bm *b;
                if (!ids[i])
                    continue;
                dpy_image(ids[i], cl, &b);
                if (!b && !shared_named(ids[i]))
                    return -EINVAL;
            }
            for (int i = 0; i < 28; i++)
                shbits[ids[i] >> 3] |= (u8)(ids[i] ? 1 << (ids[i] & 7) : 0);
        }
        if (!a[0] && !st2on)
            return 0;
        theme_event();                  /* (before the windows' exposes) */
        restyle_at = 0;                 /* (all is drawn again below) */
        font_gamma(a[0] ? st.gamma : 0);
        if (a[0] && !st2on)
            drag_was = style.drag;
        style.drag = a[0] ? st.drag : drag_was;
        hold_on = rtg;                  /* (stage 7: shown when the windows are drawn again) */
        hold_win[0] = hold_win[1] = 0;
        hold_t0 = sys_hrtime();
        win_style2(a[0] ? &st : 0);
        return 0;
    }
    case DPY_DND:                       /* D70 stage 9: drag and drop */
        return dnd_req(m, cl, a);
    case DPY_CLIP:                      /* D70 stage 11: the clipboard */
        return clip_req(m, a);
    case DPY_WM_PAL8: {                 /* D70 stage 8: a theme's 8-bit palette (its ramps) */
        static dpx tab[DPY_PAL8MAX];
        if (cl != wm_cl)
            return -EPERM;
        if (a[1] > DPY_PAL8MAX || a[2] > 255)
            return -EINVAL;
        if (a[1]) {
            if ((a[0] & 1) || peer(m, PEER_RD, a[0], a[1] * 4) < 0)
                return -EFAULT;
            memcpy(tab, (const void *)a[0], a[1] * 4);
            for (u32 i = 0; i < a[1]; i++)
                if (tab[i] & ~(0xFFFFFFu | PAL8_START))
                    return -EINVAL;
        }
        pal8_set(tab, (int)a[1], (int)a[2]);
        return 0;
    }
    case DPY_POINTER2: {                /* D70 stage 4: the theme's pointer, an ARGB picture */
        if (cl != wm_cl)
            return -EPERM;
        if (!rtg || !DEEP_BM(&scr))
            return -ENODEV;
        if (a[0]) {
            struct bm *b;
            int stale;
            dpy_image_draw((int)a[0], cl, &b, &stale);
            if (a[0] > 0xFFFF || !b)
                return -ENOENT;
            int hx = (int)(a[1] >> 8 & 0xFF), hy = (int)(a[1] & 0xFF);
            if (a[1] > 0xFFFF || !DEEP_BM(b) || b->w > 32 || b->h > 32 || hx >= b->w || hy >= b->h)
                return -EINVAL;
            for (int y = 0; y < b->h; y++)
                memcpy(p2buf + y * b->w, b->p + (u32)y * b->stride, (u32)b->w * 4);
            p2w = b->w;
            p2h = b->h;
            p2hx = hx;
            p2hy = hy;
        }
        p2on = a[0] != 0;
        mouse_image();
        mouse_apply(-1, -1);            /* (the kernel's hot spot) */
        return 0;
    }
#endif
    case DPY_PALETTE: {
        u32 n = a[1] > 16 ? 16 : a[1];
        if (n && peer(m, PEER_WR, a[0], n * 2) < 0)
            return -EFAULT;
        for (u32 i = 0; i < n; i++)
            ((u16 *)a[0])[i] = rtg || i < (1u << scr.depth) ? style.palette[i] : 0;
        return rtg ? 4 : scr.depth;
    }
    case DPY_BYE:
        drop(cl);
        return 0;
    case DPY_MENU: {
        if (!(w = mine(cl, a[0])) || w->cl != cl)
            return -ENOENT;
        if (a[2] > DPY_MENUBIG || (a[2] && peer(m, PEER_RD, a[1], a[2]) < 0))
            return a[2] > DPY_MENUBIG ? -EINVAL : -EFAULT;
        char *t = a[2] ? malloc(a[2]) : 0;
        if (a[2] && !t)
            return -ENOMEM;
        if (t)
            memcpy(t, (const void *)a[1], a[2]);
#ifdef ZENITH
        win_menu((int)(w - wins), t, a[2]);     /* (its frame's row of titles) */
#else
        free(w->menu);
        w->menu = t;
        w->nmenu = (u16)a[2];
#endif
        ev_wm(EV_WM_MENU, w->id, 0, 0, 0, 0, 0, 0);
        return 0;
    }
    case DPY_STAT: {
#ifdef ZENITH
        int nw = a[1] & 8 ? 17 : a[1] & 4 ? 15 : a[1] & 2 ? 12 : 6;     /* (D70 29: bit 3, the pushes) */
#else
        int nw = a[1] & 4 ? 15 : a[1] & 2 ? 12 : 6;
#endif
        if (peer(m, PEER_WR, a[0], (u32)nw * 4) < 0)
            return -EFAULT;
        u32 *o = (u32 *)a[0];
        o[0] = nblits; o[1] = npix; o[2] = nglyphs; o[3] = ndraws; o[4] = npaints; o[5] = ncopies;
        if (nw > 6) {
            o[6] = nmoves; o[7] = tmoves; o[8] = nshows; o[9] = tshows; o[10] = twaits; o[11] = nlate;
        }
        if (nw > 12) {                  /* D61: a card's pointer: shows, their ticks from the kernel's record, the most */
            o[12] = nptr; o[13] = tptr; o[14] = mptr;
        }
#ifdef ZENITH
        if (nw > 15) {                  /* D70 29: pixels pushed onto the card, the rectangles they came in */
            o[15] = npush; o[16] = npushr;
        }
#endif
#ifdef ZT_PROFILE                       /* (make UDIAG=-DZT_PROFILE: where a Zenith change's time goes, E-clock ticks) */
        if (a[1] & 1) {
#ifdef ZENITH
            extern unsigned dp_nvisit, dp_nover;
#else
            static unsigned dp_nvisit, dp_nover;
#endif
            dprintf(1, "displayd: prof show %u ovl %u paint %u frame %u requests %u blends %u of %u pushed %u hook %u "
                    "bands %u draw %u\n", prof[0], prof[1], prof[2], prof[3], prof[4], dp_nover, dp_nvisit, prof[5],
                    prof[6], prof[7], prof[8]);
            dprintf(1, "displayd: prof orders fill %u text %u copy %u image %u rfill %u rtext %u rimage %u nine %u\n",
                    oprof[O_FILL], oprof[O_TEXT], oprof[O_COPY], oprof[O_IMAGE], oprof[O_RFILL], oprof[O_RTEXT],
                    oprof[O_RIMAGE], oprof[O_NINE]);
            memset(oprof, 0, sizeof oprof);
#ifdef ZENITH
            extern u32 pput[6];
            dprintf(1, "displayd: prof put columns %u aside %u asideput %u asidepx %u straight %u straightpx %u\n", pput[0], pput[1], pput[2], pput[3], pput[4], pput[5]);
            memset(pput, 0, sizeof pput);
#endif
            dprintf(1, "displayd: prof text runs %u: glyphs looked up %u, boxes filled %u, ink %u; O_RTEXT %u in %u "
                    "calls\n", tprofx[3], tprofx[0], tprofx[1], tprofx[2], tprofx[4], tprofx[5]);
            memset(tprofx, 0, sizeof tprofx);
            dp_nvisit = dp_nover = 0;
            memset(prof, 0, sizeof prof);
        }
#endif
        if (a[1] & 1)
            nblits = npix = nglyphs = ndraws = npaints = ncopies = nmoves = tmoves = nshows = tshows = twaits =
                nlate = nptr = tptr = mptr = 0;
#ifdef ZENITH
        if (a[1] & 1)
            npush = npushr = 0;
#endif
        return 0;
    }
    case DPY_SCREEN:                    /* D55: a screen of its own (screen.c) */
    case DPY_SCR_SET:
    case DPY_SCR_CLOSE:
        return scr_req(m, cl);
    case DPY_JOY:                       /* D139 5: for the client in front alone, as the keys are */
        if (a[0] != 1)
            return -EINVAL;
        return shown_on && (scr_shown() ? scr_mine(cl) : focus >= 0 && wins[focus].cl == cl) ? sys_conjoy(gfd) : 0;
    case DPY_MOUSE: {                   /* D61: the same clients: the mouse's setting */
        if (peer(m, a[1] == DPYMO_GET ? PEER_WR : PEER_RD, a[0], DPYMOUSE_FIRST) < 0)
            return -EFAULT;
        struct dpymouse *u = (struct dpymouse *)a[0];
        if (a[1] == DPYMO_GET) {
            memcpy(u, &ms, DPYMOUSE_FIRST);
            u->size = DPYMOUSE_FIRST;
            u->x = (short)ptx;
            u->y = (short)pty;
            return 0;
        }
        struct dpymouse n;
        memcpy(&n, u, DPYMOUSE_FIRST);
        if (a[1] != DPYMO_SET || mouse_ok(&n) < 0)
            return -EINVAL;
        n.size = DPYMOUSE_FIRST;
        ms = n;
        mouse_image();
        mouse_apply(ptx, pty);
        return 0;
    }
    case DPY_MODE:                      /* any client of the desktop's session (a preferences program) */
        if (rtg)                        /* D43: a card's screen has the mode AmigaOS gave it; nothing changes */
            return a[1] == DPYMD_ASK ? DPYM_RTG | 4 << 8 : a[0] == DPYM_ASK || a[0] <= DPYM_RTG ? DPYM_RTG : -EINVAL;
        if (a[1] == DPYMD_ASK)          /* D62: the mode and the depth */
            return cur_mode() | scr.depth << 8;
        if (a[0] == DPYM_ASK && !a[1])
            return cur_mode();
        if ((a[0] > DPYM_SHRES_LACE && a[0] != DPYM_ASK) || a[0] == DPYM_RTG || a[1] > 8) {
            return -EINVAL;
        } else {
            int r = mode_switch(a[0] == DPYM_ASK ? cur_mode() : (int)a[0], (int)a[1]);
            return r < 0 || !a[1] ? r : r | scr.depth << 8;
        }
    case DPY_CARD: {                    /* D63: the same clients: a card's size, the Pi's changed live */
        if (a[1] > DPYC_GET || peer(m, PEER_WR, a[0], DPYCARD_FIRST) < 0)
            return a[1] > DPYC_GET ? -EINVAL : -EFAULT;
        struct dpycard *u = (struct dpycard *)a[0];
        if (u->size < DPYCARD_FIRST)
            return -EINVAL;
        if (!rtg)
            return -ENODEV;
#ifndef NO_RTG
        if (a[1] == DPYC_SET) {
            int r = drv_switch(u->w, u->h, u->bits);
            if (r < 0)
                return r;
        }
        u->flags = drv_on ? DPYCF_LIVE | DPYCF_DRIVER | (drv_pi ? DPYCF_PI : 0) : 0;
        u->ow = drv_on ? drv_ow : 0;
        u->oh = drv_on ? drv_oh : 0;
#else
        if (a[1] == DPYC_SET)
            return -ENODEV;
        u->flags = 0;
        u->ow = u->oh = 0;
#endif
        u->size = DPYCARD_FIRST;
        u->w = card.pw ? card.pw : card.w;      /* (D66: the card's picture, not the scaled desktop) */
        u->h = card.ph ? card.ph : card.h;
        u->bits = (u8)(card.bpp * 8);
        u->pad = 0;
        u->pad2 = 0;
        return 0;
    }
    case DPY_SCALE:                     /* D66: the same clients (a preferences program, zdesk at a session's start) */
        return a[1] ? -EINVAL : scale_switch(a[0]);
    case DPY_FONT_SET: {                /* the same clients: a[0] 32 bytes, the name (0: the 8 x 8), a[1] the size */
        char nm[32];
        nm[0] = 0;
        if (a[0]) {
            if (peer(m, PEER_RD, a[0], sizeof nm) < 0)
                return -EFAULT;
            memcpy(nm, (const void *)a[0], sizeof nm);
            if (nm[sizeof nm - 1] || !nm[0] || a[1] < 1 || a[1] > 255)
                return -EINVAL;
        }
        return font_switch(nm, (int)a[1]);
    }
    case DPY_SESSION:
        if (m->uid != 0 || cls[cl]->uid != 0)
            return -EPERM;
        if (sys_peer(m, PEER_CTTY, 0) != grabbed_con)
            return -EBUSY;              /* a login manager of another console: this desktop is not its */
        if (a[0] > 0xFFFF)
            return -EINVAL;
        if (session_uid != (int)a[0])
            session_forget();           /* (the last user's clipboard and drag are not the next one's) */
        session_uid = (int)a[0];
        for (int i = 0; i < NCL; i++)   /* the last session's programs leave with it (no fake greeter over dlogin's) */
            if (cls[i]->used && cls[i]->uid != 0 && cls[i]->uid != session_uid)
                drop_hup(i);
        return 0;
    case DPY_WIN_INFO: {
        if (!(w = mine(cl, a[0])))
            return -ENOENT;
        struct dpyinfo *d = (struct dpyinfo *)a[1];
        if (peer(m, PEER_WR, a[1], DPYINFO_FIRST) < 0 || d->size < DPYINFO_FIRST)
            return -EFAULT;
        struct rect in;
        win_inside(w, &in);
        d->x = w->fx; d->y = w->fy; d->w = w->iw; d->h = w->ih; d->ix = in.x0; d->iy = in.y0;
        d->state = (u16)(w->state | ((int)(w - wins) == focus ? WST_FOCUS : 0));
        d->kind = w->kind;
        d->pid = cls[w->cl]->pid;
        memcpy(d->title, w->title, DPY_TITLE);
        return 0;
    }
    case DPY_WM_HELLO:
        if (wm_cl >= 0 && wm_cl != cl && cl_live(cls[wm_cl]))
            return -EBUSY;
        if (m->uid != session_uid && m->uid != 0)
            return -EPERM;
        if (wm_cl >= 0 && wm_cl != cl)  /* the last one's program ended less than a second ago (the main loop's look
                                         * once a second has not dropped it yet): login started the session again */
            drop(wm_cl);
        wm_cl = cl;
        for (int k = 0; k < norder; k++) {      /* the windows there already are the new manager's */
            struct win *x = &wins[order[k]];
            if (x->id && x->cl != cl)
                ev_wm(EV_WM_NEW, x->id, 0, x->kind | ((x->state & WST_SHOWN) ? 0x100 : 0) | (x->flags & WF_PART ? 0x800 : 0), x->fx, x->fy, x->iw, x->ih);
        }
        return 0;
    }
    if (cl != wm_cl)
        return m->type >= DPY_WM_HELLO ? -EPERM : -ENOSYS;
    if (m->type == DPY_WM_MOUSE) {      /* D38's acceleration (an older zdesk): into D61's setting */
        if ((a[0] & 0x80) || a[0] - 0x100 > 0x7FF)
            return -EINVAL;
        ms.thresh = (u8)a[0];
        ms.mult = (u16)((a[0] >> 8) * 100);
        mouse_apply(-1, -1);
        return 0;
    }
    if (m->type == DPY_WM_BYE) {
        wm_gone();
        return 0;
    }
    int s = (w = win_get((int)a[0])) ? (int)(w - wins) : -1;
    switch (m->type) {
    case DPY_WM_STYLE: {
        struct dpystyle *d = (struct dpystyle *)a[0];
        if (peer(m, PEER_RD, a[0], DPYSTYLE_FIRST) < 0 || d->size < DPYSTYLE_FIRST)
            return -EFAULT;
        struct dpystyle st = *d;
        st.size = sizeof st;
        if (st.title > st.top || st.left > 64 || st.right > 64 || st.top > 64 || st.bottom > 64 || st.shadow > 8)
            return -EINVAL;
#ifdef ZENITH
        if (st2on && rtg && DEEP_BM(&scr)) {
            /* D70 stage 6: the frames are DPY_WM_STYLE2's, so this changes the classic pens' colours only; drawing
             * every window again waits for the DPY_WM_STYLE2 a theme's publisher sends next (which draws them all),
             * half a second to a second later (docs/d70-zenith.md 22: a theme switch drew everything three times) */
            style = st;
            deep_pens(style.palette, ptrcol);   /* (set_palette's deep part, without its push of the whole screen) */
            cw(&copl[0][cop_col + 1], style.palette[0] & 0xFFF);
            cw_flush();
            fb_pens(&card, style.palette, 16, ptrcol);
            fb_strip(&card);
            restyle_at = (sys_ticks() + 50) | 1;
            return 0;
        }
#endif
        win_style(&st);
        set_palette();
        return 0;
    }
    case DPY_WM_GRAB: {
        u32 n = a[1] > DPY_MAXGRAB ? DPY_MAXGRAB : a[1];
        if (n && peer(m, PEER_RD, a[0], n * sizeof(struct dpykey)) < 0)
            return -EFAULT;
        memcpy(grabs, (const void *)a[0], n * sizeof(struct dpykey));
        ngrabs = (int)n;
        if (holding)
            hold_release();             /* the manager answered: the keys held since go through its new grabs */
        return 0;
    }
    }
    if (s < 0)
        return m->type == DPY_WM_FOCUS && !a[0] ? (win_focus(-1), 0) : -ENOENT;
    switch (m->type) {
    case DPY_WM_PLACE: {
        int near = a[3] & DPYPL_NEAR;       /* (win_place takes a step's start) */
        win_place(s, (s16)(a[1] >> 16), (s16)(a[1] & 0xFFFF), (int)(a[2] >> 16) + (near ? wins[s].stepw / 2 : 0),
                  (int)(a[2] & 0xFFFF) + (near ? wins[s].steph / 2 : 0));
    }
        return 0;
    case DPY_WM_STACK:                  /* (D122: a[1] 2, a depth gadget: back if in front, else to the front) */
        win_stack(s, a[1] == 2 ? win_front(s) : a[1] != 0);
        return 0;
    case DPY_WM_FOCUS:
        win_focus(s);
        return 0;
    case DPY_WM_SHOW:
        wins[s].placed = 1;
        win_show(s, 1, 0);
        return 0;
    case DPY_WM_HIDE:
        win_show(s, 0, (int)a[1]);
        return 0;
    case DPY_WM_DRAG:
#ifdef ZENITH
        if (dnd.on)
            return -EBUSY;
#endif
        if (dragging || fpress.win != wins[s].id)
            return -EINVAL;             /* a drag runs, or no press on this window's frame to follow */
        win_drag(s, (int)a[1], fpress.x, fpress.y);
        if (fpress.up)                  /* let go already: the whole drag at once */
            win_drag_event(fpress.ux, fpress.uy, 1);
        else if (ptx != fpress.x || pty != fpress.y)
            win_drag_event(ptx, pty, 0);
        fpress.win = 0;
        return 0;
    case DPY_WM_CLOSE:
        ev_win(s, EV_CLOSE, 0, 0, 0, 0, 0, 0);
        return 0;
    case DPY_WM_MENUGET: {
        u32 n = wins[s].nmenu < a[2] ? wins[s].nmenu : a[2];
        if (n && peer(m, PEER_WR, a[1], n) < 0)
            return -EFAULT;
        if (n)
            memcpy((void *)a[1], wins[s].menu, n);
        return (int)n;
    }
#ifdef ZENITH
    case DPY_WM_MENUROW:
        if (a[1] && ((a[1] & 1) || peer(m, PEER_WR, a[1], sizeof(struct dpymenurow)) < 0))
            return -EFAULT;
        return win_menurow(s, (struct dpymenurow *)a[1], a[2] > DPY_MENUROW_N ? 0 : (int)a[2]);
#endif
    case DPY_WM_MENUPICK:
        if (a[1] > 255 || a[2] > 0xFFFF)
            return -EINVAL;
        if (a[1] == 255 && a[2] >= MENUPICK_VERIFY && wins[s].kind != WK_GUEST)
            return 0;                   /* (D57 (d): the null pick and the verify only for guests) */
        ev_win(s, EV_MENU, (int)a[1], (int)a[2], 0, 0, 0, 0);
        return 0;
    case DPY_WM_PGRAB:
#ifdef ZENITH
        if (dnd.on)
            return -EBUSY;              /* (D70 stage 9: a drag has the pointer) */
#endif
        if (!btns || wins[s].cl != cl)
            return -EINVAL;
        if (grab_w >= 0 && grab_w != s) {       /* the window the button went to sees it let go */
            struct dpyev v;
            memset(&v, 0, sizeof v);
            v.type = EV_BUTTON;
            v.win = wins[grab_w].id;
            for (int i = 0; i < 3; i++)
                if (btns & bit[i]) {
                    v.code = (u8)((i + 1) | 0x80);
                    ev_to(wins[grab_w].cl, &v);
                }
            grab_w = -1;
        }
        pgrab_w = s;
        pgrab_id = wins[s].id;
        return 0;
    case DPY_WM_KILL: {
        int id = wins[s].id;
        win_close(s);
        ev_wm(EV_WM_GONE, id, 0, 0, 0, 0, 0, 0);
        return 0;
    }
    }
    return -ENOSYS;
}

u32 pass_ticks;
int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-persist"))
            persist = 1;
    port = sys_port_create(DPY_PORTNAME);
    if (port < 0) {
        dprintf(2, "displayd: the port %s: %s\n", DPY_PORTNAME, zwhy("busy"));
        return 1;
    }
    /* the windows' tables (dpyd.h NWIN): 64 windows where more than 12 MB of fast RAM are free now, else 32 */
    u32 mi0[4] = { 0, 0, 0, 0 };
    sys_meminfo(mi0);
    if (win_tables(mi0[1] > (12u << 20) ? NWIN_MAX : 32) < 0) {
        dprintf(2, "displayd: no memory for the windows' tables\n");
        return 1;
    }
    int had = 0;
    u32 alive_at = sys_ticks();
    for (;;) {
        struct pollfd p[2] = { { port, POLLPORT | POLLIN, 0 }, { gfd, POLLIN, 0 } };
        blit_flush();                   /* (D69: nothing of the last pass left unsent while we sleep) */
#ifndef NO_SCREEN
#ifdef ZENITH
        sys_evwait(p, gfd >= 0 ? 2 : 1, scr_owing() || hold_on || holding ? 2 : 50);  /* (stage 7: a held show's end) */
#else
        sys_evwait(p, gfd >= 0 ? 2 : 1, scr_owing() || holding ? 2 : 50);    /* (D69 17: a front buffer's colours by then) */
#endif
#else
        sys_evwait(p, gfd >= 0 ? 2 : 1, holding ? 2 : 50);
#endif
        if (gfd >= 0)
            kernel_events();
        if (rtg)
            ptr_show(0);                /* D61: a card's pointer on the glass before the requests are served */
        struct umsg *m;
        u32 kt = sys_ticks();
        pass_ticks = kt;                /* (D69 17: the pass's tick, for the screens' colour debts) */
        while ((m = sys_recv(port, 0)) && (int)m != -1) {
            int bye = m->type == DPY_BYE, r = req(m);
            sys_reply(m, r);
            if (bye && !persist && !has_clients())
                break;                  /* the last one left: a call behind it is the next server's, which takes the
                                         * screen anew (dlogin's goodbye and zdesk's hello, D65 12.1) */
            if (rtg && gfd >= 0 && sys_ticks() != kt) {     /* a long pass: the mouse looked at once a tick */
                kt = sys_ticks();
                kernel_events();
                ptr_show(0);
            }
        }
        if (holding && (s32)(sys_ticks() - hold_until) >= 0)
            hold_release();             /* the manager never answered (asked after its requests: a slow pass of ours is
                                         * not its silence): the keys go their way */
#ifndef NO_SCREEN
        scr_owe_due();
#endif
#ifdef ZENITH
        if (restyle_at && (int)(sys_ticks() - restyle_at) >= 0 && !dragging) {
            restyle_at = 0;             /* no DPY_WM_STYLE2 came: the classic pens' new colours drawn everywhere */
            if (grabbed)
                win_screen();
        }
#endif
        /* a whole drag (D38 6.3): one move a pass, to where the mouse is by then; what changed shown at once, timed
         * to the beam - unless a program still has to draw a part the move uncovered (then the next pass) */
#ifdef ZENITH
        if (dnd.on && dnd.moved) {      /* D70 stage 9: the drop target told where the drag is, once a pass */
            dnd.moved = 0;
            dnd_follow();
        }
#endif
        if (expose_wait && (!shadowing || (u32)(sys_hrtime() - expose_t) >= 42000u))
            expose_wait = 0;
        if (!expose_wait) {
            if (drag_moved) {
                drag_moved = 0;
                if (dragging)
                    win_drag_event(ptx, pty, 0);
            }
            if (shadowing && !expose_wait) {
                if (dragging)
                    shadow_show();
                else
                    shadow_end();
            }
        }
        if ((u32)(sys_ticks() - alive_at) >= 100) {     /* once a second: a client that ended without DPY_BYE */
            alive_at = sys_ticks();
            for (int i = 0; i < NCL; i++)
                if (cls[i]->used && !cl_live(cls[i]))
                    drop(i);
        }
        for (int i = 0; i < NCL; i++) {
            flush(i);
            if (cls[i]->used && cls[i]->dead)
                drop_hup(i);            /* (its ring could not be written: if it still runs, it is told) */
        }
#ifdef ZENITH
        if (rtg && held()) {
            if (pend)
                ptr_show(0);            /* (a held show: the pointer still moves, alone) */
        } else if (rtg && !(shadowing && expose_wait)) {
#else
        if (rtg && !(shadowing && expose_wait)) {
#endif
            if (pend)
                ptr_show(1);            /* (the same show, counted for the pointer) */
            else
                fb_show();              /* D43: what changed this pass onto the card */
        }
        if (has_clients())
            had = 1;
        else if ((had || grabbed) && !persist)     /* (grabbed: it came and left within one pass) */
            break;
    }
    blit_idle();
    hvs_show(0);
#ifndef NO_RTG                          /* (the demo floppy's server has no card, and no test_record: it did not build) */
    if (test_card) {
        test_card->magic = 0;           /* its memory goes with us: no later server may take it */
        test_record(test_card);         /* (the kernel's record too) */
    }
#endif
    if (gfd >= 0)
        sys_close(gfd);                 /* the console is text again */
    return 0;
}
