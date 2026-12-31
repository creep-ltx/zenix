/* SPDX-License-Identifier: GPL-2.0-only */
/* displayd's screens of their own (DESIGN D55, docs/d55-screens.md): a client's own mode, palette and planes (its
 * chip RAM, held by the kernel while shown: CON_HOLD), and a Copper list of Zenix's own instructions that is checked
 * here and translated into Copper words in displayd's chip RAM. Shown by pointing the changing part's jump word at a
 * screen buffer's trampoline (cop_show): still one word. Two buffers a screen; colours change in place (a colour word
 * can do no harm), pointers and the list's shape only by a flip after cop_settle. */
#include "dpyd.h"
#include "../../kernel/chipsproto.h"        /* D69: COPA_POKE (a screen's colours) */

#ifndef DIW_V
#define DIW_V 0x2C
#endif
#ifndef F3L_DDFSTOP
#define F3L_DDFSTOP 0xB0                /* lores at the 64-bit fetch (section 7: the screen test measures it) */
#endif
#define NSCR 4
#define SCR_BUDGET (160u << 10)         /* the lists' chip RAM, all screens */
#define PERLINE 14                      /* moves the Copper is sure to make in a line, any mode (section 5) */
#define VBLINE 40                       /* ... in a line of the vertical blank */
#define MAXMOVES (4096 - 64 - 3)        /* the kernel's contract less displayd's fixed part and a trampoline */

struct ptr { u16 at; u16 pad; s32 rel0, rel1; };       /* a pointer's high word in the list; its offsets from off */
struct scrn {
    int used, cl, slot;
    u16 w, h, depth, flags, bpr, ncop, ncol, npal, fetch, slace, hires;
    s16 mod0;                           /* the default modulo: bpr - fetch */
    u32 planes, bytes, pstride, off;
    s32 lo, hi;                         /* the whole list's fetch, relative to off: [lo, hi) */
    u32 pal[256];
    struct dpycop *list, *spare;        /* the instructions, nlist of them; a new list is checked in spare */
    int nlist;
    u16 *buf[2][2];                     /* [buffer][field]: the lists (chip RAM) */
    u32 room;                           /* each list's words */
    u32 chip;                           /* their bytes, for the budget */
    u16 *arena;                         /* D69: the lists' own memory with a checked grab (the kernel's), else 0 */
    void *chipmem;                      /* the one region all of it is in (this record, the lists, the arrays): no
                                         * growth of displayd's heap, whose regions its images need too */
    u32 gen, bgen[2];                   /* the shape's version, each buffer's */
    int cur;                            /* the buffer that is complete and current (the one shown in front) */
    u16 *tramp[2][2];
    struct ptr *ptrs;                   /* depth + the CO_PLANEs */
    int nptr;
    u16 (*colat)[2];                    /* each instruction's colour words (hi, lo; 0: not a colour) */
    u16 *cidx;                          /* the CO_COLOURs' instruction indexes, in order (SS_COLOURS' fast path) */
    int ncidx;
    u32 *owed[2];                       /* D69 17 (a checked grab): the colours (bit k: CO_COLOUR cidx[k]) each buffer
                                         * still lacks: SS_COLOURS writes the back buffer at once, the front by the
                                         * next tick (owe_due) unless a flip comes first; a flip pays what the buffer
                                         * it shows still lacks before it shows it */
    u16 nowed[2];
    u32 owed_t;                         /* the tick of the front's first debt */
    u16 palat[256][2];
    u32 spr[8];                         /* D139 4 (DPYSF_SPRITES): each sprite's place in the planes' memory, ~0 none */
    u16 sprat;                          /* the first one's pointer in the list (its high word), the others 4 words on */
    struct dpyptr ptr;                  /* D57 21.3: its own pointer (SS_POINTER) when hasptr */
    u8 hasptr;
    u8 fresh;                           /* what the last flip brought (FL_*) */
};
static struct scrn *scrs[NSCR];         /* allocated while open: no memory taken for screens never opened */
static int front = -1, last = -1;       /* the screen in front; the one in front last (Left Amiga+N brings it back) */
static u32 chip_lists;
static int nofocus = 1;                 /* the console is not shown (GEV_RELEASE) */

int scr_shown(void) { return front >= 0; }
int scr_mine(int cl) { return front >= 0 && scrs[front]->cl == cl; }
const struct dpyptr *scr_ptr(void) { return front >= 0 && scrs[front]->hasptr ? &scrs[front]->ptr : 0; }

static struct scrn *of(int cl)
{
    for (int i = 0; i < NSCR; i++)
        if (scrs[i] && scrs[i]->cl == cl)
            return scrs[i];
    return 0;
}

static void tell(struct scrn *s, int type, int code, int arg, int x, int y, u16 qual, const u8 *ch)
{
    struct dpyev e;
    memset(&e, 0, sizeof e);
    e.type = (u8)type;
    e.code = (u8)code;
    e.arg = (u16)arg;
    e.qual = qual;
    e.x = (s16)x;
    e.y = (s16)y;
    if (ch)
        memcpy(e.ch, ch, 4);
    ev_to(s->cl, &e);
}

/* ---- the frame from which a change shows: count, beam, count again (section 4) ---- */
static int when(void)
{
    u32 c1, c2;
    int b;
    do {
        c1 = (u32)sys_vblank(CONV_ASK);
        b = dpy_beam() + DIW_V;
        c2 = (u32)sys_vblank(CONV_ASK);
    } while (c1 != c2);
    if ((int)c1 < 0)
        return 0;
    return (int)((c1 + (b < 16 ? 2u : 1u)) & 0x7FFFFFFFu);
}

/* ---- the chips' facts for a screen (section 7) ---- */
static int ddf_start(const struct scrn *s)
{
    int sc = s->flags & DPYSF_SCROLL;
    if (aga)
        return s->hires ? (sc ? 0x28 : 0x38) : (sc ? 0x18 : 0x38);
    return s->hires ? (sc ? 0x38 : 0x3C) : (sc ? 0x30 : 0x38);
}
static int ddf_stop(const struct scrn *s) { return aga ? (s->hires ? 0xC0 : F3L_DDFSTOP) : (s->hires ? 0xD4 : 0xD0); }
/* D139 4: the sprites whose slots the planes' early fetch leaves (sprite n's at $14 + 4n) */
static int sprites(const struct scrn *s)
{
    int n = (ddf_start(s) - 0x14 + 3) / 4;
    return n < 8 ? n : 8;
}
static u32 spr_at(const struct scrn *s, int k)
{
    return !k && (s->flags & DPYSF_POINTER) ? (u32)ptr_spr : s->spr[k] == ~0u ? (u32)scr_zero : s->planes + s->spr[k];
}
static u16 con0(const struct scrn *s)
{
    u16 v = (u16)(0x0200 | (s->hires ? 0x8000 : 0) | (s->flags & DPYSF_HAM ? 0x0800 : 0) | (s->slace ? 4 : 0));
    return s->depth == 8 ? (u16)(v | 0x0010) : (u16)(v | (u16)(s->depth << 12));
}
#define RGB12(c) ((u16)(((c) >> 12 & 0xF00) | ((c) >> 8 & 0x0F0) | ((c) >> 4 & 0x00F)))   /* (D69 17: inline where hot) */
#define RGBLO(c) ((u16)(((c) >> 8 & 0xF00) | ((c) >> 4 & 0x0F0) | ((c) & 0x00F)))
static u16 rgb12(u32 c) { return RGB12(c); }
static u16 rgblo(u32 c) { return RGBLO(c); }
/* the hardware modulo for a client's modulo m (interlaced: each field passes over the other's line) */
static s32 hwmod(const struct scrn *s, s32 m) { return s->slace ? s->fetch + 2 * m : m; }
static int hold_ok(s32 v) { return v >= -32768 && v <= 32767; }
static u32 align(void) { return aga ? 7u : 1u; }

