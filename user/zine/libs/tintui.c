/* SPDX-License-Identifier: GPL-2.0-only */
/* tintui.library: questions on the screen for the whole-machine mode (docs/d29-zine.md 16.73), loaded for the first one:
 * EasyRequestArgs, AutoRequest and DisplayAlert (asked by the blob, ztui.h), BuildEasyRequestArgs, SysReqHandler and
 * FreeSysRequest (in Intuition's slots), and the mouse pointer while one is up.
 *
 * A question lies on the screen shown, when it can be read there, or on a display of the library's own, run by the Copper's
 * FIRST list (COP1LC, which ZINE's own start set to ZCOP1): the second list, the program's or ZINE's, stays as it is. The CPU draws: the
 * blitter may be the program's. The vertical blank (hook) only keeps the events in a ring and moves the sprite; the program's own
 * call works them.
 *
 * What cannot be asked is never waited for (TT_NO: the blob says and answers it as without this file): no vertical blank
 * reaches the blob, the program's own first Copper list runs, or no memory. Both are looked at in every frame of the wait.
 *
 * Written from the RKRM (Libraries: Intuition's requesters and alerts, sprites), the HRM and the NDK 3.2's autodocs and include
 * files for names and numbers; never from AmigaOS code. */
#include "zlib.h"
#include "../ztui.h"
#include "../amigaofs.h"

#define REG(o)   (*(volatile u16 *)(0xDFF000 + (o)))
#define DMACONR  REG(0x002)
#define INTENAR  REG(0x01C)
#define INTREQR  REG(0x01E)
#define COP1LC   (*(volatile u32 *)0xDFF080)
#define DMACON   REG(0x096)
#define INTENA   REG(0x09A)
#define INTREQ   REG(0x09C)
#define BPLCON2  REG(0x104)
#define BPLCON3  REG(0x106)
#define COLOR(n) REG(0x180 + 2 * (n))
#define COPER    0x0010u
#define DMAS     0x03A0u                /* master, planes, Copper, sprites */

#define LMB 0x68
#define RMB 0x69
#define UP 0x80
#define MOVE 0xFF                       /* (no key's code) */
#define QUAL_LCOMMAND 0x0040
#define IDCMP_MOUSEBUTTONS 0x008u
#define IDCMP_RAWKEY 0x400u

#define NRING 32
#define NITEM 24
#define NBUT 10
#define PMAX 64                         /* the pointer's rows */
#define SPRSZ ((PMAX + 2) * 16)
#define LISTSZ 400
#define GAD 44                          /* struct Gadget */

struct tev { u16 code, qual; s16 x, y; };
struct item { s16 x, y; u16 n; const char *s; };
struct but { s16 x, y, w; u16 n; const char *s; u8 id; };
struct st {
    u8 own, alert, dead, pt;            /* a display of our own; an alert; a dead-end one (2: gone again); the pointer is shown */
    u8 sx, sy, pw, gone;                /* the screen's halvings; the sprite's width in words; the program's own list 1 came */
    u16 dma;                            /* DMACONR's bits before */
    u8 nev, nitem, nbut, known;         /* known: the colour registers' contents (2: both halves) */
    s8 sel, drawn;                      /* the button pressed; the one drawn so */
    s16 x, y, sw, sh;                   /* the pointer, the screen's size */
    s16 ox, oy;                         /* binput.c's pointer before */
    u32 fn, miss, cmiss;
    struct tev ring[NRING];
    u16 hi[32], lo[32];
    u32 chip, chipsz, save, savesz, spr, data;
    /* where it is drawn */
    u32 pl[8], bpr;
    u32 depth;
    u8 *sc;                             /* the program's screen, and its first plane */
    u32 p0;
    u8 bg, text, shine, shadow, fill, ftext;
    s16 bx, by, bw, bh;                 /* the box */
    struct item it[NITEM];
    struct but but[NBUT];
    const char *title;
    u8 *win;
    u32 user, pos, neg;                 /* the caller's IDCMP classes; AutoRequest's */
    u32 out[2];                         /* tz_put's */
    char body[1000], lab[200];
    u8 gad[NBUT][GAD];
    u8 fake[440];                       /* a struct Screen for a window on our display */
};
static struct st *S;
static struct ztui *T;
static u8 *Gfx, *Int;
static u8 busy, never;                  /* one question at a time; never: none at all */

static u32 X(void *b, s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1)
{
    u32 r[14] = { [D(0)] = d0, [D(1)] = d1, [A(0)] = a0, [A(1)] = a1 };
    return zl_call(b, lvo, r);
}
static u32 alloc(u32 n, u32 f) { return X(zl_sys, -198, n, f, 0, 0); }
static void freem(u32 p, u32 n) { if (p) X(zl_sys, -210, n, 0, 0, p); }
static u32 mem(u32 p) { return p ? X(zl_sys, -534, 0, 0, 0, p) : 0; }   /* TypeOfMem */
static u16 irq_off(void) { u16 s = INTENAR & 0x4000; INTENA = 0x4000; return s; }
static void irq_on(u16 s) { if (s) INTENA = 0xC000; }

/* ---- the vertical blank's part: the ring and the pointer ---- */
static void put(u16 code, u16 q)
{
    struct st *s = S;
    struct tev e = { code, q, s->x, s->y };
    u32 n = s->nev, k = 0;
    if (code == MOVE && n && s->ring[n - 1].code == MOVE) {
        s->ring[n - 1] = e;
        return;
    }
    if (n == NRING) {                   /* the oldest move goes, never a button or a key */
        while (k < n && s->ring[k].code != MOVE)
            k++;
        if (k == n)
            return;
        for (n--; k < n; k++)
            s->ring[k] = s->ring[k + 1];
    }
    s->ring[n] = e;
    s->nev = (u8)(n + 1);
}
static int take(struct tev *e)
{
    struct st *s = S;
    u16 i = irq_off();
    int n = s->nev;
    if (n) {
        *e = s->ring[0];
        for (int k = 1; k < n; k++)
            s->ring[k - 1] = s->ring[k];
        s->nev = (u8)(n - 1);
    }
    irq_on(i);
    return n;
}

