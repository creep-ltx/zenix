/* SPDX-License-Identifier: GPL-2.0-only */
/* ZINE's blob: the calls the Top 100 productions asked for next (docs/d29-zine.md 16.13, the third round of
 * docs/zine-top100-findings.md): exec FindSemaphore; graphics GetVPModeID, ModeNotAvailable, BltClear, GetSprite,
 * FreeSprite, Draw, PolyDraw; intuition QueryOverscan, WBenchToFront/Back, DisplayAlert, ActivateWindow,
 * AllocRemember/FreeRemember, DrawBorder; dos DateStamp. Written from the RKRM Includes and Autodocs and the NDK 3.2's
 * autodocs, include and .fd files (names, numbers and documented behaviour); never from AmigaOS code. */
#include "blob.h"
#include "zvol.h"
void c_InitSemaphore(u8 *ss);           /* blibload.c */

/* ---- exec ---- */

/* FindSemaphore(name a1) (-594): a public semaphore by its name (exec's SemaphoreList); AddSemaphore(semaphore a1)
 * (-600) initialises one and puts it there by its priority, RemSemaphore (-606) is Remove */
u32 c_FindSemaphore(const char *name)
{
    return name ? c_FindName((struct zlist *)(ZEXEC + ZO_ExecBase_SemaphoreList), name) : 0;
}
void c_AddSemaphore(u8 *ss)
{
    if (!ss)
        return;
    c_InitSemaphore(ss);                /* (the name and the priority are the program's) */
    c_Enqueue((struct zlist *)(ZEXEC + ZO_ExecBase_SemaphoreList), (struct znode *)ss);
}

/* SumKickData (-612): the KickMem/KickTag lists' checksum: ZINE has none of them, 0 */
u32 c_SumKickData(void) { return 0; }

/* ---- graphics ---- */

#define VP_KEYS (0x8000 | 0x0800 | 0x0400 | 0x0080 | 0x0020 | 0x0004)   /* HIRES, HAM, DUALPF, EHB, SUPERHIRES, LACE */
static u32 dhandle[16];                 /* FindDisplayInfo's handles (below) */
static u32 dnext;
static const u32 *cm_dinfo(const u8 *cm)        /* a V39 ColorMap's NormalDisplayInfo, when it is one of those */
{
    const u32 *h = *(const u32 *const *)(cm + 24);
    return h >= dhandle && h < dhandle + 16 && !((u32)h & 3) ? h : 0;
}
/* the display ID a ViewPort's mode bits stand for (graphics/modeid.h): the PAL or NTSC monitor and the mode keys */
u32 zb_mode_id(u32 modes)
{
    return (Z.pal ? 0x00021000u : 0x00011000u) | (modes & VP_KEYS);
}

/* GetVPModeID(vp a0) (-792, V36): the ViewPort's display ID; a V39 ColorMap (cm_Type 2) holds it in cm_VPModeID
 * (offset 36), which ZINE's screens set; else from vp_Modes. INVALID_ID for no ViewPort. */
u32 c_GetVPModeID(const u8 *vp)
{
    if (!vp || !c_TypeOfMem((u32)vp))
        return ~0u;
    const u8 *cm = *(const u8 *const *)(vp + 4);
    if (cm && c_TypeOfMem((u32)cm) && cm[1] == 2)
        return *(const u32 *)(cm + 36) == ~0u && cm_dinfo(cm) ? *cm_dinfo(cm) : *(const u32 *)(cm + 36);
    return zb_mode_id(*(const u16 *)(vp + 32));
}
/* 16.63: the mode bits a ViewPort is shown in: those of its ColorMap's NormalDisplayInfo (VTAG_NORMAL_DISP_SET, the RKRM's
 * way since V36; AmigaOS leaves vp_Modes at 0 then, measured on 3.1), else vp_Modes */
u16 zb_vp_modes(const u8 *vp)
{
    u16 m = *(const u16 *)(vp + 32);
    const u8 *cm = *(const u8 *const *)(vp + 4);
    const u32 *h = cm && c_TypeOfMem((u32)cm) && cm[1] == 2 ? cm_dinfo(cm) : 0;
    return h ? (u16)((m & ~VP_KEYS) | (*h & VP_KEYS)) : m;
}

/* ModeNotAvailable(id d0) (-798, V36): 0 for the native PAL and NTSC modes (any monitor ZINE shows); other monitors
 * (DblPAL, Multiscan, a graphics card's) DI_AVAIL_NOMONITOR (2); INVALID_ID DI_AVAIL_NOCHIPS (1) */
u32 c_ModeNotAvailable(u32 id)
{
    if (id == ~0u)
        return 1;
    u32 mon = id & 0xFFFF1000u;
    return mon == 0 || mon == 0x00011000u || mon == 0x00021000u ? 0 : 2;
}

/* graphics' extended nodes and the monitor (graphics/gfxnodes.h, view.h, monitor.h, NDK 3.2; 16.48): GfxNew(type d0)
 * (-660) a cleared node of type 1-4 (ViewExtra, ViewPortExtra, SpecialMonitor, MonitorSpec), GfxFree(node a0) (-666),
 * GfxAssociate(ptr a0, node a1) (-672), GfxLookUp(ptr a0) (-702) the node tied to a View or ViewPort: Intuition's View
 * has one, whose Monitor is the machine's own (demos keep its ms_BeamCon0 to put the register back), OpenMonitor(name
 * a1, id d0) (-714) that monitor or 0, CloseMonitor(monitor a0) (-720) 0. The values are AmigaOS's, measured. What a
 * program sets in a node of its own changes nothing on the screen. */
