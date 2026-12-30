/* SPDX-License-Identifier: GPL-2.0-only */
/* gasl (DESIGN D57, docs/d57-zine-guest.md 15.12): guest mode's step (d) beyond what Lister calls. Written in C with
 * the NDK's names and numbers (no NDK file used), built like ggfx (ggadc.S's start and lcall, one code hunk). One line
 * per check, "gasl: NAME ok" or "gasl: NAME BAD ...": the request structures' offsets (asl.library loaded on demand),
 * dos's list (LockDosList), a catalog in svenska read through ENV:Language, ParseDate, StrConvert, PutDiskObject and
 * DeleteDiskObject, ZipWindow (CHANGEWINDOW at the zoom box and back). Then the requesters, each announced by a line
 * the test waits for: the file requester ("gasl: file DRAWER NAME" or "gasl: cancel"), a second one cancelled, the font
 * requester (its font opened with diskfont.library and a line drawn in it: "gasl: diskfont ok NAME SIZE"), the screen
 * mode requester ("gasl: mode ID W H D"); then its menus opened and closed without a pick ("gasl: verify",
 * "gasl: menunull"), then "gasl: end". `gasl checks`: the checks only. `gasl detach`: a second process lives on, the main one returns 5 (zine's
 * status 5 at once, 15.2). */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
extern void hook_get(void);                     /* ggadc.S: a hook giving the bytes at h_Data one by one */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int, *Gfx, *Gt, *Asl, *Icon, *Loc, *Df;

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static int seq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define WA(n) (0x80000063u + (n))
#define ASL_TB 0x80080000u
static void pr(const char *f, u32 a, u32 b, u32 c, u32 d)
{
    u32 v[4] = { a, b, c, d };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);    /* VPrintf */
}
static void *lib(const char *n) { return (void *)C(Sys, -552, _r[A1] = (u32)n, _r[D0] = 0); }
static void ok(const char *what, int good, u32 a, u32 b)
{
    if (good)
        pr("gasl: %s ok\n", (u32)what, 0, 0, 0);
    else
        pr("gasl: %s BAD %ld %ld\n", (u32)what, a, b, 0);
}
static void wfile(const char *name, const void *d, u32 n)
{
    u32 fh = C(Dos, -30, _r[D1] = (u32)name, _r[D2] = 1006);
    if (fh) {
        C(Dos, -48, _r[D1] = fh, _r[D2] = (u32)d, _r[D3] = n);
        C(Dos, -36, _r[D1] = fh);
    }
}