/* plane k's place in the client's memory: in order; DPYSF_HAMTOP: the chips' first two planes are its last two */
static s32 prel(const struct scrn *s, int k)
{
    return (s32)((u32)(s->flags & DPYSF_HAMTOP ? (k + 6) & 7 : k) * s->pstride);
}
/* ---- the check (section 5): the list's lines, its Copper time, every plane's fetch; also its words' count ---- */
struct chk {                            /* reach()'s */
    s32 p0[8], p1[8];                   /* each plane's pointer at its segment's start, relative to off (fields 0, 1) */
    int s[8];                           /* the segment's first frame line */
    s32 m[2];                           /* the modulos (client's values): odd planes (plane 0, 2...), even */
    s32 lo, hi;
};
static void seg(const struct scrn *s, struct chk *k, int pl, int to)
{
    int n = to - k->s[pl];
    if (n <= 0)
        return;
    s32 mod = k->m[pl & 1], a = s->slace ? 2 * (s->fetch + mod) : s->fetch + mod;
    for (int f = 0; f <= s->slace; f++) {
        s32 p = f ? k->p1[pl] : k->p0[pl], e = (s32)(n - 1) * a;
        s32 lo = p + (e < 0 ? e : 0), hi = p + (e > 0 ? e : 0) + s->fetch;
        if (lo < k->lo) k->lo = lo;
        if (hi > k->hi) k->hi = hi;
        if (f) k->p1[pl] = p + (s32)n * a; else k->p0[pl] = p + (s32)n * a;
    }
    k->s[pl] = to;
}
/* every plane's fetch down the picture with the checked list l: [*lo, *hi) relative to off. The cnt CO_PLANEs from
 * instruction first on count as if they had the offsets v (SS_COPPLANES) -> how many of them there are */
static int reach(const struct scrn *s, const struct dpycop *l, int n, int first, int cnt, const s32 *v, s32 *lo, s32 *hi)
{
    struct chk k;
    int line = 0, set = 0;
    k.lo = 0x7FFFFFFF;
    k.hi = -0x7FFFFFFF;
    k.m[0] = k.m[1] = s->mod0;
    for (int p = 0; p < s->depth; p++) {
        k.p0[p] = prel(s, p);
        k.p1[p] = k.p0[p] + s->fetch + s->mod0;
        k.s[p] = 0;
    }
    for (int i = 0; i < n; i++) {
        const struct dpycop *c = &l[i];
        if (c->op == CO_WAIT)
            line = c->a >> s->slace;
        else if (c->op == CO_PLANE) {
            s32 rel = i >= first && set < cnt ? v[set++] : (s32)((u32)c->b << 16 | c->c);
            seg(s, &k, c->a, line);
            k.p0[c->a] = rel;
            k.p1[c->a] = rel + s->fetch + k.m[c->a & 1];
        } else if (c->op == CO_MOD) {
            for (int p = 0; p < s->depth; p++)
                seg(s, &k, p, line);
            k.m[0] = (s16)c->a;         /* (the pointers go on from where they are, in both fields) */
            k.m[1] = (s16)c->b;
        }
    }
    for (int p = 0; p < s->depth; p++)
        seg(s, &k, p, s->h >> s->slace);
    *lo = k.lo;
    *hi = k.hi;
    return set;
}
static int base_moves(const struct scrn *s);
static int ddf_start(const struct scrn *s);
static int hpos(const struct scrn *s, int b) { return b ? 0x40 + (s->hires ? b / 4 : b / 2) : 0; }
/* the moves the Copper is sure to make from a WAIT at (line, hp) until one at (L, hp2): what is left of its own line
 * before the fetch's end ($D9) and PERLINE for each whole line between (the next WAIT's pointers and modulos are
 * written from (L - 1, $D9), so the group must be done by then) */
static int budget(int line, int hp, int L, int hp2)
{
    if (L == line)
        return (hp2 - hp) / 8;
    int own = hp < 0xD9 ? (0xD9 - hp) / 8 : 0;
    return (own < PERLINE ? own : PERLINE) + PERLINE * (L - line - 1);
}
/* D139 7, AGA: the colours written together from l[0] on: neighbours of one kind (CO_COLOUR or CO_COLOUR12) and one bank,
 * none of them twice (a colour changed again further along a line keeps its order) -> how many. b3: BPLCON3 as the moves
 * before leave it, and after these; *moves: all the high halves, then (CO_COLOUR) all the low ones, BPLCON3 before each half
 * where it is another. check() and build() both ask here: what is counted is what is written */
static int cgroup(const struct dpycop *l, int n, u16 *b3, int *moves)
{
    u32 used = 0;
    int k = 0, bank = l->a >> 5;
    u16 hi = (u16)(0x0C00 | bank << 13);
    while (k < n && l[k].op == l->op && l[k].a >> 5 == bank && !(used & 1u << (l[k].a & 31)))
        used |= 1u << (l[k++].a & 31);
    *moves = k + (*b3 != hi);
    *b3 = hi;
    if (l->op == CO_COLOUR) {
        *moves += k + 1;
        *b3 = hi | 0x0200;
    }
    return k;
}
/* -> the translated list's instructions (moves and waits), or -1 with *bad the instruction's index (-1: the whole) */
static int check(const struct scrn *s, const struct dpycop *l, int n, s32 *lo, s32 *hi, int *bad)
{
    int H = s->h >> s->slace, ncol = aga ? 256 : 32;
    int line = -1, x = 0, pm = 1, pmmoves = 0, grp = 0, pre = 0, words = 0, wrapped = 0, beam;
    u16 b3 = 0x0C00;                    /* (the base part's last) */
    int pmmax = ((0xE2 - 0xD9) + ddf_start(s)) / 4 - 1;     /* moves between the line above's $D9 and DDFSTRT */
    if (pmmax > 12)
        pmmax = 12;
    *bad = -1;
    for (int i = 0; i < n; i++) {
        const struct dpycop *c = &l[i];
        *bad = i;
        switch (c->op) {
        case CO_WAIT: {
            int L = c->a >> s->slace;
            if (c->a >= s->h || c->b >= s->w || L < line || (L == line && c->b < x))
                return -1;
            if (line < 0)
                pre += grp;
            else if (grp > budget(line, hpos(s, x), L, hpos(s, c->b)))
                return -1;              /* the Copper could not make these moves before the next WAIT */
            grp = 0;
            pm = c->b == 0 && L > line; /* pointers and modulos: only at a new line's start */
            pmmoves = 0;
            /* the translation: a WAIT for the end of the line above (pointers and modulos), then the line's */
            beam = DIW_V + L;
            if (pm) {
                if (beam - 1 >= 256 && !wrapped) { wrapped = 1; words++; }
                words++;
            }
            if (beam >= 256 && !wrapped) { wrapped = 1; words++; }
            words++;
            line = L;
            x = c->b;
            break;
        }
        case CO_COLOUR:
        case CO_COLOUR12: {
            int g = 1, mv = 1;
            if (c->a >= ncol)
                return -1;
            if (aga)
                g = cgroup(c, n - i, &b3, &mv);     /* (one bank: every register below ncol) */
            pm = 0;
            grp += mv;
            words += mv;
            i += g - 1;
            break;
        }
        case CO_SCROLL:
            pm = 0;
            grp++;
            words++;
            break;
        case CO_PLANE:
        case CO_MOD: {
            if (!pm)
                return -1;              /* only at a line's start (after a WAIT with b 0) or before the first WAIT */
            if (c->op == CO_PLANE) {
                s32 rel = (s32)((u32)c->b << 16 | c->c);
                if (c->a >= s->depth || ((u32)rel & align()) || rel < 0 || (u32)rel >= s->bytes)
                    return -1;
            } else {
                s32 m0 = (s16)c->a, m1 = (s16)c->b;
                if (((u32)m0 & align()) || ((u32)m1 & align()) || !hold_ok(hwmod(s, m0)) || !hold_ok(hwmod(s, m1)))
                    return -1;
            }
            pmmoves += 2;
            if (pmmoves > pmmax)
                return -1;              /* they would not all be written before the line's first fetch */
            grp += 2;
            words += 2;
            break;
        }
        default:
            return -1;
        }
    }
    *bad = -1;
    if (line >= 0 && grp > budget(line, hpos(s, x), H, 0))
        return -1;                      /* (the end's moves start at (H - 1, $D9), as a pointer group would) */
    if (line < 0)
        pre += grp;
    reach(s, l, n, 0, 0, 0, lo, hi);
    if (pre + base_moves(s) > VBLINE * (DIW_V - cop_wline - 2))
        return -1;                      /* more than the vertical blank can hold before the picture */
    return words;
}

