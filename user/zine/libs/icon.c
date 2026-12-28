/* SPDX-License-Identifier: GPL-2.0-only */
/* icon.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 14.4): Workbench icons read
 * from NAME.info files and their tool types. Written from the RKRM (Libraries, "Workbench and Icon Library": the
 * DiskObject, DrawerData, the tool types) and the icon.library autodocs, with the NDK 3.2's names and numbers; the
 * file's layout (the DiskObject, then the DrawerData, the images, the default tool, the tool types, the tool window,
 * DrawerData2) checked on real icons, each length against the file's end. Never from AmigaOS code. The colour picture after
 * all that (OS 3.5 and later: a FORM ICON, read by the file manager's amicon.c) is kept beside the DiskObject (23.11). */
#include "zlib.h"
#include "amicon.h"

#define WB_DISKMAGIC 0xE310
#define DO_SIZEOF 78                    /* struct DiskObject */
#define DO_Gadget 4                     /* its Gadget: GadgetRender at +18, SelectRender at +22, UserData at +40 */
#define DO_Type 48
#define DO_DefaultTool 50
#define DO_ToolTypes 54
#define DO_DrawerData 66
#define DO_ToolWindow 70
#define DO_StackSize 74
#define DD_FILE 56                      /* OldDrawerData in the file; struct DrawerData in memory: 62 */
#define DD_SIZEOF 62
#define IM_SIZEOF 20                    /* struct Image: ..., ImageData at 10 */
#define ERROR_OBJECT_WRONG_TYPE 212
#define ERROR_NO_FREE_STORE 103
#define MAXICON (256u * 1024)

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c >= 0xC0 && c <= 0xDE && c != 0xD7 ? c + 32 : c; }

/* ---- the colour pictures (23.11): an icon read from a file with a FORM ICON at its end has that form kept here, in a node
 * of its own (a DiskObject has no room for it), with a sum of its planes: a program that writes the icon back gets its
 * colour picture written with it, unless it has changed the planes (a drawing program's work must not be hidden behind
 * the old picture) ---- */
struct own { struct own *next; const u8 *d; u32 sum, len; u8 form[]; };
static struct own *owns;
static u32 images_sum(const u8 *d)
{
    u32 s = 1;
    for (u32 o = DO_Gadget + 18; o <= DO_Gadget + 22; o += 4) {
        const u8 *im = (const u8 *)P32(d, o);
        s = s * 31 + (im != 0);
        if (!im)
            continue;
        u32 w = P16(im, 4), h = P16(im, 6), dep = P16(im, 8), n = P32(im, 10) && w <= 1024 && h <= 1024 && dep <= 8 ? (w + 15) / 16 * h * dep : 0;
        s = s * 31 + (w << 16 | h) + dep;
        for (const u16 *p = (const u16 *)P32(im, 10); n; n--)
            s = (s << 5 | s >> 27) + *p++;
    }
    return s;
}
static void forbid(int on) { u32 r[14] = { 0 }; zl_call(zl_sys, on ? -132 : -138, r); }
static struct own *own_of(const u8 *d)
{
    forbid(1);
    struct own *o = owns;
    while (o && o->d != d)
        o = o->next;
    forbid(0);
    return o;
}
static void own_add(const u8 *d, const u8 *f, u32 n)    /* (no memory: an icon without its colours) */
{
    if (n < 20 || P32(f, 0) != 0x464F524D || P32(f, 8) != 0x49434F4E || P32(f, 4) > n - 8)     /* FORM, ICON */
        return;
    n = 8 + P32(f, 4);
    struct own *o = (struct own *)AllocVec(sizeof *o + n, MEMF_PUBLIC);
    if (!o)
        return;
    o->d = d, o->len = n, o->sum = images_sum(d);
    zl_copy(o->form, f, n);
    forbid(1);
    o->next = owns, owns = o;
    forbid(0);
}
static void own_drop(const u8 *d)
{
    forbid(1);
    struct own **p = &owns, *o;
    while ((o = *p) && o->d != d)
        p = &o->next;
    if (o)
        *p = o->next;
    forbid(0);
    if (o)
        FreeVec(o);
}
int memcmp(const void *a, const void *b, unsigned long n)      /* (what amicon.c calls) */
{
    const u8 *p = a, *q = b;
    for (; n; n--, p++, q++)
        if (*p != *q)
            return *p - *q;
    return 0;
}
static void *own_get(unsigned long n) { return (void *)AllocVec((u32)n, MEMF_PUBLIC); }
/* d's colour picture (FreeVec), 0: none */
static u32 *own_picture(const u8 *d, u32 *w, u32 *h)
{
    struct own *o = own_of(d);
    return o && o->sum == images_sum(d) ? amicon_form(o->form, o->len, w, h, own_get, FreeVec) : 0;
}
static void icon_size(const u8 *d, s32 *w, s32 *h)      /* the picture's, else the gadget's */
{
    struct own *o = own_of(d);
    *w = (s16)P16(d, DO_Gadget + 8), *h = (s16)P16(d, DO_Gadget + 10);
    if (o && o->len >= 22 && P32(o->form, 12) == 0x46414345 && o->sum == images_sum(d))        /* FACE */
        *w = o->form[20] + 1, *h = o->form[21] + 1;
}