#define XLN_SIZE 160                    /* the largest: a MonitorSpec */
static u8 mon_spec[XLN_SIZE] __attribute__((aligned(4))), view_extra[36] __attribute__((aligned(4)));
static u32 *xlns;                       /* the nodes handed out, each behind two longs: the next, the pointer tied to it */
static void xln_set(u8 *n, u32 type)
{
    n[8] = 18;                          /* NT_GRAPHICS */
    n[14] = 2;                          /* SS_GRAPHICS */
    n[15] = (u8)type;
    *(u32 *)(n + 16) = (u32)Z.lib[1];
}
static u8 *monitor(void)
{
    u8 *m = mon_spec;
    if (!m[8]) {
        xln_set(m, 4);
        *(const char **)(m + 10) = Z.pal ? "pal.monitor" : "ntsc.monitor";
        *(u16 *)(m + 24) = Z.pal ? 2 : 1;       /* ms_Flags REQUEST_PAL, REQUEST_NTSC */
        *(u32 *)(m + 26) = *(u32 *)(m + 30) = 16;       /* ratioh, ratiov: 1 */
        *(u16 *)(m + 34) = Z.pal ? 312 : 262;   /* total_rows */
        *(u16 *)(m + 36) = 226;         /* total_colorclocks */
        *(u16 *)(m + 38) = 455;         /* DeniseMaxDisplayColumn */
        *(u16 *)(m + 40) = Z.pal ? 0x0020 : 0;  /* BeamCon0 */
        *(u16 *)(m + 42) = Z.pal ? 29 : 21;     /* min_row */
        *(u16 *)(m + 48) = 1;           /* ms_OpenCount */
        *(u16 *)(m + 82) = 93;          /* DeniseMinDisplayColumn */
    }
    return m;
}
u32 c_GfxNew(u32 type)
{
    u32 *b = type >= 1 && type <= 4 ? (u32 *)zx_AllocMem(8 + XLN_SIZE, 1 << 16) : 0;
    if (!b)
        return 0;
    b[0] = (u32)xlns;
    xlns = b;
    xln_set((u8 *)(b + 2), type);
    return (u32)(b + 2);
}
void c_GfxFree(u32 node)
{
    for (u32 **p = &xlns; *p; p = (u32 **)*p)
        if (node == (u32)(*p + 2)) {
            u32 *b = *p;
            *p = (u32 *)b[0];
            zx_FreeMem((u32)b, 8 + XLN_SIZE);
            return;
        }
}
void c_GfxAssociate(u32 ptr, u32 node)
{
    for (u32 *b = xlns; b; b = (u32 *)b[0])
        if (node == (u32)(b + 2))
            b[1] = b[2 + 24 / 4] = ptr; /* (ve_View, vpe_ViewPort) */
}
u32 c_GfxLookUp(u32 ptr)
{
    if (!ptr)
        return 0;
    for (u32 *b = xlns; b; b = (u32 *)b[0])
        if (b[1] == ptr)
            return (u32)(b + 2);
    if (ptr != IB_VIEWLORD(Z.lib[3]))
        return 0;
    xln_set(view_extra, 1);
    *(u32 *)(view_extra + 24) = ptr;
    *(u32 *)(view_extra + 28) = (u32)monitor();
    return (u32)view_extra;
}
u32 c_OpenMonitor(const char *name, u32 id)
{
    u8 *m = monitor();
    if (name) {
        const char *q = *(const char **)(m + 10);
        while (*q && *q == *name)
            q++, name++;
        if (*q || *name)
            return 0;
    } else if ((id & 0xFFFF1000u) && (id & 0xFFFF1000u) != (Z.pal ? 0x00021000u : 0x00011000u))
        return 0;
    ++*(u16 *)(m + 48);
    return (u32)m;
}
u32 c_CloseMonitor(u32 m)
{
    if (m == (u32)mon_spec && *(u16 *)(mon_spec + 48) > 1)
        --*(u16 *)(mon_spec + 48);
    return 0;
}

/* the display database (graphics/displayinfo.h, NDK 3.2; 16.17): FindDisplayInfo(id d0) (-726) a handle for a
 * native PAL or NTSC mode (0 for another, as ModeNotAvailable says), NextDisplayInfo(id d0) (-732) the native modes
 * of the machine's video standard in turn (lores, hires, super-hires, each also laced; INVALID_ID at the end),
 * GetDisplayInfoData(handle a0, buf a1, size d0, tagID d1, id d2) (-756) the record as AmigaOS fills it for these
 * chips: DTAG_DISP (properties, ticks per pixel, the colours' bits), DTAG_DIMS (depth, sizes, the nominal
 * rectangle), DTAG_MNTR (rows and colour clocks of a frame: 312/313 x 227 PAL, 262/263 x 227 NTSC), DTAG_NAME ("PAL:
 * LowRes" ...). The bytes given (at most size), 0 for another tag. Elude's 14bit sound driver asks DTAG_MNTR of the
 * front screen's mode. */
u32 c_FindDisplayInfo(u32 id)
{
    if (c_ModeNotAvailable(id))
        return 0;
    for (u32 i = 0; i < 16 && i < dnext; i++)   /* (one handle a mode, as AmigaOS: a ColorMap may keep it) */
        if (dhandle[i] == id)
            return (u32)&dhandle[i];
    dhandle[dnext & 15] = id;
    return (u32)&dhandle[dnext++ & 15];
}

u32 c_NextDisplayInfo(u32 last)
{
    static const u16 keys[] = { 0x0000, 0x0004, 0x8000, 0x8004, 0x8020, 0x8024 };
    u32 mon = Z.pal ? 0x00021000u : 0x00011000u;
    u32 i = 0;
    if (last != ~0u)
        while (i < 6 && (mon | keys[i]) != last)
            i++;
    i = last == ~0u ? 0 : i + 1;
    return i < 6 ? mon | keys[i] : ~0u;
}