/* the pointer's own image, an arrow: its inside (colour 17) and its edge (18) */
#define PROWS 14
static const u16 arrow[PROWS][2] = {
    { 0x0000, 0x8000 }, { 0x0000, 0xC000 }, { 0x4000, 0xA000 }, { 0x6000, 0x9000 }, { 0x7000, 0x8800 }, { 0x7800, 0x8400 }, { 0x7C00, 0x8200 },
    { 0x7E00, 0x8100 }, { 0x7C00, 0x8380 }, { 0x4C00, 0xB200 }, { 0x0600, 0xC900 }, { 0x0600, 0x8900 }, { 0x0300, 0x0480 }, { 0x0000, 0x0300 } };
static s16 clip(s32 v, s16 n) { return (s16)(v < 0 ? 0 : v >= n ? n - 1 : v); }
/* the sprite's words (the HRM's SPRxPOS, SPRxCTL and data): a row is two fetches of pw words, the image in each one's first;
 * the window's own image (SetPointer: Pointer 74, PtrHeight 78, XOffset 80, YOffset 81) is copied in every frame */
static void pointer(void)
{
    struct st *s = S;
    if (!s->pt)
        return;
    u32 data = s->win ? P32(s->win, 74) : 0, n = PROWS, fm = s->own ? 0 : *T->sprfm, ww = fm == 0xC ? 4 : fm ? 2 : 1;
    s32 x = s->x >> s->sx, y = s->y >> s->sy;
    if (data && ((data & 1) || !mem(data)))
        data = 0;
    if (data) {
        n = P8(s->win, 78), x += (s8)P8(s->win, 80), y += (s8)P8(s->win, 81);
        if (n > PMAX)
            n = PMAX;
    }
    u16 *d = (u16 *)s->spr;
    if (data || data != s->data || ww != s->pw) {
        const u16 *im = data ? (const u16 *)data + 2 : arrow[0];
        for (u32 i = 0; i < 2 * ww * (n + 1); i++)
            d[2 * ww + i] = i % ww || i >= 2 * ww * n ? 0 : im[i / ww];
        s->data = data, s->pw = (u8)ww;
    }
    u32 v0 = (u32)(0x2C + y), h = (u32)(0x81 + x), v1;
    if ((s32)v0 < 0)
        v0 = 0;
    v1 = v0 + n;
    d[0] = (u16)((v0 & 0xFF) << 8 | (h >> 1 & 0xFF));
    d[ww] = (u16)((v1 & 0xFF) << 8 | (v0 >> 8 & 1) << 2 | (v1 >> 8 & 1) << 1 | (h & 1));
}

static void colours_back(void);
static void cop1(u32 a, u32 b);
static void cop1_reset(void);
/* a dead-end alert stays five seconds, and the program goes on; then the display is its own again, unless it took list 1 meanwhile.
 * (The memory: with the next question. An interrupt does not free any) */
static void dead(void)
{
    struct st *s = S;
    if (T->n == s->fn)
        return;
    s->fn = T->n;
    int seen = INTREQR & COPER;
    INTREQ = COPER;
    s->miss++;
    s->cmiss = seen ? 0 : s->cmiss + 1;
    if (s->cmiss > 3)
        s->miss = 252;                  /* not our list any more */
    if (s->miss == 250)
        cop1_reset();
    if (s->miss < 251)
        return;
    if (s->miss == 251) {
        cop1(0x008A0000, 0xFFFFFFFE);
        colours_back();
        DMACON = DMAS & (u16)~s->dma;
    }
    s->dead = 2;
    T->hook = 0;
    T->update();
}

static u32 hook(u32 chain)
{
    struct st *s = S;
    if (s->dead) {
        dead();
        return 0;
    }
    for (int n = 0; chain && n < 64; n++, chain = P32(chain, 0)) {      /* (InputEvent: class 4, code 6, qualifier 8, x 10, y 12) */
        u32 cls = P8(chain, 4), c = P16(chain, 6), q = P16(chain, 8);
        if (cls == 1)
            put((u16)c, (u16)q);
        if (cls != 2)
            continue;
        s16 dx = (s16)P16(chain, 10), dy = (s16)P16(chain, 12);
        if (dx || dy) {
            s->x = clip(s->x + dx, s->sw), s->y = clip(s->y + dy, s->sh);
            put(MOVE, (u16)q);
        }
        if ((c & 0x7F) == LMB || (c & 0x7F) == RMB)
            put((u16)c, (u16)q);
    }
    pointer();
    return s->alert;
}

