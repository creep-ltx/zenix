/* SPDX-License-Identifier: GPL-2.0-only */
/* displayd's own declarations (DESIGN D38 section 3-6, docs/d38-desktop.md): the screen and its bitmaps (draw.c),
 * fonts (font.c), windows, their regions, kept copies and frames (win.c), clients, the protocol and the input
 * (displayd.c). */
#pragma once
#ifndef ZENITH
#undef ZT_PROFILE                       /* (the profile is displayd-zenith's alone) */
#endif
#include "libz.h"
#include "../proto.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef short s16;
typedef int s32;

/* ---- bitmaps: interleaved planes (a line holds plane 0's bytes, then plane 1's ...), as the console's ---- */
struct bm {
    u8 *p;                      /* chip RAM */
    u16 w, h;                   /* pixels */
    u16 bpr;                    /* bytes a plane's line: (w + 15) / 16 * 2 */
    u16 depth;
    u32 stride;                 /* bytes a line: bpr * depth */
    u8 kept;                    /* a kept copy: counted in chip_used */
    u8 lead;                    /* D69: bytes allocated before p (a checked grab: the drag's playfield 1 names p - 8) */
};
struct rect { s16 x0, y0, x1, y1; };    /* x1, y1 exclusive */
#ifdef ZENITH
#define RMAX 64                 /* (D70 stage 8: rounded corners cut each window's outline into three rectangles, so
                                 * the desktop behind four windows and the panel needed more than 24 pieces: what was
                                 * dropped was never drawn, seen as unpainted strips of the wallpaper) */
#else
#define RMAX 24                 /* rectangles a region holds; more: the rest is not drawn (too little, never over
                                 * another window: the painter draws what it holds back to front) */
#endif
struct region { u16 n; u8 over; struct rect r[RMAX]; };    /* over: pieces were dropped */

extern struct bm scr;           /* the screen (on a card, D43: the pens' bitmap in fast RAM, shown by fb_show) */
#define CHUNKY 8                /* a bitmap's depth that means a byte a pixel, the pen (D43: a card's screen, its kept
                                 * copies); planar bitmaps have 1-4 planes */
#ifdef NO_RTG                   /* the demo floppy's displayd (`make demo`): its bootblock writes no card record (D43
                                 * 3), so fb.c and every card branch are left out: rtg is the constant 0 */
#define rtg 0
#define CHUNKY_BM(b) 0
static inline void fb_show(void) {}
static inline void fb_all(void) {}
static inline void fb_pointer(int x, int y) { (void)x; (void)y; }
static inline void fb_pointer_image(const u16 *a, const u16 *b) { (void)a; (void)b; }
static inline void fb_ptr_show(void) {}
#else
extern int rtg;                 /* the screen is a graphics card's (DESIGN D43, docs/d43-rtg.md) */
#define CHUNKY_BM(b) ((b)->depth == CHUNKY)     /* a byte a pixel: only on a card (its screen, its kept copies) */
void fb_show(void);             /* what was drawn on the screen since the last show onto the card, and the pointer */
void fb_all(void);              /* the whole screen to be shown again (the pens changed) */
void fb_pointer(int x, int y);  /* the pointer's place on the card (its picture's top left) */
void fb_pointer_image(const u16 *a, const u16 *b);     /* its picture: 16 rows of two planes (kept, not copied) */
void fb_ptr_show(void);         /* D61: only the pointer's old and new place onto the card, now */
extern void (*fb_band_hook)(void);      /* D61: called between fb_show's bands of 32 lines */
#endif
#ifdef ZENITH                   /* D70 (docs/d70-zenith.md 4.3): Zenith's build, a card of 15-32 bits drawn in RGB */
void fb_ptr_damage(void);       /* (D70 29) only the pointer's place to be shown again */
#define NCL_MAX 32              /* displayd.c's NCL: the font table holds a 32-bit mask of clients */
#define TF_PERCL 12             /* fonts of the table one client may hold (D94: a browser holds the kit's 6 and up
                                 * to 6 sizes of a page's; with 8 the third failed and fell back to the kit's text) */