u32 c_GetDisplayInfoData(const u32 *h, u8 *buf, u32 size, u32 tag, u32 id)
{
    if (h && c_TypeOfMem((u32)h))
        id = *h;
    if (!buf || !c_TypeOfMem((u32)buf) || !size || c_ModeNotAvailable(id))
        return 0;
    u8 d[96];
    zmemset(d, 0, sizeof d);
    u32 len;
    int pal = (id & 0xFFFF1000u) == 0x00021000u || ((id & 0xFFFF1000u) == 0 && Z.pal);
    int lace = (id & 4) != 0, hi = (id & 0x8000) != 0, shi = (id & 0x8020) == 0x8020;
    u16 w = (u16)(shi ? 1280 : hi ? 640 : 320), h2 = (u16)((pal ? 256 : 200) << lace);
    switch (tag) {
    case 0x80000000u:                   /* DTAG_DISP: dis_SIZEOF 56 */
        len = 56;
        *(u32 *)(d + 18) = (u32)(lace | (id & 0x0800 ? 8 : 0) | (id & 0x0080 ? 0x1000 : 0) | (id & 0x0400 ? 2 : 0) |
                                 (pal ? 0x20 : 0) | 0x40 | 0x200 | 0x800 | (Z.aga ? 0x00010000u | 0x2000 : 0) |
                                 (Z.ecs ? 0x10 : 0) | 0x00100000u | (id & 0x0880 ? 0 : 0x100));
        *(u16 *)(d + 22) = (u16)(shi ? 11 : hi ? 22 : 44);     /* dis_Resolution: ticks per pixel x, y */
        *(u16 *)(d + 24) = (u16)(lace ? 22 : 44);
        *(u16 *)(d + 26) = (u16)(shi ? 35 : hi ? 70 : 140);    /* dis_PixelSpeed, ns */
        *(u16 *)(d + 28) = 8;           /* dis_NumStdSprites */
        *(u16 *)(d + 30) = Z.aga ? 0xFFFF : 4096;                /* dis_PaletteRange */
        *(u16 *)(d + 32) = 44, *(u16 *)(d + 34) = 44;           /* dis_SpriteResolution */
        d[40] = d[41] = d[42] = (u8)(Z.aga ? 8 : 4);            /* RedBits, GreenBits, BlueBits */
        break;
    case 0x80001000u:                   /* DTAG_DIMS: dim_SIZEOF 88 */
        len = 88;
        *(u16 *)(d + 16) = (u16)(Z.aga ? 8 : hi ? 4 : 6);       /* dim_MaxDepth */
        *(u16 *)(d + 18) = 16, *(u16 *)(d + 20) = 1;
        *(u16 *)(d + 22) = 16368, *(u16 *)(d + 24) = 16384;
        for (int r = 0; r < 5; r++) {   /* Nominal, MaxOScan, VideoOScan, TxtOScan, StdOScan: 0,0 - w-1,h-1 */
            *(s16 *)(d + 26 + 8 * r + 4) = (s16)(w - 1);
            *(s16 *)(d + 26 + 8 * r + 6) = (s16)(h2 - 1);
        }
        break;
    case 0x80002000u:                   /* DTAG_MNTR: mtr_SIZEOF 96 */
        len = 96;
        *(u16 *)(d + 20) = 129, *(u16 *)(d + 22) = (u16)(pal ? 44 : 44);    /* mtr_ViewPosition */
        *(u16 *)(d + 24) = 22, *(u16 *)(d + 26) = 22;           /* mtr_ViewResolution */
        *(u16 *)(d + 36) = (u16)(pal ? 312 : 262);              /* mtr_TotalRows */
        *(u16 *)(d + 38) = 227;         /* mtr_TotalColorClocks */
        *(u16 *)(d + 40) = (u16)(pal ? 29 : 21);                /* mtr_MinRow */
        *(u16 *)(d + 76) = 129, *(u16 *)(d + 78) = 44;          /* mtr_DefaultViewPosition */
        *(u32 *)(d + 80) = id;          /* mtr_PreferredModeID */
        break;
    case 0x80003000u: {                 /* DTAG_NAME: nif_SIZEOF 16 + 32 + 8 */
        len = 56;
        const char *a = pal ? "PAL:" : "NTSC:", *b = shi ? "SuperHighRes" : hi ? "HighRes" : "LowRes";
        u32 k = 16;
        while (*a)
            d[k++] = (u8)*a++;
        while (*b)
            d[k++] = (u8)*b++;
        if (lace)
            for (const char *c = " Laced"; *c; c++)
                d[k++] = (u8)*c;
        break;
    }
    default:
        return 0;
    }
    *(u32 *)d = tag;                    /* the QueryHeader: StructID, DisplayID, SkipID (TAG_SKIP), Length (8 bytes) */
    *(u32 *)(d + 4) = id;
    *(u32 *)(d + 8) = 3;
    *(u32 *)(d + 12) = (len - 16 + 7) / 8;
    u32 n = size < len ? size : len;
    if (!c_TypeOfMem((u32)buf + n - 1))
        return 0;
    zmemcpy(buf, d, n);
    return n;
}

/* BltClear(memBlock a1, bytecount d0, flags d1) (-300): bytes cleared; flags bit 1: d0 is rows << 16 | bytes a row.
 * Done by the processor after the blitter is idle (the autodoc's "wait" bit 0 is then always kept). Only the
 * program's own memory is cleared. */
void c_BltClear(u8 *mem, u32 count, u32 flags)
{
    u32 n = flags & 2 ? (count >> 16) * (count & 0xFFFF) : count;
    zb_waitblit();
    if (!mem || !n || !c_TypeOfMem((u32)mem) || !c_TypeOfMem((u32)mem + n - 1))
        return;
    zmemset(mem, 0, n);
}

/* ---- hardware sprites (16.13, 16.19; the RKRM Libraries' sprite chapter and the NDK 3.2's autodocs for what each
 * call does, graphics/sprite.h for the structures, the AHRM and the AGA documents for the data and SPRxPOS/SPRxCTL):
 * GetSprite(ss a0, num d0) (-408), FreeSprite(num d0) (-414), ChangeSprite(vp a0, ss a1, data a2) (-420),
 * MoveSprite(vp a0, ss a1, x d0, y d1) (-426), GetExtSpriteA(es a2, tags a1) (-930), AllocSpriteDataA(bm a2, tags a1)
 * (-1020), ChangeExtSpriteA(vp a0, old a1, new a2, tags a3) (-1026), FreeSpriteData(es a2) (-1032).
 * A SimpleSprite: posctldata 0, height 4, x 6, y 8, num 10; an ExtSprite adds es_wordwidth 12 and es_flags 14.
 * Hardware sprite 0 is the mouse pointer's, as intuition keeps it, until the program calls FreeSprite(0); the lowest free
 * number is handed out first (measured on 3.1 and 3.2, d57 29.12). A sprite's data is shown through zg_spr (the screen's Copper list
 * points the sprite there each frame, blibs.c zg_spr_show); 16-pixel sprites, and on AGA 32 and 64 (FMODE's sprite
 * bits, zg_sprfm: all sprites have the width of the widest one taken). ---- */
