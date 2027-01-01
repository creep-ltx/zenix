/* SPDX-License-Identifier: GPL-2.0-only */
/* ZINE's blob: the calls the Top 100 productions asked for (docs/d29-zine.md 16.12; docs/zine-top100-findings.md):
 * exec's debug serial port, IO requests and public ports; dos IsInteractive, FRead/FWrite, GetProgramName,
 * GetArgStr, ReadArgs/FreeArgs, AllocDosObject; graphics' ROM font and text (OpenFont, SetFont, Text...), SetChipRev,
 * GetBitMapAttr, BestModeIDA; utility.library. Written from the RKRM Includes and Autodocs (2.04) and the NDK 3.2's
 * include and .fd files (names and numbers only); never from AmigaOS code. */
#include "blob.h"
#define up1 zu_up1
#define low1 zu_low1




/* ---- exec ---- */

/* RawIOInit, RawMayGetChar, RawPutChar (-504, -510, -516): exec's debug serial port. The port stays at the speed
 * Zenix set (zine_args serper, put back on the way out anyway): what the other end of Zenix's serial line reads. */
#define SERDATR CUSTOM(0x018)
#define SERDAT  CUSTOM(0x030)
void c_RawIOInit(void) {}
u32 c_RawMayGetChar(void)
{
    u16 d = SERDATR;
    if (!(d & 0x4000))                  /* RBF: nothing received */
        return (u32)-1;
    INTREQ = 0x0800;
    return d & 0xFF;
}
void c_RawPutChar(u32 c)
{
    c &= 0xFF;
    if (!c)
        return;
    u8 t0 = CIAA(CIA_TODLO);            /* at most two frames for the transmit buffer (CLAUDE.md: a timed wait) */
    while (!(SERDATR & 0x2000))
        if ((u8)(CIAA(CIA_TODLO) - t0) > 2)
            return;
    SERDAT = (u16)(0x100 | c);
}

/* CreateIORequest(port a0, size d0) (-654), DeleteIORequest(a0) (-660): a cleared request of that size, its reply
 * port and length set (mn_ReplyPort 14, mn_Length 18) */
u32 c_CreateIORequest(u32 port, u32 size)
{
    if (!port || size < 20)
        return 0;
    u8 *io = (u8 *)zx_AllocMem(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!io)
        return 0;
    io[8] = 7;                          /* NT_REPLYMSG: not in progress */
    *(u32 *)(io + 14) = port;
    *(u16 *)(io + 18) = (u16)size;
    return (u32)io;
}
void c_DeleteIORequest(u8 *io)
{
    if (io)
        zx_FreeMem((u32)io, *(u16 *)(io + 18));
}

/* AddPort(a1) (-354), RemPort(a1) (-360), FindPort(a1 name) (-390): the public ports, ExecBase's PortList (the port's
 * message list made new, as the autodoc says AddPort does). AddPort leaves PortList's address in d0, as Kickstart 3.1's
 * and 3.2.1's do (measured 2026-12-27): My Kingdom takes a 0 there for a failure.
 * The list's type byte is left as it is (FileMaster's port is 32 bytes, a name right after it) */
#define MP_MsgList 20
u32 c_AddPort(u8 *mp)
{
    struct zlist *pl = (struct zlist *)(ZEXEC + ZO_ExecBase_PortList);
    if (!mp)
        return 0;
    mp[8] = NT_MSGPORT;
    struct zlist *l = (struct zlist *)(mp + MP_MsgList);
    l->head = (struct znode *)&l->tail;
    l->tail = 0;
    l->tailpred = (struct znode *)&l->head;
    c_Enqueue(pl, (struct znode *)mp);
    return (u32)pl;
}
void c_RemPort(u8 *mp) { if (mp) c_Remove((struct znode *)mp); }
u32 c_FindPort(const char *name) { return name ? c_FindName((struct zlist *)(ZEXEC + ZO_ExecBase_PortList), name) : 0; }

