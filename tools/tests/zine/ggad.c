/* SPDX-License-Identifier: GPL-2.0-only */
/* ggad (DESIGN D57, docs/d57-zine-guest.md 13.8): guest mode's step (b). Written in C with the NDK's names and
 * numbers (no NDK file used), built by the project's 68k compiler into one code hunk (tools/mkhunktest.py -r); library
 * calls through lcall (ggadc.S: the registers from an array, a6 the base).
 * At its start one "ok" line each for utility, the math libraries, dos (ReadArgs, a folder read with ExNext, a
 * pattern, a variable) and timer.device; then a window on the desktop with one gadget of each GadTools kind and an
 * Intuition boolean gadget, and two menus (sub-items, check marks, a disabled item, a separator, shortcuts). Each
 * message is one line: "ggad: up ID CODE", "down ID CODE", "move ID CODE", "menu M I S" (with "checks T A B" after an
 * Options pick), "string TEXT", "integer N", "req N" (the menu's Request: an EasyRequest), "ticks" (five INTUITICKS),
 * "change X Y"; Quit or the close gadget ends it with "ggad: end". With the name "checks" (ggad checks COUNT 3 QUIET) only
 * the start's checks run. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S: d0 back, d1 in lcall_d1 */
extern u32 lcall_d1;
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };

static void *Sys, *Dos, *Int, *Gt, *Ut, *Ffp, *Ftr, *Dbas, *Dtr, *Tim;
static int only_checks;                 /* NAME "checks": the start's checks only (no window: part f) */

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static int seq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
static void pr(const char *f, u32 a, u32 b, u32 c, u32 d)
{
    u32 v[4] = { a, b, c, d };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);    /* VPrintf */
}
static void *lib(const char *n) { return (void *)C(Sys, -552, _r[A1] = (u32)n, _r[D0] = 0); }

/* a Requester with gadgets (23.28): 200 x 60 at 100,40 in the window: a string gadget (40), a button that ends it (41,
 * GACT_ENDGADGET), a text; no NOISYREQ, so keys it does not use are nobody's */
static u8 req[112], sgad[44], ogad[44], sinfo[36], rtext[20], otext[20], sbuf[20], undo[20];
static void requester(u8 *w)
{
    void *Gfx = lib("graphics.library");
    memset(sgad, 0, 44), memset(ogad, 0, 44), memset(sinfo, 0, 36), memset(sbuf, 0, 20);
    *(u32 *)sinfo = (u32)sbuf, *(u32 *)(sinfo + 4) = (u32)undo, *(s16 *)(sinfo + 10) = 20;
    *(s16 *)(sgad + 4) = 20, *(s16 *)(sgad + 6) = 24, *(s16 *)(sgad + 8) = 120, *(s16 *)(sgad + 10) = 8;
    *(u16 *)(sgad + 14) = 1, *(u16 *)(sgad + 16) = 0x1004, *(u32 *)(sgad + 34) = (u32)sinfo, *(u16 *)(sgad + 38) = 40;
    *(s16 *)(ogad + 4) = 20, *(s16 *)(ogad + 6) = 40, *(s16 *)(ogad + 8) = 40, *(s16 *)(ogad + 10) = 12;
    *(u16 *)(ogad + 14) = 5, *(u16 *)(ogad + 16) = 0x1001, *(u32 *)(ogad + 26) = (u32)otext, *(u16 *)(ogad + 38) = 41;
    otext[0] = 1, *(s16 *)(otext + 4) = 12, *(s16 *)(otext + 6) = 2, *(u32 *)(otext + 12) = (u32)"OK";
    rtext[0] = 1, *(s16 *)(rtext + 4) = 20, *(s16 *)(rtext + 6) = 8, *(u32 *)(rtext + 12) = (u32)"A name, please";
    C(Int, -138, _r[A0] = (u32)req);                    /* InitRequester */
    *(s16 *)(req + 4) = 100, *(s16 *)(req + 6) = 40, *(s16 *)(req + 8) = 200, *(s16 *)(req + 10) = 60;
    *(u32 *)(req + 16) = (u32)sgad, *(u32 *)(req + 24) = (u32)rtext, req[30] = 2;
    u32 pos = C(Int, -438, _r[A0] = (u32)w, _r[A1] = (u32)ogad, _r[D0] = 0xFFFF, _r[D1] = 1, _r[A2] = (u32)req);   /* AddGList */
    u32 ok = C(Int, -240, _r[A0] = (u32)req, _r[A1] = (u32)w);
    u8 *ly = *(u8 **)(req + 32), *rp = ly ? *(u8 **)(ly + 12) : 0;
    u32 px = rp ? C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = 195, _r[D1] = 55) : 99;
    pr("ggad: requester %ld %ld %ld %ld\n", ok, pos, px, *(u8 **)(req + 72) == w && *(u8 **)(w + 36) == req);
    pr("ggad: activate %ld\n", C(Int, -462, _r[A0] = (u32)sgad, _r[A1] = (u32)w, _r[A2] = (u32)req), 0, 0, 0);
}