/* a parse of the file into one block of memory: the DiskObject at its start (FreeDiskObject frees the block) */
struct rd { const u8 *f; u32 n, at; u8 *out; u32 used, cap; int bad; };
static const u8 *take(struct rd *r, u32 n)
{
    if (r->bad || n > r->n - r->at) {
        r->bad = 1;
        return 0;
    }
    const u8 *p = r->f + r->at;
    r->at += n;
    return p;
}
static u8 *put(struct rd *r, const void *src, u32 n)
{
    u32 a = (r->used + 3) & ~3u;
    if (r->bad || a > r->cap || n > r->cap - a) {
        r->bad = 1;
        return 0;
    }
    u8 *d = r->out + a;
    if (src)
        zl_copy(d, src, n);
    r->used = a + n;
    return d;
}
static u32 len4(struct rd *r)
{
    const u8 *p = take(r, 4);
    return p ? P32(p, 0) : 0;
}
static char *string(struct rd *r)       /* a length (with its 0), then the bytes */
{
    u32 n = len4(r);
    if (!n || n > 4096) {
        r->bad = 1;
        return 0;
    }
    const u8 *s = take(r, n);
    char *d = (char *)put(r, s, n + 1);
    if (d)
        d[n] = 0;
    return d;
}
static u8 *image(struct rd *r)
{
    const u8 *h = take(r, IM_SIZEOF);
    u8 *im = (u8 *)put(r, h, IM_SIZEOF);
    if (!im)
        return 0;
    u32 w = P16(im, 4), hh = P16(im, 6), dep = P16(im, 8);
    if (w > 1024 || hh > 1024 || dep > 8) {
        r->bad = 1;
        return 0;
    }
    if (P32(im, 10)) {                  /* the planes follow */
        u32 n = (w + 15) / 16 * 2 * hh * dep;
        const u8 *d = take(r, n);
        P32(im, 10) = (u32)put(r, d, n);
    }
    P32(im, 16) = 0;                    /* NextImage */
    return im;
}

/* an icon file's bytes made a DiskObject in one block; 0 and IoErr when they are none */
static u32 parse(const u8 *f, u32 size)
{
    struct rd r = { f, size, 0, 0, 0, 0, 0 };
    r.cap = DO_SIZEOF + DD_SIZEOF + 2 * size + 64;
    r.out = (u8 *)AllocVec(r.cap, MEMF_PUBLIC | MEMF_CLEAR);
    if (!r.out) {
        SetIoErr(ERROR_NO_FREE_STORE);
        return 0;
    }
    u8 *d = put(&r, take(&r, DO_SIZEOF), DO_SIZEOF);
    if (!d || P16(d, 0) != WB_DISKMAGIC || P16(d, 2) != 1)
        r.bad = 1;
    else                                /* pointers in the file mean nothing here: NextGadget, GadgetText, SpecialInfo */
        P32(d, DO_Gadget + 0) = P32(d, DO_Gadget + 26) = P32(d, DO_Gadget + 34) = 0;
    if (!r.bad && P32(d, DO_DrawerData)) {
        u8 *dd = put(&r, 0, DD_SIZEOF);
        const u8 *src = take(&r, DD_FILE);
        if (dd && src) {
            zl_copy(dd, src, DD_FILE);
            P32(dd, 18) = P32(dd, 26) = P32(dd, 30) = P32(dd, 34) = 0;  /* its NewWindow's pointers */
        }
        P32(d, DO_DrawerData) = (u32)dd;
    }
    if (!r.bad)                         /* the images: by their pointers (review 13) */
        P32(d, DO_Gadget + 18) = P32(d, DO_Gadget + 18) ? (u32)image(&r) : 0;
    if (!r.bad)
        P32(d, DO_Gadget + 22) = P32(d, DO_Gadget + 22) ? (u32)image(&r) : 0;
    if (!r.bad && P32(d, DO_DefaultTool))
        P32(d, DO_DefaultTool) = (u32)string(&r);
    if (!r.bad && P32(d, DO_ToolTypes)) {
        u32 cnt = len4(&r) / 4;
        if (!cnt || cnt > 1024)
            r.bad = 1;
        else {
            char **tt = (char **)put(&r, 0, cnt * 4);
            for (u32 i = 0; tt && i + 1 < cnt && !r.bad; i++)
                tt[i] = string(&r);
            if (tt)
                tt[cnt - 1] = 0;
            P32(d, DO_ToolTypes) = (u32)tt;
        }
    }
    if (!r.bad && P32(d, DO_ToolWindow))
        P32(d, DO_ToolWindow) = (u32)string(&r);
    u8 t = d ? P8(d, DO_Type) : 0;      /* DrawerData2, only a drawer's (WBDISK 1, WBDRAWER 2, WBGARBAGE 5) */
    if (!r.bad && P32(d, DO_DrawerData) && P32(d, DO_Gadget + 40) == 1 && (t == 1 || t == 2 || t == 5) &&
        r.n - r.at >= 6) {              /* (an icon without it is still good) */
        const u8 *x = take(&r, 6);
        if (x)
            zl_copy((u8 *)P32(d, DO_DrawerData) + DD_FILE, x, 6);
    }
    if (r.bad) {
        FreeVec(r.out);
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }
    own_add(r.out, f + r.at, r.n - r.at);       /* (the colour picture OS 3.5's and later icons have after this) */
    return (u32)r.out;
}
/* GetDiskObject(name a0) (-78): NAME.info read; 0 and IoErr when there is none or it is not an icon */
u32 c_GetDiskObject(const char *name)
{
    if (!name)
        return 0;
    u32 nl = zl_strlen(name);
    char *path = (char *)AllocVec(nl + 6, MEMF_PUBLIC);
    if (!path) {
        SetIoErr(ERROR_NO_FREE_STORE);
        return 0;
    }
    zl_copy(path, name, nl);
    zl_copy(path + nl, ".info", 6);
    u32 fh = Open(path, MODE_OLDFILE);
    FreeVec(path);
    if (!fh)
        return 0;                       /* (IoErr: Open's) */
    Seek(fh, 0, OFFSET_END);
    s32 size = Seek(fh, 0, OFFSET_BEGINNING);
    u8 *f = size > 0 && (u32)size <= MAXICON ? (u8 *)AllocVec((u32)size, MEMF_PUBLIC) : 0;
    if (!f || Read(fh, f, size) != size) {
        Close(fh);
        if (f)
            FreeVec(f);
        SetIoErr(size <= 0 || (u32)size > MAXICON ? ERROR_OBJECT_WRONG_TYPE : ERROR_NO_FREE_STORE);
        return 0;
    }
    Close(fh);
    u32 d = parse(f, (u32)size);
    FreeVec(f);
    return d;
}
/* FreeDiskObject(diskobj a0) (-90) */
void c_FreeDiskObject(u8 *d)
{
    if (!d)
        return;
    own_drop(d);
    FreeVec(d);
}
/* GetDefDiskObject(type d0) (-120, 18): ENV:Sys/def_TYPE.info, else ENVARC:'s (what PutDefDiskObject writes), else
 * the built-in icon (one for every type): a small window in two planes (frame pen 1, title bar pen 3, inside pen 2) */
