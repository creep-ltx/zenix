/* SPDX-License-Identifier: GPL-2.0-only */
/* gmui38 (DESIGN D57, docs/d57-zine-guest.md 17.6 and 17.10): what a MUI 3.x muimaster.library opens beyond OpenMUI,
 * called as the autodocs describe them (never MUI 3.8 itself): iffparse's entry and exit handlers and collections,
 * the clipboard through iffparse and clipboard.device, a datatypes picture from an ILBM file this program writes,
 * rexxsyslib's argstrings and messages, BOOPSI's pointerclass. Written in C with the NDK's names and numbers (no NDK
 * file used), built like gboopsi (ggadc.S's start, lcall and hook_c). One line per check, "gmui38: NAME ok" or
 * "gmui38: NAME BAD ...". `gmui38 write TEXT`: TEXT put on the clipboard (FTXT/CHRS) only; `gmui38 read`: the
 * clipboard's text said ("gmui38: clip TEXT"), for a second guest to read what the first wrote. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
extern void hook_c(void);                       /* ggadc.S: a hook's entry, the C function in h_SubEntry */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int, *Gfx, *Util, *Iff;

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define MKID(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))
#define TAG_USER 0x80000000u
#define DTA_Dummy (TAG_USER + 0x1000)

static void pr(const char *f, u32 a, u32 b, u32 c, u32 d)
{
    u32 v[4] = { a, b, c, d };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);    /* VPrintf */
}
static void *lib(const char *n) { return (void *)C(Sys, -552, _r[A1] = (u32)n, _r[D0] = 0); }
static void ok(const char *what, int good, u32 a, u32 b)
{
    if (good)
        pr("gmui38: %s ok\n", (u32)what, 0, 0, 0);
    else
        pr("gmui38: %s BAD %ld %ld\n", (u32)what, a, b, 0);
}
static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static int same(const u8 *a, const char *b, u32 n) { for (u32 i = 0; i < n; i++) if (a[i] != (u8)b[i]) return 0; return 1; }

