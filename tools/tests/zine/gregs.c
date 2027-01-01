/* SPDX-License-Identifier: GPL-2.0-only */
/* gregs (DESIGN D57 29.5): what 75 calls of exec's, graphics', intuition's and utility's do with d0, d1, a0 and a1, which a function may change and
 * programs still count on. A line a call: k kept, 0 zero, d the same as the answer in d0, - changed. gregs.txt is AmigaOS
 * 3.2.1's output (3.1's differs in one letter); tools/regs_check.py says where a k of it is lost. "gregs short": the first 49 */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef int s32; typedef short s16;
u32 lcall(void *base, s32 lvo, u32 *r); void rcall(void *base, s32 lvo, u32 *r);
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static u8 *Sys, *Dos, *Gfx, *Int;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
static void pr(const char *f, u32 a, u32 b, u32 c, u32 d) { u32 v[4] = { a, b, c, d }; C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v); }
#define X 0xFFFFFFFFu
#define M0 0x11110000u
/* An argument that may be kept is never 0: a register lost to 0 would look kept (AvailMem's d1 did, d29 16.45).
 * X: a marker there. Prints for d0 d1 a0 a1: k kept, 0 zero, d the same as d0's answer, - changed */
static u32 go(const char *n, u8 *base, s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1, u32 d2, u32 d3, u32 a2)
{
    u32 r[7] = { d0 == X ? M0 : d0, d1 == X ? M0 + 2 : d1, a0 == X ? M0 + 4 : a0, a1 == X ? M0 + 6 : a1, d2, d3, a2 }, o[4];
    static char s[5];
    for (int i = 0; i < 4; i++) o[i] = r[i];
    rcall(base, lvo, r);
    for (int i = 0; i < 4; i++) s[i] = r[i] == o[i] ? 'k' : !r[i] ? '0' : i && r[i] == r[0] ? 'd' : '-';
    pr("%-14s %s\n", (u32)n, (u32)s, 0, 0);
    return r[0];
}
int gmain(void)
{
    Sys = *(u8 **)4;
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library"); Gfx = (void *)C(Sys, -552, _r[A1] = (u32)"graphics.library");
    Int = (void *)C(Sys, -552, _r[A1] = (u32)"intuition.library");
    u8 *mp = (u8 *)C(Sys, -666), *rp = (u8 *)C(Sys, -666);
    static u8 msg[40] __attribute__((aligned(4))), n1[20] __attribute__((aligned(4))), n2[20] __attribute__((aligned(4))), n3[20] __attribute__((aligned(4)));
    static u32 li[4];
    *(u32 *)(msg + 14) = (u32)rp; *(u16 *)(msg + 18) = 40;
    go("PutMsg", Sys, -366, X, X, (u32)mp, (u32)msg, 0, 0, 0);
    go("WaitPort", Sys, -384, X, X, (u32)mp, X, 0, 0, 0);
    go("GetMsg", Sys, -372, X, X, (u32)mp, X, 0, 0, 0);
    go("GetMsg none", Sys, -372, X, X, (u32)mp, X, 0, 0, 0);
    go("ReplyMsg", Sys, -378, X, X, X, (u32)msg, 0, 0, 0);
    C(Sys, -372, _r[A0] = (u32)rp);
    u32 me = go("FindTask", Sys, -294, X, X, X, 0, 0, 0, 0);
    go("FindTask name", Sys, -294, X, X, X, (u32)"gregs nobody", 0, 0, 0);
    go("FindPort", Sys, -390, X, X, X, (u32)"gregs nobody", 0, 0, 0);
    u32 b = go("AllocSignal", Sys, -330, X, X, X, X, 0, 0, 0);
    go("Signal", Sys, -324, 1u << (b & 31), X, X, me, 0, 0, 0);
    go("Wait", Sys, -318, 1u << (b & 31), X, X, X, 0, 0, 0);
    go("SetSignal", Sys, -306, 0, 1u << 30, X, X, 0, 0, 0);
    go("FreeSignal", Sys, -336, b, X, X, X, 0, 0, 0);
    go("SetTaskPri", Sys, -300, 0, X, X, me, 0, 0, 0);
    u32 m = go("AllocMem", Sys, -198, 64, 0x10001, X, X, 0, 0, 0);
    go("FreeMem", Sys, -210, 64, X, X, m, 0, 0, 0);
    m = go("AllocVec", Sys, -684, 64, 0x10001, X, X, 0, 0, 0);
    go("FreeVec", Sys, -690, X, X, X, m, 0, 0, 0);
    go("AvailMem", Sys, -216, X, 2, X, X, 0, 0, 0);
    go("TypeOfMem", Sys, -534, X, X, X, (u32)msg, 0, 0, 0);
    go("CopyMem", Sys, -624, 20, X, (u32)n1, (u32)n2, 0, 0, 0);
    li[0] = (u32)&li[1], li[1] = 0, li[2] = (u32)&li[0];
    *(char **)(n1 + 10) = "a", *(char **)(n2 + 10) = "b", *(char **)(n3 + 10) = "c";
    go("AddHead", Sys, -240, X, X, (u32)li, (u32)n1, 0, 0, 0);
    go("AddTail", Sys, -246, X, X, (u32)li, (u32)n2, 0, 0, 0);
    go("Insert", Sys, -234, X, X, (u32)li, (u32)n3, 0, 0, (u32)n1);
    go("FindName", Sys, -276, X, X, (u32)li, (u32)"b", 0, 0, 0);
    go("FindName none", Sys, -276, X, X, (u32)li, (u32)"z", 0, 0, 0);
    go("Remove", Sys, -252, X, X, X, (u32)n3, 0, 0, 0);
    go("RemHead", Sys, -258, X, X, (u32)li, X, 0, 0, 0);
    go("RemTail", Sys, -264, X, X, (u32)li, X, 0, 0, 0);
    go("RemHead none", Sys, -258, X, X, (u32)li, X, 0, 0, 0);
    go("Enqueue", Sys, -270, X, X, (u32)li, (u32)n1, 0, 0, 0);
    u32 l = go("OldOpenLibrary", Sys, -408, X, X, X, (u32)"dos.library", 0, 0, 0);
    go("CloseLibrary", Sys, -414, X, X, X, l, 0, 0, 0);
    l = go("OpenLibrary", Sys, -552, 0, X, X, (u32)"dos.library", 0, 0, 0);
    C(Sys, -414, _r[A1] = l);
    static u8 rpt[100] __attribute__((aligned(4))), bm[40] __attribute__((aligned(4))); u32 pl = C(Sys, -198, _r[D0] = 40 * 40, _r[D1] = 0x10002);
    go("InitBitMap", Gfx, -390, 1, 320, (u32)bm, X, 40, 0, 0);
    *(u32 *)(bm + 8) = pl;
    go("InitRastPort", Gfx, -198, X, X, X, (u32)rpt, 0, 0, 0);
    *(u32 *)(rpt + 4) = (u32)bm;
    go("SetAPen", Gfx, -342, 1, X, X, (u32)rpt, 0, 0, 0);
    go("SetBPen", Gfx, -348, 0, X, X, (u32)rpt, 0, 0, 0);
    go("SetDrMd", Gfx, -354, 1, X, X, (u32)rpt, 0, 0, 0);
    go("Move", Gfx, -240, 10, 10, X, (u32)rpt, 0, 0, 0);
    go("Draw", Gfx, -246, 40, 20, X, (u32)rpt, 0, 0, 0);
    go("Text", Gfx, -60, 3, X, (u32)"abc", (u32)rpt, 0, 0, 0);
    go("TextLength", Gfx, -54, 3, X, (u32)"abc", (u32)rpt, 0, 0, 0);
    go("RectFill", Gfx, -306, 2, 2, X, (u32)rpt, 30, 30, 0);
    go("WritePixel", Gfx, -324, 5, 5, X, (u32)rpt, 0, 0, 0);
    go("ReadPixel", Gfx, -318, 5, 5, X, (u32)rpt, 0, 0, 0);
    go("SetRast", Gfx, -234, 1, X, X, (u32)rpt, 0, 0, 0);
    go("BltClear", Gfx, -300, 1600, 1, X, pl, 0, 0, 0);
    go("VBeamPos", Gfx, -384, X, X, X, X, 0, 0, 0);     /* (16.69: ScreaM's scroller keeps its place in d1 over it) */
    u32 cm = go("GetColorMap", Gfx, -570, 4, X, X, X, 0, 0, 0);
    go("SetRGB4CM", Gfx, -630, 1, 2, cm, X, 3, 4, 0);
    go("GetRGB4", Gfx, -582, 1, X, cm, X, 0, 0, 0);
    go("FreeColorMap", Gfx, -576, X, X, cm, X, 0, 0, 0);
    static u8 vw[20] __attribute__((aligned(4))), vp[44] __attribute__((aligned(4)));
    go("InitView", Gfx, -360, X, X, X, (u32)vw, 0, 0, 0);
    go("InitVPort", Gfx, -204, X, X, (u32)vp, X, 0, 0, 0);
    u32 ra = go("AllocRaster", Gfx, -492, 320, 8, X, X, 0, 0, 0);
    go("FreeRaster", Gfx, -498, 320, 8, ra, X, 0, 0, 0);
    go("CacheClearU", Sys, -636, X, X, X, X, 0, 0, 0);
    go("CacheControl", Sys, -648, 0, 0, X, X, 0, 0, 0);
    go("Output", Dos, -60, X, X, X, X, 0, 0, 0);
    go("IoErr", Dos, -132, X, X, X, X, 0, 0, 0);
    go("WaitTOF", Gfx, -270, X, X, X, X, 0, 0, 0);
    C(Gfx, -228);
    char *as = (char *)C(Dos, -534);
    if (as && *as == 's')                        /* "short": what the whole machine's libraries have too */
        goto end;
    /* (29.26) */
    static u8 te[12] __attribute__((aligned(4))), it[20] __attribute__((aligned(4)));
    static u32 ta[2] = { (u32)"topaz.font", 8 << 16 }, tg[4] = { 0x80000001u, 5, 0, 0 }; static s16 xy[4] = { 1, 1, 9, 9 };
    u8 *Util = (void *)C(Sys, -552, _r[A1] = (u32)"utility.library");
    go("TextFit", Gfx, -696, 3, 1, (u32)"abc", (u32)rpt, 80, 8, (u32)te);
    go("TextFit none", Gfx, -696, 0, 1, (u32)"abc", (u32)rpt, 80, 8, (u32)te);
    go("TextExtent", Gfx, -690, 3, X, (u32)"abc", (u32)rpt, 0, 0, (u32)te);
    go("AskSoftStyle", Gfx, -84, X, X, X, (u32)rpt, 0, 0, 0);
    go("SetSoftStyle", Gfx, -90, 0, 255, X, (u32)rpt, 0, 0, 0);
    u32 f = go("OpenFont", Gfx, -72, X, X, (u32)ta, X, 0, 0, 0);
    go("SetFont", Gfx, -66, X, X, f, (u32)rpt, 0, 0, 0);
    go("CloseFont", Gfx, -78, X, X, X, f, 0, 0, 0);
    go("SetABPenDrMd", Gfx, -894, 1, 0, X, (u32)rpt, 0, 0, 0);
    go("GetAPen", Gfx, -858, X, X, (u32)rpt, X, 0, 0, 0);
    go("EraseRect", Gfx, -810, 2, 2, X, (u32)rpt, 20, 20, 0);
    go("PolyDraw", Gfx, -336, 2, X, (u32)xy, (u32)rpt, 0, 0, 0);
    go("WaitBlit", Gfx, -228, X, X, X, X, 0, 0, 0);
    it[0] = 1, *(char **)(it + 12) = "abc";
    go("PrintIText", Int, -216, 3, 1, (u32)rpt, (u32)it, 0, 0, 0);
    go("IntuiTextLen", Int, -330, X, X, (u32)it, X, 0, 0, 0);
    go("FindTagItem", Util, -30, 0x80000001u, X, (u32)tg, X, 0, 0, 0);
    go("FindTagItem no", Util, -30, 7, X, (u32)tg, X, 0, 0, 0);
    go("GetTagData", Util, -36, 0x80000001u, 0, (u32)tg, X, 0, 0, 0);
    go("SMult32", Util, -138, 7, 9, X, X, 0, 0, 0);
    go("UMult32", Util, -144, 7, 9, X, X, 0, 0, 0);
    go("SDivMod32", Util, -150, 97, 9, X, X, 0, 0, 0);
    go("UDivMod32", Util, -156, 97, 9, X, X, 0, 0, 0);
    go("Stricmp", Util, -162, X, X, (u32)"abc", (u32)"abd", 0, 0, 0);
    go("Strnicmp", Util, -168, 2, X, (u32)"abc", (u32)"abd", 0, 0, 0);
    go("ToUpper", Util, -174, 'a', X, X, X, 0, 0, 0);
    go("ToLower", Util, -180, 'A', X, X, X, 0, 0, 0);
end:
    C(Sys, -210, _r[A1] = pl, _r[D0] = 40 * 40);
    C(Sys, -672, _r[A0] = (u32)mp), C(Sys, -672, _r[A0] = (u32)rp);
    pr("gregs: end\n", 0, 0, 0, 0);
    return 0;
}