/* ---- the beam, the Copper's first list ---- */
static void beam(void)                  /* to the next frame, interrupts or not (100 ms at most) */
{
    u32 last = 0;
    for (u32 it = 0; it < 400000; it++) {
        u32 l = *(volatile u32 *)0xDFF004 >> 8 & 0x7FF;
        if (l < last)
            return;
        last = l;
    }
}
static volatile u32 *list1(void)        /* (through a register: the compiler takes an address this low for a null pointer's) */
{
    u32 a = TT_COP1;
    __asm__("" : "+r"(a));
    return (volatile u32 *)a;
}
static void cop1(u32 a, u32 b)          /* list 1 in place, its first instruction last */
{
    volatile u32 *c = list1();
    c[1] = b;
    c[2] = 0xFFFFFFFE;
    c[0] = a;
}
#define PROBE() cop1(0x009C8010, 0x008A0000)    /* INTREQ: SETCLR COPER; then on to list 2 */
#define PLAIN() cop1(0x008A0000, 0xFFFFFFFE)
/* back to list 1 as ZINE made it, the display's state (which a blank display's list does not set) before its jump for one frame */
static void cop1_reset(void)
{
    volatile u32 *c = list1();
    u32 i = 0;
    c[i++] = 0x01000200, c[i++] = 0x01040000, c[i++] = 0x01080000, c[i++] = 0x010A0000;
    if (T->chips[0])
        c[i++] = 0x01FC0000 | *T->sprfm, c[i++] = 0x01060C00, c[i++] = 0x010C0011;
    c[i] = 0x008A0000;                  /* (32 bytes at most; nothing is read after the jump) */
    COP1LC = TT_COP1;
}

/* a frame of the wait: 0 when the question can no longer be seen or answered */
static int tick(void)
{
    struct st *s = S;
    if (*T->on)
        X(Gfx, -270, 0, 0, 0, 0);       /* WaitTOF: the other tasks run */
    else
        beam();
    if (T->n != s->fn)
        s->fn = T->n, s->miss = 0;
    else if (++s->miss >= 3)
        return 0;
    if (INTREQR & COPER)
        INTREQ = COPER, s->cmiss = 0;
    else if (++s->cmiss >= 3)
        s->gone = 1;
    return !s->gone && !(INTENAR & COPER);
}

/* the colour registers: read back on AGA (BPLCON2's RDRAM, BPLCON3's LOCT for the low halves), else as the screen's ColorMap has them */
static void colours(void)
{
    struct st *s = S;
    const u8 *sc = (const u8 *)*T->shown, *cm = sc ? (const u8 *)P32(sc, 48) : 0;
    if (T->chips[0]) {
        u16 i = irq_off();
        BPLCON2 = 0x0124;
        for (int k = 0; k < 64; k++) {
            BPLCON3 = k & 1 ? 0x0200 : 0;
            (k & 1 ? s->lo : s->hi)[k >> 1] = COLOR(k >> 1) & 0xFFF;
        }
        BPLCON3 = 0x0C00;
        BPLCON2 = 0x0024;
        irq_on(i);
        s->known = 2;
    } else if (mem((u32)cm) && mem(P32(cm, 4)) && P16(cm, 2) >= 32) {
        zl_copy(s->hi, (const void *)P32(cm, 4), 64);
        s->known = 1;
    }
}
static void colours_back(void)
{
    struct st *s = S;
    for (int i = s->own ? 0 : 17; i < 20; i == 3 ? i = 17 : i++) {
        if (s->known || !i)             /* (OCS and no screen: black; the program's own writes cannot be read there) */
            COLOR(i) = s->hi[i];
        if (s->known == 2) {
            BPLCON3 = 0x0E00;
            COLOR(i) = s->lo[i];
            BPLCON3 = 0x0C00;
        }
    }
}

static void end(void)
{
    struct st *s = S;
    if (!s)
        return;
    if (s->dead != 2) {
        if (s->win)
            X(Int, -72, 0, 0, (u32)s->win, 0), s->win = 0;      /* CloseWindow */
        if (s->own && !s->gone) {
            cop1_reset();
            beam();
        } else if (s->save) {           /* what was under it, when it is still that screen's */
            u32 *sc = (u32 *)P32(Int, 60);
            while (sc && sc != (u32 *)s->sc)
                sc = (u32 *)*sc;
            u32 bm = sc ? P32(P32(s->sc, 80), 4) : 0, n = (u32)s->bw >> 3, p = s->save;
            if (bm && P32(bm, 8) == s->p0)
                for (u32 k = 0; k < s->depth; k++)
                    for (int y = s->by; y < s->by + s->bh; y++, p += n)
                        zl_copy((void *)(s->pl[k] + (u32)y * s->bpr + ((u32)s->bx >> 3)), (const void *)p, n);
        }
        if (s->pt && !s->own)
            T->spr0(0);
        PLAIN();
        if (s->own || (s->pt && s->depth < 5))
            colours_back();
        DMACON = DMAS & (u16)~s->dma;
        if (!(INTENAR & COPER))
            INTREQ = COPER;
        if (s->pt)
            T->x = s->ox, T->y = s->oy;
        T->hook = 0;
        T->update();
        if (s->pt)
            beam();                     /* (sprite DMA is off its words) */
    }
    freem(s->save, s->savesz);
    freem(s->chip, s->chipsz);
    S = 0;
    freem((u32)s, sizeof *s);
    busy = 0;
}

/* the question's memory, the vertical blank and list 1 looked at; 0: it cannot be asked */
static int begin(void)
{
    if (S && S->dead)
        end();
    u16 i = irq_off();
    u8 up = busy;
    int was = up || never;
    busy = 1;
    irq_on(i);
    if (was) {
        busy = up;
        return 0;
    }
    struct st *s = (struct st *)alloc(sizeof *s, MEMF_PUBLIC | MEMF_CLEAR);
    if (!s) {
        busy = 0;
        return 0;
    }
    s->dma = DMACONR & DMAS;
    s->sel = s->drawn = -1;
    s->alert = 1;
    s->ox = T->x, s->oy = T->y;
    s->fn = T->n;
    S = s;
    int ok = 0;
    if (!(INTENAR & COPER)) {
        T->hook = hook;
        T->update();
        PROBE();
        INTREQ = COPER;
        DMACON = 0x8280;
        for (int k = 0; k < 4 && ok != 3; k++) {
            beam();
            ok |= (T->n != s->fn) | (INTREQR & COPER ? 2 : 0);
        }
        s->gone = !(ok & 2);
    }
    if (ok == 3)
        return 1;
    end();
    return 0;
}

