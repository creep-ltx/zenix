/* SPDX-License-Identifier: GPL-2.0-only */
/* asl.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 15.4): the file, font and
 * screen mode requesters. A disk library like any other: it opens intuition, graphics, gadtools and dos through exec
 * and draws its requesters with GadTools' own gadgets in an ordinary guest window. Written from the asl.library
 * autodoc (asl.doc) and the RKRM (Libraries, "ASL Library") with the NDK 3.2's names and numbers (libraries/asl.h's
 * structures and tags); never from AmigaOS code. Not done (said in docs/d57-zine-guest.md 15): the hooks other than
 * the filter, sorting other than by name, ASLFR_SleepWindow, ASLFO_ModeList and the pen lists (ASLFO_FrontPens). */
#include "zlib.h"

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; zl_call(base, lvo, _r); })
static u8 *Int, *Gfx, *Gt, *Df;
static u32 lib(const char *n, u32 v) { return C(zl_sys, -552, _r[A(1)] = (u32)n, _r[D(0)] = v); }

/* ---- tags (utility's rules: TAG_DONE 0, TAG_IGNORE 1, TAG_MORE 2, TAG_SKIP 3) ---- */
static const u32 *next_tag(const u32 **tp)
{
    for (const u32 *t = *tp; t;) {
        if (t[0] == 0)
            return 0;
        if (t[0] == 1) { t += 2; continue; }
        if (t[0] == 2) { t = (const u32 *)t[1]; continue; }
        if (t[0] == 3) { t += 2 + 2 * t[1]; continue; }
        *tp = t + 2;
        return t;
    }
    return 0;
}

/* ---- the structures (libraries/asl.h) ---- */
#define ASL_TB 0x80080000u
#define ASL_FileRequest 0
#define ASL_FontRequest 1
#define ASL_ScreenModeRequest 2
#define FR_File 4
#define FR_Drawer 8
#define FR_LeftEdge 22
#define FR_NumArgs 32
#define FR_ArgList 36
#define FR_UserData 40
#define FR_Pattern 52
#define FR_SIZEOF 56
#define FO_Attr 8
#define FO_FrontPen 16
#define FO_BackPen 17
#define FO_DrawMode 18
#define FO_UserData 20
#define FO_LeftEdge 24
#define FO_TAttr 32
#define FO_SIZEOF 44
#define SM_DisplayID 0
#define SM_DisplayWidth 4
#define SM_DisplayHeight 8
#define SM_DisplayDepth 12
#define SM_OverscanType 14
#define SM_AutoScroll 16
#define SM_BitMapWidth 18
#define SM_BitMapHeight 22
#define SM_LeftEdge 26
#define SM_UserData 44
#define SM_SIZEOF 48
#define FRF_DOSAVEMODE 0x20u
#define FRF_DOMULTISELECT 0x08u
#define FRF_DOPATTERNS 0x01u
#define FRF_DRAWERSONLY 0x01u
#define FRF_REJECTICONS 0x04u
#define FOF_FIXEDWIDTHONLY 0x10u
#define FOF_DOFRONTPEN 0x01u            /* (18) the front pen, the back pen, the styles, the draw mode gadgets */
#define FOF_DOBACKPEN 0x02u
#define FOF_DOSTYLE 0x04u
#define FOF_DODRAWMODE 0x08u
#define NDRAWER 256
#define NFILE 108
#define NPAT 64
#define NENT 1000                       /* entries a drawer: more are said once and left out */

struct ent { u8 node[14]; u8 dir; u8 pad; u16 size; char show[64]; char name[NFILE]; };
struct req {
    u8 pub[64];                         /* the public structure: FileRequester, FontRequester, ScreenModeRequester */
    u32 type;
    char file[NFILE], drawer[NDRAWER], pat[NPAT], ppat[2 * NPAT + 2];
    const char *title, *ok, *cancel;
    const u8 *accept, *reject;          /* parsed patterns (ParsePatternNoCase's), the caller's */
    u32 f1, f2, fixed, minh, maxh;
    s16 x, y, w, h;
    u8 *win, *scr;
    u8 wbarg[8];
    char fname[40], ffull[48];          /* the font's name; with .font, as fo_Attr gives it */
    u16 fsize;
    u8 fpen, bpen, style, mode;         /* (18) the font requester's choices: pens, FSF_* styles, JAM1/JAM2/COMPLEMENT */
    char pubname[140];                  /* (21.2) ASLxx_PubScreenName */
    u32 smid, smw, smh, smdepth;        /* (21.2, 25.5) ASLSM_InitialDisplayID, Width, Height and Depth; 0 none */
    u32 smdo, smprop, smmask, smfilter; /* the ASLSM_Do tags' bits, PropertyFlags, PropertyMask, FilterFunc */
    u32 smmin[3], smmax[3];             /* the width, height and depth allowed */
    u16 smos, smas;                     /* the overscan type (1 text .. 4 maximum), AutoScroll */
};

/* ---- small helpers ---- */
static void scopy(char *d, const char *s, u32 n)
{
    u32 i = 0;
    if (s)
        for (; s[i] && i + 1 < n; i++)
            d[i] = s[i];
    d[i] = 0;
}
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int icmp(const char *a, const char *b)
{
    while (*a && lower((u8)*a) == lower((u8)*b))
        a++, b++;
    return lower((u8)*a) - lower((u8)*b);
}
static int endsi(const char *s, const char *e)
{
    u32 a = zl_strlen(s), b = zl_strlen(e);
    return a >= b && !icmp(s + a - b, e);
}
static void num(char *o, u32 v)
{
    char t[12];
    int n = 0;
    do t[n++] = (char)('0' + v % 10); while ((v /= 10) && n < 11);
    while (n) *o++ = t[--n];
    *o = 0;
}
static void cat(char *d, const char *s, u32 n) { u32 l = zl_strlen(d); scopy(d + l, s, n > l ? n - l : 0); }

/* ---- the screen and the window ---- */
#define SC_Width 12
#define SC_Height 14
#define SC_WBorTop 35
#define SC_WBorLeft 36
#define SC_Font 40
#define SC_BitMap 184
#define WD_LeftEdge 4
#define WD_Width 8
#define WD_RPort 50
#define WD_UserPort 86
#define WD_WScreen 46
#define IM_Class 20
#define IM_Code 24
#define IM_IAddress 28
#define IM_Seconds 36
#define IM_Micros 40
#define GG_GadgetID 38
#define GG_SpecialInfo 34
#define IDCMP_GADGETUP 0x40u
#define IDCMP_CLOSEWINDOW 0x200u
#define IDCMP_VANILLAKEY 0x200000u
#define IDCMP_REFRESHWINDOW 0x4u
#define WA(n) (0x80000063u + (n))
#define GTLV_Labels (0x80080000u + 6)
#define GTLV_Top (0x80080000u + 5)
#define GTLV_Selected (0x80080000u + 54)
#define GTLV_ShowSelected (0x80080000u + 53)
#define GTST_String (0x80080000u + 45)
#define GTST_MaxChars (0x80080000u + 46)
#define GTTX_Text (0x80080000u + 11)
#define GTTX_Border (0x80080000u + 57)
enum { BUTTON = 1, CHECKBOX = 2, INTEGER = 3, LISTVIEW = 4, CYCLE = 7, PALETTE = 8, SLIDER = 11, STRING = 12, TEXTK = 13 };
#define GTCB_Checked (0x80080000u + 4)
#define GTCY_Labels (0x80080000u + 14)
#define GTCY_Active (0x80080000u + 15)
#define GTSL_Min (0x80080000u + 38)
#define GTSL_Max (0x80080000u + 39)
#define GTSL_Level (0x80080000u + 40)
#define GTSL_MaxLevelLen (0x80080000u + 41)
#define GTSL_LevelFormat (0x80080000u + 42)
#define GTSL_DispFunc (0x80080000u + 44)
#define GTIN_Number (0x80080000u + 47)
#define GTIN_MaxChars (0x80080000u + 48)
#define GTPA_Depth (0x80080000u + 16)
#define GTPA_Color (0x80080000u + 17)