static const char *const defname[] = { "", "disk", "drawer", "tool", "project", "trashcan", "disk", "kick", "appicon" };
#define DEFW 28
#define DEFH 14
u32 c_GetDefDiskObject(u32 type)
{
    for (int k = 0; type && type <= 8 && k < 2; k++) {
        char p[40];
        const char *pre = k ? "ENVARC:Sys/def_" : "ENV:Sys/def_";
        u32 n = zl_strlen(pre);
        zl_copy(p, pre, n);
        for (const char *q = defname[type]; *q; q++)
            p[n++] = *q;
        p[n] = 0;
        u32 d = c_GetDiskObject(p);
        if (d)
            return d;
    }
    u32 plane = (DEFW + 15) / 16 * 2 * DEFH;
    u8 *d = (u8 *)AllocVec(DO_SIZEOF + 2 + 20 + 2 * plane, MEMF_PUBLIC | MEMF_CLEAR);
    if (!d)
        return 0;
    P16(d, 0) = WB_DISKMAGIC, P16(d, 2) = 1;
    P8(d, DO_Type) = (u8)type;
    P32(d, 58) = P32(d, 62) = 0x80000000u;  /* NO_ICON_POSITION */
    P32(d, DO_StackSize) = 4096;
    u8 *im = d + DO_SIZEOF + 2, *pl = im + 20;  /* (the Image on a word boundary) */
    P16(im, 4) = DEFW, P16(im, 6) = DEFH, P16(im, 8) = 2;
    P32(im, 10) = (u32)pl, P8(im, 14) = 3;      /* ImageData, PlanePick */
    for (u32 y = 0; y < DEFH; y++)
        for (u32 x = 0; x < DEFW; x++) {
            u32 pen = y == 0 || y == DEFH - 1 || x == 0 || x == DEFW - 1 || y == 4 ? 1 : y < 4 ? 3 : 2;
            u32 o = y * ((DEFW + 15) / 16 * 2) + x / 8;
            u8 m = (u8)(0x80 >> (x & 7));
            if (pen & 1)
                pl[o] |= m;
            if (pen & 2)
                pl[plane + o] |= m;
        }
    P16(d, DO_Gadget + 8) = DEFW, P16(d, DO_Gadget + 10) = DEFH;
    P16(d, DO_Gadget + 12) = 4;                 /* GFLG_GADGIMAGE */
    P32(d, DO_Gadget + 18) = (u32)im;
    return (u32)d;
}
/* GetDiskObjectNew(name a0) (-132): GetDiskObject, else a default project icon */
u32 c_GetDiskObjectNew(const char *name)
{
    u32 d = c_GetDiskObject(name);
    return d ? d : c_GetDefDiskObject(4);   /* WBPROJECT */
}
/* FindToolType(array a0, name a1) (-96): the value after "NAME=" (or the end of "NAME"), the name without case. An entry
 * that is no memory ends the array as a 0 does: a program that builds its own may forget the 0 (23.32) */
u32 c_FindToolType(char **tt, const char *name)
{
    for (u32 i = 0; tt && name && tt[i] && i < 1024; i++) {
        u32 r[14] = { [A(1)] = (u32)tt[i] };
        if (!zl_call(zl_sys, -534, r))  /* TypeOfMem */
            return 0;
        const char *s = tt[i], *n = name;
        while (*n && *s && lower((u8)*s) == lower((u8)*n))
            s++, n++;
        if (!*n && (*s == '=' || !*s))
            return (u32)(*s ? s + 1 : s);
    }
    return 0;
}
/* MatchToolValue(typeString a0, value a1) (-102): value is one of typeString's '|'-separated words, without case */
u32 c_MatchToolValue(const char *t, const char *v)
{
    if (!t || !v)
        return 0;
    while (*t) {
        const char *a = v;
        while (*t && *t != '|' && *a && lower((u8)*t) == lower((u8)*a))
            t++, a++;
        if (!*a && (!*t || *t == '|'))
            return 1;
        while (*t && *t != '|')
            t++;
        if (*t == '|')
            t++;
    }
    return 0;
}
/* BumpRevision(newname a0, oldname a1) (-108): "copy of NAME", then "copy 2 of NAME", ...; at most 30 bytes */
static u32 bump(char *nw, const char *old, u32 max)
{
    static const char co[] = "copy of ", c_[] = "copy ";
    u32 n = 2;
    const char *rest = old;
    if (!nw || !old)
        return (u32)nw;
    const char *p = old;
    int is = 1;
    for (u32 i = 0; i < 5 && is; i++)   /* (stops at a short name's end) */
        if (lower((u8)p[i]) != c_[i])
            is = 0;
    if (is) {
        if (lower((u8)p[5]) == 'o' && p[6] && lower((u8)p[6]) == 'f' && p[7] == ' ')
            rest = p + 8;
        else {
            u32 k = 0, i = 5;
            while (p[i] >= '0' && p[i] <= '9' && k < 100000)
                k = k * 10 + (u32)(p[i++] - '0');
            if (i > 5 && p[i] == ' ' && lower((u8)p[i + 1]) == 'o' && lower((u8)p[i + 2]) == 'f' && p[i + 3] == ' ')
                rest = p + i + 4, n = k + 1;
        }
    }
    char buf[112];
    u32 k = 0;
    if (rest == old)
        for (u32 i = 0; co[i]; i++)
            buf[k++] = co[i];
    else {
        for (u32 i = 0; c_[i]; i++)
            buf[k++] = c_[i];
        char num[8];
        int m = 0;
        do
            num[m++] = (char)('0' + n % 10), n /= 10;
        while (n && m < 7);
        while (m)
            buf[k++] = num[--m];
        for (const char *o = " of "; *o; o++)
            buf[k++] = *o;
    }
    if (max > sizeof buf - 1)
        max = sizeof buf - 1;
    for (const char *r = rest; *r && k < max; r++)
        buf[k++] = *r;
    buf[k < max ? k : max] = 0;
    zl_copy(nw, buf, (k < max ? k : max) + 1);
    return (u32)nw;
}
u32 c_BumpRevision(char *nw, const char *old) { return bump(nw, old, 30); }
/* BumpRevisionLength(newname a0, oldname a1, length d0) (-204, V45): at most length bytes; 0 when not even "copy N of "
 * and a letter fit */