/* ---- drawing, by the CPU ---- */
static void fill(int x0, int y0, int x1, int y1, u32 pen)      /* x1, y1: not in it */
{
    struct st *s = S;
    u32 a = (u32)x0 >> 3, b = (u32)(x1 - 1) >> 3;
    u8 ma = (u8)(0xFF >> (x0 & 7)), mb = (u8)(0xFF << (7 - ((x1 - 1) & 7)));
    for (u32 k = 0; k < s->depth; k++)
        for (int y = y0; y < y1; y++) {
            u8 *d = (u8 *)(s->pl[k] + (u32)y * s->bpr), v = pen >> k & 1 ? 0xFF : 0;
            for (u32 i = a; i <= b; i++) {
                u8 m = (u8)((i == a ? ma : 0xFF) & (i == b ? mb : 0xFF));
                d[i] = (u8)((d[i] & ~m) | (v & m));
            }
        }
}
/* text in the system's font (topaz 8: GfxBase DefaultFont), its top left corner at x, y */
static void text(int x, int y, const char *t, u32 n, u32 pen)
{
    struct st *s = S;
    const u8 *tf = (const u8 *)P32(Gfx, ZO_GfxBase_DefaultFont);
    u8 first = P8(tf, ZO_TextFont_tf_LoChar), last = P8(tf, ZO_TextFont_tf_HiChar);
    for (; n--; t++, x += 8) {
        u8 c = (u8)*t;
        if (c < first || c > last)
            c = ' ';
        u32 at = P16(P32(tf, ZO_TextFont_tf_CharLoc) + 4 * (u32)(c - first), 0);
        const u8 *g = (const u8 *)P32(tf, ZO_TextFont_tf_CharData) + (at >> 3);
        for (int r = 0; r < 8; r++, g += P16(tf, ZO_TextFont_tf_Modulo)) {
            u32 b = ((u32)(g[0] << 8 | g[1]) << (at & 7) & 0xFF00) >> (x & 7);
            for (u32 k = 0; k < s->depth; k++) {
                u8 *d = (u8 *)(s->pl[k] + (u32)(y + r) * s->bpr + ((u32)x >> 3));
                if (pen >> k & 1)
                    d[0] |= (u8)(b >> 8), d[1] |= (u8)b;
                else
                    d[0] &= (u8)~(b >> 8), d[1] &= (u8)~b;
            }
        }
    }
}
static void bevel(int x0, int y0, int x1, int y1, u32 a, u32 b)
{
    fill(x0, y0, x1, y0 + 1, a), fill(x0, y0, x0 + 1, y1, a);
    fill(x0, y1 - 1, x1, y1, b), fill(x1 - 1, y0, x1, y1, b);
}
static void button(int i, int in)
{
    struct st *s = S;
    struct but *b = &s->but[i];
    int x = s->bx + b->x, y = s->by + b->y;
    fill(x, y, x + b->w, y + 13, in ? s->fill : s->bg);
    bevel(x, y, x + b->w, y + 13, in ? s->shadow : s->shine, in ? s->shine : s->shadow);
    text(x + (b->w - 8 * b->n) / 2, y + 3, b->s, b->n, in ? s->ftext : s->text);
}
static void draw(void)
{
    struct st *s = S;
    int x = s->bx, y = s->by, w = s->bw;
    u32 n = zl_strlen(s->title), most = (u32)(w - 16) >> 3;
    fill(x, y, x + w, y + s->bh, s->bg);
    fill(x, y, x + w, y + 11, s->fill);
    bevel(x, y, x + w, y + s->bh, s->shine, s->shadow);
    fill(x, y + 11, x + w, y + 12, s->shadow);
    text(x + 8, y + 2, s->title, n < most ? n : most, s->ftext);
    for (int i = 0; i < s->nitem; i++)
        text(x + 16 + s->it[i].x, y + 17 + s->it[i].y, s->it[i].s, s->it[i].n, s->text);
    for (int i = 0; i < s->nbut; i++)
        button(i, 0);
}