/* ---- iffparse: entry and exit handlers, collections ---- */
static u32 entries, exits, rtc;
static u32 h_entry(u8 *hook, u8 *obj, s32 *cmd)
{
    u32 a4;                             /* ParseIFF's caller's: a program's small data (docs/d57-zine-guest.md 28) */
    __asm__ volatile("move.l %%a4,%0" : "=d"(a4));
    (void)hook;
    entries += *cmd == 5 && obj == (u8 *)&entries && a4 == 0x5A5A0004;
    return 0;
}
static u32 h_exit(u8 *hook, u8 *obj, s32 *cmd)
{
    (void)hook, (void)obj;
    exits += *cmd == 6;
    return exits == 1 && rtc ? (u32)-12 : 0;     /* IFF_RETURN2CLIENT the first time, when asked */
}
static u32 hk_entry[5] = { 0, 0, (u32)hook_c, (u32)h_entry, 0 }, hk_exit[5] = { 0, 0, (u32)hook_c, (u32)h_exit, 0 };
static void chunk(u8 *iff, u32 id, const char *d)
{
    C(Iff, -84, _r[A0] = (u32)iff, _r[D0] = 0, _r[D1] = id, _r[D2] = slen(d));       /* PushChunk */
    C(Iff, -66, _r[A0] = (u32)iff, _r[A1] = (u32)d, _r[D0] = slen(d));                /* WriteChunkBytes */
    C(Iff, -90, _r[A0] = (u32)iff);                                                   /* PopChunk */
}
static void check_iff(void)
{
    u8 *iff = (u8 *)C(Iff, -30);
    u32 fh = iff ? C(Dos, -30, _r[D1] = (u32)"T:gmui38.iff", _r[D2] = 1006) : 0;
    if (!fh) {
        ok("handlers", 0, (u32)iff, 0);
        return;
    }
    *(u32 *)iff = fh;
    C(Iff, -234, _r[A0] = (u32)iff);                                                  /* InitIFFasDOS */
    C(Iff, -36, _r[A0] = (u32)iff, _r[D0] = 1);                                       /* OpenIFF, write */
    C(Iff, -84, _r[A0] = (u32)iff, _r[D0] = MKID('T', 'E', 'S', 'T'), _r[D1] = MKID('F', 'O', 'R', 'M'), _r[D2] = (u32)-1);
    chunk(iff, MKID('N', 'A', 'M', 'E'), "one");
    chunk(iff, MKID('D', 'A', 'T', 'A'), "x");
    chunk(iff, MKID('N', 'A', 'M', 'E'), "two");
    C(Iff, -90, _r[A0] = (u32)iff);
    C(Iff, -48, _r[A0] = (u32)iff);                                                   /* CloseIFF */
    C(Dos, -36, _r[D1] = fh);
    C(Iff, -54, _r[A0] = (u32)iff);                                                   /* FreeIFF */
    for (int pass = 0; pass < 2; pass++) {      /* pass 1: the exit handler answers IFF_RETURN2CLIENT once (a new
                                                 * handle each pass: handlers stay with a handle until FreeIFF) */
        entries = exits = 0, rtc = pass;
        if (!(iff = (u8 *)C(Iff, -30)))
            break;
        fh = C(Dos, -30, _r[D1] = (u32)"T:gmui38.iff", _r[D2] = 1005);
        *(u32 *)iff = fh;
        C(Iff, -234, _r[A0] = (u32)iff);
        C(Iff, -36, _r[A0] = (u32)iff, _r[D0] = 0);
        C(Iff, -102, _r[A0] = (u32)iff, _r[D0] = MKID('T', 'E', 'S', 'T'), _r[D1] = MKID('F', 'O', 'R', 'M'), _r[D2] = 1,
          _r[A1] = (u32)hk_entry, _r[A2] = (u32)&entries);                            /* EntryHandler */
        C(Iff, -108, _r[A0] = (u32)iff, _r[D0] = MKID('T', 'E', 'S', 'T'), _r[D1] = MKID('D', 'A', 'T', 'A'), _r[D2] = 1,
          _r[A1] = (u32)hk_exit, _r[A2] = 0);                                         /* ExitHandler */
        C(Iff, -138, _r[A0] = (u32)iff, _r[D0] = MKID('T', 'E', 'S', 'T'), _r[D1] = MKID('N', 'A', 'M', 'E'));   /* Collection */
        C(Iff, -150, _r[A0] = (u32)iff, _r[D0] = MKID('T', 'E', 'S', 'T'), _r[D1] = MKID('F', 'O', 'R', 'M')); /* StopOnExit */
        s32 r = (s32)C(Iff, -42, _r[A0] = (u32)iff, _r[D0] = 0, _r[12] = 0x5A5A0004);  /* ParseIFF, SCAN */
        u32 e1 = exits;
        if (pass == 1)
            r = (s32)C(Iff, -42, _r[A0] = (u32)iff, _r[D0] = 0);                      /* on to the FORM's end */
        u32 *ci = (u32 *)C(Iff, -162, _r[A0] = (u32)iff, _r[D0] = MKID('T', 'E', 'S', 'T'), _r[D1] = MKID('N', 'A', 'M', 'E'));
        u32 *ci2 = ci ? (u32 *)ci[0] : 0;
        int good = r == -2 && entries == 1 && exits == 1 && ci && ci[1] == 3 && same((u8 *)ci[2], "two", 3) && ci2 &&
                   same((u8 *)ci2[2], "one", 3) && !ci2[0] && (pass == 0 || e1 == 1);
        ok(pass ? "return2client" : "handlers", good, (u32)r, entries * 10 + exits);
        C(Iff, -48, _r[A0] = (u32)iff);
        C(Dos, -36, _r[D1] = fh);
        C(Iff, -54, _r[A0] = (u32)iff);
    }
}

