/* SPDX-License-Identifier: GPL-2.0-only */
/* exec's library building (docs/d29-zine.md 16.8; D57 14.4: shared by the take-over blob and the guest runtime):
 * InitStruct, MakeFunctions, MakeLibrary, AddLibrary, RemLibrary, AddResource, InitResident and the RomTag search of a
 * loaded library. Moved unchanged out of blibload.c; what differs between the builds is the ExecBase, the call of a
 * library's code (RES_CALL) and the line said about a bad table. Written from the RKRM Includes and Autodocs
 * (InitResident, InitStruct, MakeLibrary, MakeFunctions) and the NDK 3.2's include files for numbers; never from
 * AmigaOS code. */
#ifdef ZINE_BLOB
#include "blob.h"
#define RES_EXEC ZEXEC
#define RES_CALL zb_libcall
#define RES_SAY(why) (zb_say("ZINE: "), zb_say(Z.blk->name), zb_say(why "\n"))
#else
#include "guest.h"
#define RES_EXEC ((u32)G.exec)
#define RES_CALL gx_libcall
#define RES_SAY(why) gx_say("%s%s", G.name, why)
#endif

#define LIBLIST ((struct zlist *)(RES_EXEC + ZO_ExecBase_LibList))
#define RESLIST ((struct zlist *)(RES_EXEC + ZO_ExecBase_ResourceList))
#define DEVLIST ((struct zlist *)(RES_EXEC + ZO_ExecBase_DeviceList))
#define LIBF_CHANGED 2
#define RTC_MATCHWORD 0x4AFC
#define RTF_AUTOINIT 0x80

/* ---- InitStruct (-78): clear size bytes, then the table's byte commands ddssnnnn: dd 00 the next destination, 01
 * the same, repeated, 10 a byte offset follows, 11 a 24-bit offset follows; ss 00 long, 01 word, 10 byte; nnnn the
 * count - 1. Commands are read from the next even byte, words and longs from the next even byte; 0 ends it ---- */
void c_InitStruct(const u8 *t, u8 *mem, u32 size)
{
    if (size)
        zmemset(mem, 0, size & ~1u);
    u8 *d = mem;
    for (u32 guard = 0; t && guard < 65536; guard++) {
        t = (const u8 *)(((u32)t + 1) & ~1u);
        u32 cmd = *t++;
        if (!cmd)
            return;
        u32 dd = cmd >> 6, ss = cmd >> 4 & 3, cnt = (cmd & 15) + 1;
        if (dd == 2)
            d = mem + *t++;
        else if (dd == 3)
            d = mem + ((u32)t[0] << 16 | (u32)t[1] << 8 | t[2]), t += 3;
        if (ss == 3) {
            RES_SAY(" gave InitStruct a table with a command of size 11 (an error): stopped there");
            return;
        }
        u32 w = ss == 0 ? 4 : ss == 1 ? 2 : 1;
        if (w > 1)
            t = (const u8 *)(((u32)t + 1) & ~1u);
        for (u32 i = 0; i < cnt; i++) {
            zmemcpy(d, t, w);           /* bytewise: d may be odd for a byte, the table's data even */
            d += w;
            if (dd != 1)
                t += w;
        }
        if (dd == 1)
            t += w;
    }
}

/* ---- MakeFunctions (-90): the jump table below target; funcs absolute longs, or (disp) words added to disp;
 * either ends at -1. The table's bytes */
u32 c_MakeFunctions(u8 *target, const u8 *funcs, u32 disp)
{
    u32 n = 0;
    for (;; n++) {
        u32 f;
        if (disp) {
            s16 v = *(const s16 *)(funcs + 2 * n);
            if (v == -1)
                break;
            f = disp + (u32)(s32)v;
        } else {
            f = *(const u32 *)(funcs + 4 * n);
            if (f == 0xFFFFFFFFu)
                break;
        }
        u8 *slot = target - 6 * (n + 1);
        *(u16 *)slot = 0x4EF9;          /* jmp abs.l */
        *(u32 *)(slot + 2) = f;
        if (n == 1023)                  /* far more than any library's; a table without its end stops here */
            break;
    }
    extern void zx_CacheClearU(void);
    zx_CacheClearU();                   /* code was written (the autodoc: the instruction cache is cleared) */
    return n * 6;
}

/* ---- MakeLibrary (-84): the vectors (first word -1: word displacements from vectors after it), the base data
 * (dsize bytes, the Library at its start) cleared and InitStruct'd, the base longword aligned (V36), then init called
 * with d0 the base, a0 segList, a6 ExecBase: its answer is the library (0: it failed and freed itself) ---- */
u32 c_MakeLibrary(const u8 *vec, const u8 *st, u32 init, u32 dsize, u32 seg)
{
    u32 n = 0, rel = *(const s16 *)vec == -1;
    const u8 *arr = rel ? vec + 2 : vec;
    while (n < 1024 && (rel ? *(const s16 *)(arr + 2 * n) != -1 : *(const u32 *)(arr + 4 * n) != 0xFFFFFFFFu))
        n++;
    u32 neg = (n * 6 + 3) & ~3u, pos = (dsize + 3) & ~3u;
    if (pos < ZO_Library_SIZEOF)
        pos = (ZO_Library_SIZEOF + 3) & ~3u;
    u32 mem = zx_AllocMem(neg + pos, MEMF_PUBLIC | MEMF_CLEAR);
    if (!mem)
        return 0;
    u8 *lib = (u8 *)mem + neg;
    c_MakeFunctions(lib, arr, rel ? (u32)vec : 0);
    struct zlib *l = (struct zlib *)lib;
    l->negsize = (u16)neg;
    l->possize = (u16)dsize;
    if (st)
        c_InitStruct(st, lib, 0);
    if (init)
        return RES_CALL(init, RES_EXEC, (u32)lib, seg, 0, 0);
    return (u32)lib;
}