/* ---- the layout ---- */
static void add(int x, int y, const char *t, u32 n)
{
    struct st *s = S;
    if (s->nitem < NITEM)
        s->it[s->nitem++] = (struct item){ (s16)x, (s16)y, (u16)n, t };
}
static void lines(u32 cols)             /* the body's lines; a long one goes on below, from a space when it has one */
{
    struct st *s = S;
    int y = 0;
    s->nitem = 0;
    for (const char *t = s->body; *t; y += 9) {
        u32 n = 0, sp = 0;
        while (t[n] && t[n] != '\n' && n < cols) {
            if (t[n] == ' ')
                sp = n;
            n++;
        }
        if (n == cols && t[n] && t[n] != '\n' && t[n] != ' ' && sp)
            n = sp;
        add(0, y, t, n);
        t += n;
        if (*t == '\n' || *t == ' ')
            t++;
    }
}
/* the box for W x H pixels at most; 0: too big for that. force: cut to it */
static int layout(s32 W, s32 H, int force)
{
    struct st *s = S;
    s32 w = 160, tw = 0, th = 8, bw = 8 * (s->nbut - 1);
    if (s->body[0])
        lines((u32)(W - 32) >> 3);
    for (int i = 0; i < s->nitem; i++) {
        struct item *it = &s->it[i];
        if (force && it->y > H - 54) {
            s->nitem = (u8)i;
            break;
        }
        if (force && it->x + 8 * it->n > W - 32)
            it->n = it->x < W - 32 ? (u16)((u32)(W - 32 - it->x) >> 3) : 0;
        if (it->x + 8 * it->n > tw) tw = it->x + 8 * it->n;
        if (it->y + 8 > th) th = it->y + 8;
    }
    u32 most = force ? ((u32)(W - 32) / s->nbut - 24) >> 3 : 255;
    for (int i = 0; i < s->nbut; i++) {
        struct but *b = &s->but[i];
        b->w = (s16)(8 * b->n + 16), bw += b->w;
    }
    if (force && bw > W - 24) {
        bw = 8 * (s->nbut - 1);
        for (int i = 0; i < s->nbut; i++) {
            struct but *b = &s->but[i];
            if (b->n > most)
                b->n = (u16)most;
            b->w = (s16)(8 * b->n + 16), bw += b->w;
        }
    }
    if (tw + 32 > w) w = tw + 32;
    if (bw + 24 > w) w = bw + 24;
    tw = 8 * (s32)zl_strlen(s->title) + 16;
    if (tw > w) w = tw < W ? tw : W;
    w = (w + 15) & ~15;
    s->bw = (s16)w, s->bh = (s16)(17 + th + 8 + 13 + 5);
    if (w > W || s->bh > H)
        return 0;
    s32 gap = s->nbut > 1 ? (w - 24 - bw + 8 * (s->nbut - 1)) / (s->nbut - 1) : 0, x = s->nbut > 1 ? 12 : (w - s->but[0].w) / 2;
    for (int i = 0; i < s->nbut; i++) {
        s->but[i].x = (s16)x, s->but[i].y = (s16)(s->bh - 18);
        x += s->but[i].w + gap;
    }
    return 1;
}

/* ---- where it lies ---- */
static u32 lum(u32 c) { return 2 * (c >> 8 & 15) + 5 * (c >> 4 & 15) + (c & 15); }
/* on the program's screen: when that is an Intuition screen whose list runs, plain planes from their corner, with two pens
 * that can be told apart, the pointer's sprite still the pointer's, and room for the box */
static int on_screen(void)
{
    struct st *s = S;
    u8 *sc = (u8 *)*T->shown;
    u32 *q = (u32 *)P32(Int, 60);
    while (q && q != (u32 *)sc)
        q = (u32 *)*q;
    if (!q || !(s->dma & 0x0100) || !(s->dma & 0x0200))
        return 0;
    u16 *c = (u16 *)P32(sc, TT_LIST);
    u32 ri = P32(sc, 80), bm = ri ? P32(ri, 4) : 0;
    if (!c || !mem(bm) || P32(ri, 8) || P32(sc, 72) || P32(sc, 64) || P16(sc, 10) || c[40] != 0x100 || (c[41] & 0x0C40) ||
        (c[50] == 0x1FC && (c[51] & 0x4000)))   /* (RasInfo's offsets, the ViewPort's, its user list, the top edge; HAM, two playfields...) */
        return 0;
    s32 h = P16(bm, 2), most = (T->chips[2] ? 256 : 200) << (c[41] >> 2 & 1);
    s->sx = c[41] >> 15, s->sy = c[41] >> 2 & 1;
    s->sw = (s16)P16(sc, 12), s->sh = (s16)P16(sc, 14);
    if (s->sw > 320 << s->sx) s->sw = (s16)(320 << s->sx);
    if (s->sh > h) s->sh = (s16)h;
    if (s->sh > most) s->sh = (s16)most;
    s->depth = P8(bm, 5) < 8 ? P8(bm, 5) : 8, s->bpr = P16(bm, 0), s->p0 = P32(bm, 8);
    for (u32 k = 0; k < s->depth; k++)
        if (!((s->pl[k] = P32(bm, 8 + 4 * k)) && (mem(s->pl[k]) & 2)))
            return 0;
    u32 a = 0, b = 0;
    for (u32 i = 1; i < (s->depth < 5 ? 1u << s->depth : 32); i++) {
        if (lum(s->hi[i]) < lum(s->hi[a])) a = i;
        if (lum(s->hi[i]) > lum(s->hi[b])) b = i;
    }
    if (!s->known || !s->depth || lum(s->hi[b]) < lum(s->hi[a]) + 50 || !layout(s->sw, s->sh, 0) || !T->spr0(0))
        return 0;
    s->bg = s->ftext = (u8)b, s->text = s->shine = s->shadow = s->fill = (u8)a;
    /* does the Copper run that list? Its eighth sprite's high word lends its place for a frame */
    u32 *l = (u32 *)(c + 28), was = *l, seen = 0;
    PLAIN();
    beam();
    INTREQ = COPER;
    *l = 0x009C8010;
    for (int k = 0; k < 2 && !seen; k++)
        beam(), seen = INTREQR & COPER;
    if (*l == 0x009C8010)
        *l = was;
    PROBE();
    INTREQ = COPER;
    if (!seen)
        return 0;
    s->bx = (s16)((s->sw - s->bw) / 2 & ~7), s->by = (s16)((s->sh - s->bh) / 2);
    s->savesz = ((u32)s->bw >> 3) * (u32)s->bh * s->depth;
    s->save = alloc(s->savesz, MEMF_PUBLIC);
    s->chip = s->save ? alloc(s->chipsz = SPRSZ, 2 | MEMF_CLEAR) : 0;
    if (!s->chip)
        return 0;
    s->spr = s->chip;
    X(Gfx, -228, 0, 0, 0, 0);           /* WaitBlit */
    u32 p = s->save, n = (u32)s->bw >> 3;
    for (u32 k = 0; k < s->depth; k++)
        for (int y = s->by; y < s->by + s->bh; y++, p += n)
            zl_copy((void *)p, (const void *)(s->pl[k] + (u32)y * s->bpr + ((u32)s->bx >> 3)), n);
    return 1;
}