/* ---- the clipboard: FTXT/CHRS through iffparse on clipboard.device's unit 0 ---- */
static int clip_write(const char *text)
{
    u8 *iff = (u8 *)C(Iff, -30), *ch = (u8 *)C(Iff, -246, _r[D0] = 0);              /* OpenClipboard */
    int good = 0;
    if (iff && ch) {
        *(u32 *)iff = (u32)ch;
        C(Iff, -240, _r[A0] = (u32)iff);                                              /* InitIFFasClip */
        if (!C(Iff, -36, _r[A0] = (u32)iff, _r[D0] = 1)) {
            C(Iff, -84, _r[A0] = (u32)iff, _r[D0] = MKID('F', 'T', 'X', 'T'), _r[D1] = MKID('F', 'O', 'R', 'M'), _r[D2] = (u32)-1);
            chunk(iff, MKID('C', 'H', 'R', 'S'), text);
            good = C(Iff, -90, _r[A0] = (u32)iff) == 0;
            C(Iff, -48, _r[A0] = (u32)iff);
        }
    }
    if (ch)
        C(Iff, -252, _r[A0] = (u32)ch);                                               /* CloseClipboard */
    if (iff)
        C(Iff, -54, _r[A0] = (u32)iff);
    return good;
}
static int clip_read(u8 *buf, u32 max)
{
    u8 *iff = (u8 *)C(Iff, -30), *ch = (u8 *)C(Iff, -246, _r[D0] = 0);
    s32 n = -1;
    if (iff && ch) {
        *(u32 *)iff = (u32)ch;
        C(Iff, -240, _r[A0] = (u32)iff);
        if (!C(Iff, -36, _r[A0] = (u32)iff, _r[D0] = 0)) {
            C(Iff, -126, _r[A0] = (u32)iff, _r[D0] = MKID('F', 'T', 'X', 'T'), _r[D1] = MKID('C', 'H', 'R', 'S'));   /* StopChunk */
            if (C(Iff, -42, _r[A0] = (u32)iff, _r[D0] = 0) == 0)
                n = (s32)C(Iff, -60, _r[A0] = (u32)iff, _r[A1] = (u32)buf, _r[D0] = max - 1);   /* ReadChunkBytes */
            C(Iff, -48, _r[A0] = (u32)iff);
        }
    }
    if (ch)
        C(Iff, -252, _r[A0] = (u32)ch);
    if (iff)
        C(Iff, -54, _r[A0] = (u32)iff);
    if (n >= 0)
        buf[n] = 0;
    return n;
}