u32 c_BumpRevisionLength(char *nw, const char *old, u32 max) { return max < 16 ? 0 : bump(nw, old, max); }

/* ---- writing (15.6): the same layout GetDiskObject reads, a pointer in the file only saying "it follows" ---- */
struct wr { u8 *b; u32 n, cap; int bad; };
static void wput(struct wr *w, const void *s, u32 n)
{
    if (w->bad || n > w->cap - w->n) {
        w->bad = 1;
        return;
    }
    if (s && w->b)
        zl_copy(w->b + w->n, s, n);
    w->n += n;
}
static void wlong(struct wr *w, u32 v) { wput(w, &v, 4); }
static void wstring(struct wr *w, const char *s)
{
    u32 n = zl_strlen(s) + 1;
    if (n > 4096) {
        w->bad = 1;
        return;
    }
    wlong(w, n);
    wput(w, s, n);
}
static void wimage(struct wr *w, const u8 *im)
{
    u8 h[IM_SIZEOF];
    zl_copy(h, im, IM_SIZEOF);
    u32 wd = P16(h, 4), ht = P16(h, 6), dep = P16(h, 8);
    if (wd > 1024 || ht > 1024 || dep > 8) {
        w->bad = 1;
        return;
    }
    const u8 *data = (const u8 *)P32(h, 10);
    P32(h, 10) = data ? 1 : 0, P32(h, 16) = 0;
    wput(w, h, IM_SIZEOF);
    if (data)
        wput(w, data, (wd + 15) / 16 * 2 * ht * dep);
}
static void icon_out(struct wr *w_, const u8 *d)
{
    struct wr *wp = w_;
    u8 h[DO_SIZEOF];
    zl_copy(h, d, DO_SIZEOF);
    const u8 *dd = (const u8 *)P32(d, DO_DrawerData), *gr = (const u8 *)P32(d, DO_Gadget + 18),
             *sr = (const u8 *)P32(d, DO_Gadget + 22);
    const char *dt = (const char *)P32(d, DO_DefaultTool), *tw = (const char *)P32(d, DO_ToolWindow);
    char **tt = (char **)P32(d, DO_ToolTypes);
    u8 t = P8(d, DO_Type);
    int dd2 = dd && (t == 1 || t == 2 || t == 5);
    P32(h, DO_Gadget + 0) = P32(h, DO_Gadget + 26) = P32(h, DO_Gadget + 34) = 0;
    P32(h, DO_Gadget + 18) = gr ? 1 : 0, P32(h, DO_Gadget + 22) = sr ? 1 : 0;
    if (dd2)
        P32(h, DO_Gadget + 40) = 1;      /* (DrawerData2 follows; another icon's UserData kept as it is) */
    P32(h, DO_DrawerData) = dd ? 1 : 0, P32(h, DO_DefaultTool) = dt ? 1 : 0;
    P32(h, DO_ToolTypes) = tt ? 1 : 0, P32(h, DO_ToolWindow) = tw ? 1 : 0;
    wput(wp, h, DO_SIZEOF);
    if (dd) {
        u8 o[DD_FILE];
        zl_copy(o, dd, DD_FILE);
        P32(o, 18) = P32(o, 26) = P32(o, 30) = P32(o, 34) = 0;
        wput(wp, o, DD_FILE);
    }
    if (gr) wimage(wp, gr);
    if (sr) wimage(wp, sr);
    if (dt) wstring(wp, dt);
    if (tt) {
        u32 n = 0;
        while (tt[n] && n < 1023)
            n++;
        wlong(wp, (n + 1) * 4);
        for (u32 i = 0; i < n; i++)
            wstring(wp, tt[i]);
    }
    if (tw) wstring(wp, tw);
    if (dd2)
        wput(wp, dd + DD_FILE, 6);
    const struct own *o = own_of(d);
    if (o && o->sum == images_sum(d))
        wput(wp, o->form, o->len);
}
/* PutDiskObject(name a0, diskobj a1) (-84): NAME.info written; TRUE, or FALSE and IoErr */
u32 c_PutDiskObject(const char *name, const u8 *d)
{
    if (!name || !d || P16(d, 0) != WB_DISKMAGIC) {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }
    u32 nl = zl_strlen(name);
    char *path = (char *)AllocVec(nl + 6, MEMF_PUBLIC);
    if (!path) {
        SetIoErr(ERROR_NO_FREE_STORE);
        return 0;
    }
    zl_copy(path, name, nl);
    zl_copy(path + nl, ".info", 6);
    struct wr w = { 0, 0, MAXICON, 0 };
    icon_out(&w, d);                    /* counted first, then written into memory of that size */
    u32 need = w.n;
    w.b = w.bad ? 0 : (u8 *)AllocVec(need ? need : 1, MEMF_PUBLIC);
    if (!w.b) {
        FreeVec(path);
        SetIoErr(w.bad ? ERROR_OBJECT_WRONG_TYPE : ERROR_NO_FREE_STORE);
        return 0;
    }
    w.n = 0, w.cap = need;
    icon_out(&w, d);
    u32 fh = w.bad ? 0 : Open(path, MODE_NEWFILE);
    int ok = fh && Write(fh, w.b, (s32)w.n) == (s32)w.n;
    if (fh)
        Close(fh);
    FreeVec(path);
    FreeVec(w.b);
    if (w.bad)
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
    return ok ? 1 : 0;
}
/* DeleteDiskObject(name a0) (-138): NAME.info deleted */
u32 c_DeleteDiskObject(const char *name)
{
    u32 nl = name ? zl_strlen(name) : 0;
    char *path = name ? (char *)AllocVec(nl + 6, MEMF_PUBLIC) : 0;
    if (!path)
        return 0;
    zl_copy(path, name, nl);
    zl_copy(path + nl, ".info", 6);
    u32 r = DeleteFile(path);
    FreeVec(path);
    return r ? 1 : 0;
}
/* PutDefDiskObject(diskobj a0) (-126): ENVARC:Sys/def_TYPE.info (disk, drawer, tool, project, trashcan, a device as
 * disk, kick, appicon), which GetDefDiskObject reads back */