static const u16 cols[7] = { 0xAAA, 0x000, 0xFFF, 0x68B, 0xE44, 0x000, 0xEEC };   /* a screen's first four (defcol.h) and 17-19 */
/* a display of our own, hires: planes for the rows by to by + rows only, a row of zeros for the others of a question's. col: an
 * alert's one colour, else 0 */
static int own_planes(u32 rows, u32 depth)
{
    struct st *s = S;
    freem(s->save, s->savesz), s->save = 0;
    s->chipsz = SPRSZ + LISTSZ + 80 * (rows * depth + 1);
    if (!(s->chip = alloc(s->chipsz, 2 | MEMF_CLEAR)))
        return 0;
    s->spr = s->chip;
    s->own = 1, s->sx = 1, s->sy = 0, s->sw = 640, s->sh = T->chips[2] ? 256 : 200;
    s->depth = depth, s->bpr = 80;
    for (u32 k = 0; k < depth; k++)
        s->pl[k] = s->chip + SPRSZ + LISTSZ + 80 * (rows * k + 1) - 80 * (u32)s->by;
    return 1;
}
static u16 *planes(u16 *l, const u32 *p, u32 n)
{
    for (u32 k = 0; k < n; k++)
        *l++ = (u16)(0xE0 + 4 * k), *l++ = (u16)(p[k] >> 16), *l++ = (u16)(0xE2 + 4 * k), *l++ = (u16)p[k];
    return l;
}
#define M(r, v) (*l++ = (r), *l++ = (u16)(v))
static void own_show(u32 rows, u32 col)
{
    struct st *s = S;
    u16 *l = (u16 *)(s->chip + SPRSZ);
    u32 blank = s->chip + SPRSZ + LISTSZ, zero[2] = { blank, blank }, top[2];
    for (u32 k = 0; k < 2; k++)
        top[k] = s->pl[k] + 80 * (u32)s->by;
    M(0x09C, 0x8010);
    for (int i = 0; i < 8; i++) {
        u32 p = i || !s->pt ? 0x0B80 : s->spr;  /* (blob.h ZNULLSPR) */
        M(0x120 + 4 * i, p >> 16), M(0x122 + 4 * i, p);
    }
    u32 y1 = 0x2C + (col ? rows : (u32)s->sh);
    M(0x08E, 0x2C81), M(0x090, (y1 & 0xFF) << 8 | 0xC1), M(0x092, 0x3C), M(0x094, 0xD4);
    M(0x100, 0x8200 | s->depth << 12), M(0x102, 0), M(0x104, 0x24);
    if (T->chips[0])
        M(0x1FC, 0), M(0x106, 0x0C00), M(0x10C, 0x0011);
    if (col) {
        M(0x180, 0), M(0x182, col);
    } else
        for (int i = 0; i < 7; i++)
            M(0x180 + 2 * (i < 4 ? i : i + 13), cols[i]);
    u32 mod = col ? 0 : (u32)-80;
    M(0x108, mod), M(0x10A, mod);
    l = planes(l, col ? top : zero, s->depth);
    if (!col) {                         /* the box's rows: from after the line before it to after its last one */
        M((0x2B + s->by) << 8 | 0xDF, 0xFFFE);
        M(0x108, 0), M(0x10A, 0);
        l = planes(l, top, 2);
        M((0x2B + s->by + s->bh) << 8 | 0xDF, 0xFFFE);
        M(0x108, mod), M(0x10A, mod);
        l = planes(l, zero, 2);
    }
    *(u32 *)l = 0xFFFFFFFE;
    COP1LC = s->chip + SPRSZ;
    DMACON = 0x8000 | DMAS;
}

