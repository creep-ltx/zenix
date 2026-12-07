/* SPDX-License-Identifier: GPL-2.0-only */
/* icon.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 14.4): Workbench icons read
 * from NAME.info files and their tool types. Written from the RKRM (Libraries, "Workbench and Icon Library": the
 * DiskObject, DrawerData, the tool types) and the icon.library autodocs, with the NDK 3.2's names and numbers; the
 * file's layout (the DiskObject, then the DrawerData, the images, the default tool, the tool types, the tool window,
 * DrawerData2) checked on real icons, each length against the file's end. Never from AmigaOS code. */
#include "zlib.h"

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
    struct rd r = { f, (u32)size, 0, 0, 0, 0, 0 };
    r.cap = DO_SIZEOF + DD_SIZEOF + 2 * (u32)size + 64;
    r.out = (u8 *)AllocVec(r.cap, MEMF_PUBLIC | MEMF_CLEAR);
    if (!r.out) {
        FreeVec(f);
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
    FreeVec(f);                         /* (a tail after this, as OS 3.5's icons have, is left alone) */
    if (r.bad) {
        FreeVec(r.out);
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }
    return (u32)r.out;
}
/* FreeDiskObject(diskobj a0) (-90) */
void c_FreeDiskObject(u8 *d) { if (d) FreeVec(d); }
/* GetDefDiskObject(type d0) (-120): a plain icon of that type (no image) */
u32 c_GetDefDiskObject(u32 type)
{
    u8 *d = (u8 *)AllocVec(DO_SIZEOF + 4, MEMF_PUBLIC | MEMF_CLEAR);
    if (!d)
        return 0;
    P16(d, 0) = WB_DISKMAGIC, P16(d, 2) = 1;
    P8(d, DO_Type) = (u8)type;
    P32(d, 58) = P32(d, 62) = 0x80000000u;  /* NO_ICON_POSITION */
    P32(d, DO_StackSize) = 4096;
    return (u32)d;
}
/* GetDiskObjectNew(name a0) (-132): GetDiskObject, else a default project icon */
u32 c_GetDiskObjectNew(const char *name)
{
    u32 d = c_GetDiskObject(name);
    return d ? d : c_GetDefDiskObject(4);   /* WBPROJECT */
}
/* FindToolType(array a0, name a1) (-96): the value after "NAME=" (or the end of "NAME"), the name without case */
u32 c_FindToolType(char **tt, const char *name)
{
    for (u32 i = 0; tt && name && tt[i] && i < 1024; i++) {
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
u32 c_BumpRevision(char *nw, const char *old)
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
    char buf[40];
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
    for (const char *r = rest; *r && k < 30; r++)
        buf[k++] = *r;
    buf[k < 30 ? k : 30] = 0;
    zl_copy(nw, buf, (k < 30 ? k : 30) + 1);
    return (u32)nw;
}