/* ---- dos ---- */
#define DOSTRUE ((u32)-1)
/* the calling process (16.16: a process of the program's own has its own arguments; a plain task uses the first's) */
static u32 cur_proc(void)
{
    u32 t = EB(ZO_ExecBase_ThisTask, u32);
    return ((struct znode *)t)->type == NT_PROCESS ? t : Z.proc;
}
#define TASKP(o) (*(volatile u32 *)(cur_proc() + (o)))

/* IsInteractive(d1) (-216): the console's own handles (Input(), Output(): what the user sees) are; files, NIL: and a
 * command's redirections are not */
u32 c_IsInteractive(u32 fh) { return fh && (fh == Z.in_fh || fh == Z.out_fh) ? DOSTRUE : 0; }

/* FRead/FWrite(fh d1, buf d2, blocklen d3, blocks d4) (-324, -330): whole blocks, the number done */
static u32 blocks(u32 fh, u32 buf, u32 bl, u32 n, int wr)
{
    if (!bl || !n || n > 0x7FFFFFFFu / bl)
        return 0;
    u32 r = wr ? c_Write(fh, (const char *)buf, (s32)(bl * n)) : c_Read(fh, (char *)buf, (s32)(bl * n));
    return r == (u32)-1 ? 0 : r / bl;
}
u32 c_FRead(u32 fh, u32 buf, u32 bl, u32 n) { return blocks(fh, buf, bl, n, 0); }
u32 c_FWrite(u32 fh, u32 buf, u32 bl, u32 n) { return blocks(fh, buf, bl, n, 1); }

/* GetProgramName(buf d1, len d2) (-576): the CLI's cli_CommandName (a BSTR); too long: cut, DOSFALSE and
 * ERROR_LINE_TOO_LONG */
u32 c_GetProgramName(char *buf, s32 len)
{
    if (len <= 0)
        return 0;
    u32 cli = TASKP(ZO_Process_pr_CLI) << 2;
    const u8 *b = cli ? (const u8 *)(*(u32 *)(cli + ZO_CommandLineInterface_cli_CommandName) << 2) : 0;
    u32 n = b ? b[0] : 0, k = n < (u32)len - 1 ? n : (u32)len - 1;
    if (b)
        zmemcpy(buf, b + 1, k);
    buf[k] = 0;
    if (!cli) {
        Z.ioerr = 212;                  /* ERROR_OBJECT_WRONG_TYPE */
        return 0;
    }
    if (k < n) {
        Z.ioerr = 120;                  /* ERROR_LINE_TOO_LONG */
        return 0;
    }
    return DOSTRUE;
}

u32 c_NameFromLock(u32 lock, char *buf, u32 len);
/* GetCurrentDirName(buf d1, len d2) (-564): the current directory's name as NameFromLock gives it; SetCurrentDirName
 * (-558): accepted, as in window mode (ZINE's name always follows CurrentDir) */
u32 c_GetCurrentDirName(char *buf, s32 len)
{
    return len <= 0 ? 0 : c_NameFromLock(TASKP(ZO_Process_pr_CurrentDir), buf, (u32)len);
}
u32 c_SetCurrentDirName(void) { return DOSTRUE; }

u32 c_Lock(const char *name, s32 mode);
/* GetProgramDir (-600): a lock on PROGDIR:, kept: never UnLocked by the caller (the autodoc) */
static u32 pd;
u32 c_GetProgramDir(void) { return pd ? pd : (pd = c_Lock("PROGDIR:", -2)); }
u32 c_SetProgramDir(u32 lk) { u32 o = c_GetProgramDir(); pd = lk; return o; }       /* (-594) */

/* GetArgStr (-534): the arguments the program was started with */
u32 c_GetArgStr(void) { return TASKP(ZO_Process_pr_Arguments); }

/* AllocDosObject(type d1, tags d2) (-228), FreeDosObject(type d1, ptr d2) (-234): a FileInfoBlock (DOS_FIB 2, 260
 * bytes, longword aligned) or an RDArgs (DOS_RDARGS 5, 32 bytes), cleared; the others ZINE has not (0,
 * ERROR_BAD_NUMBER as an unknown type) */