static void check_offsets(void)         /* the UserData fields where libraries/asl.h has them */
{
    u32 t[3] = { ASL_TB + 52, 0x1234, 0 };
    u8 *f = (u8 *)C(Asl, -48, _r[D0] = 0, _r[A0] = (u32)t), *o = (u8 *)C(Asl, -48, _r[D0] = 1, _r[A0] = (u32)t),
       *s = (u8 *)C(Asl, -48, _r[D0] = 2, _r[A0] = (u32)t);
    ok("offsets", f && o && s && *(u32 *)(f + 40) == 0x1234 && *(u32 *)(o + 20) == 0x1234 &&
       *(u32 *)(s + 44) == 0x1234 && *(u32 *)(f + 8) && *(u32 *)(o + 8), (u32)f, (u32)s);
    C(Asl, -54, _r[A0] = (u32)f);
    C(Asl, -54, _r[A0] = (u32)o);
    C(Asl, -54, _r[A0] = (u32)s);
}
static void check_doslist(void)
{
    int work = 0, home = 0;
    u32 task = 0;
    u32 dl = C(Dos, -654, _r[D1] = 16 | 8 | 1);       /* LDF_ASSIGNS | LDF_VOLUMES | LDF_READ */
    for (u32 e = dl; (e = C(Dos, -690, _r[D1] = e, _r[D2] = 16 | 8)) != 0;) {
        const u8 *b = (const u8 *)(*(u32 *)(e + 40) << 2);
        char n[40];
        u32 k = b[0] < 39 ? b[0] : 39;
        memcpy(n, b + 1, k);
        n[k] = 0;
        work |= seq(n, "Work");
        home |= seq(n, "Home");
        if (*(u32 *)(e + 4) == 2)       /* DLT_VOLUME: its dol_Task */
            task = *(u32 *)(e + 8);
    }
    u32 f = C(Dos, -684, _r[D1] = dl, _r[D2] = (u32)"work:", _r[D3] = 16);
    C(Dos, -660, _r[D1] = 16 | 8 | 1);
    ok("doslist", work && home && f, (u32)work, (u32)home);
    /* what AmigaOS 3.2's Find asks the volume (23.9): ACTION_IS_FILESYSTEM, its root by ACTION_LOCATE_OBJECT, a name in it */
    static u8 nm[2][8] __attribute__((aligned(4))) = { "\0", "\5tests" };
    static u32 id[9] __attribute__((aligned(4)));
    char b1[40] = "", b2[40] = "";
    s32 fs = task ? (s32)C(Dos, -240, _r[D1] = task, _r[D2] = 1027) : 0;
    u32 l1 = task ? C(Dos, -240, _r[D1] = task, _r[D2] = 8, _r[D4] = (u32)nm[0] >> 2, _r[D5] = (u32)-2) : 0;
    u32 l2 = l1 ? C(Dos, -240, _r[D1] = task, _r[D2] = 8, _r[D3] = l1, _r[D4] = (u32)nm[1] >> 2, _r[D5] = (u32)-2) : 0;
    u32 di = task ? C(Dos, -240, _r[D1] = task, _r[D2] = 25, _r[D3] = (u32)id >> 2) : 0;
    C(Dos, -402, _r[D1] = l1, _r[D2] = (u32)b1, _r[D3] = 40);
    C(Dos, -402, _r[D1] = l2, _r[D2] = (u32)b2, _r[D3] = 40);
    C(Dos, -90, _r[D1] = l1);
    C(Dos, -90, _r[D1] = l2);
    pr("gasl: vol <%s> <%s> %ld", (u32)b1, (u32)b2, fs, 0);
    pr(" %ld %lx %ld\n", di, id[6], id[3], 0);
    ok("volume", fs == -1 && l1 && l2 && di && id[6] == 0x444F5301u && seq(b1, "Zenix:") && seq(b2, "Zenix:tests"), l1, l2);
    u32 fh = C(Dos, -30, _r[D1] = (u32)"ENV:Sys/gasl.prefs", _r[D2] = 1006);      /* the preferences' folder (23.9) */
    if (fh)
        C(Dos, -36, _r[D1] = fh);
    ok("envsys", fh && C(Dos, -72, _r[D1] = (u32)"ENV:Sys/gasl.prefs"), fh, 0);
}
static void check_catalog(void)         /* a catalog of two strings in svenska, written here */
{
    static const u8 cat[] = {
        'F', 'O', 'R', 'M', 0, 0, 0, 52, 'C', 'T', 'L', 'G',
        'L', 'A', 'N', 'G', 0, 0, 0, 8, 's', 'v', 'e', 'n', 's', 'k', 'a', 0,
        'S', 'T', 'R', 'S', 0, 0, 0, 24, 0, 0, 0, 1, 0, 0, 0, 4, 'h', 'e', 'j', 0,
        0, 0, 0, 7, 0, 0, 0, 2, 'v', 0, 0, 0 };
    C(Dos, -120, _r[D1] = (u32)"LOCALE:Catalogs/svenska");     /* CreateDir (its lock unlocked) */
    wfile("LOCALE:Catalogs/svenska/gasl.catalog", cat, sizeof cat);
    C(Dos, -900, _r[D1] = (u32)"Language", _r[D2] = (u32)"svenska", _r[D3] = 7, _r[D4] = 0x100);
    u8 *c = (u8 *)C(Loc, -150, _r[A0] = 0, _r[A1] = (u32)"gasl.catalog", _r[A2] = 0);
    const char *s1 = (const char *)C(Loc, -72, _r[A0] = (u32)c, _r[D0] = 1, _r[A1] = (u32)"hello");
    const char *s7 = (const char *)C(Loc, -72, _r[A0] = (u32)c, _r[D0] = 7, _r[A1] = (u32)"v?");
    const char *s3 = (const char *)C(Loc, -72, _r[A0] = (u32)c, _r[D0] = 3, _r[A1] = (u32)"three");
    ok("catalog", c && seq(s1, "hej") && seq(s7, "v") && seq(s3, "three"), (u32)c, 0);
    C(Loc, -36, _r[A0] = (u32)c);
    C(Dos, -912, _r[D1] = (u32)"Language", _r[D2] = 0x100);   /* DeleteVar */
    /* a whole path as the name (regedit), and no language built in: opened even as English; built in: none */
    static u32 tg[] = { 0x80090001u, 0, 0x80090004u, (u32)"english", 0 }, tb[] = { 0x80090004u, (u32)"english", 0 };
    c = (u8 *)C(Loc, -150, _r[A0] = 0, _r[A1] = (u32)"LOCALE:Catalogs/svenska/gasl.catalog", _r[A2] = (u32)tg);
    s1 = (const char *)C(Loc, -72, _r[A0] = (u32)c, _r[D0] = 1, _r[A1] = (u32)"hello");
    u32 b = C(Loc, -150, _r[A0] = 0, _r[A1] = (u32)"LOCALE:Catalogs/svenska/gasl.catalog", _r[A2] = (u32)tb);
    ok("catalog path", c && seq(s1, "hej") && !b, (u32)c, b);
    C(Loc, -36, _r[A0] = (u32)c);
}
static void check_locale(void)
{
    static const char in[] = "07-12-2026 19:30";
    u32 hook[5] = { 0, 0, (u32)hook_get, 0, (u32)in }, ds[3] = { 0, 0, 1 };
    u32 r = C(Loc, -162, _r[A0] = 0, _r[A1] = (u32)ds, _r[A2] = (u32)"%d-%m-%Y %H:%M", _r[A3] = (u32)hook);
    ok("parsedate", r && ds[0] == 17872 && ds[1] == 19 * 60 + 30 && ds[2] == 0, ds[0], ds[1]);
    char b[16];
    u32 n = C(Loc, -174, _r[A0] = 0, _r[A1] = (u32)"teSt", _r[A2] = (u32)b, _r[D0] = sizeof b, _r[D1] = 1);
    ok("strconvert", n == 4 && seq(b, "TEST"), n, 0);
}
static void check_icon(void)
{
    u8 *d = (u8 *)C(Icon, -120, _r[D0] = 3);   /* GetDefDiskObject(WBTOOL) */
    static char *tt[] = { "A=1", "COLOUR=two", 0 };
    if (!d) {
        ok("puticon", 0, 0, 0);
        return;
    }
    *(u32 *)(d + 54) = (u32)tt;
    *(u32 *)(d + 50) = (u32)"SYS:Utilities/More";
    u32 w = C(Icon, -84, _r[A0] = (u32)"T:gaslicon", _r[A1] = (u32)d);
    C(Icon, -90, _r[A0] = (u32)d);
    u8 *g = (u8 *)C(Icon, -78, _r[A0] = (u32)"T:gaslicon");
    const char *v = g ? (const char *)C(Icon, -96, _r[A0] = *(u32 *)(g + 54), _r[A1] = (u32)"colour") : 0;
    int good = w && g && g[48] == 3 && v && seq(v, "two") && seq((const char *)*(u32 *)(g + 50), "SYS:Utilities/More");
    if (g)
        C(Icon, -90, _r[A0] = (u32)g);
    u32 del = C(Icon, -138, _r[A0] = (u32)"T:gaslicon");
    u32 gone = !C(Icon, -78, _r[A0] = (u32)"T:gaslicon");
    ok("puticon", good && del && gone, w, (u32)g);
}
/* an icon with a colour picture at its end (23.11: 2 x 2, white, black, nothing, white): kept when the icon is written back with
 * other tool types, gone when its planes were changed, drawn by DrawIconStateA in the screen's pens */