struct dpmix;                   /* deep.h's (draw.c, font.c and displayd.c include it; win.c has a dpx of its own) */
#define DEEP 32                 /* a bitmap's depth that means 4 bytes a pixel, 0x00RRGGBB (deep.h): the deep screen,
                                 * its kept copies, IMG_ARGB images (premultiplied) */
#define DEEP_BM(b) ((b)->depth == DEEP)
#define DPM(b) (&(struct dpmap){ (unsigned *)(b)->p, (b)->stride / 4 })    /* a deep bitmap as deep.c's */
extern unsigned pen_rgb[16];         /* the 16 pens' colours on the deep screen (the palette's) */
extern int deep_next;           /* (displayd.c) the next screen made on a card is deep */
void deep_pens(const u16 *pal, const u16 ptrcol[3]);   /* the pens' and the pointer's colours */
void bm_rfill(struct bm *b, const struct rect *r, u32 argb);   /* O_RFILL: A 255 a fill, 0 nothing, else blended */
/* an image (IMG_ARGB: blended; planar: its pens, the mask kept) at a global opacity */
void bm_rimage(const struct bm *img, const u8 *mask, int sx, int sy, struct bm *d, const struct rect *dr, int alpha);
void pix_damage(const struct rect *r);  /* D78 12.5: the screen changed there (win.c: the kept picture forgotten) */
extern int pix_direct;           /* D78 12.5: DPY_PIXELS may write the card in the same pass (draw.c's deep_direct) */
void bm_chunky8(struct bm *d, const struct rect *dr, const u8 *src, u32 bpr, int ox, int oy, int scale, const u32 *pal);
/* a run's 1-bit mask (bm_mask's layout) in RGB; bg DP_NOBG: only the set bits */
void bm_rmask(struct bm *b, int bx0, int y0, int rows, const u8 *mask, int ms, int x0, int x1, u32 fg, u32 bg);
/* smooth text's coverage (deep.h dp_cov's layout) at (x, y), the part inside c */
void bm_cov(struct bm *b, int x, int y, const u8 *cov, int cs, const struct rect *c, struct dpmix *m, u32 fg, u32 bg);
/* D107: a turned glyph's coverage (deep.h dp_covturn), the part inside c */
void bm_covturn(struct bm *b, const u8 *cov, int cs, int w, int h, int ox, int oy, int gx, int gy, int cs14, int sn14,
                const struct rect *c, struct dpmix *m, u32 fg);
/* D70 stage 12: a row of text's n glyphs from their ready runs (deep.h dp_spanrun), h rows from y, inside c */
struct dpglyph;
void bm_spans(struct bm *b, int y, int h, const struct dpglyph *g, int n, const struct rect *c, struct dpmix *m);
/* font.c: the font table (DPY_FONT with DPYFN_LOAD), ids 2 .. 2 + NTF - 1, and text in RGB (O_RTEXT, DPY_TEXTW) */
int font_tload(const char *name, int size, int smooth, int cl);   /* -> the id, or -ENOENT, -ENOSPC, -ENOMEM, -EINVAL */
int font_tfree(int f, int cl);          /* -> 0, or -EINVAL: not one cl holds */
void font_tdrop(int cl);                /* every font cl holds (its end) */
int font_tfree_n(void);                 /* entries free */
int font_rok(int f);                    /* the font O_RTEXT's word asks for: 0, 1 (when loaded) or a table id in use */
int font_rh(int f);
int font_rw(int f, const u8 *s, u32 n);
int font_rwa(int f, const u8 *s, u32 n, int attr);   /* (D107) O_RTEXT's box width for attr (TA_FRAC: exact) */
void font_rbox(int f, int x, int y, int tw, int attr, struct rect *r);    /* (D107) where O_RTEXT may draw */
int font_frac(int f, u8 *out);          /* (D107) DPY_FONT_FRAC's 256 bytes -> 0, -EINVAL */
int font_tinfo(int f, struct dpyfont *o);   /* a table id's metrics -> 0, -EINVAL */
/* n bytes at (x, y), their width tw (font_rw's), fg on bg (O_RTEXT's rules), clipped to clip */
void font_rrun(struct bm *b, int x, int y, int f, const u8 *s, u32 n, int tw, u32 fg, u32 bg, int attr,
               const struct rect *clip);