/* ---- the start's checks ---- */
static void check_utility(void)
{
    u32 q = C(Ut, -150, _r[D0] = 17, _r[D1] = 5), rem = lcall_d1;      /* SDivMod32 */
    u16 cd[7];
    C(Ut, -120, _r[D0] = 86400u * 365 + 3600 * 5, _r[A0] = (u32)cd);    /* Amiga2Date: 1979-01-01 05:00 */
    u32 tags[] = { 0x80000001, 7, 0 };
    u32 t = C(Ut, -36, _r[D0] = 0x80000001, _r[D1] = 9, _r[A0] = (u32)tags);  /* GetTagData */
    if (q == 3 && rem == 2 && cd[5] == 1979 && cd[4] == 1 && cd[3] == 1 && cd[2] == 5 && t == 7)
        pr("ggad: utility ok\n", 0, 0, 0, 0);
    else
        pr("ggad: utility BAD %ld %ld %ld %ld\n", q, rem, cd[5], t);
}
static void check_math(void)
{
    u32 a = C(Ffp, -36, _r[D0] = 3), b = C(Ffp, -36, _r[D0] = 4);       /* SPFlt */
    u32 m = C(Ffp, -78, _r[D1] = a, _r[D0] = b);                        /* SPMul */
    s32 f = (s32)C(Ffp, -30, _r[D0] = m);                               /* SPFix: 12 */
    u32 s16v = C(Ffp, -36, _r[D0] = 16);
    s32 sq = (s32)C(Ffp, -30, _r[D0] = C(Ftr, -96, _r[D0] = s16v));     /* SPSqrt: 4 */
    u32 hi = C(Dbas, -36, _r[D0] = 7), lo = lcall_d1;                   /* IEEEDPFlt */
    u32 hi2 = C(Dbas, -36, _r[D0] = 6), lo2 = lcall_d1;
    u32 mh = C(Dbas, -78, _r[D0] = hi, _r[D1] = lo, _r[D2] = hi2, _r[D3] = lo2), ml = lcall_d1;    /* IEEEDPMul */
    s32 df = (s32)C(Dbas, -30, _r[D0] = mh, _r[D1] = ml);               /* IEEEDPFix: 42 */
    u32 h81 = C(Dbas, -36, _r[D0] = 81), l81 = lcall_d1;
    u32 rh = C(Dtr, -96, _r[D0] = h81, _r[D1] = l81), rl = lcall_d1;    /* IEEEDPSqrt: 9 */
    s32 ds = (s32)C(Dbas, -30, _r[D0] = rh, _r[D1] = rl);
    s32 cm = (s32)C(Ffp, -42, _r[D1] = b, _r[D0] = a);                  /* SPCmp(d1 4, d0 3): 1, as Kickstart answers */
    if (f == 12 && sq == 4 && df == 42 && ds == 9 && cm == 1)
        pr("ggad: math ok\n", 0, 0, 0, 0);
    else
        pr("ggad: math BAD %ld %ld %ld %ld\n", (u32)f, (u32)sq, (u32)df, (u32)ds);
}
static void check_dos(void)
{
    u32 arr[3] = { 0, 0, 0 };
    u32 rda = C(Dos, -798, _r[D1] = (u32)"NAME/A,COUNT/N,QUIET/S", _r[D2] = (u32)arr, _r[D3] = 0);
    u32 count = rda && arr[1] ? *(u32 *)arr[1] : 0;
    int args_ok = rda && arr[0] && (seq((const char *)arr[0], "test") || seq((const char *)arr[0], "checks")) &&
                  count == 3 && arr[2];
    only_checks = arr[0] && seq((const char *)arr[0], "checks");
    if (rda)
        C(Dos, -858, _r[D1] = rda);
    static const char *const names[] = { "T:ggd/a.txt", "T:ggd/b.TXT", "T:ggd/c.dat" };
    u32 l = C(Dos, -120, _r[D1] = (u32)"T:ggd");                        /* CreateDir */
    if (l)
        C(Dos, -90, _r[D1] = l);
    for (int i = 0; i < 3; i++) {
        u32 fh = C(Dos, -30, _r[D1] = (u32)names[i], _r[D2] = 1006);
        if (fh) {
            C(Dos, -48, _r[D1] = fh, _r[D2] = (u32)"x", _r[D3] = 1);
            C(Dos, -36, _r[D1] = fh);
        }
    }
    char pat[40];
    s32 wild = (s32)C(Dos, -966, _r[D1] = (u32)"#?.txt", _r[D2] = (u32)pat, _r[D3] = sizeof pat);
    u32 lk = C(Dos, -84, _r[D1] = (u32)"T:ggd", _r[D2] = (u32)-2);
    static u32 fibm[260 / 4 + 1];
    u8 *fib = (u8 *)fibm;
    int n = 0, txt = 0, exact = 0;
    if (lk && C(Dos, -102, _r[D1] = lk, _r[D2] = (u32)fib))
        while (C(Dos, -108, _r[D1] = lk, _r[D2] = (u32)fib)) {
            n++;
            if (C(Dos, -972, _r[D1] = (u32)pat, _r[D2] = (u32)(fib + 8)))
                txt++;
            if (seq((const char *)(fib + 8), "a.txt"))     /* fib_FileName: a 0-ended name */
                exact++;
        }
    /* the cased match, alternatives, and a name longer than 64 characters */
    char p2[80], p3[80];
    C(Dos, -840, _r[D1] = (u32)"#?.txt", _r[D2] = (u32)p2, _r[D3] = sizeof p2);           /* ParsePattern */
    C(Dos, -840, _r[D1] = (u32)"(a|b)#?x", _r[D2] = (u32)p3, _r[D3] = sizeof p3);
    static const char longname[] = "a-name-of-more-than-sixty-four-characters-to-see-the-matcher-keeps-up-x";
    int pats = !C(Dos, -846, _r[D1] = (u32)p2, _r[D2] = (u32)"b.TXT") &&                 /* MatchPattern */
               C(Dos, -846, _r[D1] = (u32)p2, _r[D2] = (u32)"a.txt") &&
               C(Dos, -846, _r[D1] = (u32)p3, _r[D2] = (u32)longname) &&
               !C(Dos, -846, _r[D1] = (u32)p3, _r[D2] = (u32)"cx");
    if (lk)
        C(Dos, -90, _r[D1] = lk);
    for (int i = 0; i < 3; i++)
        C(Dos, -72, _r[D1] = (u32)names[i]);
    C(Dos, -72, _r[D1] = (u32)"T:ggd");
    char v[16];
    C(Dos, -900, _r[D1] = (u32)"ggadvar", _r[D2] = (u32)"hi", _r[D3] = (u32)-1, _r[D4] = 0x200);     /* SetVar local */
    s32 vl = (s32)C(Dos, -906, _r[D1] = (u32)"ggadvar", _r[D2] = (u32)v, _r[D3] = sizeof v, _r[D4] = 0x200);
    if (args_ok && n == 3 && txt == 2 && exact == 1 && pats && wild == 1 && vl == 2 && seq(v, "hi"))
        pr("ggad: dos ok 3 files, 2 match\n", 0, 0, 0, 0);
    else
        pr("ggad: dos BAD args %ld files %ld match %ld var %ld\n", (u32)args_ok, (u32)n, (u32)(txt + 10 * exact + 100 * pats),
           (u32)vl);
}
static void check_timer(void)
{
    u32 port = C(Sys, -666, (void)0);
    u8 *io = (u8 *)C(Sys, -654, _r[A0] = port, _r[D0] = 40);           /* CreateIORequest */
    if (!io || C(Sys, -444, _r[A0] = (u32)"timer.device", _r[D0] = 0, _r[A1] = (u32)io, _r[D1] = 0)) {
        pr("ggad: timer BAD open\n", 0, 0, 0, 0);
        return;
    }
    Tim = *(void **)(io + 20);
    u32 t0[2], t1[2];
    C(Tim, -66, _r[A0] = (u32)t0);                                      /* GetSysTime */
    *(u16 *)(io + 28) = 9;                                              /* TR_ADDREQUEST */
    *(u32 *)(io + 32) = 0, *(u32 *)(io + 36) = 500000;
    C(Sys, -456, _r[A1] = (u32)io);                                     /* DoIO */
    C(Tim, -66, _r[A0] = (u32)t1);
    u32 ms = (t1[0] - t0[0]) * 1000 + t1[1] / 1000 - t0[1] / 1000;
    s32 c = (s32)C(Tim, -54, _r[A0] = (u32)t0, _r[A1] = (u32)t1);       /* CmpTime: dest less: +1 */
    C(Sys, -450, _r[A1] = (u32)io);
    C(Sys, -660, _r[A0] = (u32)io);
    C(Sys, -672, _r[A0] = port);
    if (ms >= 450 && ms < 2000 && c == 1)
        pr("ggad: timer ok\n", 0, 0, 0, 0);
    else
        pr("ggad: timer BAD %ld ms cmp %ld\n", ms, (u32)c, 0, 0);
}