static const u8 colour_form[] = {
        0x46, 0x4F, 0x52, 0x4D, 0x00, 0x00, 0x00, 0x40, 0x49, 0x43, 0x4F, 0x4E, 0x46, 0x41, 0x43, 0x45, 0x00, 0x00,
        0x00, 0x06, 0x01, 0x01, 0x00, 0x11, 0x00, 0x00, 0x41, 0x52, 0x47, 0x42, 0x00, 0x00, 0x00, 0x25, 0x00, 0x00,
        0x00, 0x01, 0x00, 0x00, 0x00, 0x1A, 0x00, 0x00, 0x78, 0x01, 0x01, 0x10, 0x00, 0xEF, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x4F, 0xC0, 0x08, 0xF8, 0x00
};
static int form_at_end(const char *name)
{
    static u8 b[4096];
    u32 fh = C(Dos, -30, _r[D1] = (u32)name, _r[D2] = 1005), n = fh ? C(Dos, -42, _r[D1] = fh, _r[D2] = (u32)b, _r[D3] = sizeof b) : 0;
    if (fh)
        C(Dos, -36, _r[D1] = fh);
    if (n < sizeof colour_form || n >= sizeof b)
        return 0;
    for (u32 i = 0; i < sizeof colour_form; i++)
        if (b[n - sizeof colour_form + i] != colour_form[i])
            return 0;
    return 1;
}
static void check_colour_icon(void)
{
    static char *tt[] = { "B=2", 0 };
    static u32 rp[26];                  /* (a RastPort: 100 bytes) */
    u8 *d = (u8 *)C(Icon, -120, _r[D0] = 3);
    u32 w = d ? C(Icon, -84, _r[A0] = (u32)"T:gaslcol", _r[A1] = (u32)d) : 0;
    if (d)
        C(Icon, -90, _r[A0] = (u32)d);
    int none = !form_at_end("T:gaslcol.info");
    u32 fh = C(Dos, -30, _r[D1] = (u32)"T:gaslcol.info", _r[D2] = 1005);
    if (fh) {
        C(Dos, -66, _r[D1] = fh, _r[D2] = 0, _r[D3] = 1);       /* Seek: the end */
        C(Dos, -48, _r[D1] = fh, _r[D2] = (u32)colour_form, _r[D3] = sizeof colour_form);
        C(Dos, -36, _r[D1] = fh);
    }
    u8 *g = (u8 *)C(Icon, -78, _r[A0] = (u32)"T:gaslcol");
    if (!w || !g) {
        ok("colouricon", 0, w, (u32)g);
        return;
    }
    u32 old = *(u32 *)(g + 54), was;
    *(u32 *)(g + 54) = (u32)tt;
    C(Icon, -84, _r[A0] = (u32)"T:gaslcol2", _r[A1] = (u32)g);
    *(u32 *)(g + 54) = old;
    int kept = form_at_end("T:gaslcol2.info");
    u32 dup = C(Icon, -150, _r[A0] = (u32)g, _r[A1] = 0);       /* DupDiskObjectA: a copy has it, too */
    C(Icon, -84, _r[A0] = (u32)"T:gaslcol2", _r[A1] = dup);
    int duped = form_at_end("T:gaslcol2.info");
    C(Icon, -90, _r[A0] = dup);
    ok("colouricon", none && kept && duped, (u32)none << 1 | (u32)kept, (u32)duped);
    /* drawn: over pen 3, the see-through pixel stays */
    static const u32 bl[] = { 0x80009000u + 83, 1, 0 };         /* ICONDRAWA_Borderless */
    u32 bm = C(Gfx, -918, _r[D0] = 16, _r[D1] = 8, _r[D2] = 2, _r[D3] = 1, _r[A0] = 0), px = 0;
    C(Gfx, -198, _r[A1] = (u32)rp);     /* InitRastPort */
    rp[1] = bm;
    if (bm) {
        C(Gfx, -234, _r[A1] = (u32)rp, _r[D0] = 3);             /* SetRast */
        C(Icon, -162, _r[A0] = (u32)rp, _r[A1] = (u32)g, _r[A2] = 0, _r[D0] = 4, _r[D1] = 2, _r[D2] = 0, _r[A3] = (u32)bl);
        for (u32 i = 0; i < 6; i++)     /* (its four pixels, then two beside it) */
            px = px << 4 | (C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = 4 + i % 2 + 2 * (i / 4), _r[D1] = 2 + i / 2 % 2) & 15);
        C(Gfx, -924, _r[A0] = bm);
    }
    ok("drawcolour", px == 0x213233, px, bm);
    u16 *pl = (u16 *)*(u32 *)(*(u32 *)(g + 22) + 10);           /* a pixel of its planes changed: another picture */
    was = pl[0], pl[0] = (u16)~was;
    C(Icon, -84, _r[A0] = (u32)"T:gaslcol2", _r[A1] = (u32)g);
    pl[0] = (u16)was;
    ok("colourgone", !form_at_end("T:gaslcol2.info"), 0, 0);
    C(Icon, -90, _r[A0] = (u32)g);
    C(Icon, -138, _r[A0] = (u32)"T:gaslcol");
    C(Icon, -138, _r[A0] = (u32)"T:gaslcol2");
}