int font_tcount(void);                  /* the table's entries */
int font_rsmooth(int f);                /* f is a smooth font of the table */
void font_gamma(int tenths);            /* smooth text's gamma from now on (DPY_WM_STYLE2's; 0 the default) */
u32 font_rfit(int f, const u8 *s, u32 n, int maxw, int *w);    /* whole characters within maxw, *w their width */
#else
#define DEEP_BM(b) 0
#endif
struct fbcard;
extern struct fbcard card;      /* that card (fb.h) */
void clear_damage(void);        /* (D63) the damage list emptied */
extern int use_blit;            /* the blitter is ours (the console is shown): else the CPU draws */
extern int aga;
extern int lace;               /* the screen is interlaced (D38 "Screen modes"): line y on frame line y / 2 */
extern int frame_l;            /* a frame's lines: 312 PAL, 262 NTSC */
extern u32 chip_used, chip_budget;      /* the kept copies' chip RAM (D38 6.2: 256 KB, then simple refresh) */
extern u32 nblits, npix, nglyphs, ncopies;  /* DPY_STAT's counters (draw.c) */
extern u32 ndraws, npaints;             /* DPY_DRAW batches (displayd.c), damage painted (win.c) */
#ifdef ZENITH
extern u32 npush, npushr;               /* (D70 29) DPY_STAT a[1] bit 3: pixels and rectangles pushed onto the card */
#endif
extern u32 nmoves, tmoves;              /* DPY_STAT's drag counters: a whole window's moves, their E-clock ticks (win.c) */
extern u32 nshows, tshows, twaits, nlate;   /* shows onto the screen on view, their ticks, the ticks waited for the
                                         * beam, shows that missed the beam's rule (draw.c) */

/* draw.c */
void blit_idle(void);           /* the blitter's last blit ended (before letting go of it) */
void fill_measure(void);        /* once, the blitter ours: is the CPU or the blitter faster at filling? */
void blit_c2p4(struct bm *x, struct bm *y);   /* D114: the blitter's merge passes of a 4-plane c2p */
void blit_flush(void);          /* D69: the blits gathered for the kernel sent (not waited for): before sleeping */
void bm_fill(struct bm *b, const struct rect *r, int pen);
void bm_xor(struct bm *b, const struct rect *r, int pen);            /* invert the pen's planes */
void bm_copy(struct bm *s, int sx, int sy, struct bm *d, const struct rect *dr);   /* dr's size from (sx, sy) */
void bm_text(struct bm *b, int x, int y, const u8 *glyph, int fg, int bg, int attr, const struct rect *clip);
void bm_mask(struct bm *b, int bx0, int y0, int rows, const u8 *mask, int ms, int x0, int x1, int fg, int bg);
void bm_image(const struct bm *img, const u8 *mask, int sx, int sy, struct bm *d, const struct rect *dr);
int bm_alloc(struct bm *b, int w, int h, int depth);
int bm_alloc_nz(struct bm *b, int w, int h, int depth);   /* not cleared: every pixel is copied in at once */
extern int shadowing;           /* a whole window's drag: scr is a drawn screen, shown once a pass (D38 6.3) */
int shadow_begin(void);         /* 1: drawing goes to the drawn screen from now on; 0: no chip RAM for it */
void shadow_show(void);         /* what changed onto the screen on view, timed to the beam */
void shadow_end(void);
int dpy_beam(void);             /* the display line the beam is on (0 the screen's first) */          /* shown, freed: drawing on the screen on view again */   /* chip RAM, 0 or -ENOMEM; a kept copy (b->kept) counted */
void bm_free(struct bm *b);

/* rectangles and regions */
int r_and(struct rect *o, const struct rect *a, const struct rect *b);  /* 1: not empty */
void rg_set(struct region *g, const struct rect *r);
void rg_sub(struct region *g, const struct rect *r);
void rg_and(struct region *g, const struct rect *r);
void rg_add(struct region *g, const struct rect *r);