/* ---- datatypes: a 16 x 8 picture of 2 planes (4 colours, ByteRun1) written to T:, then read as an object ---- */
static void check_datatypes(void)
{
    void *Dt = lib("datatypes.library");
    static const u8 head[] = { 'F','O','R','M', 0,0,0,0, 'I','L','B','M',
        'B','M','H','D', 0,0,0,20, 0,16, 0,8, 0,0, 0,0, 2, 0, 1, 0, 0,0, 10,11, 1,64, 0,200,
        'C','M','A','P', 0,0,0,12, 0,0,0, 255,255,255, 255,0,0, 0,0,255,
        'B','O','D','Y' };
    u8 f[sizeof head + 4 + 64], *p = f + sizeof head + 4;
    memcpy(f, head, sizeof head);
    /* each row: plane 0 then plane 1, two bytes each; rows 0-3 colour 1 (plane 0 set) as a run, rows 4-7 colour 2
     * (plane 1 set) written literally */
    for (int y = 0; y < 8; y++) {
        u8 a = y < 4 ? 0xFF : 0, b = y < 4 ? 0 : 0xFF;
        *p++ = (u8)-1, *p++ = a;                        /* run: 2 bytes of a */
        *p++ = 1, *p++ = b, *p++ = b;                   /* literal: 2 bytes */
    }
    u32 blen = (u32)(p - (f + sizeof head + 4)), flen = (u32)(p - f);
    f[sizeof head] = 0, f[sizeof head + 1] = 0, f[sizeof head + 2] = (u8)(blen >> 8), f[sizeof head + 3] = (u8)blen;
    f[4] = 0, f[5] = 0, f[6] = (u8)((flen - 8) >> 8), f[7] = (u8)(flen - 8);
    u32 fh = C(Dos, -30, _r[D1] = (u32)"T:gmui38.ilbm", _r[D2] = 1006);
    if (fh) {
        C(Dos, -48, _r[D1] = fh, _r[D2] = (u32)f, _r[D3] = flen);
        C(Dos, -36, _r[D1] = fh);
    }
    u8 *o = Dt ? (u8 *)C(Dt, -48, _r[D0] = (u32)"T:gmui38.ilbm", _r[A0] = 0) : 0;   /* NewDTObjectA */
    u32 w = 0, h = 0, nc = 0, bm = 0, gid = 0;
    u32 gt[] = { DTA_Dummy + 125, (u32)&w, DTA_Dummy + 124, (u32)&h, DTA_Dummy + 209, (u32)&nc, DTA_Dummy + 202, (u32)&bm,
                 DTA_Dummy + 31, (u32)&gid, 0 };
    u32 n = o ? C(Dt, -66, _r[A0] = (u32)o, _r[A2] = (u32)gt) : 0;                  /* GetDTAttrsA */
    u32 px0 = 0, px7 = 0;
    if (bm) {                                           /* the pixels at (0,0) and (0,7) from its planes */
        u32 bpr = *(u16 *)bm;
        u8 *p0 = *(u8 **)(bm + 8), *p1 = *(u8 **)(bm + 12);
        px0 = (p0[0] >> 7 & 1) | (p1[0] >> 7 & 1) << 1;
        px7 = (p0[7 * bpr] >> 7 & 1) | (p1[7 * bpr] >> 7 & 1) << 1;
    }
    ok("datatypes", o && n == 5 && w == 16 && h == 8 && nc == 4 && gid == MKID('p', 'i', 'c', 't') && px0 == 1 && px7 == 2,
       w * 1000 + h * 100 + nc * 10 + n, px0 * 10 + px7);
    /* laid out for the public screen with remapping: the colours become its pens, a bitmap of its depth */
    u8 *scr = (u8 *)C(Int, -510, _r[A0] = 0);                                       /* LockPubScreen */
    u32 st[] = { DTA_Dummy + 212, (u32)scr, 0 };
    if (o)
        C(Dt, -60, _r[A0] = (u32)o, _r[A1] = 0, _r[A2] = 0, _r[A3] = (u32)st);       /* SetDTAttrsA */
    u32 lay[3] = { 0x602, 0, 1 }, dest = 0, ct = 0;
    u32 lr = o ? C(Dt, -90, _r[A0] = (u32)o, _r[A1] = 0, _r[A2] = 0, _r[A3] = (u32)lay) : 0;   /* DTM_PROCLAYOUT */
    u32 gt2[] = { DTA_Dummy + 215, (u32)&dest, DTA_Dummy + 206, (u32)&ct, 0 };
    if (o)
        C(Dt, -66, _r[A0] = (u32)o, _r[A2] = (u32)gt2);
    u8 *sbm = scr ? *(u8 **)(scr + 88) : 0;
    ok("dtlayout", lr && dest && ct && sbm && *(u8 *)(dest + 5) == *(u8 *)(sbm + 5), lr, dest ? *(u8 *)(dest + 5) : 0);
    if (scr)
        C(Int, -516, _r[A0] = 0, _r[A1] = (u32)scr);
    if (o)
        C(Dt, -54, _r[A0] = (u32)o);                                                  /* DisposeDTObject */
    u8 *bad = Dt ? (u8 *)C(Dt, -48, _r[D0] = (u32)"T:gmui38.iff", _r[A0] = 0) : 0;   /* not a picture */
    u32 err = C(Dos, -132);
    ok("dtunknown", Dt && !bad && err == 2000, (u32)bad, err);
}