/* ---- the window ---- */
#define GT_TB 0x80080000u
#define TAG(n) (0x80000063u + (n))
static const char *cyc[] = { "One", "Two", "Three", 0 };
static const char *mx[] = { "A", "B", "C", 0 };
static u16 lnodes[5][7];                /* Node: succ 0, pred 4, type 8, pri 9, name 10 (14 bytes) */
static u32 lhead[3];                    /* List: head, tail (0), tailpred */
static const char *lnames[] = { "Zero", "One", "Two", "Three", "Four" };
static void mklist(void)
{
    for (int i = 0; i < 5; i++) {
        u8 *n = (u8 *)lnodes[i];
        *(u32 *)(n + 0) = i < 4 ? (u32)lnodes[i + 1] : (u32)&lhead[1];
        *(u32 *)(n + 4) = i ? (u32)lnodes[i - 1] : (u32)lhead;
        *(u32 *)(n + 10) = (u32)lnames[i];
    }
    lhead[0] = (u32)lnodes[0], lhead[1] = 0, lhead[2] = (u32)lnodes[4];
}
static u8 *gad(u32 kind, u8 *prev, int x, int y, int w, int h, const char *label, int id, u32 flags, void *vi,
               const u32 *tags)
{
    u8 ng[30];
    memset(ng, 0, sizeof ng);
    *(s16 *)(ng + 0) = (s16)x, *(s16 *)(ng + 2) = (s16)y, *(s16 *)(ng + 4) = (s16)w, *(s16 *)(ng + 6) = (s16)h;
    *(u32 *)(ng + 8) = (u32)label;
    *(u16 *)(ng + 16) = (u16)id;
    *(u32 *)(ng + 18) = flags;
    *(u32 *)(ng + 22) = (u32)vi;
    return (u8 *)C(Gt, -30, _r[D0] = kind, _r[A0] = (u32)prev, _r[A1] = (u32)ng, _r[A2] = (u32)tags);
}
/* NewMenu: type, label, key, flags, mutualexclude, userdata (20 bytes) */
struct nm { u8 type, pad; const char *label, *key; u16 flags; s32 mx; void *ud; } __attribute__((packed));
#define BAR ((const char *)-1)
static struct nm menus[] = {
    { 1, 0, "Project", 0, 0, 0, 0 },
    { 2, 0, "Open...", "O", 0, 0, 0 },
    { 2, 0, "Request", "R", 0, 0, 0 },
    { 2, 0, BAR, 0, 0, 0, 0 },
    { 2, 0, "Sub", 0, 0, 0, 0 },
    { 3, 0, "Alpha", 0, 0, 0, 0 },
    { 3, 0, "Beta", "B", 0, 0, 0 },
    { 2, 0, "Disabled", "K", 0x10, 0, 0 },        /* NM_ITEMDISABLED */
    { 2, 0, "Quit", "Q", 0, 0, 0 },
    { 1, 0, "Options", 0, 0, 0, 0 },
    { 2, 0, "Toggle", 0, 1 | 8, 0, 0 },         /* CHECKIT | MENUTOGGLE */
    { 2, 0, "Mode A", 0, 1 | 0x100, 4, 0 },     /* CHECKIT | CHECKED, excludes Mode B */
    { 2, 0, "Mode B", 0, 1, 2, 0 },
    { 0, 0, 0, 0, 0, 0, 0 },
};