/* the window's messages: the next of class cls (others dropped), 0 when only others came */
static u8 *win;
static u32 wait_msg(u32 cls, u32 *code)
{
    u8 *port = (u8 *)*(u32 *)(win + 86);
    for (int n = 0; n < 200; n++) {
        u8 *m = (u8 *)C(Gt, -72, _r[A0] = (u32)port);
        if (!m) {
            C(Sys, -384, _r[A0] = (u32)port);
            continue;
        }
        u32 c = *(u32 *)(m + 20), k = *(u16 *)(m + 24);
        C(Gt, -78, _r[A1] = (u32)m);
        if (c & cls) {
            if (code)
                *code = k;
            return c;
        }
    }
    return 0;
}

static int zip_to(int w, int h)         /* CHANGEWINDOWs until the window has that size (the one from its opening first) */
{
    for (int k = 0; k < 8; k++)
        if (wait_msg(0x2000000u, 0) && *(s16 *)(win + 8) == w && *(s16 *)(win + 10) == h)
            return 1;
    return 0;
}
static void child(void)                 /* gasl detach's second process: a second, then its end */
{
    C(Dos, -198, _r[D1] = 50);
}
static int detach(void)
{
    u32 t[] = { 0x800003EBu, (u32)child, 0x800003F4u, (u32)"gasl child", 0 };     /* NP_Entry, NP_Name */
    u32 p = C(Dos, -498, _r[D1] = (u32)t);
    pr("gasl: detached %ld\n", p ? 1 : 0, 0, 0, 0);
    return 5;
}