u32 c_PutDefDiskObject(const u8 *d)
{
    u8 t = d ? P8(d, DO_Type) : 0;
    if (!t || t > 8) {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }
    char p[40] = "ENVARC:Sys/def_";
    u32 k = zl_strlen(p);
    for (const char *q = defname[t]; *q; q++)
        p[k++] = *q;
    p[k] = 0;
    return c_PutDiskObject(p, d);
}

/* ---- the calls of V44 and later (23.1), for the traditional, planar icon this library reads: no palette-mapped image is
 * ever made, so what asks for one is told there is none ---- */
#define IA(n) (0x80009000u + (n))       /* ICONA_Dummy + n (workbench/icon.h) */
#define ICONA_ErrorCode IA(1)
static u8 *Int, *Gfx, *Uti;
static u32 lib(u8 **b, const char *n)
{
    if (!*b) {
        u32 r[14] = { [A(1)] = (u32)n, [D(0)] = 36 };
        *b = (u8 *)zl_call(zl_sys, -552, r);
    }
    return (u32)*b;
}
static const u32 *tag(const u32 *tags, u32 id)
{
    u32 r[14] = { [D(0)] = id, [A(0)] = (u32)tags };
    return tags && lib(&Uti, "utility.library") ? (const u32 *)zl_call(Uti, -30, r) : 0;   /* FindTagItem */
}
static u32 tagv(const u32 *tags, u32 id, u32 def)
{
    const u32 *t = tag(tags, id);
    return t ? t[1] : def;
}
static u32 answer(const u32 *tags, u32 res)     /* ICONA_ErrorCode: 0, or IoErr */
{
    u32 *e = (u32 *)tagv(tags, ICONA_ErrorCode, 0), err = res ? 0 : IoErr();
    if (e)
        *e = err;
    return res;
}

/* the lists of memory (struct FreeList: a count, then a List of MemLists of one entry) */
static void fl_ready(u8 *fl)
{
    if (!P32(fl, 2))                    /* never used: an empty list */
        P32(fl, 2) = (u32)fl + 6, P32(fl, 6) = 0, P32(fl, 10) = (u32)fl + 2;
}
/* AddFreeList(freelist a0, mem a1, size a2) (-72): the memory is freed with the list */
u32 c_AddFreeList(u8 *fl, u32 mem, u32 size)
{
    u32 r[14] = { [D(0)] = 24, [D(1)] = MEMF_PUBLIC | MEMF_CLEAR };
    u8 *m = (u8 *)zl_call(zl_sys, -198, r);     /* AllocMem: a MemList */
    if (!m)
        return 0;
    P16(m, 14) = 1, P32(m, 16) = mem, P32(m, 20) = size;
    fl_ready(fl);
    u32 h[14] = { [A(0)] = (u32)fl + 2, [A(1)] = (u32)m };
    zl_call(zl_sys, -240, h);           /* AddHead */
    P16(fl, 0)++;
    return 1;
}
/* FreeAlloc(freelist a0, size a1, type a2) (-114): AllocMem, on the list */
u32 c_FreeAlloc(u8 *fl, u32 size, u32 type)
{
    u32 r[14] = { [D(0)] = size, [D(1)] = type };
    u32 m = zl_call(zl_sys, -198, r);
    if (m && !c_AddFreeList(fl, m, size)) {
        u32 f[14] = { [A(1)] = m, [D(0)] = size };
        zl_call(zl_sys, -210, f);
        m = 0;
    }
    return m;
}
static void fl_drop(u8 *fl, u8 *m)
{
    u32 r[14] = { [A(1)] = (u32)m };
    zl_call(zl_sys, -252, r);           /* Remove */
    u32 f[14] = { [A(0)] = (u32)m };
    zl_call(zl_sys, -228, f);           /* FreeEntry */
    P16(fl, 0)--;
}
/* FreeFree(freelist a0, mem a1) (-144): one piece; FreeFreeList(freelist a0) (-54): them all */
u32 c_FreeFree(u8 *fl, u32 mem)
{
    fl_ready(fl);
    for (u8 *m = (u8 *)P32(fl, 2); mem && P32(m, 0); m = (u8 *)P32(m, 0))
        if (P32(m, 16) == mem) {
            fl_drop(fl, m);
            return 1;
        }
    return 0;
}
void c_FreeFreeList(u8 *fl)
{
    fl_ready(fl);
    while (P32(P32(fl, 2), 0))
        fl_drop(fl, (u8 *)P32(fl, 2));
}