#define DOS_FIB 2
#define DOS_RDARGS 5
u32 c_AllocDosObject(u32 type, u32 tags)
{
    (void)tags;
    u32 n = type == DOS_FIB ? 260 : type == DOS_RDARGS ? 32 : 0;
    if (!n) {
        Z.ioerr = 115;
        return 0;
    }
    u32 p = c_AllocVec(n, MEMF_PUBLIC | MEMF_CLEAR);
    if (!p)
        Z.ioerr = 103;                  /* ERROR_NO_FREE_STORE */
    return p;
}
void c_FreeDosObject(u32 type, u32 p) { (void)type; if (p) c_FreeVec(p); }

/* ReadArgs and FreeArgs: bargs.c (shared with the guest, D57 13.3) */


/* ---- graphics: the ROM font and text ----
 * topaz 8, ZINE's stand-in for the ROM's (its glyphs are Zenix's own console font's, user/zine/zfont.h: the ROM's
 * topaz is Kickstart's and not ZINE's to copy). A TextFont (graphics/text.h, amigaofs.h's offsets) whose CharData is
 * the glyphs side by side, one byte each, ZF_N of them: ZF_LO to ZF_HI and the box after them for every other
 * character, as a ROM font draws a character it lacks. OpenFont finds it by name (any size: the nearest ZINE has);
 * every other name answers 0, said once, as AmigaOS answers for a font not in memory (diskfont.library is not ZINE's).
 * Text draws with the CPU into the RastPort's BitMap: FgPen and BgPen, JAM1, JAM2, COMPLEMENT and INVERSVID, the
 * RastPort's Mask, clipped to the BitMap (no layers: ZINE has none). */
#define RP_BitMap 4
#define RP_Mask 24
#define RP_FgPen 25
#define RP_BgPen 26
#define RP_DrawMode 28
#define RP_cp_x 36
#define RP_cp_y 38
#define RP_Font 52
#define RP_TxHeight 58
#define RP_TxWidth 60
#define RP_TxBaseline 62
#define RP_TxSpacing 64
#define TF_(f) ZO_TextFont_##f
#define topaz zd_topaz                  /* the TextFont (bdraw.c's, in the ZINE block) */
static const char topaz_name[] = "topaz.font";  /* (bdraw.c names it the same) */

void zb_font_init(u32 (*take)(u32))
{
    u8 *tf = zd_topaz_make((u8 *)take(ZD_TOPAZ_BYTES));
    u32 gb = Z.lib[1];
    *(u32 *)(gb + ZO_GfxBase_DefaultFont) = (u32)tf;
    struct zlist *fl = (struct zlist *)(gb + ZO_GfxBase_TextFonts);
    fl->head = (struct znode *)&fl->tail;
    fl->tail = 0;
    fl->tailpred = (struct znode *)&fl->head;
    fl->type = 12;
    c_AddTail(fl, (struct znode *)tf);
}

static int name_eq(const char *a, const char *b)
{
    while (*a && up1((u8)*a) == up1((u8)*b))
        a++, b++;
    return !*a && !*b;
}

void zb_font_add(u8 *tf) { c_AddTail((struct zlist *)(Z.lib[1] + ZO_GfxBase_TextFonts), (struct znode *)tf); }

/* OpenFont(textAttr a0) (-72): a font in memory (graphics' list: topaz 8, and the ones diskfont loaded, 16.13) of the
 * name, the size asked first, else the nearest size of the name; any size of topaz is topaz 8 */