u32 zg_spr[8];                          /* each sprite's data, 0: the null sprite */
u16 zg_sprfm;                           /* FMODE's sprite width bits: 0, 0x4 (32), 0xC (64) */
static u8 sprites_taken, spr_ext;       /* taken; taken by GetExtSpriteA */
static u8 spr_sys = 1;                  /* 1: sprite 0 is the pointer's */
static u8 spr_ww[8];                    /* the data's width in words (1, 2, 4) */
static u8 *spr_ss[8];                   /* the ExtSprite shown (its partner moves with it) */
static u8 spr_att;                      /* bit n: sprite n+1 is n's attached partner */
static int ss_ok(const u8 *ss) { return ss && !((u32)ss & 1) && c_TypeOfMem((u32)ss) && c_TypeOfMem((u32)ss + 11); }
static s32 ss_num(const u8 *ss)        /* its sprite number when that is taken, else -1 */
{
    s32 n = ss_ok(ss) ? *(const s16 *)(ss + 10) : -1;
    return n >= 0 && n <= 7 && (sprites_taken & (1u << n)) ? n : -1;
}
static void spr_widths(void)            /* FMODE's sprite bits from the widest sprite taken */
{
    u16 fm = 0;
    for (int i = 0; i < 8; i++)
        if (sprites_taken & (1u << i))
            fm = spr_ww[i] == 4 ? 0xC : spr_ww[i] == 2 && fm != 0xC ? 0x4 : fm;
    if (fm != zg_sprfm) {
        zg_sprfm = fm;
        zg_spr_mode();
    }
}
static void spr_set(s32 n, u32 data)
{
    zg_spr[n] = data && c_TypeOfMem(data) ? data : 0;
    zg_spr_show();
}
static s32 spr_take(s32 num, int pair, u32 ww)
{
    for (int i = 0; i < 8; i++)         /* one width for all (the autodoc: no mode change while others are in use) */
        if ((sprites_taken & (1u << i)) && spr_ww[i] != ww)
            return -1;
    if (num < -1 || num > 7 || (pair && num >= 0 && (num & 1)))
        return -1;
    for (int k = 0; k < (num >= 0 ? 1 : pair ? 4 : 8); k++) {
        s32 i = num >= 0 ? num : pair ? 2 * k : k;
        u32 m = (pair ? 3u : 1u) << i;
        if (!((sprites_taken | spr_sys) & m)) {
            sprites_taken |= (u8)m;
            for (s32 j = i; j <= i + pair; j++)
                spr_ww[j] = (u8)ww, spr_ss[j] = 0;
            return i;
        }
    }
    return -1;
}
u32 zg_spr0(u32 data)                   /* the pointer's image (tintui.library): while the sprite is not the program's */
{
    if (!spr_sys || (sprites_taken & 1))
        return 0;
    spr_set(0, data);
    return 1;
}
s32 c_GetSprite(u8 *ss, s16 num)
{
    s32 i = spr_take(num, 0, 1);
    if (ss_ok(ss))
        *(s16 *)(ss + 10) = (s16)i;
    if (i >= 0)
        spr_widths();
    return i;
}
void c_FreeSprite(s16 num)
{
    if (!num) {
        spr_sys = 0;
        spr_set(0, 0);                  /* (the pointer's image, when a question shows it: 16.73) */
    }
    if (num < 0 || num > 7 || !(sprites_taken & (1u << num)))
        return;
    sprites_taken &= (u8)~(1u << num);
    spr_ext &= (u8)~(1u << num);
    spr_att &= (u8)~(1u << num);
    if (num)
        spr_att &= (u8)~(1u << (num - 1));
    spr_ss[num] = 0;
    spr_set(num, 0);
    spr_widths();
}
/* the position words (the AHRM's SPRxPOS and SPRxCTL: SV7-0 SH8-1; EV7-0, ATT, SV8, EV8, SH0) from x and y in the
 * ViewPort's resolution (vp 0: the View's), the display window's corner $2C/$81 (a SimpleSprite one pixel to the
 * left, as the autodoc's BUGS section says AmigaOS puts it); the ATTACHED bit kept */