/* the base part's and the tail's instructions (section 4) */
static int base_moves(const struct scrn *s)
{
    int n = (aga ? 3 : 0) + 7 + (s->flags & DPYSF_SPRITES ? 16 : 2) + 2 * s->depth;
    n += aga ? ((s->npal + 31) / 32) * 2 + 2 * s->npal + 1 : s->npal;
    return n;
}
static int tail_moves(const struct scrn *s) { (void)s; return 2 + 5 + 8 + 1; }

/* ---- the translation into one list (buffer b, field f); rec: record the words' places (one buffer's first build of
 * a shape: the places are the same in every buffer and field) ---- */
static int wrapped;
static u16 *wait_to(u16 *c, int beam, int hp)
{
    if (beam >= 256 && !wrapped) {
        *c++ = 0xFFDF; *c++ = 0xFFFE;
        wrapped = 1;
    }
    *c++ = (u16)((beam & 0xFF) << 8 | (hp & 0xFE) | 1);
    *c++ = 0xFFFE;
    return c;
}
static void build(struct scrn *s, int b, int f, int rec)
{
    u16 *l0 = s->buf[b][f], *c0 = SH(l0), *c = c0;     /* (D69: written into its shadow with a checked grab) */
    u32 pa = s->planes + s->off;
    s32 m[2] = { s->mod0, s->mod0 };
    u16 b3 = 0x0C00;
#define MOVE(r, v) do { *c++ = (u16)(r); *c++ = (u16)(v); } while (0)
#define PTR(k, R0, R1) do { s32 r0_ = (R0), r1_ = (R1); u32 a_ = pa + (u32)(f ? r1_ : r0_); \
        if (rec) { s->ptrs[s->nptr].at = (u16)(c - c0 + 1); s->ptrs[s->nptr].rel0 = r0_; s->ptrs[s->nptr].rel1 = r1_; s->nptr++; } \
        MOVE(0x0E0 + 4 * (k), a_ >> 16); MOVE(0x0E2 + 4 * (k), a_); } while (0)
    wrapped = 0;
    if (rec)
        s->nptr = 0;
    if (aga) {
        MOVE(0x1FC, 3);                 /* FMODE: 64-bit planes, 16-pixel sprites (the kernel's contract) */
        MOVE(0x106, 0x0C00);
        MOVE(0x10C, 0x0011);
    }
    MOVE(0x100, con0(s));
    MOVE(0x102, 0);
    MOVE(0x104, aga && !(s->flags & DPYSF_EHB) ? 0x0224 : 0x0024);  /* KILLEHB unless EHB (AGA) */
    MOVE(0x108, hwmod(s, s->mod0));
    MOVE(0x10A, hwmod(s, s->mod0));
    MOVE(0x092, ddf_start(s));
    MOVE(0x094, ddf_stop(s));
    if (rec)
        s->sprat = (u16)(c - c0 + 1);   /* (before the colours: sprite DMA starts at line 25, NTSC's 20) */
    for (int k = 0; k < (s->flags & DPYSF_SPRITES ? 8 : 1); k++) {
        u32 z = spr_at(s, k);
        MOVE(0x120 + 4 * k, z >> 16);   /* sprite 0: the desktop's pointer (DPYSF_POINTER, D57 (f)), else empty */
        MOVE(0x122 + 4 * k, z);
    }
    if (aga) {
        for (int bk = 0; bk * 32 < s->npal; bk++) {
            int e = bk * 32 + 32 < s->npal ? bk * 32 + 32 : s->npal;
            MOVE(0x106, 0x0C00 | bk << 13);
            for (int i = bk * 32; i < e; i++) {
                if (rec) s->palat[i][0] = (u16)(c - c0 + 1);
                MOVE(0x180 + 2 * (i & 31), rgb12(s->pal[i]));
            }
            MOVE(0x106, 0x0E00 | bk << 13);
            for (int i = bk * 32; i < e; i++) {
                if (rec) s->palat[i][1] = (u16)(c - c0 + 1);
                MOVE(0x180 + 2 * (i & 31), rgblo(s->pal[i]));
            }
        }
        MOVE(0x106, 0x0C00);
    } else
        for (int i = 0; i < s->npal; i++) {
            if (rec) s->palat[i][0] = (u16)(c - c0 + 1);
            MOVE(0x180 + 2 * i, rgb12(s->pal[i]));
        }
    for (int k = 0; k < s->depth; k++) {
        s32 r0 = prel(s, k);
        PTR(k, r0, r0 + s->fetch + s->mod0);
    }
    for (int i = 0; i < s->nlist; i++) {
        const struct dpycop *o = &s->list[i];
        if (rec)
            s->colat[i][0] = s->colat[i][1] = 0;
        switch (o->op) {
        case CO_WAIT: {
            int L = o->a >> s->slace, hp = hpos(s, o->b);
            int j = i + 1;
            if (o->b == 0 && j < s->nlist && (s->list[j].op == CO_PLANE || s->list[j].op == CO_MOD)) {
                c = wait_to(c, DIW_V + L - 1, 0xD9);    /* the line above's fetch is over: pointers, modulos */
                for (; j < s->nlist && (s->list[j].op == CO_PLANE || s->list[j].op == CO_MOD); j++) {
                    const struct dpycop *q = &s->list[j];
                    if (rec)
                        s->colat[j][0] = s->colat[j][1] = 0;
                    if (q->op == CO_PLANE) {
                        s32 rel = (s32)((u32)q->b << 16 | q->c);
                        PTR(q->a, rel, rel + s->fetch + m[q->a & 1]);
                    } else {
                        m[0] = (s16)q->a;
                        m[1] = (s16)q->b;
                        MOVE(0x108, hwmod(s, m[0]));
                        MOVE(0x10A, hwmod(s, m[1]));
                    }
                }
            }
            c = wait_to(c, DIW_V + L, hp);
            i = j - 1;
            break;
        }
        case CO_PLANE:                  /* before the first WAIT: from line 0 */
        case CO_MOD:
            if (o->op == CO_PLANE) {
                s32 rel = (s32)((u32)o->b << 16 | o->c);
                PTR(o->a, rel, rel + s->fetch + m[o->a & 1]);
            } else {
                m[0] = (s16)o->a;
                m[1] = (s16)o->b;
                MOVE(0x108, hwmod(s, m[0]));
                MOVE(0x10A, hwmod(s, m[1]));
            }
            break;
        case CO_COLOUR:
        case CO_COLOUR12: {
            int g = 1, mv, lows = aga && o->op == CO_COLOUR;
            if (aga) {
                u16 was = b3, hi = (u16)(0x0C00 | (o->a >> 5) << 13);
                g = cgroup(o, s->nlist - i, &b3, &mv);
                if (was != hi)
                    MOVE(0x106, hi);
            }
            for (int h = 0; h <= lows; h++) {
                if (h)
                    MOVE(0x106, b3);
                for (int j = 0; j < g; j++) {
                    u32 v = (u32)o[j].b << 16 | o[j].c;
                    if (rec) {
                        s->colat[i + j][h] = (u16)(c - c0 + 1);
                        if (!h)
                            s->colat[i + j][1] = 0;
                    }
                    MOVE(0x180 + 2 * (o[j].a & 31), h ? rgblo(v) : rgb12(v));
                }
            }
            i += g - 1;
            break;
        }
        case CO_SCROLL:
            MOVE(0x102, aga ? o->a : o->a & 0xFF);
            break;
        }
    }
    int H = s->h >> s->slace;
    if (H < base_h) {                   /* a short screen: the empty line below it (still a plane fetched) */
        c = wait_to(c, DIW_V + H, 0);   /* the next line's start: BPLCON0 changed after the last line is shown
                                         * (at its $D9 the line's last pixels would show one plane) */
        MOVE(0x100, 0x1200 | (s->hires ? 0x8000 : 0) | (s->slace ? 4 : 0));    /* one plane: 5 moves before the fetch */
        MOVE(0x0E0, (u32)scr_zero >> 16);   /* (the empty line, never the sprite: z is the pointer's with
                                         * DPYSF_POINTER; found by D57 21's 200-line screen) */
        MOVE(0x0E2, (u32)scr_zero);
        MOVE(0x108, -s->fetch);
        MOVE(0x10A, -s->fetch);
    }
    if (s->slace) {                     /* the desktop's field scheme: the long field's list next, the short one's at
                                         * the line only a long field has */
        MOVE(0x080, cop1[0] >> 16);
        MOVE(0x082, cop1[0]);
        c = wait_to(c, 256, 0);         /* (only the wrap, if not passed yet) */
        c -= 2;
        *c++ = (u16)((frame_l & 0xFF) << 8 | 0x01);
        *c++ = 0xFFFE;
        MOVE(0x080, cop1[1] >> 16);
        MOVE(0x082, cop1[1]);
    } else {
        MOVE(0x080, cop1[0] >> 16);
        MOVE(0x082, cop1[0]);
    }
    *c++ = 0xFFFF;
    *c++ = 0xFFFE;
    u32 used = (u32)(c - c0);
    if (chk_chips)                      /* D69: the rest of the list's room ends too (no lone half left behind) */
        while (c < c0 + 2 * s->room) {
            *c++ = 0xFFFF;
            *c++ = 0xFFFE;
        }
    cdirty(l0, (u32)(c - c0));