u32 c_OpenFont(const u8 *ta)
{
    static u8 said;
    const char *n = ta ? *(const char *const *)(ta + ZO_TextAttr_ta_Name) : 0;
    if (!n || !c_TypeOfMem((u32)n))
        return 0;
    u32 want = *(const u16 *)(ta + ZO_TextAttr_ta_YSize), best = 0, bd = 0xFFFF;
    struct zlist *fl = (struct zlist *)(Z.lib[1] + ZO_GfxBase_TextFonts);
    for (struct znode *f = fl->head; f && f->succ; f = f->succ) {
        if (!f->name || !name_eq(f->name, n))
            continue;
        u32 ys = *(u16 *)((u8 *)f + TF_(tf_YSize)), d = ys > want ? ys - want : want - ys;
        if (d < bd)
            bd = d, best = (u32)f;
    }
    if (best && (bd == 0 || !name_eq(n, topaz_name))) {
        (*(u16 *)(best + TF_(tf_Accessors)))++;
        return best;
    }
    if (name_eq(n, topaz_name)) {
        (*(u16 *)(topaz + TF_(tf_Accessors)))++;
        return (u32)topaz;
    }
    if (said < 4 && !zb_font_quiet) {
        said++;
        zb_say_text("ZINE: no font \"", (u32)n, "\" in memory (topaz 8 and the fonts diskfont.library opened)\n");
    }
    return 0;
}

void zb_rp_font(u8 *rp) { if (topaz) c_SetFont(rp, topaz); }

/* SetChipRev(want d0) (-888, V39): the chips are what they are; the answer the revision bits they have
 * (gb_ChipRevBits0) */
u32 c_SetChipRev(u32 want)
{
    (void)want;
    return *(u8 *)(Z.lib[1] + ZO_GfxBase_ChipRevBits0);
}

/* GetBitMapAttr(bm a0, attr d1) (-960, V39; graphics/gfx.h: BMA_HEIGHT 0, BMA_DEPTH 4, BMA_WIDTH 8, BMA_FLAGS 12;
 * BMF_DISPLAYABLE 2, BMF_INTERLEAVED 4, BMF_STANDARD 8). Interleaved: the planes one plane row apart. */
u32 c_GetBitMapAttr(const u8 *bm, u32 attr)
{
    if (!bm)
        return 0;
    u32 row = zbm_row(bm), p0 = *(const u32 *)(bm + ZO_BitMap_Planes);
    switch (attr) {
    case 0:
        return *(const u16 *)(bm + ZO_BitMap_Rows);
    case 4:
        return bm[ZO_BitMap_Depth];
    case 8:
        return row * 8;
    case 12:
        return 8 | ((c_TypeOfMem(p0) & MEMF_CHIP) && !(Z.aga && ((row | p0) & 7)) ? 2u : 0) | (zbm_il(bm) ? 4u : 0);
    }
    return 0;
}

/* BestModeIDA(tags a0) (-1050, V39; graphics/modeid.h): the native mode for the size and depth asked: the machine's
 * PAL or NTSC monitor (or the one asked), HIRES from 640 wide, LACE when taller than a frame, HAM or EHB when
 * DIPF_IS_HAM or DIPF_IS_EXTRAHALFBRITE must be had; INVALID_ID for more planes than the chips show */