static void spr_pos(const u8 *vp, u8 *ss, s32 x, s32 y, int ext, u32 ww, int att)
{
    u16 *d = *(u16 **)ss;
    if (!d || ((u32)d & 1) || !c_TypeOfMem((u32)d) || !c_TypeOfMem((u32)d + 2 * ww + 1))
        return;
    if (vp && c_TypeOfMem((u32)vp)) {
        u16 modes = zb_vp_modes(vp);
        x += *(const s16 *)(vp + 28), y += *(const s16 *)(vp + 30);    /* its place: in its own pixels too (16.66) */
        x = modes & 0x0020 ? x >> 2 : modes & 0x8000 ? x >> 1 : x;     /* superhires, hires */
        if (modes & 0x0004)
            y >>= 1;                    /* interlaced */
        else if (Z.aga && (modes & 0x8008) == 0x0008)
            y *= 2;                     /* every row twice (16.68) */
    }
    s32 v0 = 0x2C + y, h = 0x80 + ext + x, v1 = v0 + *(const u16 *)(ss + 4);
    if (v0 < 0) v0 = 0;
    if (v1 < v0) v1 = v0;
    if (v0 > 511) v0 = 511;             /* (9 bits: an end that wrapped came early in the frame, and the chip then read the
                                         * picture's words as a position: Dreamscape's sprites below the screen, 16.63) */
    if (v1 > 511) v1 = 511;
    if (h < 0) h = 0;
    d[0] = (u16)((v0 & 0xFF) << 8 | (h >> 1 & 0xFF));
    d[ww] = (u16)((v1 & 0xFF) << 8 | ((d[ww] & 0x80) | (att ? 0x80 : 0)) | (v0 >> 8 & 1) << 2 | (v1 >> 8 & 1) << 1 |
                  (h & 1));
}
void c_MoveSprite(const u8 *vp, u8 *ss, s16 x, s16 y)
{
    if (!ss_ok(ss))
        return;
    *(s16 *)(ss + 6) = (s16)x;
    *(s16 *)(ss + 8) = (s16)y;
    s32 n = ss_num(ss);
    int ext = n >= 0 && (spr_ext & (1u << n));
    u32 ww = n >= 0 ? spr_ww[n] : 1;
    spr_pos(vp, ss, x, y, ext, ww, 0);
    u8 *p = n >= 0 && n < 7 && (spr_att & (1u << n)) ? spr_ss[n + 1] : 0;
    if (ss_ok(p)) {                     /* the attached partner at the same place */
        *(s16 *)(p + 6) = (s16)x;
        *(s16 *)(p + 8) = (s16)y;
        spr_pos(vp, p, x, y, ext, ww, 1);
    }
}
void c_ChangeSprite(const u8 *vp, u8 *ss, u32 data)
{
    s32 n = ss_num(ss);
    if (n < 0)
        return;
    *(u32 *)ss = data;
    spr_set(n, data);
    c_MoveSprite(vp, ss, *(s16 *)(ss + 6), *(s16 *)(ss + 8));
}
#define ZSPR 0x5A535052u                /* "ZSPR": an ExtSprite of AllocSpriteDataA's (its data's block, size after) */
#define ES_SIZE 28
static int es_mine(const u8 *es)
{
    return ss_ok(es) && c_TypeOfMem((u32)es + ES_SIZE - 1) && *(const u32 *)(es + 24) == ZSPR;
}
s32 c_GetExtSpriteA(u8 *es, u32 *tags)
{
    s32 num = -1;
    u8 *two = 0;
    u32 *t = tags, *ti;
    for (u32 k = 0; k < 64 && t && (ti = (u32 *)c_NextTagItem(&t)); k++) {
        if (!c_TypeOfMem((u32)ti))
            break;
        if (ti[0] == 0x82000020)        /* GSTAG_SPRITE_NUM */
            num = (s32)ti[1];
        if (ti[0] == 0x82000022)        /* GSTAG_ATTACHED: the pair's second ExtSprite */
            two = (u8 *)ti[1];
    }
    if (!ss_ok(es) || !c_TypeOfMem((u32)es + 15) || (two && !ss_ok(two)))
        return -1;
    u32 ww = *(u16 *)(es + 12);
    ww = ww == 2 || ww == 4 ? ww : 1;
    s32 i = spr_take(num, two != 0, ww);
    *(s16 *)(es + 10) = (s16)i;
    if (i < 0)
        return -1;
    spr_ext |= (u8)((two ? 3u : 1u) << i);
    spr_ss[i] = es;
    spr_set(i, *(u32 *)es);
    if (two) {
        *(s16 *)(two + 10) = (s16)(i + 1);
        spr_ss[i + 1] = two;
        spr_att |= (u8)(1u << i);
        u16 *d = *(u16 **)two;
        if (d && !((u32)d & 1) && c_TypeOfMem((u32)d + 2 * ww + 1))
            d[ww] |= 0x80;              /* the odd one's ATTACHED bit */
        spr_set(i + 1, (u32)d);
    }
    spr_widths();
    return i;
}
u32 c_ChangeExtSpriteA(const u8 *vp, u8 *old, u8 *es, u32 *tags)
{
    (void)tags;
    s32 n = ss_num(old);
    if (n < 0 || !ss_ok(es))
        return 0;
    *(s16 *)(es + 10) = (s16)n;
    *(s16 *)(es + 6) = *(s16 *)(old + 6);
    *(s16 *)(es + 8) = *(s16 *)(old + 8);
    spr_ss[n] = es;
    spr_set(n, *(u32 *)es);
    c_MoveSprite(vp, es, *(s16 *)(es + 6), *(s16 *)(es + 8));
    return 1;
}
/* AllocSpriteDataA: SPRITEA_Width (16; 32 and 64 on AGA only, else 0), _XReplication and _YReplication (0 1:1, 1 and 2
 * each pixel 2 or 4 times, -1 and -2 every 2nd or 4th), _OutputHeight (the BitMap's rows), _Attached (planes 2 and 3),
 * _OldDataFormat (the "BitMap" is a simple sprite's rows of two words); the data in chip RAM, aligned to its fetch:
 * the two control words' fetches, a row's plane A then plane B words, two empty fetches at the end */