#undef PTR
#undef MOVE
    if (used > 2 * s->room)             /* never: check() counted the instructions */
        dprintf(2, "displayd: a screen's list overran its room (%u > %u)\n", used / 2, s->room);
}
static void build_all(struct scrn *s, int b)
{
    build(s, b, 0, 1);
    if (s->slace)
        build(s, b, 1, 0);
    s->bgen[b] = s->gen;
    if (s->nowed[b]) {                  /* (D69 17: every colour of the list written) */
        memset(s->owed[b], 0, ((u32)s->ncop + 31) / 32 * 4);
        s->nowed[b] = 0;
    }
}
/* D69 17: the colours buffer b lacks, written (its shadow and COPA_POKE: the changed words alone) */
#define NPOKE 256                       /* (a frame of zintro's colours, ~140 words, in one call) */
static struct { u32 n; struct { u32 dst; u16 val, pad; } p[NPOKE]; } pk __attribute__((aligned(4)));
                                        /* (struct ucoppoke's form; its longs on longs) */
static int pk_bad;                      /* a refused poke: the ranges are written instead (never: the words are
                                         * colours' data words) */
static void pk_send(void)
{
    if (pk.n && !pk_bad && sys_concopper(gfd, COPA_POKE, (u32)&pk) < 0) {
        pk_bad = 1;
        dprintf(2, "displayd: the kernel refused a screen's colours (%s)\n", zwhy("refused"));
    }
    pk.n = 0;
}
/* a buffer's lists and their shadows, once a request (its fields) */
struct pkb { u16 *l[2], *sh[2]; int nf; u16 clo, chi; };
static void pk_buf(struct scrn *s, int b, struct pkb *q)
{
    q->nf = s->slace + 1;
    for (int f = 0; f < q->nf; f++)
        q->sh[f] = SH(q->l[f] = s->buf[b][f]);
    q->clo = 0xFFFF;
    q->chi = 0;
}
/* colour cidx[k]'s words into the buffer's lists (shadow, and the poke queue); q->clo, q->chi: the words' span */
static void pk_colour(const struct scrn *s, struct pkb *q, int k)
{
    const struct dpycop *o = &s->list[s->cidx[k]];
    u32 c = (u32)o->b << 16 | o->c;
    const u16 *at = s->colat[s->cidx[k]];
    u16 a0 = at[0], a1 = at[1], hi = RGB12(c), lo = RGBLO(c);
    for (int f = 0; f < q->nf; f++) {
        u16 *sh = q->sh[f];
        if (pk.n + 2 > NPOKE)
            pk_send();
        if (sh[a0] != hi) {             /* (a word the list holds already is not sent: often one of AGA's halves) */
            sh[a0] = hi;
            pk.p[pk.n].dst = (u32)(q->l[f] + a0);
            pk.p[pk.n++].val = hi;
        }
        if (a1 && sh[a1] != lo) {
            sh[a1] = lo;
            pk.p[pk.n].dst = (u32)(q->l[f] + a1);
            pk.p[pk.n++].val = lo;
        }
    }
    u16 e = a1 > a0 ? a1 : a0;
    if (a0 < q->clo) q->clo = a0;
    if (e > q->chi) q->chi = e;
}
/* what buffer b lacks into the poke queue */
static void owe_queue(struct scrn *s, int b, struct pkb *q)
{
    if (!s->nowed[b])
        return;
    for (int w = 0; w < (s->ncidx + 31) / 32; w++)
        for (u32 m = s->owed[b][w]; m; m &= m - 1)
            pk_colour(s, q, w * 32 + __builtin_ctz(m));
    memset(s->owed[b], 0, ((u32)s->ncop + 31) / 32 * 4);
    s->nowed[b] = 0;
}
static void pk_done(struct pkb *q)       /* the queue sent; a refused poke: the ranges from the shadows instead */
{
    pk_send();
    if (pk_bad && q->clo <= q->chi) {
        for (int f = 0; f < q->nf; f++)
            cdirty(q->l[f] + q->clo, (u32)(q->chi - q->clo + 1));
        cw_flush();
    }
}
static void owe_pay(struct scrn *s, int b)
{
    if (!s->nowed[b])
        return;
    struct pkb q;
    pk_buf(s, b, &q);
    owe_queue(s, b, &q);
    pk_done(&q);
}
/* a buffer's pointers for the offset off now (its shape the current one) */
static void points(struct scrn *s, int b)
{
    for (int f = 0; f <= s->slace; f++) {
        u16 *c = SH(s->buf[b][f]), lo = 0xFFFF, hi = 0;     /* (D69: its shadow; each run of them sent, not what is
                                                             * between: a band's pointers are far below the base's) */
        for (int i = 0; i < s->nptr; i++) {
            u32 a = s->planes + s->off + (u32)(f ? s->ptrs[i].rel1 : s->ptrs[i].rel0);
            u16 at = s->ptrs[i].at;
            if (hi && at > hi + 64) {   /* (in the list's order; cdirty joins what is nearer) */
                cdirty(s->buf[b][f] + lo, (u32)(hi - lo + 1));
                lo = 0xFFFF;
            }
            c[at] = (u16)(a >> 16);
            c[at + 2] = (u16)a;
            if (at < lo) lo = at;
            hi = (u16)(at + 2);
        }
        if (s->nptr)
            cdirty(s->buf[b][f] + lo, (u32)(hi - lo + 1));
        if (s->flags & DPYSF_SPRITES) {
            for (int k = 0; k < 8; k++) {
                u32 a = spr_at(s, k);
                c[s->sprat + 4 * k] = (u16)(a >> 16);
                c[s->sprat + 4 * k + 2] = (u16)a;
            }
            cdirty(s->buf[b][f] + s->sprat, 31);
        }
    }
}
static void show_buf(struct scrn *s, int b)
{
    cop_show(s->tramp[b][0], s->tramp[b][s->slace]);
}
/* the next picture: the buffer not in use made current, then shown (in front) */
enum { FL_PLANES = 1, FL_COPPLANES = 2, FL_SPRITES = 4, FL_LIST = 8 };       /* what a flip brings */
static u32 flip_took;                   /* the last time points and owe_pay took, E-clock ticks (0: not known) */
static void pointed(struct scrn *s, int b)
{
    u32 t = sys_hrtime();
    points(s, b);
    owe_pay(s, b);                      /* (D69 17: its colours in place before it is shown) */
    cw_flush();
    flip_took = sys_hrtime() - t;
}
static void flip(struct scrn *s, int what)
{
    /* D139 16: another kind of change for the frame a flip already waits for (its sprites, then a band's planes): into the
     * same buffer, not yet on view, when there is time for it twice over; the same kind again waits its turn, a frame each */
    if (s->slot == front && !s->slace && !(s->fresh & what) && s->bgen[s->cur] == s->gen && flip_took &&
        cop_pending(2 * flip_took + 500)) {
        s->fresh |= (u8)what;
        pointed(s, s->cur);
        return;
    }
    cop_settle();
    s->fresh = (u8)what;
    int b = s->cur ^ 1;
    if (s->bgen[b] != s->gen)
        build_all(s, b);
    else
        pointed(s, b);
    if (s->slot == front)
        show_buf(s, b);
    cw_flush();
    s->cur = b;
}
/* colours written in place into every buffer of the current shape */
static void poke(struct scrn *s, u16 at, u16 atlo, u32 v)
{
    for (int b = 0; b < 2; b++)
        if (s->bgen[b] == s->gen)
            for (int f = 0; f <= s->slace; f++) {
                if (at) cw(&s->buf[b][f][at], rgb12(v));
                if (atlo) cw(&s->buf[b][f][atlo], rgblo(v));
            }
    cw_flush();
}