#define BIDTAG(n) (0x80000000u + (n))
#define DIPF_IS_LACE 0x00000001u
#define DIPF_IS_HAM 0x00000008u
#define DIPF_IS_EXTRAHALFBRITE 0x00001000u
u32 c_BestModeIDA(const u32 *t)
{
    u32 w = 320, h = Z.pal ? 256 : 200, depth = 1, must = 0, mon = Z.pal ? 0x00021000u : 0x00011000u, src = ~0u;
    for (; t && t[0]; t += 2) {
        if (t[0] == 2) {                /* TAG_MORE */
            if (!t[1])
                break;
            t = (const u32 *)t[1] - 2;
            continue;
        }
        if (t[0] == 1)                  /* TAG_IGNORE */
            continue;
        if (t[0] == 3) {                /* TAG_SKIP */
            t += 2 * t[1];
            continue;
        }
        switch (t[0]) {
        case BIDTAG(1): must = t[1]; break;
        case BIDTAG(4): case BIDTAG(6): w = t[1]; break;
        case BIDTAG(5): case BIDTAG(7): h = t[1]; break;
        case BIDTAG(8): depth = t[1]; break;
        case BIDTAG(9): mon = t[1] & 0xFFFF1000u; break;
        case BIDTAG(10): src = t[1]; break;
        case BIDTAG(3):                 /* a ViewPort: its Modes (offset 32) */
            if (t[1])
                src = *(const u16 *)(t[1] + 32);
            break;
        }
    }
    u32 id = src != ~0u ? (src & 0x8804u) : 0;
    if (w >= 640)
        id |= 0x8000;                   /* HIRES_KEY */
    if (h > (Z.pal ? 256u : 200u) || (must & DIPF_IS_LACE))
        id |= 0x0004;                   /* LACE */
    if (must & DIPF_IS_HAM)
        id |= 0x0800;
    if (must & DIPF_IS_EXTRAHALFBRITE)
        id |= 0x0080;
    u32 most = Z.aga ? 8 : (id & 0x8000) ? 4 : 6;
    if (depth > most)
        return ~0u;                     /* INVALID_ID */
    return mon | id;
}

/* utility.library's C half: butil.c (shared with the guest, D57 13.3) */

/* ---- the libraries beyond the four (utility, the math ones in bmath.c): built at the start in the ZINE block,
 * found by OpenLibrary by name (zb_more_open), named in zine's stop line by their number (kernel/zine.h's lib) ---- */
extern const u16 zu_ut_lvo[], zu_ut_n;  /* butil.c */
extern void (*const zu_ut_fn[])(void);
#define ut_lvo zu_ut_lvo
#define ut_fn zu_ut_fn

/* the math libraries' tables (bmath.c) */
struct zb_mlib { const char *name; u16 slots; const u16 *lvo; void (*const *fn)(void); u16 n; };
extern const struct zb_mlib zb_mlibs[6];

u32 zb_xlib[ZB_NXLIB];                  /* the bases, by number - 4 (kernel/zine.h ZINE_LIB_ numbers) */
static const char *const xname[ZB_NXLIB] = { "utility.library", "mathffp.library", "mathtrans.library",
    "mathieeedoubbas.library", "mathieeedoubtrans.library", "mathieeesingbas.library", "mathieeesingtrans.library",
    "diskfont.library", "keymap.library", "gadtools.library", "lowlevel.library", "icon.library",
    "asl.library" };
/* icon.library (16.39): no icon is ever found (GetIcon, GetDiskObject, FindToolType... answer 0) and none is written */
extern void zs_Ret0(void);
static const u16 ic_lvo[] = { 6, 12, 18, 24, 42, 48, 54, 72, 78, 84, 90, 96, 102, 108, 120, 126, 132, 138 };
static void (*const ic_fn[])(void) = { zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0,
    zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0, zs_Ret0 };
/* asl.library (16.41): it opens and gives requesters, and asking one is a Cancel: there are no windows to show it in. A screen
 * mode is the exception (16.51): the one the program suggests, else the machine's own lowres one, in the limits it
 * sets, is chosen. ScreenModeRequester (libraries/asl.h): DisplayID 0, -Width 4, -Height 8, -Depth 12, OverscanType 14,
 * AutoScroll 16, BitMapWidth 18, -Height 22; then ZINE's own: the type and the limits */