int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    const char *args = (const char *)C(Dos, -534, (void)0);
    if (args && args[0] == 'd')
        return detach();
    Int = lib("intuition.library");
    Gfx = lib("graphics.library");
    Gt = lib("gadtools.library");
    Asl = lib("asl.library");
    Icon = lib("icon.library");
    Loc = lib("locale.library");
    if (!Asl || !Icon || !Loc) {
        pr("gasl: no asl, icon or locale (%lx %lx %lx)\n", (u32)Asl, (u32)Icon, (u32)Loc, 0);
        return 20;
    }
    check_offsets();
    check_doslist();
    check_catalog();
    check_locale();
    check_icon();
    check_colour_icon();
    if (args && args[0] == 'c') {       /* `gasl checks`: the checks only (part m, with memory protection) */
        pr("gasl: end\n", 0, 0, 0, 0);
        return 0;
    }
    /* its window, with a menu and a zoom box */
    static s16 zoom[4] = { 20, 30, 200, 40 };
    u8 *scr = (u8 *)C(Int, -510, _r[A0] = 0);
    u8 *vi = (u8 *)C(Gt, -126, _r[A0] = (u32)scr, _r[A1] = 0);
    u32 wt[] = { WA(1), 20, WA(2), 30, WA(3), 400, WA(4), 110, WA(0x0B), (u32)"gasl",
                 WA(7), 0x200u | 0x100u | 0x2000u | 0x2000000u, WA(0x1F), 1, WA(0x20), 1, WA(0x21), 1,
                 WA(0x1A), (u32)zoom, WA(0x60), 1, WA(0x26), 1, 0 };
    win = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    if (!win) {
        pr("gasl: no window\n", 0, 0, 0, 0);
        return 20;
    }
    static u8 nm[3][20];                /* NewMenu: Type at 0, Label at 2 */
    nm[0][0] = 1, *(u32 *)(nm[0] + 2) = (u32)"Project";
    nm[1][0] = 2, *(u32 *)(nm[1] + 2) = (u32)"Quit";
    u8 *menu = (u8 *)C(Gt, -48, _r[A0] = (u32)nm, _r[A1] = 0);
    if (menu) {
        C(Gt, -66, _r[A0] = (u32)menu, _r[A1] = (u32)vi, _r[A2] = 0);
        C(Int, -264, _r[A0] = (u32)win, _r[A1] = (u32)menu);
    }
    C(Int, -504, _r[A0] = (u32)win);    /* ZipWindow: to the zoom box, and back (CHANGEWINDOW at that size) */
    int z1 = zip_to(200, 40);
    u32 w1 = *(s16 *)(win + 8);
    C(Int, -504, _r[A0] = (u32)win);
    int z2 = zip_to(400, 110);
    ok("zip", z1 && z2, w1, *(s16 *)(win + 8));
    /* the requesters */
    u32 ft[] = { ASL_TB + 9, (u32)"Zenix:tests/zine", ASL_TB + 1, (u32)"gasl file", ASL_TB + 2, (u32)win, 0 };
    u8 *fr = (u8 *)C(Asl, -48, _r[D0] = 0, _r[A0] = (u32)ft);
    pr("gasl: file-req\n", 0, 0, 0, 0);
    if (C(Asl, -60, _r[A0] = (u32)fr, _r[A1] = 0))
        pr("gasl: file %s %s\n", *(u32 *)(fr + 8), *(u32 *)(fr + 4), 0, 0);
    else
        pr("gasl: cancel\n", 0, 0, 0, 0);
    pr("gasl: cancel-req\n", 0, 0, 0, 0);
    if (C(Asl, -60, _r[A0] = (u32)fr, _r[A1] = 0))
        pr("gasl: file %s %s\n", *(u32 *)(fr + 8), *(u32 *)(fr + 4), 0, 0);
    else
        pr("gasl: cancel\n", 0, 0, 0, 0);
    C(Asl, -54, _r[A0] = (u32)fr);
    /* (18) with the pen, style and draw mode gadgets (FOF_DOFRONTPEN | DOBACKPEN | DOSTYLE | DODRAWMODE): front pen 2,
     * back pen 3, bold, JAM1 given, answered back as chosen when the user changes nothing */
    u32 ot[] = { ASL_TB + 10, (u32)"ztest.font", ASL_TB + 11, 11, ASL_TB + 2, (u32)win, ASL_TB + 20, 0x0F,
                 ASL_TB + 14, 2, ASL_TB + 15, 3, ASL_TB + 12, 2, ASL_TB + 59, 0,
                 ASL_TB + 5, 360, ASL_TB + 6, 230, 0 };   /* (a size of the program's own: the lists fill it) */
    u8 *fo = (u8 *)C(Asl, -48, _r[D0] = 1, _r[A0] = (u32)ot);
    pr("gasl: font-req\n", 0, 0, 0, 0);
    if (fo && C(Asl, -60, _r[A0] = (u32)fo, _r[A1] = 0)) {
        const char *fn = (const char *)*(u32 *)(fo + 8);
        u32 sz = *(u16 *)(fo + 12);
        pr("gasl: font %s %ld\n", (u32)fn, sz, 0, 0);
        pr("gasl: fontopts %ld %ld %ld %ld\n", fo[16], fo[17], fo[18], fo[8 + 6]);   /* pens, mode, ta_Style */
        Df = lib("diskfont.library");
        char nb[48];
        u32 k = slen(fn);
        memcpy(nb, fn, k < 40 ? k : 40);
        nb[k < 40 ? k : 40] = 0;
        if (k < 5 || !seq(nb + k - 5, ".font"))
            memcpy(nb + (k < 40 ? k : 40), ".font", 6);
        u8 ta[8] = { 0 };
        *(u32 *)ta = (u32)nb, *(u16 *)(ta + 4) = (u16)sz;
        u8 *tf = Df ? (u8 *)C(Df, -30, _r[A0] = (u32)ta) : 0;
        u8 *rp = (u8 *)*(u32 *)(win + 50);
        if (tf) {
            C(Gfx, -66, _r[A1] = (u32)rp, _r[A0] = (u32)tf);
            C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 1);
            C(Gfx, -240, _r[A1] = (u32)rp, _r[D0] = 20, _r[D1] = 40);
            C(Gfx, -60, _r[A1] = (u32)rp, _r[A0] = (u32)"Zenix in another font", _r[D0] = 21);
            pr("gasl: diskfont ok %s %ld\n", (u32)nb, *(u16 *)(tf + 20), 0, 0);
        } else
            pr("gasl: diskfont BAD\n", 0, 0, 0, 0);
    } else
        pr("gasl: font BAD\n", 0, 0, 0, 0);
    C(Asl, -54, _r[A0] = (u32)fo);
    u8 *sm = (u8 *)C(Asl, -48, _r[D0] = 2, _r[A0] = 0);
    pr("gasl: mode-req\n", 0, 0, 0, 0);
    if (sm && C(Asl, -60, _r[A0] = (u32)sm, _r[A1] = 0))
        pr("gasl: mode %lx %ld %ld %ld\n", *(u32 *)sm, *(u32 *)(sm + 4), *(u32 *)(sm + 8), *(u16 *)(sm + 12));
    else
        pr("gasl: mode BAD\n", 0, 0, 0, 0);
    C(Asl, -54, _r[A0] = (u32)sm);
    /* every gadget asked for, first with sizes of its own (kept; the depth at most the mode's), then with another mode chosen
     * by the test (that mode's size: 25.5, as measured on AmigaOS 3.1) */
    u32 id = *(u16 *)((u8 *)Gfx + 206) & 4 ? 0x29000 : 0x19000;
    u32 mt[] = { 0x80080000u + 100, id, 0x80080000u + 101, 100, 0x80080000u + 102, 50, 0x80080000u + 103, 9, 0x80080000u + 104, 3,
                 0x80080000u + 105, 0, 0x80080000u + 109, 1, 0x80080000u + 110, 1, 0x80080000u + 111, 1, 0x80080000u + 112, 1,
                 0x80080000u + 113, 1, 0 };
    for (int k = 2; k < 4; k++) {
        sm = (u8 *)C(Asl, -48, _r[D0] = 2, _r[A0] = 0);
        pr("gasl: mode-req%ld\n", (u32)k, 0, 0, 0);
        u32 r = sm ? C(Asl, -60, _r[A0] = (u32)sm, _r[A1] = (u32)mt) : 0;
        pr("gasl: mode%ld %lx", (u32)k, r ? *(u32 *)sm : 0, 0, 0);
        pr(" %ld %ld %ld ", *(u32 *)(sm + 4), *(u32 *)(sm + 8), *(u16 *)(sm + 12), 0);
        pr("%ld %ld\n", *(u16 *)(sm + 14), *(u16 *)(sm + 16), 0, 0);
        C(Asl, -54, _r[A0] = (u32)sm);
    }
    /* its menus opened and closed without a pick: MENUVERIFY, then MENUPICK with MENUNULL */
    /* the zoom gadget in the title bar (WA_Zoom, 18): clicked by the test, to the zoom box and back */
    pr("gasl: zoom-gadget\n", 0, 0, 0, 0);
    int g1 = zip_to(200, 40);
    pr("gasl: zoomed %ld\n", g1, 0, 0, 0);
    int g2 = zip_to(400, 110);
    pr("gasl: unzoomed %ld\n", g2, 0, 0, 0);
    u32 code = 0;
    /* the iconify gadget left of it (WA_IconifyGadget, 23.8): CLOSEWINDOW with code 1 */
    pr("gasl: iconify-gadget %lx\n", *(u32 *)(win + 24) & 0x40000000u, 0, 0, 0);
    if (wait_msg(0x200u, &code))
        pr("gasl: iconified %ld\n", code, 0, 0, 0);
    code = 0;
    pr("gasl: menus\n", 0, 0, 0, 0);
    if (wait_msg(0x2000u, &code))
        pr("gasl: verify %ld\n", code, 0, 0, 0);
    if (wait_msg(0x100u, &code))
        pr("gasl: menu%s %lx\n", (u32)(code == 0xFFFF ? "null" : "pick"), code, 0, 0);
    C(Int, -54, _r[A0] = (u32)win);
    C(Gt, -54, _r[A0] = (u32)menu);
    C(Int, -72, _r[A0] = (u32)win);
    C(Gt, -132, _r[A0] = (u32)vi);
    C(Int, -516, _r[A0] = 0, _r[A1] = (u32)scr);
    pr("gasl: end\n", 0, 0, 0, 0);
    return 0;
}