/* ---- front and back ---- */
static void to_front(int i)
{
    if (front == i)
        return;
    if (front >= 0)
        tell(scrs[front], EV_FOCUS, 0, 0, 0, 0, 0, 0);
    int was = front >= 0;
    if (i >= 0)
        input_reset();                  /* (with the desktop still in front: a drag's end puts its pointer back there) */
    front = i;
    if (i >= 0) {
        last = i;
        owe_pay(scrs[i], scrs[i]->cur);    /* (D69 17: brought to the front with the colours it owes) */
        cw_flush();
        show_buf(scrs[i], scrs[i]->cur);
        if (!nofocus)
            tell(scrs[i], EV_FOCUS, 0, 1, 0, 0, 0, 0);
    } else
        cop_show(0, 0);
    if (rtg && was != (i >= 0))
        glass(i >= 0);                  /* (D139 13: the monitor on the chipset's picture, or on the card's again) */
    ptr_update();                       /* (D57 21.3: the front screen's own pointer, or the desktop's) */
}
void scr_back(void) { to_front(-1); }
void scr_focus(int in)                  /* the console shown (1) or switched away (0) */
{
    nofocus = !in;
    if (front >= 0)
        tell(scrs[front], EV_FOCUS, 0, in, 0, 0, 0, 0);
}

static void scr_free(struct scrn *s)
{
    int i = s->slot;
    if (front == i)
        to_front(-1);
    if (last == i)
        last = -1;
    cop_settle();                       /* the Copper is off its lists and planes from here */
    if (s->arena) {                     /* D69: its trampolines out (the arena is not given back while one names it) */
        for (int b = 0; b < 2; b++)
            for (int f = 0; f < 2; f++)
                for (int k = 0; k < trampw; k += 2) {
                    cw(&s->tramp[b][f][k], 0xFFFF);
                    cw(&s->tramp[b][f][k + 1], 0xFFFE);
                }
        cop_free(s->arena);
    }
    void *mem = s->chipmem;
    u32 planes = s->planes;
    chip_lists -= s->chip;
    scrs[i] = 0;
    sys_conhold(gfd, 0, planes);        /* the kernel's hold ends (a dead owner's block is freed now) */
    sys_memfree(mem);                   /* (the record too: nothing of s after this) */
}

/* the palette from the client's memory (0x00RRGGBB) into s->pal[first ..] */
static int pal_in(struct umsg *m, struct scrn *s, u32 first, u32 n, u32 addr)
{
    if (first + n > s->npal || first + n < first)
        return -EINVAL;
    if (n && ((addr & 1) || dpy_peer(m, PEER_RD, addr, n * 4) < 0))
        return -EFAULT;
    const u32 *v = (const u32 *)addr;
    for (u32 i = 0; i < n; i++)
        s->pal[first + i] = v[i] & 0xFFFFFF;
    return 0;
}