static u8 *gad_new(u8 *prev, int kind, int x, int y, int w, int h, const char *label, int id, u32 flags, u8 *vi,
                   const u32 *tags)
{
    u8 ng[30];
    for (int i = 0; i < 30; i++) ng[i] = 0;
    P16(ng, 0) = (u16)x, P16(ng, 2) = (u16)y, P16(ng, 4) = (u16)w, P16(ng, 6) = (u16)h;
    P32(ng, 8) = (u32)label;
    P16(ng, 16) = (u16)id;
    P32(ng, 18) = flags;
    P32(ng, 22) = (u32)vi;
    return (u8 *)C(Gt, -30, _r[D(0)] = (u32)kind, _r[A(0)] = (u32)prev, _r[A(1)] = (u32)ng, _r[A(2)] = (u32)tags);
}
static void gset(u8 *g, u8 *w, u32 tag, u32 v)
{
    u32 t[3] = { tag, v, 0 };
    C(Gt, -42, _r[A(0)] = (u32)g, _r[A(1)] = (u32)w, _r[A(2)] = 0, _r[A(3)] = (u32)t);
}
static const char *gstr(u8 *g) { u8 *si = (u8 *)P32(g, GG_SpecialInfo); return si ? (const char *)P32(si, 0) : ""; }

/* the requester's window on the caller's screen (its window's, ASLxx_Screen, ASLxx_PubScreenName's, or the default
 * public one, which SetDefaultPubScreen may make a custom screen: 21.2), centred */
struct box { u8 *scr, *pub; int bl, bt; };
static void box_screen(struct req *q, struct box *b)
{
    b->pub = 0;
    b->scr = q->win ? (u8 *)P32(q->win, WD_WScreen) : q->scr;
    if (!b->scr && q->pubname[0])
        b->scr = b->pub = (u8 *)C(Int, -510, _r[A(0)] = (u32)q->pubname);
    if (!b->scr)
        b->scr = b->pub = (u8 *)C(Int, -510, _r[A(0)] = 0);
    u8 *ta = b->scr ? (u8 *)P32(b->scr, SC_Font) : 0;
    b->bl = b->scr ? P8(b->scr, SC_WBorLeft) : 4;
    b->bt = (b->scr ? P8(b->scr, SC_WBorTop) : 2) + (ta ? P16(ta, 4) : 8) + 1;
}
/* the size asked for (or remembered), on the screen: the inside's width, and *rows, the list's rows, so that the list fills
 * the height beside the other things' (extra); not less than minw and minrows */
static int fit(struct req *q, struct box *b, int iw, int minw, int *rows, int minrows, int extra)
{
    int sw = b->scr ? P16(b->scr, SC_Width) : 640, sh = b->scr ? P16(b->scr, SC_Height) : 256;
    if (q->h > sh - 12) q->h = (s16)(sh - 12);  /* (the screen's bar) */
    if (q->w > sw) q->w = (s16)sw;
    if (q->w > 0) iw = q->w - b->bl - 8;
    if (iw < minw) iw = minw;
    if (q->h > 0) *rows = (q->h - b->bt - extra) / 9;
    if (*rows < minrows) *rows = minrows;
    return iw;
}
static u8 *win_open(struct req *q, struct box *b, int iw, int ih, u8 *glist, const char *title)
{
    int sw = b->scr ? P16(b->scr, SC_Width) : 640, sh = b->scr ? P16(b->scr, SC_Height) : 256;
    int w = iw + b->bl + 4 + 4, h = ih + b->bt + 2 + 2;
    if (q->w > w) w = q->w;
    if (q->h > h) h = q->h;
    int x = q->x >= 0 ? q->x : (sw - w) / 2, y = q->y >= 0 ? q->y : (sh - h) / 2;
    if (q->x < 0 && q->win) {           /* over the caller's window */
        x = (s16)P16(q->win, WD_LeftEdge) + ((s16)P16(q->win, WD_Width) - w) / 2;
        y = (s16)P16(q->win, WD_LeftEdge + 2) + 16;
    }
    if (x + w > sw) x = sw - w;
    if (y + h > sh) y = sh - h;
    if (x < 0) x = 0;
    if (y < 12) y = 12;
    u32 t[] = { WA(1), (u32)x, WA(2), (u32)y, WA(3), (u32)w, WA(4), (u32)h, WA(0x0B), (u32)title,
                WA(7), IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY |      /* (smart refresh: no REFRESHWINDOW) */
                       (q->type == ASL_ScreenModeRequest ? 0x30u : 0),  /* (GADGETDOWN, MOUSEMOVE: the slider's) */
                WA(0x1F), 1, WA(0x20), 1, WA(0x21), 1, WA(0x26), 1, WA(9), (u32)glist,
                b->pub ? WA(0x16) : WA(0x0D), (u32)b->scr, 0 };
    return (u8 *)C(Int, -606, _r[A(0)] = 0, _r[A(1)] = (u32)t);
}
static void win_close(struct req *q, struct box *b, u8 *w, u8 *glist, u8 *vi)
{
    if (w) {
        q->x = (s16)P16(w, WD_LeftEdge), q->y = (s16)P16(w, WD_LeftEdge + 2);
        q->w = (s16)P16(w, WD_Width), q->h = (s16)P16(w, WD_Width + 2);
        C(Int, -72, _r[A(0)] = (u32)w);
    }
    C(Gt, -36, _r[A(0)] = (u32)glist);
    C(Gt, -132, _r[A(0)] = (u32)vi);
    if (b->pub)
        C(Int, -516, _r[A(0)] = 0, _r[A(1)] = (u32)b->pub);
}

/* ---- a list of entries for a list view: Nodes in AllocVec'd memory, sorted (folders first, then by name) ---- */
struct elist { u8 head[14]; struct ent **v; u32 n, cap; };
static void el_free(struct elist *l)
{
    for (u32 i = 0; i < l->n; i++)
        FreeVec(l->v[i]);
    FreeVec(l->v);
    l->v = 0, l->n = l->cap = 0;
}
static struct ent *el_add(struct elist *l, const char *name, int dir)
{
    if (l->n >= NENT)
        return 0;
    if (l->n == l->cap) {
        u32 nc = l->cap ? l->cap * 2 : 64;
        struct ent **nv = (struct ent **)AllocVec(nc * 4, MEMF_PUBLIC);
        if (!nv)
            return 0;
        for (u32 i = 0; i < l->n; i++)
            nv[i] = l->v[i];
        FreeVec(l->v);
        l->v = nv, l->cap = nc;
    }
    struct ent *e = (struct ent *)AllocVec(sizeof *e, MEMF_PUBLIC | MEMF_CLEAR);
    if (!e)
        return 0;
    scopy(e->name, name, sizeof e->name);
    e->dir = (u8)dir;
    l->v[l->n++] = e;
    return e;
}
/* folders first, then by name (a font's sizes by number) */
static int before(const struct ent *a, const struct ent *b)
{
    return a->size != b->size ? a->size < b->size : a->dir != b->dir ? a->dir > b->dir : icmp(a->name, b->name) < 0;
}
/* the Nodes linked in order (Shell's sort on the pointers), each shown as its name with "Drawer" at the right */
static void el_link(struct elist *l, int room)
{
    for (u32 gap = l->n / 2; gap; gap /= 2)
        for (u32 i = gap; i < l->n; i++)
            for (u32 j = i; j >= gap && before(l->v[j], l->v[j - gap]); j -= gap) {
                struct ent *t = l->v[j];
                l->v[j] = l->v[j - gap], l->v[j - gap] = t;
            }
    if (room > (int)sizeof l->v[0]->show - 1)
        room = sizeof l->v[0]->show - 1;
    u8 *h = l->head;
    P32(h, 0) = (u32)(h + 4), P32(h, 4) = 0, P32(h, 8) = (u32)h;
    for (u32 i = 0; i < l->n; i++) {
        struct ent *e = l->v[i];
        int k = 0, nl = (int)zl_strlen(e->name), max = e->dir ? room - 7 : room;
        for (; k < nl && k < max; k++)
            e->show[k] = e->name[k];
        if (e->dir) {
            while (k < room - 6) e->show[k++] = ' ';
            scopy(e->show + k, "Drawer", 7);
        } else
            e->show[k] = 0;
        u8 *n = e->node, *tail = (u8 *)P32(h, 8);
        P32(n, 0) = (u32)(h + 4), P32(n, 4) = (u32)tail, P32(n, 10) = (u32)e->show;
        P32(tail, 0) = (u32)n, P32(h, 8) = (u32)n;
    }
}