static u32 bm_pix(const u8 *bm, u32 p, s32 x, s32 y)
{
    if (p >= bm[ZO_BitMap_Depth] || p >= 8 || x < 0 || y < 0 || (u32)y >= *(const u16 *)(bm + ZO_BitMap_Rows) ||
        (u32)x >= 8 * zbm_row(bm))
        return 0;
    const u8 *pl = *(const u8 *const *)(bm + ZO_BitMap_Planes + 4 * p);
    u32 a = (u32)pl + (u32)y * *(const u16 *)(bm + ZO_BitMap_BytesPerRow) + ((u32)x >> 3);
    return pl && c_TypeOfMem(a) ? *(const u8 *)a >> (7 - (x & 7)) & 1 : 0;
}
u32 c_AllocSpriteDataA(const u8 *bm, u32 *tags)
{
    u32 w = 16, h = ~0u, att = 0, old = 0;
    s32 xr = 0, yr = 0;
    u32 *t = tags, *ti;
    for (u32 k = 0; k < 64 && t && (ti = (u32 *)c_NextTagItem(&t)); k++) {
        if (!c_TypeOfMem((u32)ti))
            break;
        switch (ti[0]) {
        case 0x81000000: w = ti[1]; break;
        case 0x81000002: xr = (s32)ti[1]; break;
        case 0x81000004: yr = (s32)ti[1]; break;
        case 0x81000006: h = ti[1]; break;
        case 0x81000008: att = ti[1] != 0; break;
        case 0x8100000A: old = ti[1] != 0; break;
        }
    }
    if (!bm || !c_TypeOfMem((u32)bm) || (old && h == ~0u))
        return 0;
    if (h == ~0u)
        h = *(const u16 *)(bm + ZO_BitMap_Rows);
    u32 ww = w <= 16 ? 1 : w <= 32 ? 2 : w <= 64 ? 4 : 0;
    if (!w || !ww || (ww > 1 && !Z.aga) || h > 1024 || xr < -2 || xr > 2 || yr < -2 || yr > 2)
        return 0;
    u32 size = 4 * ww * (h + 2) + 8;
    u8 *es = (u8 *)zx_AllocMem(ES_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    u32 raw = es ? zx_AllocMem(size, MEMF_CHIP | MEMF_CLEAR) : 0;
    if (!raw) {
        if (es)
            zx_FreeMem((u32)es, ES_SIZE);
        return 0;
    }
    u16 *d = (u16 *)((raw + 7) & ~7u);
    *(u16 **)es = d;
    *(u16 *)(es + 4) = (u16)h;
    *(s16 *)(es + 10) = -1;
    *(u16 *)(es + 12) = (u16)ww;
    *(u32 *)(es + 16) = raw;
    *(u32 *)(es + 20) = size;
    *(u32 *)(es + 24) = ZSPR;
    if (att)
        d[ww] = 0x80;                   /* the second of a pair: its ATTACHED bit (as V40 sets it) */
    u16 *row = d + 2 * ww;
    for (u32 r = 0; r < h; r++, row += 2 * ww) {
        s32 sy = yr >= 0 ? (s32)(r >> yr) : (s32)(r << -yr);
        if (old) {                      /* a simple sprite's rows: two words each, 16 pixels */
            const u16 *o = (const u16 *)bm + 2 * (u32)sy;
            if (!c_TypeOfMem((u32)o + 3))
                break;
            row[0] = o[0], row[ww] = o[1];
            continue;
        }
        for (u32 x = 0; x < w; x++) {
            s32 sx = xr >= 0 ? (s32)(x >> xr) : (s32)(x << -xr);
            u16 bit = (u16)(0x8000u >> (x & 15));
            if (bm_pix(bm, 2 * att, sx, sy))
                row[x >> 4] |= bit;
            if (bm_pix(bm, 2 * att + 1, sx, sy))
                row[ww + (x >> 4)] |= bit;
        }
    }
    return (u32)es;
}
void c_FreeSpriteData(u8 *es)
{
    if (!es_mine(es))
        return;
    s32 n = ss_num(es);
    if (n >= 0 && zg_spr[n] == *(u32 *)es)
        spr_set(n, 0);                  /* still shown: the null sprite instead */
    for (int i = 0; i < 8; i++)
        if (spr_ss[i] == es)
            spr_ss[i] = 0;
    *(u32 *)(es + 24) = 0;
    zx_FreeMem(*(u32 *)(es + 16), *(u32 *)(es + 20));
    zx_FreeMem((u32)es, ES_SIZE);
}

/* ---- intuition ---- */

/* QueryOverscan(displayID a0, rect a1, oScanType d0) (-474, V36): the overscan rectangles ZINE's display has, in the
 * mode's own pixels: OSCAN_TEXT (1) 320 x 256 (NTSC 200) lowres pixels at 0,0; OSCAN_STANDARD (2) 352 x 283 (NTSC
 * 241) from -16, -14 (NTSC -10); OSCAN_MAX (3) and OSCAN_VIDEO (4) 368 x 283 (241) from -24, -14 (-10). Hires twice
 * as wide, superhires four times, interlace twice as tall. ZINE's own choice of values (the user's Overscan
 * preferences decide them under AmigaOS); TRUE, or FALSE for INVALID_ID or an unknown type. */
u32 c_QueryOverscan(u32 id, s16 *r, s16 type)
{
    if (id == ~0u || !r || !c_TypeOfMem((u32)r) || type < 1 || type > 4)
        return 0;
    s32 w = 320, h = Z.pal ? 256 : 200, x = 0, y = 0;
    if (type == 2)
        w = 352, h = Z.pal ? 283 : 241, x = -16, y = Z.pal ? -14 : -10;
    else if (type > 2)
        w = 368, h = Z.pal ? 283 : 241, x = -24, y = Z.pal ? -14 : -10;
    s32 sx = (id & 0x8020) == 0x8020 ? 4 : id & 0x8000 ? 2 : 1, sy = id & 4 ? 2 : 1;
    r[0] = (s16)(x * sx), r[1] = (s16)(y * sy);
    r[2] = (s16)((x + w) * sx - 1), r[3] = (s16)((y + h) * sy - 1);
    return 1;
}

/* WBenchToFront (-342), WBenchToBack (-336): FALSE, there is no Workbench screen (as when it is closed) */
u32 c_WBenchTo(void) { return 0; }

/* ActivateWindow(win a0) (-450): the window gets the keys and the mouse (binput.c, 16.17) */
void c_ActivateWindow(u8 *w) { if (w) zi_activate(w); }

/* DisplayAlert(alertNumber d0, string a0, height d1) (-90): the alert's text in the program's output (each part: a
 * 16-bit x, an 8-bit y, the text, a continuation byte), answered as if the right mouse button was pressed: FALSE, as
 * a DEADEND_ALERT and a RECOVERY_ALERT that could not be shown both answer. tintui.library (16.73) shows both, and a
 * RECOVERY_ALERT is answered by the player then */
u32 c_DisplayAlert(u32 num, const u8 *s, u16 h)
{
    u32 r = zb_tui(TT_ALERT, (const u32[]){ num, (u32)s, h });
    if (r != TT_NO)
        return r;
    zb_say("ZINE: the program shows an alert:");
    for (int part = 0; s && c_TypeOfMem((u32)s) && part < 16; part++) {
        s += 3;
        zb_say_text(" ", (u32)s, "");
        u32 n = 0;
        while (s[n] && n < 200)
            n++;
        if (s[n])
            break;
        s += n + 1;
        if (!*s++)
            break;
    }
    zb_say(num & 0x80000000u ? " (a dead-end alert)\n" : " (answered with the right mouse button: FALSE)\n");
    return 0;
}

/* AllocRemember(rememberKey a0, size d0, flags d1) (-396), FreeRemember(rememberKey a0, reallyForget d0) (-408): the
 * memory and a Remember node (NextRemember 0, RememberSize 4, Memory 8) put first on the key's list; FreeRemember
 * frees every node, and the memory too when reallyForget */
u32 c_AllocRemember(u32 *key, u32 size, u32 flags)
{
    if (!key || !size)
        return 0;
    u32 *r = (u32 *)zx_AllocMem(12, MEMF_PUBLIC);
    if (!r)
        return 0;
    u32 m = zx_AllocMem(size, flags);
    if (!m) {
        zx_FreeMem((u32)r, 12);
        return 0;
    }
    r[0] = *key, r[1] = size, r[2] = m;
    *key = (u32)r;
    return m;
}
void c_FreeRemember(u32 *key, u16 forget)
{
    if (!key)
        return;
    for (u32 n = 0; *key && n < 100000; n++) {
        u32 *r = (u32 *)*key;
        *key = r[0];
        if (forget && r[2])
            zx_FreeMem(r[2], r[1]);
        zx_FreeMem((u32)r, 12);
    }
}

/* DrawBorder: bdraw.c (shared with the guest, D57 13.3) */

/* ---- dos ---- */

/* DateStamp(ds d1) (-192): the time now as AmigaDOS counts it (days since 1978-01-01, minutes, 1/50 s): Zenix's
 * clock at the hand-over (the volume says it) and the frames since */
u32 c_DateStamp(u32 *ds)
{
    if (!ds)
        return 0;
    u32 now = ((const struct zv_hdr *)Z.a.vol)->now, base = now > 252460800u ? now - 252460800u : 0;
    u32 t = zb_ticks50();
    u32 secs = base % 86400u + t / 50;
    ds[0] = base / 86400u + secs / 86400u;
    ds[1] = secs % 86400u / 60;
    ds[2] = secs % 60 * 50 + t % 50;
    return (u32)ds;
}

/* CompareDates(date1 d1, date2 d2) (-738): the AmigaDOS manual's order, not strcmp's: below 0 when date1 is the
 * later one, 0 when they are equal, above 0 when date2 is later */
s32 c_CompareDates(const u32 *a, const u32 *b)
{
    if (!a || !b)
        return 0;
    for (int i = 0; i < 3; i++)
        if (a[i] != b[i])
            return a[i] > b[i] ? -1 : 1;
    return 0;
}

/* ---- the DOS list (16.18): LockDosList(flags d1) (-654), AttemptLockDosList (-666), UnLockDosList (-660),
 * NextDosEntry(dlist d1, flags d2) (-690), FindDosEntry(dlist d1, name d2, flags d3) (-684). ZINE's has the program's
 * volume (DLT_VOLUME, its name as Info and Lock know it) and the RAM device with its volume "Ram Disk"; dol_Task is
 * ZINE's handler port (packets: 16.7). Lock answers the list's head, which is no entry (the manual: "a special
 * value"); the walk starts from it. DosList (dos/dosextens.h): dol_Next 0 (BPTR), dol_Type 4, dol_Task 8, dol_Lock
 * 12, dol_Name 40 (BSTR); 44 bytes, then the name here. ---- */
#define DL_N dl_n                       /* the head and three entries; for a set of disks (d138) also each other disk's volume
                                         * and every disk's DFk */
#define DL_MAX (4 + 2 * ZV_MAXDISK)
static int dl_n;
#define DL_SIZE 80
static u8 *dl;                          /* DL_N records of DL_SIZE, made at the first lock */
static int dl_make(void)
{
    if (dl)
        return 1;
    const struct zv_hdr *h = (const struct zv_hdr *)Z.a.vol;
    s8 type[DL_MAX] = { -1, 2, 0, 2 };  /* the head (DLT_PRIVATE), volume, device, volume */
    const char *name[DL_MAX] = { "", h->volname, "RAM", "Ram Disk" };
    char df[ZV_MAXDISK][5];
    dl_n = 4;
    for (u32 k = 1; k < h->ndisk; k++)
        type[dl_n] = 2, name[dl_n++] = zv_ent(h, h->root[k])->name;
    for (u32 k = 0; k < h->ndisk; k++) {
        char *p = df[k];
        *p++ = 'D', *p++ = 'F';
        if (k > 9)
            *p++ = (char)('0' + k / 10);
        *p++ = (char)('0' + k % 10), *p = 0;
        name[dl_n++] = df[k];           /* (type 0: a device) */
    }
    dl = (u8 *)zx_AllocMem((u32)DL_N * DL_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (!dl)
        return 0;
    for (int i = 0; i < DL_N; i++) {
        u8 *e = dl + i * DL_SIZE;
        *(u32 *)e = i + 1 < DL_N ? (u32)(e + DL_SIZE) >> 2 : 0;
        *(s32 *)(e + 4) = type[i];
        *(u32 *)(e + 8) = i ? Z.hport : 0;
        u8 *b = e + 44;                 /* the BSTR, longword aligned */
        u32 n = 0;
        while (name[i][n] && n < DL_SIZE - 46)
            b[1 + n] = (u8)name[i][n], n++;
        b[0] = (u8)n;
        *(u32 *)(e + 40) = (u32)b >> 2;
    }
    return 1;
}
u32 zb_volnode(u32 k) { return dl_make() ? (u32)(dl + (k ? 3 + (int)k : 1) * DL_SIZE) >> 2 : 0; }
u32 c_LockDosList(u32 flags) { (void)flags; return dl_make() ? (u32)dl : 0; }
void c_UnLockDosList(u32 flags) { (void)flags; }

static int dl_wanted(const u8 *e, u32 flags)
{
    s32 t = *(const s32 *)(e + 4);
    return (t == 0 && (flags & 4)) || (t == 2 && (flags & 8)) || (t >= 1 && t != 2 && (flags & 16));
}
static int dl_mine(u32 d) { return dl && d >= (u32)dl && d < (u32)dl + (u32)DL_N * DL_SIZE && !((d - (u32)dl) % DL_SIZE); }

u32 c_NextDosEntry(u32 d, u32 flags)
{
    if (!dl_mine(d))
        return 0;
    for (u32 n = *(const u32 *)d << 2; n; n = *(const u32 *)n << 2)
        if (dl_wanted((const u8 *)n, flags))
            return n;
    return 0;
}

u32 c_FindDosEntry(u32 d, const char *name, u32 flags)
{
    if (!dl_mine(d) || !name)
        return 0;
    for (u32 n = d; n; n = *(const u32 *)n << 2) {
        const u8 *b = (const u8 *)(*(const u32 *)(n + 40) << 2);
        if (n == (u32)dl || !dl_wanted((const u8 *)n, flags))
            continue;
        u32 k = 0;
        while (k < b[0] && name[k] && ((name[k] ^ b[1 + k]) & 0xDF) == 0 && ((name[k] | 0x20) >= 'a' ||
               name[k] == b[1 + k]))
            k++;
        if (k == b[0] && (!name[k] || name[k] == ':'))
            return n;
    }
    return 0;
}

/* GetDeviceProc(name d1, devproc d2) (-642), FreeDeviceProc(devproc d1) (-648), DeviceProc(name d1) (-174) (16.18):
 * every name's handler is ZINE's (its handler port, 16.7; a volume ZINE does not know is the program's folder,
 * 16.13): a DevProc (dvp_Port, dvp_Lock 0: the volume's root, dvp_Flags 0, dvp_DevNode the program's volume in the
 * DOS list); with the DevProc of an earlier call (an assign's next directory) 0 and IoErr ERROR_NO_MORE_ENTRIES */
#define ZDVP 0x5A445650u
u32 c_SetIoErr(u32 e);
u32 c_GetDeviceProc(const char *name, u32 old)
{
    const struct zv_hdr *h = (const struct zv_hdr *)Z.a.vol;
    u32 n = 0;
    while (h->ndisk && name && name[n] && name[n] != ':')
        n++;
    int k = n ? zv_named(h, name, n) : -1;
    if (old) {
        c_SetIoErr(232);
        return 0;
    }
    u32 *d = (u32 *)zx_AllocMem(20, MEMF_PUBLIC | MEMF_CLEAR);
    if (!d) {
        c_SetIoErr(103);                /* ERROR_NO_FREE_STORE */
        return 0;
    }
    d[0] = Z.hport;
    d[3] = zb_volnode(k > 0 ? (u32)k : 0) << 2;
    d[4] = ZDVP;
    return (u32)d;
}
void c_FreeDeviceProc(u32 *d)
{
    if (d && !((u32)d & 1) && c_TypeOfMem((u32)d) && d[4] == ZDVP) {
        d[4] = 0;
        zx_FreeMem((u32)d, 20);
    }
}
u32 c_DeviceProc(const char *name) { (void)name; c_SetIoErr(0); return Z.hport; }

/* FilePart(path d1) (-870): the part after the last ':' or '/'; PathPart(path d1) (-876): where that part starts (the
 * '/' before it dropped, a ':' kept); AddPart(dir d1, name d2, size d3) (-882): name joined to dir in place with a
 * '/' as needed (a name with a ':' replaces it; leading '/' go up one each), FALSE when it does not fit */
u32 c_FilePart(const char *p)
{
    const char *f = p;
    for (const char *c = p; c && *c; c++)
        if (*c == ':' || *c == '/')
            f = c + 1;
    return (u32)f;
}
u32 c_PathPart(const char *p)
{
    const char *f = (const char *)c_FilePart(p);
    if (f > p && f[-1] == '/')
        f--;
    return (u32)f;
}
u32 c_AddPart(char *dir, const char *name, u32 size)
{
    if (!dir || !name)
        return 0;
    u32 dl = 0, nl = 0;
    while (dir[dl])
        dl++;
    while (name[nl])
        nl++;
    for (u32 i = 0; i < nl; i++)
        if (name[i] == ':') {           /* an absolute name: it replaces dir */
            if (nl + 1 > size)
                return 0;
            zmemcpy(dir, name, nl + 1);
            return (u32)-1;
        }
    while (*name == '/') {              /* each leading '/': the dir's last part goes */
        name++, nl--;
        u32 k = dl;
        while (k && dir[k - 1] != '/' && dir[k - 1] != ':')
            k--;
        if (k && dir[k - 1] == '/' && k == dl)
            k--;                        /* "a/b/" counts as "a/b" */
        dl = k && dir[k - 1] == '/' ? k - 1 : k;
    }
    int sep = dl && dir[dl - 1] != ':' && dir[dl - 1] != '/' && nl;
    if (dl + (u32)sep + nl + 1 > size)
        return 0;
    if (sep)
        dir[dl++] = '/';
    zmemcpy(dir + dl, name, nl);
    dir[dl + nl] = 0;
    return (u32)-1;
}

/* Fault and PrintFault: bargs.c (shared with the guest, D57 13.3) */

/* WaitBOVP(vp a0) (-402): until the beam is below the ViewPort (its DHeight lines from the display's top, ZINE's
 * screens start at line $2C), at most a frame */
void c_WaitBOVP(const u8 *vp)
{
    u32 end = 0x2C + (vp && c_TypeOfMem((u32)vp) ? *(const u16 *)(vp + 26) : 256);
    for (u32 it = 0; it < 4000000u; it++) {
        u32 l = ((u32)(VPOSR & 1) << 8) | (VHPOSR >> 8);
        if (l >= end || l < 0x10)
            return;
    }
}

/* QBlit(node a1) (-276), QBSBlit(node a1) (-294) (16.50; hardware/blit.h: the next node 0, the function 4, a flag byte
 * 8 with CLEANUP $40, the beam line 12, the cleanup function 14): the function is called with the node in a1 and the
 * chips in a0 when the blitter is free, again after each blit it starts until it answers 0, then the cleanup function.
 * AmigaOS does so from the blitter's interrupt, beside the program; here it is done before the call returns, or, while
 * somebody owns the blitter, when DisownBlitter gives it back. QBSBlit first waits for the beam to pass the line, at most
 * a frame. A node queued meanwhile (by such a function, or an interrupt) comes after */
static u8 *qb_first, *qb_last;
static u8 qb_on;
void zb_qblit_run(void)
{
    for (;;) {
        u16 s = zt_dis();
        u8 *n = qb_on || Z.blitter ? 0 : qb_first;
        if (n) {
            qb_first = *(u8 **)n;
            qb_on = 1;
        }
        zt_en(s);
        if (!n)
            return;
        u32 flag = n[8], clean = *(u32 *)(n + 14);
        do
            zb_waitblit();
        while (zb_call(*(u32 *)(n + 4), (u32)n, 0));
        zb_waitblit();
        if ((flag & 0x40) && clean)
            zb_call(clean, (u32)n, 0);
        qb_on = 0;
    }
}
void c_QBlit(u8 *n)
{
    u16 s = zt_dis();
    *(u32 *)n = 0;
    if (qb_first)
        *(u8 **)qb_last = n;
    else
        qb_first = n;
    qb_last = n;
    zt_en(s);
    zb_qblit_run();
}
void c_QBSBlit(u8 *n)
{
    s32 at = *(const s16 *)(n + 12), last = (s32)c_VBeamPos(), l = last;
    for (u32 it = 0; it < 400000u && l < at && l >= last; it++)
        last = l, l = (s32)c_VBeamPos();
    c_QBlit(n);
}

/* intuition CurrentTime(seconds a0, micros a1) (-84), DoubleClick(s d0, m d1, s d2, m d3) (-102): half a second, the
 * Preferences' usual time */
void c_CurrentTime(u32 *s, u32 *m)
{
    u32 tv[2];
    c_GetSysTime(tv);
    *s = tv[0], *m = tv[1];
}
u32 c_DoubleClick(u32 s0, u32 m0, u32 s1, u32 m1)
{
    u32 d = s1 - s0;
    return d < 2 && d * 1000000u + m1 - m0 <= 500000u;
}