static int scr_make(struct umsg *m, struct scrn *s, const struct dpyscr *qp, int i, int cl, struct scrn **out);
/* DPY_SCREEN (section 3) */
static int scr_open(struct umsg *m, int cl)
{
    struct dpyscr *d = (struct dpyscr *)m->a[0];
    if (dpy_peer(m, PEER_RD, m->a[0], DPYSCR_FIRST) < 0 || d->size < DPYSCR_FIRST)
        return -EFAULT;
    if (rtg && !((d->flags & DPYSF_OVERCARD) && glass_can()))
        return -ENODEV;                 /* the desktop is on a graphics card (section 9; D139 13) */
    if (of(cl))
        return -EBUSY;
    if (dragging || shadowing)
        return -EBUSY;
    int i = 0;
    while (i < NSCR && scrs[i])
        i++;
    if (i == NSCR)
        return -ENOSPC;
    struct dpyscr q = *d;               /* read once: the client cannot change it under the checks */
    int hires = q.w == 640, slace = (q.flags & DPYSF_LACE) != 0, ham = (q.flags & DPYSF_HAM) != 0;
    int ehb = (q.flags & DPYSF_EHB) != 0;
    if ((q.w != 320 && q.w != 640) || !q.h || q.h > (u32)(base_h << slace) || (slace && (q.h & 1)) ||
        q.depth < 1 || q.depth > 8 || (q.flags & ~1023u) || (ham && ehb) || (ham && q.depth != 6 && q.depth != 8) ||
        (ehb && q.depth != 6) || ((q.flags & DPYSF_HAMTOP) && !(ham && q.depth == 8)) || q.ncop > DPYSCR_COPMAX || q.ncol > 256)
        return -EINVAL;
    if (!aga && (q.ncol > 32 || q.depth > (hires ? 4 : 6) || (ham && q.depth == 8)))
        return -ENODEV;                 /* a mode the chips lack */
    if (!aga && q.depth == 6 && !ham && !ehb)
        return -EINVAL;                 /* OCS/ECS: 6 lores planes are HAM6 or EHB */
    u32 al = aga ? 7 : 1;
    if ((q.planes & al) || (q.bpr & al) || (q.pstride & al))
        return -EINVAL;
    if (q.bytes > (2u << 20) || (q.depth > 1 && q.pstride >= q.bytes))
        return -EINVAL;                 /* (bounded: the fetch's sums below stay far inside 32 bits) */
    static struct scrn tmp;             /* made here, then copied into the screen's own region */
    struct scrn *s;
    int r = scr_make(m, &tmp, &q, i, cl, &s);
    if (r < 0)
        return r;
    scrs[i] = s;
    s->used = 1;
    s->gen = 1;
    build_all(s, 0);
    s->cur = 0;
    if (!(q.flags & DPYSF_BACK))
        to_front(i);
    return when();
}
/* the screen's record and its lists (no change anywhere on failure) */
static int scr_make(struct umsg *m, struct scrn *s, const struct dpyscr *qp, int i, int cl, struct scrn **out)
{
    struct dpyscr q = *qp;
    int hires = q.w == 640, slace = (q.flags & DPYSF_LACE) != 0, ham = (q.flags & DPYSF_HAM) != 0;
    int ehb = (q.flags & DPYSF_EHB) != 0;
    memset(s, 0, sizeof *s);
    s->slot = i;
    s->cl = cl;
    s->w = q.w; s->h = q.h; s->depth = q.depth; s->flags = q.flags; s->bpr = q.bpr; s->ncop = q.ncop;
    s->hires = (u16)hires; s->slace = (u16)slace;
    s->planes = q.planes; s->bytes = q.bytes; s->pstride = q.pstride;
    s->fetch = (u16)(q.w / 8 + (q.flags & DPYSF_SCROLL ? (aga ? 8 : 2) : 0));
    s->mod0 = (s16)(q.bpr - s->fetch);
    s->npal = (u16)(ham ? (q.depth == 8 ? 64 : 16) : ehb ? 32 : 1 << q.depth);
    if (s->npal > (aga ? 256 : 32))
        s->npal = aga ? 256 : 32;
    if ((q.flags & DPYSF_SPRITES) && s->npal < 32)
        s->npal = 32;                   /* (the sprites' colours are 16-31) */
    memset(s->spr, 0xFF, sizeof s->spr);
    if (q.bpr < s->fetch || !hold_ok(hwmod(s, s->mod0)))
        return -EINVAL;
    int r = pal_in(m, s, 0, q.ncol < s->npal ? q.ncol : s->npal, q.palette);
    if (r < 0)
        return r;
    int bad;
    if (check(s, 0, 0, &s->lo, &s->hi, &bad) < 0 || s->lo < 0 || (u32)s->hi > q.bytes)
        return -EINVAL;                 /* the planes' fetch outside the memory given */
    long held = sys_conhold(gfd, m->from, q.planes);
    if (held < 0)
        return held == -EBUSY ? -EBUSY : -EINVAL;   /* not a chip RAM region of the client's (or held already) */
    if ((u32)held < q.bytes) {
        sys_conhold(gfd, 0, q.planes);
        return -EINVAL;
    }
    /* the lists: the base, the most a list of ncop translates to, the end */
    u32 room = (u32)(base_moves(s) + 4 * q.ncop + tail_moves(s) + 4);
    if (room > MAXMOVES)
        room = MAXMOVES;
    u32 lw = chk_chips ? (2 * room + 3) & ~3u : 2 * room;    /* a list's words (D69: each starts at a multiple of 8) */
    u32 lists = 2 * (1 + (u32)slace) * lw * 2, nl = q.ncop, rec = (sizeof *s + 7) & ~7u;
    u32 inl = chk_chips ? 0 : lists;    /* (D69: with a checked grab the lists are an arena of the kernel's) */
    u32 ow = chk_chips ? (nl + 31) / 32 * 4 : 0;   /* (D69 17: each buffer's debts, a bit a colour) */
    u32 bytes = rec + inl + 2 * nl * (u32)sizeof(struct dpycop) + (q.depth + nl) * (u32)sizeof(struct ptr) +
                (nl + 1) * 4 + (((nl + 1) * 2 + 7) & ~7u) + 2 * ow;
    u8 *mem = 0;
    u16 *ar = 0;
    if (chip_lists + bytes + lists - inl > SCR_BUDGET || (chk_chips && !(ar = cop_new(lists))) ||
        !(mem = sys_memalloc_chip(bytes))) {
        if (ar)
            cop_free(ar);
        sys_conhold(gfd, 0, q.planes);
        return -ENOMEM;
    }
    s->arena = ar;
    bytes += lists - inl;
    s->room = room;
    s->chip = bytes;
    s->chipmem = mem;
    chip_lists += bytes;
    u16 *c = ar ? ar : (u16 *)(mem + rec);
    for (int b = 0; b < 2; b++)
        for (int f = 0; f < 2; f++) {
            s->buf[b][f] = f && !slace ? s->buf[b][0] : c;
            if (!f || slace)
                c += lw;
            u16 *tr = scr_tramp + trampw * (4 * i + 2 * b + f), *t = SH(tr);  /* the slot's trampolines (displayd.c's
                                                                             * block; D69: 8 words, a pair at 8) */
            u32 a = (u32)s->buf[b][f];
            t[0] = 0x084; t[1] = (u16)(a >> 16);
            t[2] = 0x086; t[3] = (u16)a;
            t[4] = 0x08A; t[5] = 0;
            if (trampw == 8) {
                t[6] = 0x1FE;
                t[7] = 0;
            }
            cdirty(tr, (u32)trampw);
            s->tramp[b][f] = tr;
        }
    u8 *p = mem + rec + inl;
    s->list = (struct dpycop *)p; p += nl * sizeof(struct dpycop);
    s->spare = (struct dpycop *)p; p += nl * sizeof(struct dpycop);
    s->ptrs = (struct ptr *)p; p += (q.depth + nl) * sizeof(struct ptr);
    s->colat = (u16 (*)[2])p; p += (nl + 1) * 4;
    s->cidx = (u16 *)p; p += ((nl + 1) * 2 + 7) & ~7u;
    s->owed[0] = (u32 *)p;
    s->owed[1] = (u32 *)(p + ow);
    memset(p, 0, 2 * ow);
    s->nowed[0] = s->nowed[1] = 0;
    memcpy(mem, s, sizeof *s);          /* the record into its region */
    *out = (struct scrn *)mem;
    return 0;
}