struct asmr { u32 type, lo[3], hi[3]; };        /* width, height, depth: 0 no limit */
#define ASMR(p) ((struct asmr *)((u8 *)(p) + 128))
static void asl_tags(u8 *p, u32 *t)
{
    struct asmr *a = ASMR(p);
    u32 *ti;
    while (a->type == 2 && t && (ti = (u32 *)c_NextTagItem(&t))) {
        u32 n = ti[0] - 0x80080000u, v = ti[1];
        if (n >= 100 && n < 103)        /* ASLSM_InitialDisplayID, -Width, -Height */
            *(u32 *)(p + 4 * (n - 100)) = v;
        else if (n >= 103 && n < 106)   /* -Depth, -OverscanType, -AutoScroll */
            *(u16 *)(p + 12 + 2 * (n - 103)) = (u16)v;
        else if (n >= 116 && n < 122)   /* ASLSM_MinWidth, MaxWidth, MinHeight... */
            (n & 1 ? a->hi : a->lo)[(n - 116) / 2] = v;
    }
}
u32 c_AslAlloc(u32 type, u32 *tags)
{
    u32 *p = (u32 *)c_AllocVec(160, MEMF_PUBLIC | MEMF_CLEAR);
    if (p && !type)
        p[1] = p[2] = (u32)"";          /* fr_File, fr_Drawer */
    if (p) {
        ASMR(p)->type = type;
        p[0] = type == 2 ? ~0u : 0;
        asl_tags((u8 *)p, tags);
    }
    return (u32)p;
}
u32 c_AslAllocFile(void) { return c_AslAlloc(0, 0); }
u32 c_ModeNotAvailable(u32 id);           /* bnext.c */
static int asl_mode(u8 *p)
{
    struct asmr *a = ASMR(p);
    u32 id = *(u32 *)p, v[3];
    if (id == ~0u || c_ModeNotAvailable(id))
        id = Z.pal ? 0x21000 : 0x11000;
    v[0] = *(u32 *)(p + 4), v[1] = *(u32 *)(p + 8), v[2] = *(u16 *)(p + 12);
    if (!v[0])
        v[0] = id & 0x8000 ? 640 : 320;
    if (!v[1])
        v[1] = (Z.pal ? 256u : 200u) << (id & 4 ? 1 : 0);
    u32 most = Z.aga ? 8 : id & 0x8000 ? 4 : 6;
    if (!v[2])
        v[2] = most;
    for (int i = 0; i < 3; i++) {
        if (a->hi[i] && v[i] > a->hi[i]) v[i] = a->hi[i];
        if (v[i] < a->lo[i]) v[i] = a->lo[i];
    }
    if (v[2] > most)
        return 0;                       /* (more planes than the chips show: no such mode) */
    *(u32 *)p = id;
    *(u32 *)(p + 4) = *(u32 *)(p + 18) = v[0];
    *(u32 *)(p + 8) = *(u32 *)(p + 22) = v[1];
    *(u16 *)(p + 12) = (u16)v[2];
    if (!*(u16 *)(p + 14))
        *(u16 *)(p + 14) = 1;           /* OSCAN_TEXT */
    return 1;
}
u32 c_AslAsk(u8 *p, u32 *tags)
{
    static u8 said, smsaid;
    if (p && ASMR(p)->type == 2) {
        asl_tags(p, tags);
        if (asl_mode(p)) {
            if (!smsaid++)
                zb_say_text("ZINE: ", (u32)Z.blk->name, " asks for a screen mode: the one it suggests, or the standard one, chosen for it\n");
            return 1;
        }
    }
    if (!said++)
        zb_say_text("ZINE: ", (u32)Z.blk->name, " asks with a requester: this mode shows none, answered Cancel\n");
    Z.ioerr = 0;                        /* (cancelled, not failed: the autodoc's) */
    return 0;
}
extern void zs_AslAlloc(void), zs_AslAllocFile(void), zs_AslFree(void), zs_AslAsk(void), zs_AslAskFile(void);
static const u16 al_lvo[] = { 30, 36, 42, 48, 54, 60, 78, 84 };
static void (*const al_fn[])(void) = { zs_AslAllocFile, zs_AslFree, zs_AslAskFile, zs_AslAlloc, zs_AslFree, zs_AslAsk, zs_Ret0, zs_Ret0 };
extern const u16 *const zb_df_lvo;      /* bfont.c (16.13) */
extern void (*const *const zb_df_fn)(void);
extern const u16 zb_df_n;
extern const u16 *const zb_gt_lvo, *const zb_km_lvo;   /* bgad.c (16.17) */
extern void (*const *const zb_gt_fn)(void), (*const *const zb_km_fn)(void);
extern const u16 zb_gt_n, zb_km_n;
extern const u16 *const zb_ll_lvo;      /* binput.c (16.18) */
extern void (*const *const zb_ll_fn)(void);
extern const u16 zb_ll_n;
void zi_ll_open(void);