/* font.c: font 0 the 8 x 8 (the terminals' cells), font 1 (DPYF_UI) the desktop's, an AmigaOS bitmap font when one
 * is set (/etc/zdesk/screen's "font NAME SIZE"), else the 8 x 8 too */
void font_init(const u8 *topaz);        /* the kernel's Topaz (CON_GRAB), then /usr/share/consolefonts/zenix-8x8.zcf */
const u8 *font_glyph(u32 cp);           /* 8 bytes */
int font_ui_load(const char *name, int size);   /* 0, or -errno (said on standard error: the font in use stays) */
void font_ui_drop(void);                /* the desktop's font the 8 x 8 again */
int font_id(int f);                     /* the font O_TEXT's word asks for: 1 the desktop's if it is loaded, else 0 */
int font_h(int f);                      /* its lines */
int font_w(int f, const u8 *s, u32 n);  /* n bytes of UTF-8: their width in pixels */
u32 font_fit(int f, const u8 *s, u32 n, int maxw, int *w);  /* the bytes of whole characters within maxw, *w theirs */
void font_run(struct bm *b, int x, int y, int f, const u8 *s, u32 n, int fg, int bg, int attr, const struct rect *clip);
void font_info(int f, struct dpyfont *o);       /* DPY_FONT_INFO's answer */
u32 next_cp(const u8 *s, u32 n, u32 *i);        /* the next code point of n bytes of UTF-8 */
/* cell7.c: the terminal windows' 7 x 7 cells (DPYF_CELL), the consoles' font when it is one (D133) */
int cell_load(void);                    /* a terminal asks: 1 when it is (loaded), 0: the 8 x 8 */
int cell_on(void);                      /* loaded */
void cell_info(struct dpyfont *o);
void cell_run(struct bm *b, int x, int y, const u8 *s, u32 n, int fg, int bg, int attr, const struct rect *clip);

/* win.c */
/* The windows at once (audit 2026-12-24, desktop-12): 32, or 64 on a machine with more than 12 MB of fast RAM free
 * when the server starts (win_tables: the tables are made then, so a small machine pays for 32 as before and a big
 * one 88 KB more in the Zenith server, whose regions hold 64 rectangles each). NWIN is the number in use. */