/* D139 4: the client's eight sprite places into s->spr -> 0; nothing changes when one is refused */
static int spr_in(struct umsg *m, struct scrn *s, u32 addr)
{
    if (!(s->flags & DPYSF_SPRITES))
        return -EINVAL;
    if ((addr & 1) || dpy_peer(m, PEER_RD, addr, 32) < 0)
        return -EFAULT;
    u32 v[8];
    memcpy(v, (const void *)addr, 32);
    for (int k = 0; k < 8; k++)
        if (v[k] != ~0u && ((v[k] & align()) || v[k] >= s->bytes || s->bytes - v[k] < 4 || k >= sprites(s) ||
                            (!k && (s->flags & DPYSF_POINTER))))
            return -EINVAL;
    memcpy(s->spr, v, 32);
    return 0;
}

static int scr_set(struct umsg *m, struct scrn *s)
{
    u32 *a = m->a;
    switch (a[0]) {
    case SS_PALETTE: {
        u32 first = a[1] & 0xFFFF, n = a[1] >> 16;
        int r = pal_in(m, s, first, n, a[2]);
        if (r < 0)
            return r;
        for (u32 i = first; i < first + n; i++)
            poke(s, s->palat[i][0], aga ? s->palat[i][1] : 0, s->pal[i]);
        return when();
    }
    case SS_COPPER: {
        u32 n = a[2];
        if (n > s->ncop)
            return -EINVAL;
        if (n && ((a[1] & 1) || dpy_peer(m, PEER_RD, a[1], n * sizeof(struct dpycop)) < 0))
            return -EFAULT;
        struct dpycop *l = s->spare;
        memcpy(l, (const void *)a[1], n * sizeof *l);  /* checked and kept in our memory: never read again there */
        s32 lo, hi;
        int bad, w = check(s, l, (int)n, &lo, &hi, &bad);
        if (w >= 0 && (s32)s->off + lo >= 0 && (u32)((s32)s->off + hi) <= s->bytes &&
            (u32)(w + base_moves(s) + tail_moves(s)) <= s->room) {
            s->spare = s->list;
            s->list = l;
            s->nlist = (int)n;
            s->ncidx = 0;
            for (u32 i = 0; i < n; i++)
                if (l[i].op == CO_COLOUR || l[i].op == CO_COLOUR12)
                    s->cidx[s->ncidx++] = (u16)i;
            s->lo = lo;
            s->hi = hi;
            s->gen++;
            flip(s, FL_LIST);
            return when();
        }
        a[3] = (u32)bad;
        return -EINVAL;
    }
    case SS_PLANES: {
        u32 off = a[1];
        if ((off & align()) || off > s->bytes || (s32)off + s->lo < 0 || (u32)((s32)off + s->hi) > s->bytes)
            return -EINVAL;
        if (a[2] && (s->flags & DPYSF_SPRITES)) {      /* (the sprites with it: one flip, the same frame) */
            int r = spr_in(m, s, a[2]);
            if (r < 0)
                return r;
        }
        s->off = off;
        flip(s, a[2] ? FL_PLANES | FL_SPRITES : FL_PLANES);
        return when();
    }
    case SS_COPPLANES: {                /* D139 15: the next count CO_PLANEs from instruction first get the offsets */
        u32 first = a[1] & 0xFFFF, n = a[1] >> 16;
        if (first > (u32)s->nlist || n > s->ncop)
            return -EINVAL;
        if (n && ((a[2] & 1) || dpy_peer(m, PEER_RD, a[2], n * 4) < 0))
            return -EFAULT;
        s32 *v = (s32 *)s->spare, lo, hi;       /* (kept in our memory: never read again there) */
        memcpy(v, (const void *)a[2], n * 4);
        for (u32 k = 0; k < n; k++)
            if (((u32)v[k] & align()) || (u32)v[k] >= s->bytes)
                return -EINVAL;
        u32 set = (u32)reach(s, s->list, s->nlist, (int)first, (int)n, v, &lo, &hi);
        if (set < n || (s32)s->off + lo < 0 || (u32)((s32)s->off + hi) > s->bytes) {
            a[3] = set;
            return -EINVAL;             /* (nothing changed) */
        }
        struct ptr *q = s->ptrs + s->depth;     /* (build's order: the base's, then the list's) */
        for (u32 i = 0, k = 0; k < n; i++) {
            struct dpycop *o = &s->list[i];
            if (o->op != CO_PLANE)
                continue;
            if (i >= first) {
                q->rel1 += v[k] - q->rel0;
                q->rel0 = v[k];
                o->b = (u16)((u32)v[k] >> 16);
                o->c = (u16)v[k++];
            }
            q++;
        }
        s->lo = lo;
        s->hi = hi;
        flip(s, FL_COPPLANES);
        return when();
    }
    case SS_SPRITES: {
        int r = a[2] ? -EINVAL : spr_in(m, s, a[1]);
        if (r < 0)
            return r;
        flip(s, FL_SPRITES);
        return when();
    }
    case SS_POINTER: {                  /* D57 21.3: the screen's own pointer picture */
        if (!(s->flags & DPYSF_POINTER))
            return -EINVAL;
        if (!a[1])
            s->hasptr = 0;
        else {
            struct dpyptr q;
            int r = ptr_read(m, a[1], &q);
            if (r < 0)
                return r;
            s->ptr = q;
            s->hasptr = 1;
        }
        if (front == s->slot)
            ptr_update();
        return 0;
    }
    case SS_FRONT:
        if (dragging || shadowing)
            return -EBUSY;
        if (a[1])
            to_front(s->slot);
        else if (front == s->slot)
            to_front(-1);
        return 0;
    case SS_COLOURS: {                  /* the next count CO_COLOURs from instruction first get the colours */
        u32 first = a[1] & 0xFFFF, n = a[1] >> 16;
        if (first > (u32)s->nlist)
            return -EINVAL;
        if (n && ((a[2] & 1) || dpy_peer(m, PEER_RD, a[2], n * 4) < 0))
            return -EFAULT;
        int k0 = 0;
        while (k0 < s->ncidx && s->cidx[k0] < first)
            k0++;
        u32 have = (u32)(s->ncidx - k0), set = n < have ? n : have;
        const u32 *v = (const u32 *)a[2];
        int live[2] = { s->bgen[0] == s->gen, s->bgen[1] == s->gen }, owes = 0;
        if (chk_chips && !pk_bad) {     /* D69 17: the back buffer's words at once (COPA_POKE), the front's owed */
            int bk = s->cur ^ 1, fr = s->cur;
            struct pkb q;
            pk_buf(s, bk, &q);
            cw_flush();                 /* (what was written before goes first) */
            for (u32 k = 0; k < set; k++) {
                u32 c = v[k] & 0xFFFFFF;
                int ki = k0 + (int)k;
                struct dpycop *o = &s->list[s->cidx[ki]];
                if (((u32)o->b << 16 | o->c) == c)
                    continue;           /* (a colour a line: most lines keep theirs) */
                o->b = (u16)(c >> 16);
                o->c = (u16)c;
                u32 bit = 1u << (ki & 31);
                if (live[bk]) {
                    pk_colour(s, &q, ki);
                    if (s->owed[bk][ki >> 5] & bit) {
                        s->owed[bk][ki >> 5] &= ~bit;
                        s->nowed[bk]--;
                    }
                }
                if (live[fr] && !(s->owed[fr][ki >> 5] & bit)) {
                    if (!s->nowed[fr])
                        s->owed_t = pass_ticks;
                    s->owed[fr][ki >> 5] |= bit;
                    s->nowed[fr]++;
                    owes = 1;
                }
            }
            if (live[bk])
                owe_queue(s, bk, &q);   /* (and what it lacked from before: in the same call, so a flip after
                                         * this pays nothing) */
            pk_done(&q);
            if (pk_bad)
                owe_pay(s, fr);
        } else {                        /* (the chips our own, or a refused poke: both buffers, in place) */
            u16 clo = 0xFFFF, chi = 0;
            for (int b = 0; b < 2; b++)
                if (chk_chips && live[b])
                    owe_pay(s, b);      /* (a refused poke: what they lacked, as ranges) */
            u16 *sh[2][2];
            for (int b = 0; b < 2; b++)
                for (int f = 0; f < 2; f++)
                    sh[b][f] = SH(s->buf[b][f]);
            for (u32 k = 0; k < set; k++) {
                u32 c = v[k] & 0xFFFFFF;
                struct dpycop *o = &s->list[s->cidx[k0 + (int)k]];
                if (((u32)o->b << 16 | o->c) == c)
                    continue;
                o->b = (u16)(c >> 16);
                o->c = (u16)c;
                const u16 *at = s->colat[s->cidx[k0 + (int)k]];
                u16 hi = rgb12(c), lo = rgblo(c);
                for (int b = 0; b < 2; b++)
                    if (live[b])
                        for (int f = 0; f <= s->slace; f++) {
                            sh[b][f][at[0]] = hi;
                            if (at[1]) sh[b][f][at[1]] = lo;
                        }
                u16 e = at[1] > at[0] ? at[1] : at[0];
                if (at[0] < clo) clo = at[0];
                if (e > chi) chi = e;
            }
            if (clo <= chi)             /* (with a checked grab: the ranges written from the shadows) */
                for (int b = 0; b < 2; b++)
                    if (live[b])
                        for (int f = 0; f <= s->slace; f++)
                            cdirty(s->buf[b][f] + clo, (u32)(chi - clo + 1));
            cw_flush();
        }
        if (set < n) {                  /* fewer colours in the list than given: those found are set */
            a[3] = set;
            return -EINVAL;
        }
        if (owes && s->nowed[s->cur])   /* (D69 17: the shown buffer has them within two ticks and a wait's
                                         * lateness: the count after that, a frame or two on) */
            return (int)(((u32)when() + 2) & 0x7FFFFFFFu);
        return when();
    }
    }
    return -EINVAL;
}