void c_AddLibrary(struct zlib *l)
{
    l->node.type = NT_LIBRARY;
    l->flags |= LIBF_CHANGED;
    c_Enqueue(LIBLIST, &l->node);
}

/* RemLibrary (-402): the library's own Expunge, whose answer (its segment list, or 0) is the answer */
u32 c_RemLibrary(u32 lib)
{
    return lib ? RES_CALL(lib - 18, lib, 0, 0, 0, 0) : 0;
}

void c_SumLibrary(u32 lib) { (void)lib; }   /* ZINE does not check libraries' sums */

void c_AddResource(struct znode *r) { if (r) c_Enqueue(RESLIST, r); }

/* FindResident (-96): ZINE has no resident modules (ResModules is empty) */
u32 c_FindResident(const char *name) { (void)name; return 0; }

/* InitResident (-102): a RomTag checked (its match word and the pointer to itself); auto-init: MakeLibrary from the
 * four longwords rt_Init points to (the base's size, the vectors, the InitStruct table, the init code); the base's
 * type, name, version and id string come from the RomTag where the table gives none (AmigaOS 3.2's own classes rely
 * on it: their version was 0, too old for every program); and a library added to the library list, a resource to the resources; else rt_Init called with d0 0, a0 the segment
 * list, a6 ExecBase. The answer: what was made (0: nothing) */
u32 c_InitResident(const u8 *rt, u32 seg)
{
    if (!rt || *(const u16 *)rt != RTC_MATCHWORD || *(const u32 *)(rt + 2) != (u32)rt)
        return 0;
    u32 init = *(const u32 *)(rt + 22);
    if (!(rt[10] & RTF_AUTOINIT))
        return init ? RES_CALL(init, RES_EXEC, 0, seg, seg, 0) : 0;
    const u32 *ai = (const u32 *)init;
    if (!ai)
        return 0;
    u32 lib = c_MakeLibrary((const u8 *)ai[1], (const u8 *)ai[2], 0, ai[0], seg);
    if (lib) {
        u8 *b = (u8 *)lib;              /* what the table left empty comes from the RomTag, before the init code runs */
        if (!b[8])
            b[8] = rt[12];                                      /* ln_Type */
        if (!*(u32 *)(b + 10))
            *(u32 *)(b + 10) = *(const u32 *)(rt + 14);         /* ln_Name */
        if (!*(u16 *)(b + 20))
            *(u16 *)(b + 20) = rt[11];                          /* lib_Version */
        if (!*(u32 *)(b + 24))
            *(u32 *)(b + 24) = *(const u32 *)(rt + 18);         /* lib_IdString */
        if (ai[3])
            lib = RES_CALL(ai[3], RES_EXEC, lib, seg, 0, 0);
    }
    if (lib) {
        if (rt[12] == NT_LIBRARY)
            c_AddLibrary((struct zlib *)lib);
        else if (rt[12] == NT_RESOURCE)
            c_AddResource((struct znode *)lib);
        else if (rt[12] == NT_DEVICE && !c_FindName(DEVLIST, (const char *)((struct znode *)lib)->name))
            c_Enqueue(DEVLIST, (struct znode *)lib);    /* (console.device's file: its name is the runtime's own there) */
    }
    return lib;
}

/* a library's or device's file initialised, as ramlib does it: an init code of Kickstart 1.3's days answers any number
 * (diskfont.library 33.16: 1), so what it put on the list is found there by the RomTag's name, the last of that name
 * when ours has the same one. 0: nothing was made */
u32 zr_init_file(const u8 *rt, u32 seg)
{
    u32 r = c_InitResident(rt, seg);
    if (!r || rt[12] != NT_LIBRARY)
        return r;
    u32 f = 0;
    for (struct znode *n = LIBLIST->head; n->succ; n = n->succ)
        if ((u32)n == r)
            return r;
    for (struct zlist *l = LIBLIST;;) {
        u32 g = c_FindName(l, (const char *)*(const u32 *)(rt + 14));
        if (!g)
            break;
        f = g, l = (struct zlist *)g;   /* (FindName goes on behind a node given as the list) */
    }
    return f ? f : r & 1 ? 0 : r;       /* (an even answer: a library made and not added) */
}

/* the first RomTag in the segment list: a match word whose next longword points to it (the autodoc: the first code
 * hunk holds it; every hunk is searched) */
const u8 *zr_romtag(u32 seg)
{
    for (u32 n = 0; seg && n < 1024; n++) {
        u32 a = (seg << 2) - 4, size = *(const u32 *)a;
        const u8 *p = (const u8 *)(a + 8);
        for (u32 o = 0; size >= 8 && o + 26 <= size - 8; o += 2)
            if (*(const u16 *)(p + o) == RTC_MATCHWORD && *(const u32 *)(p + o + 2) == (u32)(p + o))
                return p + o;
        seg = *(const u32 *)(a + 4);
    }
    return 0;
}