#define NWIN_MAX 64
extern int nwin;
#define NWIN nwin
int win_tables(int n);          /* the windows' tables for n windows, once at the start -> 0, -ENOMEM */
struct win {
    u16 id;                     /* 0: a free slot */
    u8 kind, cl;                /* WK_*, the client's slot */
    u16 state;                  /* WST_* */
    u16 flags;
    s16 fx, fy;                 /* the frame's top left */
    u16 iw, ih;                 /* the inside */
    u16 minw, minh, maxw, maxh, stepw, steph;
    char title[DPY_TITLE];
    struct bm back;             /* the kept copy of the inside (back.p 0: none) */
    u8 simple;                  /* no copy could be kept: the program draws again (EV_EXPOSE) */
    u8 placed;                  /* the manager placed it (or the fallback did) */
    struct region vis;          /* what of the whole window (frame, shadow) is on the screen */
    struct rect clip;           /* the client's O_CLIP, inside-relative (x1 0: none) */
    char *menu;                 /* DPY_MENU's text (malloc'd), 0 none */
    s16 tabw;                    /* DS2_TAB: the tab's width its title asks for (Zenith) */
    u16 nmenu;
    u8 lifted;                  /* in playfield 2 for the chips' drag: not shown on the screen's planes */
    void *ptr;                  /* D57 21.3: a WK_GUEST window's own pointer (WS_POINTER, a struct dpyptr malloc'd), 0 none */
    char *ui;                   /* D24 parity: its program's answer to EV_UI (WS_UI's text, malloc'd), 0 none */
    u16 nui;
    u8 uiask;                   /* EV_UI sent, no WS_UI yet: only then is one taken */
    u16 ofocus;                 /* (D78) a WK_OVERLAY: the id of the window that had the keys before it (0 none) */
    u16 over;                   /* (D57 23.28) WS_OVER: the id of the window it lies on (0 none) */
};
extern struct win *wins;
extern u16 *order;              /* slots, back to front */
extern int norder;
extern struct dpystyle style;
extern int focus;               /* the slot with the keyboard, -1 none */
struct win *win_get(int id);
void win_frame_rect(const struct win *w, struct rect *r);   /* the frame (border included, shadow not) */
void win_inside(const struct win *w, struct rect *r);       /* the inside on the screen */
int win_new(int cl, const struct dpywin *d);                /* -> slot, or -errno */
void win_close(int slot);
void win_allow(struct win *w, int iw, int ih);             /* a guest asks for a size: its limits let it through */
void win_place(int slot, int x, int y, int w, int h);       /* move and/or resize */
void win_stack(int slot, int back);
void win_show(int slot, int show, int why);
void win_menu(int slot, char *t, u32 n);                    /* its menus' text from now on (malloc'd, or 0) */
int win_menurow(int slot, struct dpymenurow *r, int open);  /* DPY_WM_MENUROW -> 0, -ENOENT */
int win_menurow_other(int slot, int x);                     /* x is over another title than slot's open one */
void win_focus(int slot);
void win_title(int slot);
void win_style(const struct dpystyle *s);
void win_canvas(int s, struct bm *img, int sx, int dx, int dy, int w, int h);  /* D57: an image band at dx, dy */
/* D78: a client's 8-bit picture (w x h, rows bpr apart) at dx, dy of the inside, each pixel scale x scale */
void win_pixels(int s, const u8 *src, u32 bpr, int w, int h, int dx, int dy, int scale, const u32 *pal);
/* D113: DPY_PIXELS on a planar screen in chip RAM: each pixel's nearest pen, the planes made by the CPU in a chip
 * bitmap of the drawn size, copied into the window by the blitter (CON_BLIT with checked chips) -> 0, -ENOMEM, -E2BIG */
int win_pixels_planar(int s, const u8 *src, u32 bpr, int argb, int w, int h, const u32 *pal, int dx, int dy, int dw,
                      int dh, int cx, int cy, int cw, int ch);
/* D113, D137: DPY_PIXELS' PIXF_ARGB32 (a canvas frame) and the card formats: w x h pixels, rows bpr bytes apart, stretched to
 * dw x dh at dx, dy of the inside, only inside cx, cy, cw x ch of it (cw 0: everywhere) */
void win_pixels32(int s, const void *src, u32 bpr, int fmt, const u32 *pal, int w, int h, int dx, int dy, int dw, int dh, int cx, int cy,
                  int cw, int ch);
void win_draw(int slot, const u16 *o, u32 nwords, u32 *bad);    /* a DRAW batch */
int win_at(int x, int y, int *part);   /* the window under a point (front first) and the part (0 inside, FP_*) */
void win_redraw_all(void);
void win_screen(void);         /* a new screen (DPY_MODE): windows kept on it, all drawn again */
void win_drag(int slot, int mode, int px, int py);          /* follows the pointer until the button is let go */
void win_drag_event(int x, int y, int up);                  /* the pointer while a drag runs (displayd.c) */
extern int dragging;            /* a drag is under way: the slot + 1 */
void drag_hide(void);           /* the outline off while other drawing is done */
void drag_show(void);
#ifdef ZENITH
/* D70 stage 4 (docs/d70-zenith.md 4.6): frames from pictures (DPY_WM_STYLE2) and their overlay band: the shadow and the
 * see-through corners are never drawn into scr; the push blends them, back to front, where they are not covered */
extern struct dpystyle2 st2;            /* in effect while st2on */
extern int st2on;
struct ovl {                            /* a window's overlay band (win.c, calc_vis): what of it shows */
    u16 slot;
    struct rect fr, sh;                 /* its frame and its shadow's rectangle */
    struct region rg;                   /* the band (sh minus the frame's opaque part) minus every higher window's */
};
extern struct ovl *ovls;                 /* back to front */
extern int novl;
void win_style2(const struct dpystyle2 *s);     /* 0: DPY_WM_STYLE's frames again; all drawn again */
void win_gadget(int slot, int g, int st);       /* gadget g (0-7: D122 iconify, depth, front, back, size) of slot shown in state st (0, 1 hover, 2 pressed);
                                                 * slot -1: none */