/* D69 17: a screen's front buffer owes colours (SS_COLOURS wrote the back one): the main loop's wait ends by then */
int scr_owing(void)
{
    for (int i = 0; i < NSCR; i++)
        if (scrs[i] && scrs[i]->nowed[scrs[i]->cur])
            return 1;
    return 0;
}
/* ... and pays them once two ticks have passed since the first (no flip came, which would have made it the back) */
void scr_owe_due(void)
{
    for (int i = 0; i < NSCR; i++) {
        struct scrn *s = scrs[i];
        if (!s || !s->nowed[s->cur])
            continue;
        if (s->bgen[s->cur] != s->gen) {        /* (not of the current shape: its flip rebuilds it) */
            memset(s->owed[s->cur], 0, ((u32)s->ncop + 31) / 32 * 4);
            s->nowed[s->cur] = 0;
        } else if (pass_ticks - s->owed_t >= 2)     /* (the pass's tick: a pass woken by the wait's end
                                                     * reads a tick at least two on) */
            owe_pay(s, s->cur);
    }
}
int scr_req(struct umsg *m, int cl)
{
    if (m->type == DPY_SCREEN)
        return scr_open(m, cl);
    struct scrn *s = of(cl);
    if (!s)
        return -ENOENT;
    if (m->type == DPY_SCR_CLOSE) {
        scr_free(s);
        return 0;
    }
    return scr_set(m, s);
}
void scr_drop(int cl)
{
    struct scrn *s = of(cl);
    if (s)
        scr_free(s);
}
/* GEV_GONE: a held region's owner ended (the kernel handed the block to us): its screen goes now */
void scr_gone(u32 base)
{
    for (int i = 0; i < NSCR; i++)
        if (scrs[i] && scrs[i]->planes == base) {
            dprintf(1, "displayd: a screen's program ended: its screen taken off, its planes freed\n");
            scr_free(scrs[i]);
        }
}

/* ---- input while a screen is in front (and Left Amiga+N always) ---- */
#define RAW_N 0x36
#define RAW_M 0x37
int scr_key(const struct ugevent *e)
{
    int code = e->code & 0x7F, up = e->code & 0x80;
    int amiga = (e->qual & (GQ_LAMIGA | GQ_LSHIFT | GQ_RSHIFT | GQ_CTRL | GQ_LALT | GQ_RALT | GQ_RAMIGA)) == GQ_LAMIGA;
    if (amiga && (code == RAW_N || (code == RAW_M && front >= 0))) {
        if (!up && !dragging && !shadowing) {
            if (front >= 0)
                to_front(-1);
            else if (last >= 0 && scrs[last])
                to_front(last);
        }
        return 1;
    }
    if (front < 0)
        return 0;
    struct scrn *s = scrs[front];
    tell(s, EV_KEY, e->code, 0, s->hires ? e->x : e->x >> 1, e->y << s->slace, e->qual, e->ch);
    return 1;
}
int scr_pointer(const struct ugevent *e, u16 old, u16 now, int moved)
{
    if (front < 0)
        return 0;
    struct scrn *s = scrs[front];
    int x = s->hires ? e->x : e->x >> 1, y = e->y << s->slace;
    if (moved && (now || (s->flags & DPYSF_MOTION)))
        tell(s, EV_MOTION, 0, 0, x, y, e->qual, 0);
    static const u16 bit[3] = { GQ_LBUTTON, GQ_RBUTTON, GQ_MBUTTON };
    for (int i = 0; i < 3; i++)
        if ((old ^ now) & bit[i])
            tell(s, EV_BUTTON, (i + 1) | (now & bit[i] ? 0 : 0x80), 0, x, y, e->qual, 0);
    return 1;
}