/* ---- a question ---- */
/* laid out, drawn, its window opened (its port gets the keys and buttons: who waits for it wakes); 0: it cannot be */
static int show(u32 idcmp)
{
    struct st *s = S;
    u8 *sc;
    colours();
    if (on_screen()) {
        s->sc = sc = (u8 *)*T->shown;
        if (!(s->ox | s->oy))           /* (nobody has listened yet) */
            s->ox = (s16)(s->sw / 2), s->oy = (s16)(s->sh / 2);
        s->x = clip(s->ox, s->sw), s->y = clip(s->oy, s->sh);
    } else {
        s32 h = 200;
        if (!layout(600, h, 0) && !layout(600, h, 1))
            return 0;
        s32 most = ((T->chips[2] ? 256 : 200) - s->bh) / 2;
        s->by = (s16)(most < 211 - s->bh ? most : 211 - s->bh), s->bx = (s16)((640 - s->bw) / 2 & ~7);
        if (!own_planes((u32)s->bh, 2))
            return 0;
        s->bg = 0, s->text = s->shadow = 1, s->shine = s->ftext = 2, s->fill = 3;
        sc = s->fake;
        P16(sc, 12) = (u16)s->sw, P16(sc, 14) = (u16)s->sh;
        s->x = (s16)(s->bx + s->bw / 2), s->y = (s16)(s->by + s->bh / 2);
    }
    u32 tags[] = { 0x80000070, (u32)sc, 0x80000064, (u32)s->bx, 0x80000065, (u32)s->by, 0x80000066, (u32)s->bw, 0x80000067,
                   (u32)s->bh, 0x8000006A, idcmp, 0 };
    s->win = (u8 *)X(Int, -606, 0, 0, 0, (u32)tags);
    if (!s->win)
        return 0;
    P32(s->win, 32) = (u32)s->title;
    for (int i = 0; i < s->nbut; i++) { /* the window's gadgets, for a program that looks */
        u8 *g = s->gad[i];
        struct but *b = &s->but[i];
        P32(g, 0) = i + 1 < s->nbut ? (u32)(g + GAD) : 0;
        P16(g, 4) = (u16)b->x, P16(g, 6) = (u16)b->y, P16(g, 8) = (u16)b->w, P16(g, 10) = 13;
        P16(g, 14) = 1, P16(g, 16) = 1; /* GACT_RELVERIFY, GTYP_BOOLGADGET */
        P16(g, 38) = b->id;
    }
    P32(s->win, 62) = (u32)s->gad[0];
    draw();
    s->pt = 1;
    u16 i = irq_off();
    T->x = s->x, T->y = s->y;
    s->nev = 0;
    s->alert = 0;
    pointer();
    irq_on(i);
    if (s->own)
        own_show((u32)s->bh, 0);
    else {
        if (s->depth < 5)
            for (int k = 4; k < 7; k++)
                COLOR(13 + k) = cols[k];
        T->spr0(s->spr);
        DMACON = 0x8020;
    }
    return 1;
}
static int hit(int x, int y)
{
    struct st *s = S;
    for (int i = 0; i < s->nbut; i++) {
        struct but *b = &s->but[i];
        if ((u32)(x - s->bx - b->x) < (u32)b->w && (u32)(y - s->by - b->y) < 13)
            return i;
    }
    return -1;
}
static void press(int i)
{
    struct st *s = S;
    if (i == s->drawn)
        return;
    if (s->drawn >= 0)
        button(s->drawn, 0);
    if (i >= 0)
        button(i, 1);
    s->drawn = (s8)i;
}
/* the events that have come: the answer, or -2 */
static s32 work(void)
{
    struct st *s = S;
    struct tev e;
    while (take(&e)) {
        if ((e.code == 0x34 || e.code == 0x35) && (e.qual & QUAL_LCOMMAND))     /* Left Amiga+V and B: the left and the right one */
            return s->but[e.code == 0x34 ? 0 : s->nbut - 1].id;
        int at = hit(e.x, e.y);
        if (e.code == LMB)
            s->sel = (s8)at;
        if (s->sel >= 0)
            press(at == s->sel ? at : -1);
        if (e.code == (LMB | UP)) {
            int was = s->sel;
            s->sel = -1;
            press(-1);
            if (was >= 0 && was == at)
                return s->but[at].id;
        }
    }
    return -2;
}

static const char *words(u32 f, u32 *args, char *to, u32 max)   /* RawDoFmt */
{
    struct st *s = S;
    if (mem(f)) {
        s->out[0] = (u32)to, s->out[1] = (u32)to + max - 1;
        extern void tz_put(void);
        u32 r[14] = { [A(0)] = f, [A(1)] = *args, [A(2)] = (u32)tz_put, [A(3)] = (u32)s->out };
        *args = zl_call(zl_sys, -522, r);
    }
    return to;
}
static int buttons(void)                /* lab: "Yes|No|Cancel"; their ids 1, 2 ... and the last one 0 */
{
    struct st *s = S;
    const char *t = s->lab;
    for (;;) {
        u32 n = 0;
        while (t[n] && t[n] != '|')
            n++;
        struct but *b = &s->but[s->nbut++];
        b->s = t, b->n = (u16)n;
        if (!t[n] || s->nbut == NBUT)
            break;
        b->id = s->nbut;
        t += n + 1;
    }
    return 1;
}
static const char *title(u32 win, u32 t)
{
    if (!mem(t))
        t = mem(win) ? P32(win, 32) : 0;
    return mem(t) ? (const char *)t : "System Request";
}
static int easy(u32 win, u32 es, u32 idcmp, u32 args)
{
    static const u32 none[8];
    if (!begin())
        return 0;
    struct st *s = S;
    u32 a = mem(args) ? args : (u32)none;
    s->title = title(win, P32(es, 8));
    words(P32(es, 12), &a, s->body, sizeof s->body);
    words(P32(es, 16), &a, s->lab, sizeof s->lab);
    buttons();
    s->user = idcmp;
    if (show(idcmp | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY))
        return 1;
    end();
    return 0;
}
/* an IntuiText (LeftEdge 4, TopEdge 6, IText 12, NextText 16) */
static int autor(const u32 *a)
{
    s32 x0 = 32767, y0 = 32767;
    if (!begin())
        return 0;
    struct st *s = S;
    s->title = title(a[0], 0);
    for (u32 t = a[1], n = 0; mem(t) && n < NITEM; t = P32(t, 16), n++)
        if (mem(P32(t, 12))) {
            add((s16)P16(t, 4), (s16)P16(t, 6), (const char *)P32(t, 12), zl_strlen((const char *)P32(t, 12)));
            if ((s16)P16(t, 4) < x0) x0 = (s16)P16(t, 4);
            if ((s16)P16(t, 6) < y0) y0 = (s16)P16(t, 6);
        }
    for (int i = 0; i < s->nitem; i++)
        s->it[i].x = (s16)(s->it[i].x - x0), s->it[i].y = (s16)(s->it[i].y - y0);
    for (int i = 2; i < 4; i++) {
        u32 t = mem(a[i]) ? P32(a[i], 12) : 0;
        if (i == 2 && !t)
            continue;
        struct but *b = &s->but[s->nbut++];
        b->s = mem(t) ? (const char *)t : "Cancel", b->n = (u16)zl_strlen(b->s), b->id = i == 2;
    }
    s->pos = a[4], s->neg = a[5];
    s->user = s->pos | s->neg;
    if (show(s->user | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY))
        return 1;
    end();
    return 0;
}
/* the window's messages and the events worked: the answer, -1 for a class the caller asked for, -2 for neither; -3: it cannot be
 * answered any more */
