/* SPDX-License-Identifier: GPL-2.0-only */
/* diskfont.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 15.5): take-over's
 * OpenDiskFont and AvailFonts (user/zine/bfont.c, the same source, built with ZFONT_LIB) over files read through dos;
 * every .font contents file and font file is checked by the desktop's reader (display/server/amifont.c) before it is
 * loaded. FONTS: is the prefix's SYS/Fonts, then Zenix's /usr/share/fonts/amiga (15.2). */
#include "dfhook.h"

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; zl_call(base, lvo, _r); })
static struct df_z df_z;
const char *df_prog = "the program";
#define MAXFILE (1u << 20)              /* af_load's own limit (AF_BIGFILE) */

static u8 *gfx(void)
{
    if (!df_z.lib[1])
        df_z.lib[1] = (u8 *)C(zl_sys, -552, _r[A(1)] = (u32)"graphics.library", _r[D(0)] = 0);
    u8 *me = (u8 *)C(zl_sys, -294, _r[A(1)] = 0);              /* FindTask(0): its name for the messages */
    if (me && P32(me, 10))
        df_prog = (const char *)P32(me, 10);
    return df_z.lib[1];
}
struct df_z *df_get(void) { gfx(); return &df_z; }
u32 c_TypeOfMem(u32 a) { return C(zl_sys, -534, _r[A(1)] = a); }
u32 c_OpenFont(const u8 *ta) { return C(gfx(), -72, _r[A(0)] = (u32)ta); }
void c_CloseFont(u8 *tf) { C(gfx(), -78, _r[A(1)] = (u32)tf); }
u32 c_LoadSeg(const char *name, u32 a, u32 b) { (void)a, (void)b; return C(zl_dos, -150, _r[D(1)] = (u32)name); }
void zb_font_add(u8 *tf) { C(gfx(), -480, _r[A(1)] = (u32)tf); }
void zb_say(const char *s)
{
    u32 o = C(zl_dos, -60, (void)0);                           /* Output() */
    if (o)
        C(zl_dos, -48, _r[D(1)] = o, _r[D(2)] = (u32)s, _r[D(3)] = zl_strlen(s));
    else                                                       /* (started from an icon: to exec's debug output) */
        while (*s)
            C(zl_sys, -516, _r[D(0)] = (u8)*s++);
}
/* the whole file into memory (zb_file_done gives it back): 0, or 1 when it cannot be read */
int zb_file_bytes(const char *name, const u8 **f, u32 *size)
{
    u32 fh = Open(name, MODE_OLDFILE);
    if (!fh)
        return 1;
    s32 n = Seek(fh, 0, OFFSET_END);
    n = Seek(fh, 0, OFFSET_BEGINNING);
    u8 *b = n > 0 && (u32)n <= MAXFILE ? (u8 *)AllocVec((u32)n, MEMF_PUBLIC) : 0;
    if (!b || Read(fh, b, n) != n) {
        Close(fh);
        if (b)
            FreeVec(b);
        return 1;
    }
    Close(fh);
    *f = b, *size = (u32)n;
    return 0;
}
void zb_file_done(const u8 *f) { FreeVec((void *)f); }

/* each NAME.font of the two folders of FONTS: in turn (the second's names that the first has are left out by
 * AvailFonts' caller seeing them twice: a name is listed once a folder) */
static const char *const fdirs[] = { "FONTS:", "Zenix:usr/share/fonts/amiga" };
static struct { u32 lk, dir; u8 *fib, *data; char path[160]; } fs;
static void fs_end(void)
{
    if (fs.data) FreeVec(fs.data), fs.data = 0;
    if (fs.lk) C(zl_dos, -90, _r[D(1)] = fs.lk), fs.lk = 0;
    if (fs.fib) FreeVec(fs.fib), fs.fib = 0;
}
int zf_font_next(u32 *it, const char **name, u32 *nl, const u8 **d, u32 *sz)
{
    if (!*it) {
        fs_end();
        fs.dir = 0;
        fs.fib = (u8 *)AllocVec(260, MEMF_PUBLIC | MEMF_CLEAR);
        if (!fs.fib)
            return 0;
    }
    if (fs.data) FreeVec(fs.data), fs.data = 0;
    for (;;) {
        if (!fs.lk) {
            if (fs.dir >= 2) {
                fs_end();
                return 0;
            }
            fs.lk = C(zl_dos, -84, _r[D(1)] = (u32)fdirs[fs.dir], _r[D(2)] = (u32)-2);
            if (!fs.lk || !C(zl_dos, -102, _r[D(1)] = fs.lk, _r[D(2)] = (u32)fs.fib)) {
                if (fs.lk) C(zl_dos, -90, _r[D(1)] = fs.lk), fs.lk = 0;
                fs.dir++;
                continue;
            }
        }
        if (++*it > 1000 || !C(zl_dos, -108, _r[D(1)] = fs.lk, _r[D(2)] = (u32)fs.fib)) {
            C(zl_dos, -90, _r[D(1)] = fs.lk), fs.lk = 0;
            fs.dir++;
            continue;
        }
        const char *n = (const char *)fs.fib + 8;
        u32 l = zl_strlen(n), dl = zl_strlen(fdirs[fs.dir]);
        if ((s32)P32(fs.fib, 4) > 0 || l < 6 || dl + 1 + l >= sizeof fs.path)
            continue;
        zl_copy(fs.path, fdirs[fs.dir], dl);
        u32 k = dl;
        if (fs.path[k - 1] != ':')
            fs.path[k++] = '/';
        zl_copy(fs.path + k, n, l + 1);
        const u8 *data;
        u32 size;
        if (zb_file_bytes(fs.path, &data, &size))
            continue;
        fs.data = (u8 *)data;
        *name = fs.path + k, *nl = l, *d = data, *sz = size;
        return 1;
    }
}