/* ---- rexxsyslib ---- */
static void check_rexx(void)
{
    void *Rx = lib("rexxsyslib.library");
    u8 *a = Rx ? (u8 *)C(Rx, -126, _r[A0] = (u32)"hello", _r[D0] = 5) : 0;           /* CreateArgstring */
    u32 len = a ? C(Rx, -138, _r[A0] = (u32)a) : 0;
    u8 *m = Rx ? (u8 *)C(Rx, -144, _r[A0] = 0, _r[A1] = (u32)"zx", _r[D0] = (u32)"HOST") : 0;   /* CreateRexxMsg */
    u32 filled = 0, isrexx = 1;
    u8 *a1 = 0;
    if (m) {
        *(u32 *)(m + 40) = (u32)"cmd", *(u32 *)(m + 44) = 42;
        filled = C(Rx, -162, _r[A0] = (u32)m, _r[D0] = 2, _r[D1] = 2);                 /* FillRexxMsg: ARG1 a number */
        a1 = *(u8 **)(m + 44);
        isrexx = C(Rx, -168, _r[A0] = (u32)m);
    }
    int good = a && len == 5 && same(a, "hello", 6) && m && filled && a1 && same(a1, "42", 3) &&
               same(*(u8 **)(m + 40), "cmd", 4) && !isrexx;
    if (m) {
        C(Rx, -156, _r[A0] = (u32)m, _r[D0] = 2);                                     /* ClearRexxMsg */
        good = good && !*(u32 *)(m + 40);
        C(Rx, -150, _r[A0] = (u32)m);                                                 /* DeleteRexxMsg */
    }
    if (a)
        C(Rx, -132, _r[A0] = (u32)a);
    for (int off = 168; Rx && off <= 232; off += 16) {                                 /* RxsLib's lists: empty, clips 200 */
        u8 *l = (u8 *)Rx + off;
        good = good && *(u8 **)l == l + 4 && !*(u32 *)(l + 4) && *(u8 **)(l + 8) == l;
    }
    ok("rexxsyslib", good, len, filled);
}

/* ---- pointerclass ---- */
static void check_pointer(void)
{
    u32 tl[] = { 0x80039002u, (u32)-3, 0x80039004u, 1, 0 };   /* POINTERA_XOffset, POINTERA_WordWidth */
    u8 *o = (u8 *)C(Int, -636, _r[A0] = 0, _r[A1] = (u32)"pointerclass", _r[A2] = (u32)tl);
    u32 x = 0, ww = 0;
    if (o) {
        C(Int, -654, _r[D0] = 0x80039002u, _r[A0] = (u32)o, _r[A1] = (u32)&x);
        C(Int, -654, _r[D0] = 0x80039004u, _r[A0] = (u32)o, _r[A1] = (u32)&ww);
        C(Int, -642, _r[A0] = (u32)o);
    }
    ok("pointerclass", o && (s32)x == -3 && ww == 1, (u32)o, x);
}

int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    Int = lib("intuition.library");
    Gfx = lib("graphics.library");
    Util = lib("utility.library");
    Iff = lib("iffparse.library");
    const char *args = (const char *)C(Dos, -534);        /* GetArgStr */
    u8 buf[80];
    if (args && args[0] == 'w') {                         /* write TEXT */
        const char *t = args + 5;
        u32 n = 0;
        while (t[n] && t[n] != '\n' && n < 60)
            buf[n] = (u8)t[n], n++;
        buf[n] = 0;
        ok("clipwrite", clip_write((const char *)buf), 0, 0);
        return 0;
    }
    if (args && args[0] == 'r') {
        s32 n = clip_read(buf, sizeof buf);
        pr("gmui38: clip %s\n", n >= 0 ? (u32)buf : (u32)"(none)", 0, 0, 0);
        return 0;
    }
    check_iff();
    int w = clip_write("zenix clip");
    s32 n = clip_read(buf, sizeof buf);
    ok("clipboard", w && n == 10 && same(buf, "zenix clip", 11), (u32)w, (u32)n);
    check_datatypes();
    check_rexx();
    check_pointer();
    pr("gmui38: end\n", 0, 0, 0, 0);
    return 0;
}