static s32 handle(u32 *cls, int wait)
{
    struct st *s = S;
    for (;;) {
        s32 r = work();
        u32 m, port = P32(s->win, 86);
        while (r == -2 && port && (m = X(zl_sys, -372, 0, 0, port, 0))) {       /* GetMsg */
            u32 c = P32(m, 20) & s->user;
            X(zl_sys, -378, 0, 0, 0, m);        /* ReplyMsg */
            if (c) {
                if (mem((u32)cls))
                    *cls = c;
                r = -1;
            }
        }
        if (r != -2 || !wait)
            return r;
        if (!tick())
            return -3;
    }
}

/* DisplayAlert: each string at its own x and y (the baseline's), in topaz 8; amber or red, in a frame, on black. A mouse button
 * answers it, and is waited for to be let go: programs read the button itself next */
static u32 alert(u32 num, u32 str, u32 rows)
{
    if (!mem(str) || !begin())
        return TT_NO;
    struct st *s = S;
    u32 most = T->chips[2] ? 256 : 200;
    s32 r = -1;
    rows &= 0xFFFF;
    rows = rows > most ? most : rows < 24 ? 24 : rows;
    u32 all = rows < 84 ? 84 : rows;    /* (DIWSTOP's line has no bit 8 of its own: $80 and on) */
    colours();
    if (!own_planes(all, 1)) {
        end();
        return TT_NO;
    }
    fill(0, 0, 640, (int)rows, 1), fill(8, 4, 632, (int)rows - 4, 0);
    const u8 *p = (const u8 *)str;
    for (int part = 0; part < NITEM; part++) {
        u32 x = (u32)(p[0] << 8 | p[1]), y = p[2], n = zl_strlen((const char *)p + 3), k = x < 640 ? (640 - x) >> 3 : 0;
        if (y >= 6 && y + 2 <= rows)
            text((int)x, (int)y - 6, (const char *)p + 3, n < k ? n : k, 1);
        p += n + 4;
        if (!*p++)
            break;
    }
    u16 i = irq_off();
    s->nev = 0;
    s->miss = s->cmiss = 0;
    irq_on(i);
    int stop = (num & 0x80000000u) != 0;
    own_show(all, stop ? 0xF00 : 0xFA0);
    if (stop) {
        s->dead = 1;
        return TT_NO;                   /* (said too: the program ends most often) */
    }
    struct tev e;
    u32 held = 0;
    while (r < 0 || held) {
        if (!tick()) {
            if (r < 0)
                r = -2;
            break;
        }
        while (take(&e)) {
            if (r < 0 && (e.code == LMB || e.code == RMB))
                r = e.code == LMB, held = 150;
            else if (r >= 0 && e.code == (u32)(UP | (r ? LMB : RMB)))
                held = 1;
        }
        if (held)
            held--;
    }
    end();
    return r == -2 ? TT_NO : (u32)r;
}

static u32 ask(u32 what, const u32 *a)
{
    if (what == TT_ALERT)
        return alert(a[0], a[1], a[2]);
    u32 cls = 0;
    if (!(what == TT_EASY ? easy(a[0], a[1], mem(a[2]) ? P32(a[2], 0) : 0, a[3]) : autor(a)))
        return TT_NO;
    u32 pos = S->pos;
    s32 r = handle(&cls, 1);
    end();
    if (r == -3)
        return TT_NO;
    if (r == -1) {
        if (what == TT_AUTO)
            return (cls & pos) != 0;
        P32(a[2], 0) = cls;
    }
    return (u32)r;
}

/* ---- Intuition's calls ---- */
static u32 today(u32 win, u32 es, u32 args)    /* said and answered without asking */
{
    u32 r[14] = { [A(0)] = win, [A(1)] = es, [A(3)] = args };
    never = 1;
    u32 v = zl_call(Int, -588, r);
    never = 0;
    return v;
}
u32 tt_build(u32 win, u32 es, u32 idcmp, u32 args)
{
    return mem(es) ? easy(win, es, idcmp, args) ? (u32)S->win : today(win, es, args) : 0;
}
s32 tt_handler(u32 win, u32 *cls, u32 wait)
{
    if (win < 2)
        return (s32)win;
    if (!S || S->win != (u8 *)win)
        return 0;
    s32 r = handle(cls, (u16)wait != 0);
    if (r == -3) {
        u32 es[5] = { 20, 0, (u32)S->title, (u32)"%s", (u32)"%s" }, a[2] = { (u32)S->body, (u32)S->lab };
        r = (s32)today(0, (u32)es, (u32)a);
    }
    return r;
}
void tt_free(u32 win)
{
    if (win > 1 && S && S->win == (u8 *)win)
        end();
}
void tt_start(struct ztui *t)
{
    extern void tz_build(void), tz_handler(void), tz_free(void);
    static const struct { s32 lvo; void (*fn)(void); } c[] = { { -594, tz_build }, { -600, tz_handler }, { -372, tz_free } };
    T = t;
    Gfx = (u8 *)X(zl_sys, -552, 0, 0, 0, (u32)"graphics.library");
    Int = (u8 *)X(zl_sys, -552, 0, 0, 0, (u32)"intuition.library");
    for (int i = 0; i < 3; i++)
        X(zl_sys, -420, (u32)c[i].fn, 0, (u32)c[i].lvo, (u32)Int);      /* SetFunction */
    t->ask = ask;
}