/* ---- the file requester ---- */
#define FIB_SIZE 260
static int match(const u8 *pp, const char *name)
{
    return (int)C(zl_dos, -972, _r[D(1)] = (u32)pp, _r[D(2)] = (u32)name);
}
static int vol_list(struct elist *l)    /* the assigns and volumes (dos's list, 15.4) */
{
    u32 dl = C(zl_dos, -654, _r[D(1)] = 16 | 8 | 1);   /* LDF_ASSIGNS | LDF_VOLUMES | LDF_READ */
    for (u32 e = dl; (e = C(zl_dos, -690, _r[D(1)] = e, _r[D(2)] = 16 | 8)) != 0;) {
        const u8 *bs = (const u8 *)(P32(e, 40) << 2);
        char n[40];
        u32 k = bs ? bs[0] : 0;
        if (k > 36) k = 36;
        for (u32 i = 0; i < k; i++) n[i] = (char)bs[1 + i];
        n[k] = ':', n[k + 1] = 0;
        el_add(l, n, 2);
    }
    C(zl_dos, -660, _r[D(1)] = 16 | 8 | 1);
    return 0;
}
static int dir_read(struct req *q, struct elist *l, int *more)
{
    *more = 0;
    u32 lk = C(zl_dos, -84, _r[D(1)] = (u32)q->drawer, _r[D(2)] = (u32)-2);
    if (!lk)
        return -1;
    u8 *fib = (u8 *)AllocVec(FIB_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    int pat = q->pat[0] && (q->f1 & FRF_DOPATTERNS) &&
              (s32)C(zl_dos, -966, _r[D(1)] = (u32)q->pat, _r[D(2)] = (u32)q->ppat, _r[D(3)] = sizeof q->ppat) >= 0;
    if (fib && C(zl_dos, -102, _r[D(1)] = lk, _r[D(2)] = (u32)fib))
        while (C(zl_dos, -108, _r[D(1)] = lk, _r[D(2)] = (u32)fib)) {
            const char *nm = (const char *)fib + 8;
            int dir = (s32)P32(fib, 4) > 0;
            if (!dir && (q->f2 & FRF_DRAWERSONLY))
                continue;
            if (!dir && (q->f2 & FRF_REJECTICONS) && endsi(nm, ".info"))
                continue;
            if (!dir && ((q->accept && !match(q->accept, nm)) || (q->reject && match(q->reject, nm)) ||
                         (pat && !match((const u8 *)q->ppat, nm))))
                continue;
            if (!el_add(l, nm, dir)) {
                *more = 1;
                break;
            }
        }
    FreeVec(fib);
    C(zl_dos, -90, _r[D(1)] = lk);
    return 0;
}
/* the drawer one level up: its parent's Amiga name, or nothing at a volume's top */
static int parent(struct req *q)
{
    u32 lk = C(zl_dos, -84, _r[D(1)] = (u32)q->drawer, _r[D(2)] = (u32)-2), pl = lk ? C(zl_dos, -210, _r[D(1)] = lk) : 0;
    int ok = pl && C(zl_dos, -402, _r[D(1)] = pl, _r[D(2)] = (u32)q->drawer, _r[D(3)] = NDRAWER);
    if (pl) C(zl_dos, -90, _r[D(1)] = pl);
    if (lk) C(zl_dos, -90, _r[D(1)] = lk);
    return ok ? 0 : -1;
}
static void enter(struct req *q, const char *name)
{
    if (!q->drawer[0] || name[zl_strlen(name) - 1] == ':')
        scopy(q->drawer, name, NDRAWER);
    else
        C(zl_dos, -882, _r[D(1)] = (u32)q->drawer, _r[D(2)] = (u32)name, _r[D(3)] = NDRAWER);    /* AddPart */
}

enum { G_LIST = 1, G_DRAWER, G_FILE, G_PAT, G_OK, G_VOL, G_PARENT, G_CANCEL };
static int file_req(struct req *q)
{
    struct box b;
    box_screen(q, &b);
    u8 *vi = (u8 *)C(Gt, -126, _r[A(0)] = (u32)b.scr, _r[A(1)] = 0), *glist = 0;
    if (!vi) {
        if (b.pub) C(Int, -516, _r[A(0)] = 0, _r[A(1)] = (u32)b.pub);
        return 0;
    }
    int pats = (q->f1 & FRF_DOPATTERNS) != 0, rows = 12, iw = fit(q, &b, 304, 240, &rows, 5, 36 + 16 * (2 + pats));
    int lh = rows * 9 + 4, y = 4 + b.bt, x = 4 + b.bl, sy = y + lh + 4, by = sy + 16 + 16 * pats;
    int ih = by - b.bt + 14 + 4, bw = (iw - 3 * 4) / 4;
    struct elist l = { { 0 }, 0, 0, 0 };
    el_link(&l, (iw - 16 - 8) / 8);
    u8 *g = (u8 *)C(Gt, -114, _r[A(0)] = (u32)&glist);
    u32 lt[] = { GTLV_Labels, (u32)l.head, 0 };
    u8 *lv = g = gad_new(g, LISTVIEW, x, y, iw, lh, 0, G_LIST, 0, vi, lt);
    u32 dt[] = { GTST_String, (u32)q->drawer, GTST_MaxChars, NDRAWER - 1, 0 };
    u8 *gd = g = gad_new(g, STRING, x + 64, sy, iw - 64, 12, "Drawer", G_DRAWER, 1, vi, dt);
    u32 ft[] = { GTST_String, (u32)q->file, GTST_MaxChars, NFILE - 1, 0 };
    u8 *gf = g = gad_new(g, STRING, x + 64, sy + 16, iw - 64, 12, "File", G_FILE, 1, vi, ft);
    u8 *gp = 0;
    if (pats) {
        u32 pt[] = { GTST_String, (u32)q->pat, GTST_MaxChars, NPAT - 1, 0 };
        gp = g = gad_new(g, STRING, x + 64, sy + 32, iw - 64, 12, "Pattern", G_PAT, 1, vi, pt);
    }
    by = sy + 16 * (2 + pats) + 2;
    g = gad_new(g, BUTTON, x, by, bw, 14, q->ok ? q->ok : (q->f1 & FRF_DOSAVEMODE) ? "Save" : "OK", G_OK, 0x10, vi, 0);
    g = gad_new(g, BUTTON, x + bw + 4, by, bw, 14, "Volumes", G_VOL, 0x10, vi, 0);
    g = gad_new(g, BUTTON, x + 2 * (bw + 4), by, bw, 14, "Parent", G_PARENT, 0x10, vi, 0);
    g = gad_new(g, BUTTON, x + 3 * (bw + 4), by, iw - 3 * (bw + 4), 14, q->cancel ? q->cancel : "Cancel", G_CANCEL,
                0x10, vi, 0);
    ih = by + 14 + 4 - b.bt;
    u8 *w = g ? win_open(q, &b, iw + 8, ih, glist, q->title ? q->title : "Select a file") : 0;
    if (!w) {
        win_close(q, &b, 0, glist, vi);
        return 0;
    }
    C(Gt, -84, _r[A(0)] = (u32)w, _r[A(1)] = 0);
    C(Int, -462, _r[A(0)] = (u32)gf, _r[A(1)] = (u32)w, _r[A(2)] = 0);    /* typing goes to the file's name */
    int answer = -1, vols = 0, more = 0;
    char *keep = (char *)AllocVec(NFILE + NDRAWER, MEMF_PUBLIC);     /* the fields as they were: back on Cancel */
    if (keep)
        zl_copy(keep, q->file, NFILE), zl_copy(keep + NFILE, q->drawer, NDRAWER);
    u32 lsec = 0, lmic = 0;
    int lord = -1;
    for (int reload = 1; answer < 0;) {
        if (reload) {
            gset(lv, w, GTLV_Labels, ~0u);
            el_free(&l);
            if (vols)
                vol_list(&l);
            else if (dir_read(q, &l, &more) < 0)
                vols = 1, vol_list(&l);       /* a drawer that is not there: the volumes instead */
            if (more && l.n) {       /* the limit said in the list itself */
                l.n--;
                FreeVec(l.v[l.n]);
                el_add(&l, "(more not shown)", 3);
            }
            el_link(&l, (iw - 16 - 8) / 8);
            gset(lv, w, GTLV_Top, 0);
            gset(lv, w, GTLV_Labels, (u32)l.head);
            gset(gd, w, GTST_String, (u32)q->drawer);
            C(Int, -462, _r[A(0)] = (u32)gf, _r[A(1)] = (u32)w, _r[A(2)] = 0);
            lord = -1, reload = 0;
        }
        C(zl_sys, -384, _r[A(0)] = P32(w, WD_UserPort));
        for (u8 *m; answer < 0 && (m = (u8 *)C(Gt, -72, _r[A(0)] = P32(w, WD_UserPort))) != 0;) {
            u32 cl = P32(m, IM_Class), code = P16(m, IM_Code), sec = P32(m, IM_Seconds), mic = P32(m, IM_Micros);
            u8 *ga = (u8 *)P32(m, IM_IAddress);
            C(Gt, -78, _r[A(1)] = (u32)m);
            if (cl == IDCMP_CLOSEWINDOW || (cl == IDCMP_VANILLAKEY && code == 27)) {
                answer = 0;
            } else if (cl == IDCMP_VANILLAKEY && code == 13) {
                answer = 1;
            } else if (cl == IDCMP_GADGETUP) {
                int id = P16(ga, GG_GadgetID);
                if (id == G_LIST && code < l.n) {
                    struct ent *e = l.v[code];
                    int dbl = (int)code == lord && (sec - lsec) * 1000000u + mic - lmic < 600000u;
                    lord = (int)code, lsec = sec, lmic = mic;
                    if (e->dir == 3) {
                    } else if (e->dir == 2) {
                        scopy(q->drawer, e->name, NDRAWER), vols = 0, reload = 1;
                    } else if (e->dir) {
                        enter(q, e->name), reload = 1;
                    } else {
                        scopy(q->file, e->name, NFILE);
                        gset(gf, w, GTST_String, (u32)q->file);
                        if (dbl)
                            answer = 1;
                    }
                } else if (id == G_DRAWER) {
                    scopy(q->drawer, gstr(ga), NDRAWER), vols = 0, reload = 1;
                } else if (id == G_FILE) {
                    scopy(q->file, gstr(ga), NFILE);
                    answer = 1;
                } else if (id == G_PAT) {
                    scopy(q->pat, gstr(ga), NPAT), reload = 1;
                } else if (id == G_OK) {
                    answer = 1;
                } else if (id == G_CANCEL) {
                    answer = 0;
                } else if (id == G_VOL) {
                    vols = 1, reload = 1;
                } else if (id == G_PARENT) {
                    if (vols || parent(q) < 0)
                        vols = 1;
                    reload = 1;
                }
            }
        }
        if (reload)
            continue;
    }
    if (!answer && keep)
        zl_copy(q->file, keep, NFILE), zl_copy(q->drawer, keep + NFILE, NDRAWER);
    if (keep)
        FreeVec(keep);
    if (answer) {                       /* the strings typed but not yet entered count */
        scopy(q->file, gstr(gf), NFILE);
        scopy(q->drawer, gstr(gd), NDRAWER);
        if (gp)
            scopy(q->pat, gstr(gp), NPAT);
    }
    gset(lv, w, GTLV_Labels, ~0u);
    win_close(q, &b, w, glist, vi);
    el_free(&l);
    (void)more;
    return answer;
}

/* ---- the font requester: the names AvailFonts gives, a name's sizes, a sample in the font ---- */
#define AFF_MEMORY 1
#define AFF_DISK 2
static int font_list(struct req *q, struct elist *names, struct elist *sizes, const char *of)
{
    el_free(sizes);
    int n = 0;
    if (!Df)
        Df = (u8 *)lib("diskfont.library", 0);
    u8 *buf = 0;
    u32 bsz = 2048;
    for (int t = 0; Df && t < 4; t++) {
        buf = (u8 *)AllocVec(bsz, MEMF_PUBLIC | MEMF_CLEAR);
        u32 more = buf ? C(Df, -36, _r[A(0)] = (u32)buf, _r[D(0)] = bsz, _r[D(1)] = AFF_MEMORY | AFF_DISK) : 0;
        if (!buf || !more)
            break;
        FreeVec(buf), buf = 0;
        bsz += more + 64;
    }
    if (!buf) {                         /* no diskfont: the font in memory only */
        if (names && !names->n)
            el_add(names, "topaz", 0);
        if (of && !icmp(of, "topaz") && (!q->minh || 8 >= q->minh) && (!q->maxh || 8 <= q->maxh))
            if (el_add(sizes, "8", 0))
                sizes->v[0]->size = 8;
        return 0;
    }
    u32 cnt = P16(buf, 0);
    for (u32 i = 0; i < cnt; i++) {
        u8 *e = buf + 2 + i * 10;
        const char *fn = (const char *)P32(e, 2);
        u32 ys = P16(e, 6);
        u8 fl = e[9];
        char nm[40];
        scopy(nm, fn, sizeof nm);
        if (endsi(nm, ".font"))
            nm[zl_strlen(nm) - 5] = 0;
        if ((q->fixed && (fl & 0x20)) || (q->minh && ys < q->minh) || (q->maxh && ys > q->maxh))
            continue;
        int seen = 0;
        if (names) {
            for (u32 k = 0; k < names->n; k++)
                seen |= !icmp(names->v[k]->name, nm);
            if (!seen)
                el_add(names, nm, 0), n++;
        }
        if (of && !icmp(of, nm)) {
            char s[12];
            num(s, ys);
            seen = 0;
            for (u32 k = 0; k < sizes->n; k++)
                seen |= !icmp(sizes->v[k]->name, s);
            if (!seen && el_add(sizes, s, 0))
                sizes->v[sizes->n - 1]->size = (u16)ys;
        }
    }
    FreeVec(buf);
    return n;
}
/* the row of the size nearest to want */
static int near_size(struct elist *l, u32 want)
{
    int best = 0;
    u32 bd = ~0u;
    for (u32 i = 0; i < l->n; i++) {
        u32 v = l->v[i]->size, d = v > want ? v - want : want - v;
        if (d < bd)
            bd = d, best = (int)i;
    }
    return best;
}
static int byte_size(struct elist *l, int i) { return i >= 0 && i < (int)l->n ? l->v[i]->size : 0; }
static void sample(u8 *w, struct req *q, int x, int y, int iw)
{
    u8 *rp = (u8 *)P32(w, WD_RPort);
    u32 bgp = P8(rp, 26), fgp = bgp == 1 ? 2 : 1;      /* the window's background (RP_BgPen); text in pen 1 */
    C(Gfx, -342, _r[A(1)] = (u32)rp, _r[D(0)] = bgp);
    C(Gfx, -306, _r[A(1)] = (u32)rp, _r[D(0)] = (u32)x, _r[D(1)] = (u32)y, _r[D(2)] = (u32)(x + iw - 1), _r[D(3)] = (u32)(y + 31));
    char fn[48];
    scopy(fn, q->fname, 40);
    cat(fn, ".font", sizeof fn);
    u8 ta[8] = { 0 };
    P32(ta, 0) = (u32)fn, P16(ta, 4) = q->fsize;
    u8 *f = Df ? (u8 *)C(Df, -30, _r[A(0)] = (u32)ta) : (u8 *)C(Gfx, -72, _r[A(0)] = (u32)ta);
    if (!f)
        return;
    u8 *of = (u8 *)P32(rp, 52);
    C(Gfx, -66, _r[A(1)] = (u32)rp, _r[A(0)] = (u32)f);
    u32 opts = q->f1 & (FOF_DOFRONTPEN | FOF_DOBACKPEN | FOF_DOSTYLE | FOF_DODRAWMODE);
    u32 obg = P8(rp, 26), omd = P8(rp, 28);                                      /* (put back after the sample) */
    C(Gfx, -342, _r[A(1)] = (u32)rp, _r[D(0)] = opts ? q->fpen : fgp);
    C(Gfx, -348, _r[A(1)] = (u32)rp, _r[D(0)] = opts ? q->bpen : bgp);           /* SetBPen */
    C(Gfx, -354, _r[A(1)] = (u32)rp, _r[D(0)] = opts ? q->mode : 0);
    C(Gfx, -90, _r[A(1)] = (u32)rp, _r[D(0)] = q->f1 & FOF_DOSTYLE ? q->style : 0, _r[D(1)] = 7);   /* SetSoftStyle */
    static const char s[] = "The quick brown fox";
    C(Gfx, -240, _r[A(1)] = (u32)rp, _r[D(0)] = (u32)x + 2, _r[D(1)] = (u32)y + P16(f, 26) + 2);
    u32 n = sizeof s - 1;
    while (n && C(Gfx, -54, _r[A(1)] = (u32)rp, _r[A(0)] = (u32)s, _r[D(0)] = n) > (u32)iw - 4)
        n--;
    C(Gfx, -60, _r[A(1)] = (u32)rp, _r[A(0)] = (u32)s, _r[D(0)] = n);
    C(Gfx, -90, _r[A(1)] = (u32)rp, _r[D(0)] = 0, _r[D(1)] = 7);
    C(Gfx, -348, _r[A(1)] = (u32)rp, _r[D(0)] = obg);
    C(Gfx, -354, _r[A(1)] = (u32)rp, _r[D(0)] = omd);
    C(Gfx, -66, _r[A(1)] = (u32)rp, _r[A(0)] = (u32)of);
    C(Gfx, -78, _r[A(1)] = (u32)f);
}
enum { F_NAMES = 1, F_SIZES, F_OK, F_CANCEL, F_FPEN, F_BPEN, F_BOLD, F_ITALIC, F_UNDER, F_MODE };
static const char *const modes[] = { "Text", "Text and field", "Complement", 0 };
static int font_req(struct req *q)
{
    struct box b;
    box_screen(q, &b);
    u8 *vi = (u8 *)C(Gt, -126, _r[A(0)] = (u32)b.scr, _r[A(1)] = 0), *glist = 0;
    if (!vi) {
        if (b.pub) C(Int, -516, _r[A(0)] = 0, _r[A(1)] = (u32)b.pub);
        return 0;
    }
    struct elist nm = { { 0 }, 0, 0, 0 }, sz = { { 0 }, 0, 0, 0 };
    font_list(q, &nm, &sz, q->fname);
    if (!sz.n && nm.n) {                /* the initial name not there: the first one */
        scopy(q->fname, nm.v[0]->name, sizeof q->fname);
        font_list(q, 0, &sz, q->fname);
    }
    u32 pens = q->f1 & (FOF_DOFRONTPEN | FOF_DOBACKPEN), sty = q->f1 & FOF_DOSTYLE, dm = q->f1 & FOF_DODRAWMODE;
    int opts = (pens ? 18 : 0) + (sty ? 16 : 0) + (dm ? 18 : 0), rows = 10;     /* (18) the option rows asked for */
    int iw = fit(q, &b, 288, 288, &rows, sty || pens || dm ? 5 : 8, 70 + opts), x = 4 + b.bl, y = 4 + b.bt, lh = rows * 9 + 4;
    int sy = y + lh + 4, oy = sy + 36, by = oy + opts;  /* (the options between the sample and the buttons) */
    el_link(&nm, (iw - 112) / 8);
    el_link(&sz, 6);
    u8 *g = (u8 *)C(Gt, -114, _r[A(0)] = (u32)&glist);
    int ni = 0, si = near_size(&sz, q->fsize);          /* the rows chosen: shown, and in sight */
    u32 want = q->fsize;                /* the size asked for or clicked: kept from font to font where it can be */
    for (u32 k = 0; k < nm.n; k++)
        if (!icmp(nm.v[k]->name, q->fname))
            ni = (int)k;
    u32 t1[] = { GTLV_Labels, (u32)nm.head, GTLV_ShowSelected, 0, GTLV_Selected, (u32)ni, GTLV_Top, (u32)(ni < rows ? 0 : ni - rows + 1), 0 };
    u32 t2[] = { GTLV_Labels, (u32)sz.head, GTLV_ShowSelected, 0, GTLV_Selected, (u32)si, GTLV_Top, (u32)(si < rows ? 0 : si - rows + 1), 0 };
    u8 *ln = g = gad_new(g, LISTVIEW, x, y, iw - 80, lh, 0, F_NAMES, 0, vi, t1);
    u8 *ls = g = gad_new(g, LISTVIEW, x + iw - 72, y, 72, lh, 0, F_SIZES, 0, vi, t2);
    u32 depth = b.scr ? P8(b.scr, SC_BitMap + 5) : 2;
    if (depth > 4)
        depth = 4;                      /* (16 colours at most in a row of 100 pixels) */
    if (q->f1 & FOF_DOFRONTPEN) {
        u32 pt[] = { GTPA_Depth, depth, GTPA_Color, q->fpen, 0 };
        g = gad_new(g, PALETTE, x + 48, oy, 92, 14, "Text", F_FPEN, 0x01, vi, pt);      /* PLACETEXT_LEFT */
    }
    if (q->f1 & FOF_DOBACKPEN) {
        u32 pt[] = { GTPA_Depth, depth, GTPA_Color, q->bpen, 0 };
        g = gad_new(g, PALETTE, x + 196, oy, 92, 14, "Field", F_BPEN, 0x01, vi, pt);
    }
    oy += pens ? 18 : 0;
    if (sty) {
        static const char *const sn[3] = { "Bold", "Italic", "Underlined" };
        static const u8 sb[3] = { 2, 4, 1 };    /* FSF_BOLD, FSF_ITALIC, FSF_UNDERLINED */
        for (int k = 0; k < 3; k++) {
            u32 ct[] = { GTCB_Checked, (q->style & sb[k]) != 0, 0 };
            g = gad_new(g, CHECKBOX, x + k * 88, oy, 26, 11, sn[k], F_BOLD + k, 0x02, vi, ct);  /* PLACETEXT_RIGHT */
        }
        oy += 16;
    }
    if (dm) {
        u32 yt[] = { GTCY_Labels, (u32)modes, GTCY_Active, (q->mode & 3) > 2 ? 2 : q->mode & 3, 0 };
        g = gad_new(g, CYCLE, x + 48, oy, iw - 48, 14, "Mode", F_MODE, 0x01, vi, yt);
    }
    int bw = (iw - 4) / 2;
    g = gad_new(g, BUTTON, x, by, bw, 14, q->ok ? q->ok : "OK", F_OK, 0x10, vi, 0);
    g = gad_new(g, BUTTON, x + bw + 4, by, iw - bw - 4, 14, q->cancel ? q->cancel : "Cancel", F_CANCEL, 0x10, vi, 0);
    u8 *w = g ? win_open(q, &b, iw + 8, by + 14 + 4 - b.bt, glist, q->title ? q->title : "Select a font") : 0;
    if (!w) {
        win_close(q, &b, 0, glist, vi);
        el_free(&nm), el_free(&sz);
        return 0;
    }
    C(Gt, -84, _r[A(0)] = (u32)w, _r[A(1)] = 0);
    q->fsize = (u16)byte_size(&sz, si);
    sample(w, q, x, sy, iw);
    int answer = -1;
    while (answer < 0) {
        C(zl_sys, -384, _r[A(0)] = P32(w, WD_UserPort));
        for (u8 *m; answer < 0 && (m = (u8 *)C(Gt, -72, _r[A(0)] = P32(w, WD_UserPort))) != 0;) {
            u32 cl = P32(m, IM_Class), code = P16(m, IM_Code);
            u8 *ga = (u8 *)P32(m, IM_IAddress);
            C(Gt, -78, _r[A(1)] = (u32)m);
            if (cl == IDCMP_CLOSEWINDOW || (cl == IDCMP_VANILLAKEY && code == 27))
                answer = 0;
            else if (cl == IDCMP_VANILLAKEY && code == 13)
                answer = 1;
            else if (cl == IDCMP_GADGETUP) {
                int id = P16(ga, GG_GadgetID);
                if (id == F_NAMES && code < nm.n) {
                    scopy(q->fname, nm.v[code]->name, sizeof q->fname);
                    gset(ls, w, GTLV_Labels, ~0u);
                    font_list(q, 0, &sz, q->fname);
                    el_link(&sz, 6);
                    gset(ls, w, GTLV_Labels, (u32)sz.head);
                    si = near_size(&sz, want);
                    gset(ls, w, GTLV_Top, si < rows ? 0 : (u32)(si - rows + 1));
                    gset(ls, w, GTLV_Selected, (u32)si);
                    q->fsize = (u16)byte_size(&sz, si);
                    sample(w, q, x, sy, iw);
                } else if (id == F_SIZES && code < sz.n) {
                    want = q->fsize = (u16)byte_size(&sz, (int)code);
                    sample(w, q, x, sy, iw);
                } else if (id == F_FPEN || id == F_BPEN) {
                    *(id == F_FPEN ? &q->fpen : &q->bpen) = (u8)code;
                    sample(w, q, x, sy, iw);
                } else if (id >= F_BOLD && id <= F_UNDER) {
                    u8 bit = id == F_BOLD ? 2 : id == F_ITALIC ? 4 : 1;
                    q->style = code ? q->style | bit : q->style & (u8)~bit;
                    sample(w, q, x, sy, iw);
                } else if (id == F_MODE) {
                    q->mode = (u8)((q->mode & 4) | (code > 2 ? 2 : code));     /* JAM1 0, JAM2 1, COMPLEMENT 2;
                                                                                 * INVERSVID kept */
                    sample(w, q, x, sy, iw);
                } else if (id == F_OK)
                    answer = 1;
                else if (id == F_CANCEL)
                    answer = 0;
            }
        }
    }
    gset(ln, w, GTLV_Labels, ~0u);
    gset(ls, w, GTLV_Labels, ~0u);
    win_close(q, &b, w, glist, vi);
    el_free(&nm), el_free(&sz);
    return answer && q->fsize;
}

/* ---- the screen mode requester (21.2, 25.5): the display database's modes (graphics' NextDisplayInfo, their names and
 * sizes from GetDisplayInfoData) that have the properties asked for, and the gadgets the program asked for ---- */
enum { S_LIST = 1, S_OK, S_CANCEL, S_OSCAN, S_WIDTH, S_HEIGHT, S_DEPTH, S_AUTO };
#define SMDO(n) (1u << ((n) - 109))     /* a bit of smdo: ASLSM_DoWidth (109), Height, Depth, OverscanType, AutoScroll */
#define NMODES 48                      /* (the chips' 10 and a graphics card's 33: D137) */
static u32 clamp(u32 v, u32 lo, u32 hi) { return v > hi ? hi : v < lo ? lo : v; }
/* ASLSM_FilterFunc: the hook in a0, the mode in a1, the requester in a2 */
static u32 filter(u32 hook, u32 mode, struct req *q)
{
    register u32 d0 __asm__("d0");
    register u32 a0 __asm__("a0") = hook, a1 __asm__("a1") = mode, a2 __asm__("a2") = (u32)q, a3 __asm__("a3") = P32(hook, 8);
    __asm__ volatile("jsr (%4)" : "=d"(d0), "+a"(a0), "+a"(a1) : "a"(a2), "a"(a3) : "d1", "cc", "memory");
    return d0;
}
static s32 __attribute__((noinline)) colours(u8 *g, s32 depth) { (void)g; return 1 << (depth > 24 ? 24 : depth & 31); }  /* GTSL_DispFunc's (its level a WORD, a long on the stack) */
static u32 gnum(u8 *g) { u8 *si = (u8 *)P32(g, GG_SpecialInfo); return si ? P32(si, 28) : 0; }    /* si_LongInt */
static int mode_req(struct req *q)
{
    struct box b;
    box_screen(q, &b);
    u8 *vi = (u8 *)C(Gt, -126, _r[A(0)] = (u32)b.scr, _r[A(1)] = 0), *glist = 0;
    if (!vi) {
        if (b.pub) C(Int, -516, _r[A(0)] = 0, _r[A(1)] = (u32)b.pub);
        return 0;
    }
    u32 ids[NMODES], dim[NMODES][3];
    int n = 0, sel = 0;
    u32 own = b.scr ? C(Gfx, -792, _r[A(0)] = (u32)(b.scr + 44)) : 0xFFFFFFFFu;   /* GetVPModeID: the screen's */
    u32 first = q->smid == 0xFFFFFFFFu ? own : q->smid;     /* (no ASLSM_InitialDisplayID: the requester's screen's mode) */
    struct elist l = { { 0 }, 0, 0, 0 };
    for (u32 m = 0xFFFFFFFFu; n < NMODES && (m = C(Gfx, -732, _r[D(0)] = m)) != 0xFFFFFFFFu;) {
        u8 nb[56], db[88], pb[56];
        for (int k = 0; k < 56; k++) nb[k] = pb[k] = 0;
        if (!C(Gfx, -756, _r[A(0)] = 0, _r[A(1)] = (u32)nb, _r[D(0)] = 56, _r[D(1)] = 0x80003000u, _r[D(2)] = m) ||
            !C(Gfx, -756, _r[A(0)] = 0, _r[A(1)] = (u32)pb, _r[D(0)] = 56, _r[D(1)] = 0x80000000u, _r[D(2)] = m) ||
            !C(Gfx, -756, _r[A(0)] = 0, _r[A(1)] = (u32)db, _r[D(0)] = 88, _r[D(1)] = 0x80001000u, _r[D(2)] = m))
            continue;
        if (((P32(pb, 18) ^ q->smprop) & q->smmask) || P16(db, 16) < q->smmin[2] || (q->smfilter && !filter(q->smfilter, m, q)))
            continue;
        ids[n] = m;
        dim[n][0] = (u32)(P16(db, 30) - P16(db, 26) + 1), dim[n][1] = (u32)(P16(db, 32) - P16(db, 28) + 1);
        dim[n][2] = P16(db, 16);
        char line[64] = "";
        char t[12];
        cat(line, (const char *)nb + 16, sizeof line);
        if (!(P32(pb, 18) & 0x80000000u)) {     /* (a graphics card's name says its size: DIPF_IS_FOREIGN) */
            cat(line, ", ", sizeof line);
            num(t, dim[n][0]), cat(line, t, sizeof line), cat(line, " x ", sizeof line);
            num(t, dim[n][1]), cat(line, t, sizeof line);
        }
        el_add(&l, line, 0);
        if (m == first)
            sel = n;
        n++;
    }
    if (!n) {                           /* (nothing fits: the screen's own mode) */
        char line[48] = "This screen: ";
        char t[12];
        ids[0] = own != 0xFFFFFFFFu ? own : 0x8000u, dim[0][0] = b.scr ? P16(b.scr, SC_Width) : 640, dim[0][1] = b.scr ? P16(b.scr, SC_Height) : 256;
        dim[0][2] = b.scr ? P8(b.scr, SC_BitMap + 5) : 3;
        num(t, dim[0][0]), cat(line, t, sizeof line), cat(line, " x ", sizeof line);
        num(t, dim[0][1]), cat(line, t, sizeof line);
        el_add(&l, line, 0);
        n = 1;
    }
    /* (el_link sorts by name: the list is in the database's order, linked as it is) */
    u8 *h = l.head;
    P32(h, 0) = (u32)(h + 4), P32(h, 4) = 0, P32(h, 8) = (u32)h;
    for (u32 i = 0; i < l.n; i++) {
        struct ent *e = l.v[i];
        scopy(e->show, e->name, sizeof e->show);
        u8 *nd = e->node, *tail = (u8 *)P32(h, 8);
        P32(nd, 0) = (u32)(h + 4), P32(nd, 4) = (u32)tail, P32(nd, 10) = (u32)e->show;
        P32(tail, 0) = (u32)nd, P32(h, 8) = (u32)nd;
    }
    /* what the program asked for stays until another mode is chosen, whose own size comes then (AmigaOS 3.1, measured);
     * without a wish the mode's own size, and the screen's own depth or the most the mode has */
    u32 sd = b.scr ? P8(b.scr, SC_BitMap + 5) : 0, does = q->smdo;
    u32 mw = q->smw ? q->smw : dim[sel][0], mh = q->smh ? q->smh : dim[sel][1];
    u32 depth = q->smdepth ? q->smdepth : does & SMDO(111) ? 2 : ids[sel] == own && sd ? sd : dim[sel][2];
    u32 dmax = clamp(dim[sel][2], 1, q->smmax[2]), sz = does & (SMDO(109) | SMDO(110));
    int more = ((does & SMDO(112)) != 0) + (sz != 0) + ((does & SMDO(111)) != 0) + ((does & SMDO(113)) != 0);
    int rows = more ? 6 : 8, iw = fit(q, &b, 288, 288, &rows, more ? 4 : 5, 36 + 17 * more), x = 4 + b.bl, y = 4 + b.bt, lh = rows * 9 + 4;
    int by = y + lh + 5, bw = (iw - 4) / 2;
    static const char *const os[] = { "Text Size", "Graphics Size", "Extreme Size", "Maximum Size", 0 };
    u8 *g = (u8 *)C(Gt, -114, _r[A(0)] = (u32)&glist), *gw = 0, *gh = 0, *gd = 0;
    u32 t1[] = { GTLV_Labels, (u32)l.head, GTLV_ShowSelected, 0, GTLV_Selected, (u32)sel, 0 };
    u8 *lv = g = gad_new(g, LISTVIEW, x, y, iw, lh, 0, S_LIST, 0, vi, t1);
    if (does & SMDO(112)) {
        u32 ot[] = { GTCY_Labels, (u32)os, GTCY_Active, q->smos - 1, 0 };
        g = gad_new(g, CYCLE, x + 92, by, 164, 14, "Overscan", S_OSCAN, 0x01, vi, ot);     /* PLACETEXT_LEFT */
        by += 17;
    }
    if (sz) {
        u32 wt[] = { GTIN_Number, mw, GTIN_MaxChars, 5, 0 }, ht[] = { GTIN_Number, mh, GTIN_MaxChars, 5, 0 };
        if (does & SMDO(109)) gw = g = gad_new(g, INTEGER, x + 92, by, 56, 14, "Width", S_WIDTH, 0x01, vi, wt);
        if (does & SMDO(110)) gh = g = gad_new(g, INTEGER, x + (gw ? 220 : 92), by, 56, 14, "Height", S_HEIGHT, 0x01, vi, ht);
        by += 17;
    }
    if (does & SMDO(111)) {
        u32 dt[] = { GTSL_Min, clamp(q->smmin[2], 1, dmax), GTSL_Max, dmax, GTSL_Level, clamp(depth, q->smmin[2], dmax),
                     GTSL_MaxLevelLen, 8, GTSL_LevelFormat, (u32)"%8ld", GTSL_DispFunc, (u32)colours, 0x80030016u, 1 /* GA_RelVerify */, 0 };
        gd = g = gad_new(g, SLIDER, x + 164, by + 1, iw - 176, 12, "Colors         ", S_DEPTH, 0x01, vi, dt);
        by += 17;
    }
    if (does & SMDO(113)) {
        u32 at[] = { GTCB_Checked, q->smas, 0 };
        g = gad_new(g, CHECKBOX, x + 92, by + 1, 26, 11, "AutoScroll", S_AUTO, 0x01, vi, at);
        by += 17;
    }
    g = gad_new(g, BUTTON, x, by, bw, 14, q->ok ? q->ok : "OK", S_OK, 0x10, vi, 0);
    g = gad_new(g, BUTTON, x + bw + 4, by, iw - bw - 4, 14, q->cancel ? q->cancel : "Cancel", S_CANCEL, 0x10, vi, 0);
    u8 *w = g ? win_open(q, &b, iw + 8, by + 14 + 4 - b.bt, glist, q->title ? q->title : "Select a screen mode") : 0;
    int answer = w ? -1 : 0;
    if (w)
        C(Gt, -84, _r[A(0)] = (u32)w, _r[A(1)] = 0);
    u32 oscan = q->smos, autos = q->smas;
    while (answer < 0) {
        C(zl_sys, -384, _r[A(0)] = P32(w, WD_UserPort));
        for (u8 *m; answer < 0 && (m = (u8 *)C(Gt, -72, _r[A(0)] = P32(w, WD_UserPort))) != 0;) {
            u32 cl = P32(m, IM_Class), code = P16(m, IM_Code);
            u8 *ga = (u8 *)P32(m, IM_IAddress);
            C(Gt, -78, _r[A(1)] = (u32)m);
            if (cl == IDCMP_CLOSEWINDOW || (cl == IDCMP_VANILLAKEY && code == 27))
                answer = 0;
            else if (cl == IDCMP_VANILLAKEY && code == 13)
                answer = 1;
            else if (cl == IDCMP_GADGETUP) {
                int id = P16(ga, GG_GadgetID);
                if (id == S_DEPTH)
                    depth = code;
                else if (id == S_AUTO)
                    autos = code != 0;
                else if (id == S_OK || id == S_CANCEL)
                    answer = id == S_OK;
                else if (id == S_OSCAN || (id == S_LIST && (int)code < n)) {
                    if (id == S_OSCAN)
                        oscan = code + 1;
                    else
                        sel = (int)code;
                    mw = dim[sel][0], mh = dim[sel][1];
                    if (gw) gset(gw, w, GTIN_Number, mw);
                    if (gh) gset(gh, w, GTIN_Number, mh);
                    dmax = clamp(dim[sel][2], 1, q->smmax[2]);
                    if (gd) gset(gd, w, GTSL_Max, dmax), gset(gd, w, GTSL_Level, clamp(depth, q->smmin[2], dmax));
                    else if (!q->smdepth) depth = ids[sel] == own && sd ? sd : dmax;
                }
            }
        }
    }
    if (answer) {                       /* (a number typed without Return counts too) */
        u8 *p = q->pub;
        if (gw) mw = gnum(gw);
        if (gh) mh = gnum(gh);
        q->smid = ids[sel], q->smos = (u16)oscan, q->smas = (u16)autos;
        P32(p, SM_DisplayID) = ids[sel];
        P32(p, SM_DisplayWidth) = P32(p, SM_BitMapWidth) = clamp(mw, q->smmin[0], q->smmax[0]);
        P32(p, SM_DisplayHeight) = P32(p, SM_BitMapHeight) = clamp(mh, q->smmin[1], q->smmax[1]);
        P16(p, SM_DisplayDepth) = (u16)clamp(depth, clamp(q->smmin[2], 1, dmax), dmax);
        P16(p, SM_OverscanType) = (u16)oscan, P16(p, SM_AutoScroll) = (u16)autos;
        if (q->smw) q->smw = P32(p, SM_DisplayWidth);       /* (the same requester opened again starts with them) */
        if (q->smh) q->smh = P32(p, SM_DisplayHeight);
        if (q->smdepth || gd) q->smdepth = P16(p, SM_DisplayDepth);
    }
    if (w)
        gset(lv, w, GTLV_Labels, ~0u);
    win_close(q, &b, w, glist, vi);
    el_free(&l);
    return answer;
}

/* ---- the library's calls ---- */
static int bases(void)
{
    if (!Int) Int = (u8 *)lib("intuition.library", 37);
    if (!Gfx) Gfx = (u8 *)lib("graphics.library", 37);
    if (!Gt) Gt = (u8 *)lib("gadtools.library", 37);
    return Int && Gfx && Gt;
}
static void tags(struct req *q, const u32 *tl)
{
    for (const u32 *t; (t = next_tag(&tl)) != 0;) {
        u32 v = t[1];
        switch (t[0] - ASL_TB) {
        case 1: q->title = (const char *)v; break;
        case 2: q->win = (u8 *)v; break;
        case 3: q->x = (s16)v; break;
        case 4: q->y = (s16)v; break;
        case 5: q->w = (s16)v; break;
        case 6: q->h = (s16)v; break;
        case 8:
            if (q->type == ASL_FileRequest) scopy(q->file, (const char *)v, NFILE);
            break;
        case 9:
            if (q->type == ASL_FileRequest) scopy(q->drawer, (const char *)v, NDRAWER);
            break;
        case 10:
            if (q->type == ASL_FileRequest) scopy(q->pat, (const char *)v, NPAT);
            else if (q->type == ASL_FontRequest) {
                scopy(q->fname, (const char *)v, sizeof q->fname);
                if (endsi(q->fname, ".font"))
                    q->fname[zl_strlen(q->fname) - 5] = 0;
            }
            break;
        case 11: if (q->type == ASL_FontRequest) q->fsize = (u16)v; break;
        case 12: if (q->type == ASL_FontRequest) q->style = (u8)v; break;      /* ASLFO_InitialStyle */
        case 14: if (q->type == ASL_FontRequest) q->fpen = (u8)v; break;       /* ASLFO_InitialFrontPen */
        case 15: if (q->type == ASL_FontRequest) q->bpen = (u8)v; break;       /* ASLFO_InitialBackPen */
        case 59: if (q->type == ASL_FontRequest) q->mode = (u8)v; break;       /* ASLFO_InitialDrawMode */
        case 16: if (q->type == ASL_FontRequest) q->minh = v; break;
        case 17: if (q->type == ASL_FontRequest) q->maxh = v; break;
        case 18: q->ok = (const char *)v; break;
        case 19: q->cancel = (const char *)v; break;
        case 20:
            q->f1 = v;
            if (q->type == ASL_FontRequest) q->fixed = (v & FOF_FIXEDWIDTHONLY) != 0;
            break;
        case 22: q->f2 = v; break;
        case 40: q->scr = (u8 *)v; break;
        case 41: scopy(q->pubname, (const char *)v, sizeof q->pubname); break;     /* ASLxx_PubScreenName (21.2) */
        case 100: if (q->type == ASL_ScreenModeRequest) q->smid = v; break;        /* ASLSM_InitialDisplayID */
        case 101: if (q->type == ASL_ScreenModeRequest) q->smw = v; break;
        case 102: if (q->type == ASL_ScreenModeRequest) q->smh = v; break;
        case 103: if (q->type == ASL_ScreenModeRequest) q->smdepth = (u16)v; break;     /* ASLSM_InitialDisplayDepth */
        case 104: if (v >= 1 && v <= 4) q->smos = (u16)v; break;       /* ASLSM_InitialOverscanType */
        case 105: q->smas = v != 0; break;      /* ASLSM_InitialAutoScroll */
        case 109: case 110: case 111: case 112: case 113:       /* ASLSM_DoWidth .. DoAutoScroll */
            q->smdo = v ? q->smdo | SMDO(t[0] - ASL_TB) : q->smdo & ~SMDO(t[0] - ASL_TB);
            break;
        case 114: q->smprop = v; break;         /* ASLSM_PropertyFlags, PropertyMask */
        case 115: q->smmask = v; break;
        case 116: case 118: case 120:           /* ASLSM_MinWidth, MaxWidth, MinHeight, ... MaxDepth */
            q->smmin[(t[0] - ASL_TB - 116) / 2] = v; break;
        case 117: case 119: case 121:
            q->smmax[(t[0] - ASL_TB - 116) / 2] = v; break;
        case 122: q->smfilter = v; break;       /* ASLSM_FilterFunc */
        case 44:
            if (q->type == ASL_FileRequest) q->f1 = v ? q->f1 | FRF_DOSAVEMODE : q->f1 & ~FRF_DOSAVEMODE;
            break;
        case 45:
            if (q->type == ASL_FileRequest) q->f1 = v ? q->f1 | FRF_DOMULTISELECT : q->f1 & ~FRF_DOMULTISELECT;
            break;
        case 46:
            if (q->type == ASL_FileRequest) q->f1 = v ? q->f1 | FRF_DOPATTERNS : q->f1 & ~FRF_DOPATTERNS;
            break;
        case 47:
            if (q->type == ASL_FileRequest) q->f2 = v ? q->f2 | FRF_DRAWERSONLY : q->f2 & ~FRF_DRAWERSONLY;
            break;
        case 48: if (q->type == ASL_FontRequest) q->fixed = v != 0; break;
        case 52:
            P32(q->pub, q->type == ASL_FileRequest ? FR_UserData : q->type == ASL_FontRequest ? FO_UserData
                                                                                               : SM_UserData) = v;
            break;
        case 60:
            if (q->type == ASL_FileRequest) q->f2 = v ? q->f2 | FRF_REJECTICONS : q->f2 & ~FRF_REJECTICONS;
            break;
        case 61: q->reject = (const u8 *)v; break;
        case 62: q->accept = (const u8 *)v; break;
        default: break;
        }
    }
}
static void out(struct req *q)          /* the public structure from the private state */
{
    u8 *p = q->pub;
    if (q->type == ASL_FileRequest) {
        P32(p, FR_File) = (u32)q->file, P32(p, FR_Drawer) = (u32)q->drawer, P32(p, FR_Pattern) = (u32)q->pat;
        P16(p, FR_LeftEdge) = (u16)q->x, P16(p, FR_LeftEdge + 2) = (u16)q->y;
        P16(p, FR_LeftEdge + 4) = (u16)q->w, P16(p, FR_LeftEdge + 6) = (u16)q->h;
    } else if (q->type == ASL_FontRequest) {
        scopy(q->ffull, q->fname, 40);
        cat(q->ffull, ".font", sizeof q->ffull);
        P32(p, FO_Attr) = P32(p, FO_TAttr) = (u32)q->ffull;
        P16(p, FO_Attr + 4) = P16(p, FO_TAttr + 4) = q->fsize;
        P8(p, FO_Attr + 6) = P8(p, FO_TAttr + 6) = q->style;
        p[FO_FrontPen] = q->fpen, p[FO_BackPen] = q->bpen, p[FO_DrawMode] = q->mode;
        P16(p, FO_LeftEdge) = (u16)q->x, P16(p, FO_LeftEdge + 2) = (u16)q->y;
        P16(p, FO_LeftEdge + 4) = (u16)q->w, P16(p, FO_LeftEdge + 6) = (u16)q->h;
    } else {
        P16(p, SM_LeftEdge) = (u16)q->x, P16(p, SM_LeftEdge + 2) = (u16)q->y;
        P16(p, SM_LeftEdge + 4) = (u16)q->w, P16(p, SM_LeftEdge + 6) = (u16)q->h;
    }
}
/* AllocAslRequest(type d0, tags a0) (-48) */
u32 c_AllocAslRequest(u32 type, const u32 *tl)
{
    if (type > ASL_ScreenModeRequest || !bases())
        return 0;
    struct req *q = (struct req *)AllocVec(sizeof *q, MEMF_PUBLIC | MEMF_CLEAR);
    if (!q)
        return 0;
    q->type = type;
    q->x = q->y = -1;
    q->smid = 0xFFFFFFFFu;
    q->smprop = q->smmask = 0x100;      /* DIPF_IS_WB; the limits: the autodoc's */
    q->smmin[0] = q->smmin[1] = 16, q->smmin[2] = 1, q->smmax[0] = 16368, q->smmax[1] = 16384, q->smmax[2] = 24;
    q->smos = q->smas = 1;
    if (type == ASL_ScreenModeRequest) {        /* what the public part says before the user chose (measured) */
        P32(q->pub, SM_DisplayWidth) = 640, P32(q->pub, SM_DisplayHeight) = 200;
        P16(q->pub, SM_DisplayDepth) = 2, P16(q->pub, SM_OverscanType) = P16(q->pub, SM_AutoScroll) = 1;
    }
    if (type == ASL_FontRequest) {
        scopy(q->fname, "topaz", sizeof q->fname);
        q->fsize = 8;
        q->fpen = 1, q->mode = 1;       /* (pen 1, JAM2) */
    }
    tags(q, tl);
    out(q);
    return (u32)q;
}
u32 c_AllocFileRequest(void) { return c_AllocAslRequest(ASL_FileRequest, 0); }
void c_FreeAslRequest(struct req *q)
{
    if (!q)
        return;
    if (P32(q->wbarg, 0))
        C(zl_dos, -90, _r[D(1)] = P32(q->wbarg, 0));
    FreeVec(q);
}
/* AslRequest(requester a0, tags a1) (-60): TRUE when the user chose, FALSE when cancelled (IoErr 0) or failed */
u32 c_AslRequest(struct req *q, const u32 *tl)
{
    if (!q)
        return 0;
    tags(q, tl);
    int r = 0;
    if (q->type == ASL_FileRequest) {
        r = file_req(q);
        P32(q->pub, FR_NumArgs) = 0, P32(q->pub, FR_ArgList) = 0;
        if (r && (q->f1 & FRF_DOMULTISELECT)) {       /* one file chosen: one WBArg */
            u32 lk = C(zl_dos, -84, _r[D(1)] = (u32)q->drawer, _r[D(2)] = (u32)-2);
            if (lk) {
                if (P32(q->wbarg, 0))
                    C(zl_dos, -90, _r[D(1)] = P32(q->wbarg, 0));
                P32(q->wbarg, 0) = lk, P32(q->wbarg, 4) = (u32)q->file;
                P32(q->pub, FR_NumArgs) = 1, P32(q->pub, FR_ArgList) = (u32)q->wbarg;
            }
        }
    } else if (q->type == ASL_FontRequest) {
        r = font_req(q);
    } else {
        r = mode_req(q);
    }
    out(q);
    SetIoErr(0);
    return r ? 1 : 0;
}
u32 c_RequestFile(struct req *q) { return c_AslRequest(q, 0); }
void c_FreeFileRequest(struct req *q) { c_FreeAslRequest(q); }
u32 c_AslNothing(void) { return 0; }