static u8 bool_gad[44];
static s16 bxy[] = { 0, 0, 89, 0, 89, 13, 0, 13, 0, 0 };
static u8 bborder[16], btext[20];

int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));     /* ExecBase */
    Dos = lib("dos.library");
    Int = lib("intuition.library");
    Gt = lib("gadtools.library");
    Ut = lib("utility.library");
    Ffp = lib("mathffp.library");
    Ftr = lib("mathtrans.library");
    Dbas = lib("mathieeedoubbas.library");
    Dtr = lib("mathieeedoubtrans.library");
    if (!Dos || !Int || !Gt || !Ut || !Ffp || !Ftr || !Dbas || !Dtr) {
        if (Dos)
            pr("ggad: a library is missing\n", 0, 0, 0, 0);
        return 20;
    }
    check_utility();
    check_math();
    check_dos();
    check_timer();
    if (only_checks)
        return 0;
    u8 *scr = (u8 *)C(Int, -510, _r[A0] = 0);
    void *vi = (void *)C(Gt, -126, _r[A0] = (u32)scr, _r[A1] = 0);
    u32 glist = 0;
    u8 *txtg, *btn, *g = (u8 *)C(Gt, -114, _r[A0] = (u32)&glist);
    mklist();
    { u32 t[] = { 0 }; g = gad(1, g, 12, 16, 80, 14, "Button", 1, 0, vi, t); btn = g; }
    { u32 t[] = { GT_TB + 4, 0, 0 }; g = gad(2, g, 150, 17, 26, 11, "Check", 2, 1, vi, t); }
    { u32 t[] = { GT_TB + 14, (u32)cyc, 0 }; g = gad(7, g, 250, 16, 110, 14, "Cyc", 3, 1, vi, t); }
    { u32 t[] = { GT_TB + 45, (u32)"", GT_TB + 46, 30, 0 }; g = gad(12, g, 60, 40, 140, 14, "Str", 4, 1, vi, t); }
    { u32 t[] = { GT_TB + 47, 0, 0 }; g = gad(3, g, 260, 40, 80, 14, "Int", 5, 1, vi, t); }
    { u32 t[] = { GT_TB + 13, 7, GT_TB + 58, 1, 0 }; g = gad(6, g, 400, 40, 60, 14, "Num", 8, 1, vi, t); }
    { u32 t[] = { GT_TB + 9, (u32)mx, 0 }; g = gad(5, g, 60, 64, 17, 9, "MX", 7, 1, vi, t); }
    { u32 t[] = { GT_TB + 16, 2, 0 }; g = gad(8, g, 150, 64, 120, 30, "Pal", 9, 1, vi, t); }
    { u32 t[] = { GT_TB + 6, (u32)lhead, 0 }; g = gad(4, g, 300, 64, 160, 58, "List", 6, 4, vi, t); }
    { u32 t[] = { GT_TB + 22, 20, GT_TB + 23, 5, GT_TB + 59, 12, 0x80030016, 1, 0 };
      g = gad(9, g, 60, 104, 180, 12, "Scr", 10, 1, vi, t); }
    { u32 t[] = { GT_TB + 38, 0, GT_TB + 39, 10, GT_TB + 40, 5, GT_TB + 42, (u32)"%ld", GT_TB + 41, 2, GT_TB + 43, 2,
                  0x80030016, 1, 0 };
      g = gad(11, g, 60, 124, 180, 12, "Sld", 11, 1, vi, t); }
    { u32 t[] = { GT_TB + 11, (u32)"Zenix guest", GT_TB + 57, 1, 0 }; txtg = g = gad(13, g, 330, 128, 130, 12, "Txt", 12, 1, vi, t); }
    if (!g) {
        pr("ggad: a gadget could not be made\n", 0, 0, 0, 0);
        return 20;
    }
    /* an Intuition boolean gadget after GadTools' ones: a border, a text, highlighted by complement */
    *(s16 *)(bborder + 4) = 0, bborder[4] = 1, bborder[6] = 1, bborder[7] = 5, *(u32 *)(bborder + 8) = (u32)bxy;
    btext[0] = 1, btext[2] = 0, *(s16 *)(btext + 4) = 29, *(s16 *)(btext + 6) = 3, *(u32 *)(btext + 12) = (u32)"Bool";
    *(s16 *)(bool_gad + 4) = 380, *(s16 *)(bool_gad + 6) = 16, *(s16 *)(bool_gad + 8) = 90, *(s16 *)(bool_gad + 10) = 14;
    *(u16 *)(bool_gad + 12) = 0, *(u16 *)(bool_gad + 14) = 1, *(u16 *)(bool_gad + 16) = 1;  /* HCOMP, RELVERIFY, BOOL */
    *(u32 *)(bool_gad + 18) = (u32)bborder, *(u32 *)(bool_gad + 26) = (u32)btext, *(u16 *)(bool_gad + 38) = 13;
    *(u32 *)g = (u32)bool_gad;
    u32 idcmp = 0x40 | 0x20 | 0x10 | 0x100 | 0x200 | 0x200000 | 0x400000 | 0x2000000 | 0x4 | 0x8 | 0x80 | 0x1000 | 0x80000;
    u32 wt[] = { TAG(1), 40, TAG(2), 30, TAG(3), 480, TAG(4), 150, TAG(0xB), (u32)"ggad: GadTools in a guest",
                 TAG(7), idcmp, TAG(9), glist, TAG(0x1F), 1, TAG(0x20), 1, TAG(0x21), 1, TAG(0x26), 1, 0 };
    u8 *w = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    if (!w) {
        pr("ggad: no window\n", 0, 0, 0, 0);
        return 20;
    }
    C(Gt, -84, _r[A0] = (u32)w, _r[A1] = 0);                            /* GT_RefreshWindow */
    u8 *strip = (u8 *)C(Gt, -48, _r[A0] = (u32)menus, _r[A1] = 0);
    u32 lt[] = { 0 };
    if (strip) {
        C(Gt, -66, _r[A0] = (u32)strip, _r[A1] = (u32)vi, _r[A2] = (u32)lt);
        C(Int, -264, _r[A0] = (u32)w, _r[A1] = (u32)strip);
    }
    {   /* two gadgets that overlap: the first in the list is on top, drawn by any call (measured on Kickstart 3.1) */
        static u8 im[2][20], og[2][44];
        void *Gfx = lib("graphics.library");
        u8 *rp = *(u8 **)(w + 50);
        u32 got[4];
        for (int i = 0; i < 2; i++) {   /* no data: PlaneOnOff's pen, 1 and 2 */
            *(s16 *)(im[i] + 4) = 20, *(s16 *)(im[i] + 6) = 10, im[i][15] = (u8)(i + 1);
            *(s16 *)(og[i] + 4) = (s16)(250 + 4 * i), *(s16 *)(og[i] + 6) = 130, *(s16 *)(og[i] + 8) = 20, *(s16 *)(og[i] + 10) = 10;
            *(u16 *)(og[i] + 12) = 4 | 3, *(u16 *)(og[i] + 16) = 1, *(u32 *)(og[i] + 18) = (u32)im[i];      /* GADGIMAGE, GADGHNONE */
        }
        *(u32 *)og[0] = (u32)og[1];
        C(Int, -432, _r[A0] = (u32)og[0], _r[A1] = (u32)w, _r[A2] = 0, _r[D0] = 2);         /* RefreshGList */
        got[0] = C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = 260, _r[D1] = 135);                /* ReadPixel */
        got[1] = C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = 272, _r[D1] = 135);
        C(Int, -222, _r[A0] = (u32)og[0], _r[A1] = (u32)w, _r[A2] = 0);                     /* RefreshGadgets */
        got[2] = C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = 260, _r[D1] = 135);
        C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 0);                                         /* SetAPen, RectFill: away again */
        C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = 250, _r[D1] = 130, _r[D2] = 274, _r[D3] = 140);
        got[3] = C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = 260, _r[D1] = 135);
        pr("ggad: overlap %ld %ld %ld %ld\n", got[0], got[1], got[2], got[3]);
        /* a picture hung on a GadTools button's own (GadgetRender's NextImage: ReAction's preferences do it) */
        u8 *own = *(u8 **)(btn + 18);
        static u8 hung[20];
        *(s16 *)hung = 4, *(s16 *)(hung + 2) = 4, *(s16 *)(hung + 4) = 3, *(s16 *)(hung + 6) = 3, hung[15] = 3;
        for (int i = 0; own && i < 2; i++) {
            *(u32 *)(own + 16) = i ? 0 : (u32)hung;
            C(Int, -222, _r[A0] = (u32)btn, _r[A1] = (u32)w, _r[A2] = 0);
            got[i] = C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = 17, _r[D1] = 21);
        }
        pr("ggad: hung picture %ld %ld %ld\n", own != 0, got[0], got[1], 0);
        /* a gadget the program widens itself, so that more of it can be clicked: its picture stays as it was made (23.31) */
        s16 bw = *(s16 *)(btn + 8), ex = *(s16 *)(btn + 4) + bw + 1, ey = *(s16 *)(btn + 6) + 3;
        C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 3);
        C(Gfx, -324, _r[A1] = (u32)rp, _r[D0] = (u32)ex, _r[D1] = (u32)ey);                 /* WritePixel */
        *(s16 *)(btn + 8) = bw + 6;
        C(Int, -222, _r[A0] = (u32)btn, _r[A1] = (u32)w, _r[A2] = 0);
        got[0] = C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = (u32)ex, _r[D1] = (u32)ey);
        *(s16 *)(btn + 8) = bw;
        C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 0);
        C(Gfx, -324, _r[A1] = (u32)rp, _r[D0] = (u32)ex, _r[D1] = (u32)ey);
        pr("ggad: widened %ld\n", got[0], 0, 0, 0);
        /* a text field is drawn over what is there; its changed text clears the old one's place, no more */
        C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 2);
        C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = 334, _r[D1] = 130, _r[D2] = 455, _r[D3] = 137);
        C(Gt, -84, _r[A0] = (u32)w, _r[A1] = 0);                                            /* GT_RefreshWindow */
        got[0] = C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = 450, _r[D1] = 133);
        for (int i = 0; i < 2; i++) {                                                       /* GT_SetGadgetAttrsA */
            u32 t[] = { GT_TB + 11, (u32)(i ? "Zenix guest" : "x"), 0 };
            C(Gt, -42, _r[A0] = (u32)txtg, _r[A1] = (u32)w, _r[A2] = 0, _r[A3] = (u32)t);
            got[1 + i] = C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = i ? 450 : 334 + 84, _r[D1] = 133);
        }
        pr("ggad: field %ld %ld %ld\n", got[0], got[1], got[2], 0);
        C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 0);
        C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = 334, _r[D1] = 130, _r[D2] = 455, _r[D3] = 137);
        C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 1);
        /* a proportional gadget with a knob picture of the program's own: Intuition keeps the knob's place in the
         * picture's LeftEdge, whatever stood there, relative to an inside 4,2 in (Kickstart 3.1: 36, 18, 0) */
        static u8 kim[20], pi[22], pg[44];
        *(s16 *)kim = 7, *(s16 *)(kim + 2) = 1, *(s16 *)(kim + 4) = 11, *(s16 *)(kim + 6) = 6, kim[15] = 2;
        *(u16 *)pi = 2, *(u16 *)(pi + 2) = 0xFFFF, *(u16 *)(pi + 6) = 1023, *(u16 *)(pi + 8) = 0xFFFF;      /* FREEHORIZ */
        *(s16 *)(pg + 4) = 250, *(s16 *)(pg + 6) = 130, *(s16 *)(pg + 8) = 55, *(s16 *)(pg + 10) = 12;
        *(u16 *)(pg + 12) = 4 | 3, *(u16 *)(pg + 14) = 1, *(u16 *)(pg + 16) = 3;
        *(u32 *)(pg + 18) = (u32)kim, *(u32 *)(pg + 34) = (u32)pi;
        for (int i = 0; i < 3; i++) {
            *(u16 *)(pi + 2) = i == 0 ? 0xFFFF : i == 1 ? 0x8000 : 0;
            C(Int, -432, _r[A0] = (u32)pg, _r[A1] = (u32)w, _r[A2] = 0, _r[D0] = 1);        /* RefreshGList */
            u32 in = C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = (u32)(254 + *(s16 *)kim), _r[D1] = 133);
            u32 out = C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = (u32)(254 + *(s16 *)kim + 11), _r[D1] = 133);
            pr("ggad: knob %ld %ld %ld %ld\n", *(s16 *)kim, *(s16 *)(kim + 2), in, out);
        }
        pr("ggad: propinfo %ld %ld %ld %ld\n", *(s16 *)(pi + 10), *(u16 *)(pi + 14), *(s16 *)(pi + 18), *(s16 *)(pi + 20));
        C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 0);
        C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = 250, _r[D1] = 130, _r[D2] = 305, _r[D3] = 142);
        C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 1);
    }
    pr("ggad: open %ld %ld %ld\n", *(s16 *)(w + 4), *(s16 *)(w + 6), *(u8 *)(w + 55), 0);
    int ticks = 0, run = 1;
    u8 *port = *(u8 **)(w + 86);
    while (run) {
        C(Sys, -384, _r[A0] = (u32)port);
        u8 *m;
        while ((m = (u8 *)C(Gt, -72, _r[A0] = (u32)port))) {
            u32 cls = *(u32 *)(m + 20), code = *(u16 *)(m + 24);
            u8 *ia = *(u8 **)(m + 28), *mw = *(u8 **)(m + 44);
            s16 mx_ = *(s16 *)(m + 32), my_ = *(s16 *)(m + 34);
            C(Gt, -78, _r[A1] = (u32)m);
            switch (cls) {
            case 0x40:                  /* GADGETUP */
                pr("ggad: up %ld %ld\n", *(u16 *)(ia + 38), (u32)(s32)(s16)code, 0, 0);
                if (*(u16 *)(ia + 38) == 40)
                    pr("ggad: req text %s window %ld\n", (u32)sbuf, (u32)(mw == w), 0, 0);
                if (*(u16 *)(ia + 38) == 41)
                    pr("ggad: req button at %ld %ld\n", (u32)(s32)mx_, (u32)(s32)my_, 0, 0);
                if (*(u16 *)(ia + 38) == 4) {
                    u32 sp = 0, at[] = { GT_TB + 45, (u32)&sp, 0 };
                    C(Gt, -174, _r[A0] = (u32)ia, _r[A1] = (u32)w, _r[A2] = 0, _r[A3] = (u32)at);
                    pr("ggad: string %s\n", sp ? sp : (u32)"?", 0, 0, 0);
                }
                if (*(u16 *)(ia + 38) == 5) {
                    u32 n = 0, at[] = { GT_TB + 47, (u32)&n, 0 };
                    C(Gt, -174, _r[A0] = (u32)ia, _r[A1] = (u32)w, _r[A2] = 0, _r[A3] = (u32)at);
                    pr("ggad: integer %ld\n", n, 0, 0, 0);
                }
                break;
            case 0x20:                  /* GADGETDOWN */
                pr("ggad: down %ld %ld\n", *(u16 *)(ia + 38), (u32)(s32)(s16)code, 0, 0);
                break;
            case 0x10:                  /* MOUSEMOVE (a GadTools gadget's: IAddress is it) */
                if (ia)
                    pr("ggad: move %ld %ld\n", *(u16 *)(ia + 38), (u32)(s32)(s16)code, 0, 0);
                break;
            case 0x8:                   /* MOUSEBUTTONS: the Bool gadget let go outside; GADGETDOWN only from then on */
                if (code == 0xE8)
                    pr("ggad: let go %ld\n", *(u16 *)(bool_gad + 14), 0, 0, 0);
                *(u16 *)(bool_gad + 14) = 2;
                break;
            case 0x100: {               /* MENUPICK */
                u32 mn = code & 31, in = code >> 5 & 63, sn = code >> 11 & 31;
                if (code == 0xFFFF) {
                    pr("ggad: menunull\n", 0, 0, 0, 0);
                    break;
                }
                pr("ggad: menu %ld %ld %ld\n", mn, in, sn, 0);
                if (mn == 1) {
                    u32 f[3];
                    for (int i = 0; i < 3; i++) {
                        u8 *it = (u8 *)C(Int, -144, _r[A0] = (u32)strip, _r[D0] = 1 | (u32)i << 5 | 31u << 11);
                        f[i] = it ? (*(u16 *)(it + 12) & 0x100) != 0 : 9;
                    }
                    pr("ggad: checks %ld %ld %ld\n", f[0], f[1], f[2], 0);
                }
                if (mn == 0 && in == 1) {
                    u32 es[5] = { 20, 0, (u32)"ggad", (u32)"Is this a %s?", (u32)"Yes|No" };
                    u32 args[] = { (u32)"requester" };
                    pr("ggad: asking\n", 0, 0, 0, 0);
                    s32 r = (s32)C(Int, -588, _r[A0] = (u32)w, _r[A1] = (u32)es, _r[A2] = 0, _r[A3] = (u32)args);
                    pr("ggad: req %ld\n", (u32)r, 0, 0, 0);
                }
                if (mn == 0 && in == 5)
                    run = 0;
                break;
            }
            case 0x200000:              /* VANILLAKEY */
                pr("ggad: key %lc\n", code, 0, 0, 0);
                if (code == 'r')
                    requester(w);
                break;
            case 0x80:                  /* REQSET, REQCLEAR */
                pr("ggad: reqset\n", 0, 0, 0, 0);
                break;
            case 0x80000:               /* INACTIVEWINDOW: not for its own Requester (29.13) */
                if (*(u32 *)(w + 36))
                    pr("ggad: left\n", 0, 0, 0, 0);
                break;
            case 0x1000:
                pr("ggad: reqclear %ld %ld\n", *(u16 *)(req + 28) & 0x2000, *(u32 *)(w + 36) != 0, 0, 0);
                break;
            case 0x400000:              /* INTUITICKS */
                if (++ticks == 5)
                    pr("ggad: ticks\n", 0, 0, 0, 0);
                break;
            case 0x2000000:             /* CHANGEWINDOW */
                pr("ggad: change %ld %ld\n", *(s16 *)(w + 4), *(s16 *)(w + 6), 0, 0);
                break;
            case 0x200:                 /* CLOSEWINDOW */
                run = 0;
                break;
            }
        }
    }
    if (strip)
        C(Int, -54, _r[A0] = (u32)w);
    C(Int, -72, _r[A0] = (u32)w);
    C(Gt, -36, _r[A0] = glist);
    if (strip)
        C(Gt, -54, _r[A0] = (u32)strip);
    C(Gt, -132, _r[A0] = (u32)vi);
    C(Int, -516, _r[A0] = 0, _r[A1] = (u32)scr);
    pr("ggad: end\n", 0, 0, 0, 0);
    return 0;
}