int win_gadget_at(int slot, int x, int y);
int win_gadgets_ui(int slot, char *t, int cap);     /* (D70 29) RM_GADGETS' lines */
void hover_again(void);
#ifdef ZT_PROFILE
extern u32 prof[9];                     /* E-clock ticks: shows, overlays blended, paints, frames, requests
                                         * (displayd.c's DPY_STAT); then the card's pixels pushed, the band hook's
                                         * ticks, the bands, drawing orders' ticks */
extern u32 oprof[16];                   /* (ZT_PROFILE) E-clock ticks by drawing order */
#endif                 /* displayd.c: EV_ENTER and the gadgets for the pointer where it is (a change) */      /* the gadget (0-2) of slot under (x, y) on the screen, or -1 */
void deep_read(const struct rect *r, unsigned *out);   /* draw.c (D24 parity): r of the deep screen as shown, the
                                         * overlays blended in, into out (r's width a row) */
void fb_damage(const struct rect *r);   /* draw.c: r shown again at the pass's end (an overlay changed) */
void fb_pointer_argb(const unsigned *img, int w, int h);   /* draw.c: the pointer's ARGB picture (0: the planes') */
/* displayd.c: an image a client may draw: its own or a named one; *stale: an id once named whose image went (drawn
 * as nothing) */
const u8 *dpy_image_draw(int id, int cl, struct bm **img, int *stale);
void bm_argb(struct bm *d, const struct rect *dr, const u32 *src, u32 stride, int w, int h, const struct rect *dst);
void bm_rgb(struct bm *d, const struct rect *dr, const void *src, u32 bpr, int fmt, const u32 *pal, int w, int h,
            const struct rect *dst);    /* D137: PIXF_RGB32, PIXF_RGB16, PIXF_LUT8, the same */
                                        /* D113: draw.c, a client's premultiplied w x h stretched onto dst, inside dr */
void bm_nine(struct bm *d, const struct bm *img, int l, int t, int r, int b, const struct rect *dst,
             const struct rect *clip, int alpha, int mode);    /* draw.c: dp_nine2 on a bitmap (deep.h's DPN_*) */
#endif

/* displayd.c */
void ev_to(int cl, struct dpyev *e);                        /* an event for a client (queued, posted later) */
int win_front(int s);
void ev_win(int slot, int type, int code, int arg, int x, int y, int w, int h);
void ev_wm(int type, int win, int code, int arg, int x, int y, int w, int h);
extern int wm_cl;               /* the window manager's client slot, -1 none */
const u8 *dpy_image(int id, int cl, struct bm **img);         /* an image (cl's, or any: -1) and its mask (0: none) */
void kick(void);                /* drain the kernel's ring now (a drag's loop) */
extern int drag_moved;
/* displayd.c: the chips' drag (D38 "Dragging with the chips"): a window's bitmap b in playfield 2 (AGA) */
int hw_ok(void);                /* AGA, 4 planes, the blitter ours */
void hw_show(const struct bm *b, const u8 *zero, int x, int y, int pen);  /* at (x, y), from the next frame; pen: pen 0's
                                 * stand-in in b (-1 none) */
void hw_off(void);              /* playfield 2 off, in effect on return */
void hw_wait(void);             /* the last change in effect */          /* the pointer moved during a drag: one move a pass of the main loop */

/* displayd.c, for D55's screens (screen.c, docs/d55-screens.md) */
extern int gfd;                 /* the grab's descriptor (CON_HOLD) */
extern int base_w, base_h;      /* the console's size: a field's lines */
extern u16 *copl[2];            /* the fixed parts (a screen's list names them in COP1LC) */
extern u16 *scr_tramp;          /* 4 screens x 2 buffers x 2 fields x TRAMPW words, in the jump word's 64 KB */
/* DESIGN D69 (docs/d69-checked-chips.md 6): with full memory protection the Copper lists live in the kernel's arenas,
 * which displayd cannot write: it writes a shadow of each (SH) and hands what changed to the kernel (cw_flush, which
 * waits for the next frame's start); without protection SH is the list itself and cw_flush nothing */