static u32 xlib(u32 (*take)(u32), const char *name, u16 slots, const u16 *lvo, void (*const *fn)(void), u16 n)
{
    static const char id[] = "ZINE 40.1 (Zenix's small AmigaOS)\r\n";
    u32 base = take(slots * 6u + 64) + slots * 6u;
    zb_jumptable(base, slots, lvo, fn, n);
    struct zlib *l = (struct zlib *)base;
    l->node.type = NT_LIBRARY;
    l->node.name = (char *)name;
    l->negsize = (u16)(slots * 6);
    l->possize = 64;
    l->version = 40;
    l->revision = 1;
    l->idstring = (char *)id;
    return base;
}

void zb_more_init(u32 (*take)(u32))
{
    zb_xlib[0] = xlib(take, xname[0], 45, ut_lvo, ut_fn, zu_ut_n);
    for (int i = 0; i < 6; i++)
        zb_xlib[1 + i] = xlib(take, xname[1 + i], zb_mlibs[i].slots, zb_mlibs[i].lvo, zb_mlibs[i].fn, zb_mlibs[i].n);
    zb_xlib[7] = xlib(take, xname[7], 22, zb_df_lvo, zb_df_fn, zb_df_n);     /* diskfont_lib.fd: 18 + 4 */
    zb_xlib[8] = xlib(take, xname[8], 8, zb_km_lvo, zb_km_fn, zb_km_n);       /* keymap_lib.fd: up to -48 */
    zb_xlib[9] = xlib(take, xname[9], 29, zb_gt_lvo, zb_gt_fn, zb_gt_n);      /* gadtools_lib.fd: up to -174 */
    zb_xlib[10] = xlib(take, xname[10], 22, zb_ll_lvo, zb_ll_fn, zb_ll_n);    /* lowlevel_lib.fd: up to -162 */
    zb_xlib[11] = xlib(take, xname[11], 23, ic_lvo, ic_fn, sizeof ic_lvo / 2);   /* icon_lib.fd: up to -138 */
    zb_xlib[12] = xlib(take, xname[12], 14, al_lvo, al_fn, sizeof al_lvo / 2);   /* asl_lib.fd: up to -84 */
    extern u8 zm_fpu;                   /* bfpu.S: the math libraries' arithmetic on the FPU (16.13) */
    zm_fpu = (Z.attn & 0x70) != 0;      /* AFF_68881, AFF_68882, AFF_FPU40 */
    extern u32 zb_tracing;
    extern void zb_serial_hex(char tag, const u32 *v, int n);
    if (zb_tracing)                     /* the trace build: these libraries' bases too (X: utility, the math ones,
                                         * diskfont, in that order) */
        zb_serial_hex('X', zb_xlib, ZB_NXLIB);
    zb_font_init(take);
}

u32 zb_more_open(const char *name, u32 version)
{
    for (int i = 0; i < ZB_NXLIB; i++)
        if (name_eq(xname[i], name) && zb_xlib[i]) {
            struct zlib *l = (struct zlib *)zb_xlib[i];
            if ((short)version > (short)l->version)     /* (the low words, signed: exec's rule, seen on 3.2) */
                return 0;
            l->opencnt++;
            if (i == 10)
                zi_ll_open();               /* lowlevel: its GetKey and keyboard interrupts want the keys */
            return (u32)l;
        }
    return 0;
}

int zb_more_close(u32 lib)
{
    for (int i = 0; i < ZB_NXLIB; i++)
        if (lib && lib == zb_xlib[i]) {
            struct zlib *l = (struct zlib *)lib;
            if (l->opencnt)
                l->opencnt--;
            return 1;
        }
    return 0;
}