/* NewDiskObject(type d0) (-174): an icon without an image (its Image 0 by 0) */
u32 c_NewDiskObject(u32 type)
{
    u8 *d = type && type <= 8 ? (u8 *)AllocVec(DO_SIZEOF + 2 + IM_SIZEOF + DD_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR) : 0;
    if (!d) {
        SetIoErr(type && type <= 8 ? ERROR_NO_FREE_STORE : ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }
    P16(d, 0) = WB_DISKMAGIC, P16(d, 2) = 1;
    P8(d, DO_Type) = (u8)type;
    P32(d, 58) = P32(d, 62) = 0x80000000u;      /* NO_ICON_POSITION */
    P32(d, DO_StackSize) = 4096;
    P16(d, DO_Gadget + 12) = 4;                 /* GFLG_GADGIMAGE */
    P32(d, DO_Gadget + 18) = (u32)d + DO_SIZEOF + 2;
    if (type == 1 || type == 2 || type == 5)
        P32(d, DO_DrawerData) = (u32)d + DO_SIZEOF + 2 + IM_SIZEOF;
    return (u32)d;
}
/* DupDiskObjectA(icon a0, tags a1) (-150): written into memory and read again, so that it is one block of its own */
u32 c_DupDiskObjectA(const u8 *d, const u32 *tags)
{
    struct wr w = { 0, 0, MAXICON, 0 };
    if (!d)
        return 0;
    icon_out(&w, d);
    u32 need = w.n, n = 0;
    w.b = w.bad ? 0 : (u8 *)AllocVec(need, MEMF_PUBLIC);
    if (w.b) {
        w.n = 0, w.cap = need;
        icon_out(&w, d);
        n = parse(w.b, w.n);
        FreeVec(w.b);
    } else
        SetIoErr(w.bad ? ERROR_OBJECT_WRONG_TYPE : ERROR_NO_FREE_STORE);
    static const struct { u8 tag, at; } part[] = { { 60, DO_DrawerData }, { 61, DO_Gadget + 18 }, { 61, DO_Gadget + 22 },
        { 63, DO_DefaultTool }, { 64, DO_ToolTypes }, { 65, DO_ToolWindow } };
    for (u32 i = 0; n && i < sizeof part / sizeof part[0]; i++)
        if (!tagv(tags, IA(part[i].tag), 1))
            P32(n, part[i].at) = 0;
    if (n && !tagv(tags, IA(62), 1))            /* the images' data shared with the first icon's */
        for (u32 o = DO_Gadget + 18; o <= DO_Gadget + 22; o += 4)
            if (P32(n, o) && P32(d, o))
                P32(P32(n, o), 10) = P32(P32(d, o), 10);
    return answer(tags, n);
}
/* a default icon of a name: ENV:Sys/def_NAME.info, else ENVARC:'s */
static u32 defpath(char *p, u32 cap, const char *pre, const char *name)
{
    u32 a = zl_strlen(pre), b = zl_strlen(name);
    if (a + b + 1 > cap)
        return 0;
    zl_copy(p, pre, a);
    zl_copy(p + a, name, b + 1);
    return 1;
}
/* GetIconTagList(name a0, tags a1) (-180) */
u32 c_GetIconTagList(const char *name, const u32 *tags)
{
    const char *dn = (const char *)tagv(tags, IA(46), 0);
    u32 dt = tagv(tags, IA(45), 0), d = 0, fake = 0;
    char p[80];
    u8 *ident = (u8 *)tagv(tags, IA(122), 0);
    SetIoErr(0);
    if (ident) {                        /* no identification hook here: not known */
        ident[0] = 0;
        if (tagv(tags, IA(123), 0)) {
            answer(tags, 0);
            return 0;
        }
    }
    if (dn || dt) {
        if (dn)
            for (int k = 0; !d && k < 2; k++)
                if (defpath(p, sizeof p, k ? "ENVARC:Sys/def_" : "ENV:Sys/def_", dn))
                    d = c_GetDiskObject(p);
        if (!d && dt)
            d = c_GetDefDiskObject(dt);
        fake = 1;
    } else if (name && !(d = c_GetDiskObject(name)) && !tagv(tags, IA(47), 1))
        d = c_GetDefDiskObject(4), fake = 1;    /* WBPROJECT */
    u32 *isdef = (u32 *)tagv(tags, IA(49), 0);
    if (isdef)
        *isdef = d && fake;
    return answer(tags, d);
}
/* PutIconTagList(name a0, icon a1, tags a2) (-186) */
u32 c_PutIconTagList(const char *name, u8 *d, const u32 *tags)
{
    const char *dn = (const char *)tagv(tags, IA(55), 0);
    u32 dt = tagv(tags, IA(54), 0), ok = 0;
    char p[80];
    if (!d || !(name || dn || dt))
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
    else if (dn)
        ok = defpath(p, sizeof p, "ENVARC:Sys/def_", dn) ? c_PutDiskObject(p, d) : 0;
    else if (dt) {
        u8 was = P8(d, DO_Type);
        P8(d, DO_Type) = (u8)dt;
        ok = c_PutDefDiskObject(d);
        P8(d, DO_Type) = was;
    } else if (tagv(tags, IA(72), 0)) { /* only its position: the file's other parts as they are */
        u8 *old = (u8 *)c_GetDiskObject(name);
        if (old) {
            P32(old, 58) = P32(d, 58), P32(old, 62) = P32(d, 62);
            ok = c_PutDiskObject(name, old);
            c_FreeDiskObject(old);
        }
    } else
        ok = c_PutDiskObject(name, d);
    return answer(tags, ok);
}

/* IconControlA(icon a0, tags a1) (-156): the settings for every icon are kept and given back; the questions about a
 * palette-mapped image are answered 0 and not counted. The answer: how many tags were done */
static struct { u32 screen, precision, frameless, newicons, coloricons, hook, maxname; s16 emboss[4]; } gl =
    { 0, 16, 0, 1, 1, 0, 25, { -4, -4, 4, 4 } };        /* (PRECISION_ICON) */
u32 c_IconControlA(const u8 *d, const u32 *tags)
{
    static const struct { u8 set; u32 *v; } g[] = { { 2, &gl.screen }, { 4, &gl.precision }, { 8, &gl.frameless },
        { 10, &gl.newicons }, { 77, &gl.coloricons }, { 12, &gl.hook }, { 67, &gl.maxname } };
    u32 done = 0, err = 0, bad = 0;
    u32 st = (u32)tags;
    for (;;) {
        u32 r[14] = { [A(0)] = (u32)&st };
        const u32 *t = lib(&Uti, "utility.library") ? (const u32 *)zl_call(Uti, -48, r) : 0;   /* NextTagItem */
        if (!t)
            break;
        u32 id = t[0] - IA(0), known = 0;
        u32 *to = (u32 *)t[1];
        if (id == 1 || id == 75)
            continue;
        if (id == ICON_PICTURE - IA(0) && to) {
            u32 max = to[0], w, h, *px = d ? own_picture(d, &w, &h) : 0, *o = 0;
            if (px) {
                u32 tw = w > max ? max : w, th = h > max ? max : h;
                if ((o = (u32 *)AllocVec(8 + 4 * tw * th, MEMF_PUBLIC)))
                    o[0] = tw, o[1] = th, amicon_fit(px, w, h, o + 2, tw, th);
                FreeVec(px);
            }
            to[0] = (u32)o;
            done++;
            continue;
        }
        for (u32 i = 0; i < sizeof g / sizeof g[0]; i++)
            if (id == g[i].set)
                *g[i].v = t[1], known = 1;
            else if (id == g[i].set + 1u && to)
                *to = *g[i].v, known = 1;
        if (id == 6 && to)
            zl_copy(gl.emboss, to, 8), known = 1;
        else if (id == 7 && to)
            zl_copy(to, gl.emboss, 8), known = 1;
        else if (id >= 14 && id <= 80 && !known && id != 67) {
            if (!d) {
                err = 116, bad = (u32)t;        /* ERROR_REQUIRED_ARG_MISSING */
                break;
            }
            int get = id == 14 || id == 15 || (id <= 41 && (id & 1)) || (id >= 42 && id <= 44) || id >= 79;
            if (get && to)
                *to = id == 44 ? P32(d, DO_Gadget + 22) != 0 : 0;       /* HasRealImage2; the rest: no such image */
            known = get && (id == 33 || id == 35 || id == 42 || id == 44 || id >= 79);
        } else if (id == 49 && to && d)
            *to = 0, known = 1;
        done += known;
    }
    u32 *e = (u32 *)tagv(tags, ICONA_ErrorCode, 0), *ei = (u32 *)tagv(tags, IA(75), 0);
    if (e) *e = err;
    if (ei) *ei = bad;
    if (err) SetIoErr(err);
    return done;
}

static u32 textlen(u32 rp, const char *s)
{
    u32 r[14] = { [A(1)] = rp, [A(0)] = (u32)s, [D(0)] = zl_strlen(s) };
    return lib(&Gfx, "graphics.library") ? zl_call(Gfx, -54, r) & 0xFFFF : 0;
}
/* GetIconRectangleA(rp a0, icon a1, label a2, rect a3, tags a4) (-168) */
u32 c_GetIconRectangleA(u32 rp, const u8 *d, const char *label, s16 *q, const u32 *tags)
{
    if (!d || !q || (label && !rp))
        return 0;
    s32 w, h;
    icon_size(d, &w, &h);
    s32 x0 = 0, y0 = 0, x1 = w - 1, y1 = h - 1;
    if (!tagv(tags, IA(83), 0))
        x0 = gl.emboss[0], y0 = gl.emboss[1], x1 += gl.emboss[2], y1 += gl.emboss[3];
    if (label && *label) {
        s32 l = (s32)textlen(rp, label), lx = (w - l) / 2;
        if (lx < x0) x0 = lx;
        if (lx + l - 1 > x1) x1 = lx + l - 1;
        y1 += 1 + (s16)P16(rp, 58);             /* TxHeight */
    }
    if (x1 > 32767 || y1 > 32767 || x0 < -32768)
        return 0;
    q[0] = (s16)x0, q[1] = (s16)y0, q[2] = (s16)x1, q[3] = (s16)y1;
    return 1;
}
static void fill(u32 rp, u32 pen, s32 x0, s32 y0, s32 x1, s32 y1)
{
    if (x1 < x0 || y1 < y0)
        return;
    u32 p[14] = { [A(1)] = rp, [D(0)] = pen };
    zl_call(Gfx, -342, p);              /* SetAPen */
    u32 r[14] = { [A(1)] = rp, [D(0)] = (u32)x0, [D(1)] = (u32)y0, [D(2)] = (u32)x1, [D(3)] = (u32)y1 };
    zl_call(Gfx, -306, r);              /* RectFill */
}
/* the colour picture in the pens the screen has, each pixel the nearest (graphics' FindColor, asked once for a colour of 12
 * bits: 4096 answers at most, kept in a table), a selected one darker; the see-through parts left as they are. 0: no picture */
static int colours(u32 rp, const u8 *d, s32 x, s32 y, int sel)
{
    u32 w, h, *px = own_picture(d, &w, &h), sr[14] = { [A(0)] = 0 };
    if (!px)
        return 0;
    u8 *pen = (u8 *)AllocVec(4096 + 512 + w, MEMF_PUBLIC | MEMF_CLEAR), *has = pen + 4096;
    u32 layer = P32(rp, 0), win = layer ? P32(layer, 40) : 0, scr = win ? P32(win, 46) : 0, lock = 0;   /* (the window's screen) */
    if (!scr)
        scr = lock = zl_call(Int, -510, sr);    /* LockPubScreen(NULL) */
    u32 cm = scr ? P32(scr, 44 + 4) : 0;        /* sc_ViewPort.ColorMap */
    for (u32 v = 0; pen && cm && v < h; v++)
        for (u32 u = 0, from = 0; u <= w; u++) {
            u32 q = u < w ? px[v * w + u] : 0;
            if (q >> 31) {
                if (sel)
                    q = (q >> 1 & 0x7F7F7F) + (q >> 3 & 0x1F1F1F);
                u32 r = q >> 16 & 255, g = q >> 8 & 255, b = q & 255, k = (r >> 4) << 8 | (g >> 4) << 4 | b >> 4;
                if (!(has[k >> 3] & 1 << (k & 7))) {
                    u32 f[14] = { [A(3)] = cm, [D(1)] = r * 0x1010101u, [D(2)] = g * 0x1010101u, [D(3)] = b * 0x1010101u, [D(4)] = ~0u };
                    pen[k] = (u8)zl_call(Gfx, -1008, f);        /* FindColor */
                    has[k >> 3] |= (u8)(1 << (k & 7));
                }
                pen[4096 + 512 + u] = pen[k];
                continue;
            }
            if (u > from) {
                u32 l[14] = { [A(0)] = rp, [D(0)] = (u32)x + from, [D(1)] = (u32)y + v, [D(2)] = (u32)x + u - 1, [D(3)] = (u32)y + v,
                              [D(4)] = w, [A(2)] = (u32)pen + 4096 + 512 + from };
                zl_call(Gfx, -1056, l);         /* WriteChunkyPixels: the run before a see-through pixel */
            }
            from = u + 1;
        }
    if (lock) {
        u32 un[14] = { [A(0)] = 0, [A(1)] = lock };
        zl_call(Int, -516, un);
    }
    if (pen)
        FreeVec(pen);
    FreeVec(px);
    return pen && cm;
}
/* DrawIconStateA(rp a0, icon a1, label a2, left d0, top d1, state d2, tags a3) (-162) */
void c_DrawIconStateA(u32 rp, const u8 *d, const char *label, s32 x, s32 y, u32 state, const u32 *tags)
{
    if (!rp || !d || !lib(&Gfx, "graphics.library") || !lib(&Int, "intuition.library"))
        return;
    u32 dri = tagv(tags, IA(66), 0), sel = state == 1 || state == 6;    /* IDS_SELECTED, IDS_INACTIVESELECTED */
    const u16 *pens = dri ? (const u16 *)P32(dri, 4) : 0;
    s32 w, h;
    icon_size(d, &w, &h);
    u8 was = P8(rp, 25);                        /* FgPen */
    int frameless = tagv(tags, IA(70), gl.frameless) != 0;
    if (!tagv(tags, IA(83), 0)) {
        s32 x0 = x + gl.emboss[0], y0 = y + gl.emboss[1], x1 = x + w - 1 + gl.emboss[2], y1 = y + h - 1 + gl.emboss[3];
        u32 sh = pens ? pens[3] : 2, sd = pens ? pens[4] : 1;           /* SHINEPEN, SHADOWPEN */
        if (!frameless || tagv(tags, IA(71), 1))
            fill(rp, !frameless && sel && pens ? pens[5] : pens ? pens[7] : 0, x0, y0, x1, y1);
        if (!frameless) {
            fill(rp, sel ? sd : sh, x0, y0, x1, y0);
            fill(rp, sel ? sd : sh, x0, y0, x0, y1);
            fill(rp, sel ? sh : sd, x0 + 1, y1, x1, y1);
            fill(rp, sel ? sh : sd, x1, y0 + 1, x1, y1);
        }
    }
    u32 im = P32(d, DO_Gadget + 18), im2 = P32(d, DO_Gadget + 22);
    if (sel && im2)
        im = im2, state = 0;
    if (colours(rp, d, x, y, sel))
        ;
    else if (im) {
        u32 r[14] = { [A(0)] = rp, [A(1)] = im, [A(2)] = dri, [D(0)] = (u32)x, [D(1)] = (u32)y, [D(2)] = state };
        zl_call(Int, -618, r);          /* DrawImageState */
    }
    u32 p[14] = { [A(1)] = rp, [D(0)] = was };
    zl_call(Gfx, -342, p);
    if (label && *label) {
        s32 l = (s32)textlen(rp, label), ly = y + h + 1;
        if (!tagv(tags, IA(83), 0))
            ly += gl.emboss[3];
        u32 m[14] = { [A(1)] = rp, [D(0)] = (u32)(x + (w - l) / 2), [D(1)] = (u32)(ly + (s16)P16(rp, 62)) };
        zl_call(Gfx, -240, m);          /* Move; TxBaseline */
        u32 r[14] = { [A(1)] = rp, [A(0)] = (u32)label, [D(0)] = zl_strlen(label) };
        zl_call(Gfx, -60, r);           /* Text */
        if (tagv(tags, IA(89), 0))      /* a link: underlined */
            fill(rp, was, x + (w - l) / 2, ly + (s16)P16(rp, 62) + 1, x + (w - l) / 2 + l - 1, ly + (s16)P16(rp, 62) + 1);
    }
}
/* LayoutIconA(icon a0, screen a1, tags a2) (-192): a planar icon needs no remapping: done */
u32 c_LayoutIconA(const u8 *d) { return d != 0; }
/* ChangeToSelectedIconColor(cr a0) (-198): the colour darkened */
void c_ChangeToSelectedIconColor(u8 *cr)
{
    for (int i = 0; cr && i < 3; i++)
        cr[i] = (u8)(cr[i] * 2 / 3);
}