extern int chk_chips;           /* draw.c: the kernel's checked grab (blits, the beam, the Copper through it) */
extern volatile u32 blit_busy;   /* draw.c: D139 3 */
extern u32 cop1[2];             /* COP1LC's two values: copl[0], copl[1], or the kernel's stubs */
extern int cop_wline;           /* the stubs' WAIT line (0 without): the server's lists run from it */
extern int trampw;              /* a trampoline's words: 6, or 8 (a jump pair at a multiple of 8, its NOOP after) */
u16 *SH(u16 *p);                /* where displayd writes the list word at p */
void cdirty(u16 *p, u32 words); /* the list words from p were written (through SH) */
void cw(u16 *p, u16 v);         /* one list word */
void cw_flush(void);            /* what changed into the kernel's arenas */
u16 *cop_new(u32 bytes);        /* list memory: chip RAM of displayd's (no protection) or an arena; 0 if none */
void cop_free(u16 *p);
extern u8 *scr_zero;            /* 96 zero bytes, 8-aligned, chip RAM */
void ptr_update(void);          /* displayd.c (D57 21.3): the pointer's picture for the screen or window in front */
struct dpyptr;
int ptr_read(struct umsg *m, u32 addr, struct dpyptr *out);
const struct dpyptr *scr_ptr(void);     /* screen.c: the front screen's own pointer, or 0 */
extern u16 *ptr_spr;               /* the pointer's sprite (chip RAM; a screen with DPYSF_POINTER shows it) */
void cop_show(const u16 *t0, const u16 *t1);    /* the jump words at these trampolines (0: the desktop's lists) */
void cop_settle(void);          /* until the Copper runs only what the last flip named */
int cop_pending(u32 t);         /* 1: what the last flip named is not on view for t E-clock ticks more */
int dpy_peer(struct umsg *m, int op, u32 addr, u32 len);
void input_reset(void);
/* screen.c (not in the demo floppies' displayd, -DNO_SCREEN: no program there opens a screen of its own) */
#ifdef NO_SCREEN
static inline int scr_req(struct umsg *m, int cl) { (void)m; (void)cl; return -ENOSYS; }
static inline void scr_drop(int cl) { (void)cl; }
static inline void scr_gone(u32 base) { (void)base; }
static inline int scr_shown(void) { return 0; }
static inline int scr_mine(int cl) { (void)cl; return 0; }
static inline void scr_back(void) { }
static inline void scr_focus(int in) { (void)in; }
static inline int scr_key(const struct ugevent *e) { (void)e; return 0; }
static inline int scr_pointer(const struct ugevent *e, u16 old, u16 now, int moved)
{
    (void)e; (void)old; (void)now; (void)moved;
    return 0;
}
#else
int scr_req(struct umsg *m, int cl);    /* DPY_SCREEN, DPY_SCR_SET, DPY_SCR_CLOSE */
void scr_drop(int cl);
void scr_gone(u32 base);        /* GEV_GONE */
int scr_shown(void);            /* a screen is in front */
int scr_mine(int cl);           /* ... this client's */
void scr_back(void);            /* the desktop in front */
int glass_can(void);            /* D139 13 (displayd.c): the monitor can show the chipset's picture beside a card's desktop */
void glass(int chip);           /* ... shows it (1), or the desktop's again (0); the pointer in that picture's units */
int scr_owing(void);            /* D69 17: a screen's front buffer owes colours (the main loop wakes within 2 ticks) */
void scr_owe_due(void);         /* ... paid when due */
extern u32 pass_ticks;          /* the main loop's pass began at this tick (sys_ticks) */
void scr_focus(int in);         /* the console shown again (1), switched away (0) */
int scr_key(const struct ugevent *e);   /* 1: taken (Left Amiga+N, a screen in front) */
int scr_pointer(const struct ugevent *e, u16 old, u16 now, int moved);
#endif
