/* SPDX-License-Identifier: GPL-2.0-only */
/* ZINE's blob: the small AmigaOS's libraries (DESIGN D29 section 5; the first set of build step 3): ExecBase and the
 * other bases with their jump tables, the memory lists, the process and its CLI, and the functions beyond memory
 * (blob.c). Every vector not listed here is "jsr zx_unsup": the program stops cleanly and `zine` names the call. */
#include "blob.h"
#include "zvol.h"
#include "hunk.h"
#include "zpath.h"

/* ---- lists (exec/lists.h) ---- */
static u32 cia_base[2];                 /* ZINE's ciaa.resource and ciab.resource (below) */
static u32 timer_base;                  /* ZINE's timer.device (below) */
static int timer_step(void);

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}


/* ---- the running task's signals (FindTask, SetTaskPri, Signal, SetSignal, Wait: btask.c, d29 16.16) ---- */
#define TASK(o, t) (*(volatile t *)(EB(ZO_ExecBase_ThisTask, u32) + ZO_Task_##o))

u32 c_AllocSignal(u32 n)
{
    s32 want = (s8)n;
    u32 alloc = TASK(tc_SigAlloc, u32);
    for (s32 i = want < 0 ? 31 : want; i >= (want < 0 ? 16 : want); i--)
        if (!(alloc & (1u << i))) {
            TASK(tc_SigAlloc, u32) = alloc | 1u << i;
            TASK(tc_SigRecvd, u32) &= ~(1u << i);
            return (u32)i;
        }
    return (u32)-1;
}

void c_FreeSignal(s8 n)
{
    if (n >= 0 && n < 32)
        TASK(tc_SigAlloc, u32) &= ~(1u << n);
}

/* ---- interrupts (8.3) ---- */
extern void zx_chain(void);
#define IV(n) ((struct ziv *)(ZEXEC + ZO_ExecBase_IntVects + 12 * (n)))

/* The end of exec's own Disable/Enable pair in the three calls below: the master switch on unless the program is inside a
 * Disable, also when it had cleared it in INTENA itself (measured on AmigaOS 3.1; Jesus by RAMSES lives on it; 16.64) */
static void enable_end(void)
{
    if (EB(ZO_ExecBase_IDNestCnt, s8) < 0)
        INTENA = 0xC000;
}

u32 c_SetIntVector(u32 n, struct zint *is)
{
    if (n > 15)
        return 0;
    INTENA = 0x4000;
    struct ziv *iv = IV(n);
    u32 old = (u32)iv->node;
    iv->node = (struct znode *)is;
    iv->code = is ? is->code : 0;
    iv->data = is ? is->data : 0;
    enable_end();
    return old;
}

static struct zlist chains[16];
/* The autodocs: a chain's first server switches its interrupt on, the last one gone switches it off (MiniDemo's copper
 * server, d138 9). ZINE's own chains (the CIAs', the vertical blank) and the NMI's, which has no bit of its own, stay. */
void c_AddIntServer(u32 n, struct zint *is)
{
    if (n < 16 && chains[n].tailpred) {
        INTENA = 0x4000;
        c_Enqueue(&chains[n], &is->node);
        if (n < 14)
            INTENA = (u16)(0x8000u | 1u << n);
        enable_end();
    }
}

/* taken off whichever chain it is on: AmigaOS unlinks the node before it looks at the number, and Telekommando leaves the
 * number unset (16.35); a node on no chain is left alone */
void c_RemIntServer(u32 n, struct zint *is)
{
    (void)n;
    INTENA = 0x4000;
    for (u32 c = 0; c < 16; c++)
        for (struct znode *k = chains[c].tailpred ? chains[c].head : 0; k && k->succ; k = k->succ)
            if (k == &is->node) {
                c_Remove(k);
                if (c == 4 && !chains[c].head->succ)
                    INTENA = 0x0010;
                goto out;
            }
out:
    enable_end();
}

/* ---- the rest of exec ---- */
#define AN_BadOverlay 0x0700000Cu       /* exec/alerts.h (NDK 3.2): only the overlay supervisor raises it */
void c_Alert(u32 code)
{
    /* AN_BadOverlay as a dead end too: the supervisor that raises it retries the load it cannot do (the Guru Book's
     * sketch, 22.2.10.7), so going on would loop; LoadSeg has put why in the output */
    if ((code & AT_DeadEnd) || (code & ~AT_DeadEnd) == AN_BadOverlay) {
        Z.blk->addr = code;
        zb_stop(ZH_ALERT, 0);
    }
    static const char hx[] = "0123456789ABCDEF";
    char t[] = "ZINE: a recoverable alert 00000000\n";
    for (int i = 0; i < 8; i++)
        t[26 + i] = hx[(code >> (28 - 4 * i)) & 15];
    zb_out(t, sizeof t - 1);
}

static const char *const libname[4] = { "exec.library", "graphics.library", "dos.library", "intuition.library" };

static u32 slen(const char *s);
u32 c_OpenLibrary(const char *name, u32 version)
{
    for (int i = 0; i < 4; i++)
        if (name && streq(name, libname[i])) {
            struct zlib *l = (struct zlib *)Z.lib[i];
            if ((short)version > (short)l->version)     /* (the low words, signed: exec's rule, seen on 3.2) */
                return 0;
            l->opencnt++;
            return (u32)l;
        }
    /* utility and the math libraries, ZINE's own (16.12) */
    u32 x = name ? zb_more_open(name, version) : 0;
    if (x)
        return x;
    /* one a program added or ZINE loaded from LIBS: (blibload.c, 16.8); else named in the program's output and 0,
     * as AmigaOS answers when it has none */
    return name ? zb_lib_open(name, version) : 0;
}

/* exec's TaggedOpenLibrary (3.0, -810): a library by its OLTAG number: 1 graphics, 3 intuition, 4 dos (the NDK 3.2's
 * exec/execbase.h); the others ZINE has not (0) */
u32 c_TaggedOpenLibrary(u32 tag)
{
    static const u8 lib[] = { 0, 1, 0, 3, 2 };
    if (tag == 0 || tag >= sizeof lib || !lib[tag])
        return 0;
    struct zlib *l = (struct zlib *)Z.lib[lib[tag]];
    l->opencnt++;
    return (u32)l;
}

u32 c_OldOpenLibrary(const char *name) { return c_OpenLibrary(name, 0); }    /* any version */

void c_CloseLibrary(struct zlib *l)
{
    for (int i = 0; i < 4; i++)
        if (l && (u32)l == Z.lib[i]) {
            if (l->opencnt)
                l->opencnt--;
            return;
        }
    if (zb_more_close((u32)l))
        return;
    zb_lib_close((u32)l);               /* its own Close vector (blibload.c) */
}

static u32 slen(const char *s);
/* misc.resource and potgo.resource (the RKRM's Resources chapter): who has the serial and the parallel port's parts (units
 * 0-3; no one else is here), and POTGO's bits for the second and third mouse or joystick button */
static u32 misc_who[4], misc_base, potgo_base;
static u16 pot_taken = 0x0F00, pot_now;     /* (the mouse port's are the system's: measured on 3.1 and 3.2) */
u32 c_AllocMisc(u32 unit, const char *who)
{
    if (unit > 3)
        return 0;
    if (misc_who[unit])
        return misc_who[unit];
    misc_who[unit] = (u32)(who ? who : "?");
    return 0;
}
void c_FreeMisc(u32 unit) { if (unit < 4) misc_who[unit] = 0; }
u32 c_AllocPotBits(u32 bits)
{
    u16 b = (u16)(bits & ~(u32)pot_taken & 0xFF01);
    pot_taken |= b;
    return b;
}
void c_FreePotBits(u32 bits) { pot_taken &= (u16)~bits; }
void c_WritePotgo(u32 word, u32 mask)
{
    pot_now = (u16)((pot_now & ~mask) | (word & mask));
    CUSTOM(0x034) = pot_now;
}
u32 c_OpenResource(const char *name)
{
    static const char msg[] = "ZINE: no resource ";  /* named in the program's output (zine shows it) */
    if (name && streq(name, "ciaa.resource"))
        return cia_base[0];
    if (name && streq(name, "ciab.resource"))
        return cia_base[1];
    if (name && streq(name, "misc.resource"))
        return misc_base;
    if (name && streq(name, "potgo.resource"))
        return potgo_base;
    u32 r = name ? c_FindName((struct zlist *)(ZEXEC + ZO_ExecBase_ResourceList), name) : 0;
    if (r)
        return r;                       /* one a program added (AddResource) */
    if (name) {
        zb_out(msg, sizeof msg - 1);
        zb_out(name, slen(name));
        zb_out("\n", 1);
    }
    return 0;
}

/* no devices in the first version (5.5): the request's io_Error and the answer are IOERR_OPENFAIL */
static u32 slen(const char *s)
{
    u32 n = 0;
    while (s && s[n])
        n++;
    return n;
}

static int is_zi(const u8 *io)          /* keyboard.device or gameport.device (binput.c) */
{
    u32 d = *(const u32 *)(io + ZO_IORequest_io_Device);
    return d && (d == zb_kbd_base || d == zb_gp_base);
}

u32 c_OpenDevice(const char *name, u32 unit, u8 *io, u32 flags)
{
    (void)unit, (void)flags;
    static const char msg[] = "ZINE: no device ";     /* said once per name in the program's output (zine shows it) */
    if (name && timer_base && streq(name, "timer.device")) {
        if (io) {
            *(u32 *)(io + ZO_IORequest_io_Device) = timer_base;
            *(u32 *)(io + 24) = unit <= 4 ? unit : 0;   /* io_Unit: the unit's number (16.13: TimerBeginIO reads it) */
            io[31] = 0;                 /* io_Error */
        }
        return 0;
    }
    if (name && streq(name, "audio.device"))
        return zb_audio_open(io, unit, flags);  /* blibload.c: its channels allocated, nothing played (16.8) */
    if (name && streq(name, "console.device"))
        return zb_con_open(io, unit, flags);    /* blibload.c: its text into the output, no keys (16.14) */
    if (name && streq(name, "input.device"))
        return zb_inp_open(io);         /* blibload.c, binput.c: the handlers get the events (16.17) */
    if (name && streq(name, "keyboard.device"))
        return zi_open(io, zb_kbd_base, unit);  /* binput.c (16.17) */
    if (name && streq(name, "gameport.device"))
        return zi_open(io, zb_gp_base, unit);
    if (name && zb_td_base && streq(name, "trackdisk.device"))
        return zb_td_open(io, unit);    /* btrack.c: a set of disk images (d138 9.4) */
    if (name) {
        zb_out(msg, sizeof msg - 1);
        zb_out(name, slen(name));
        zb_out("\n", 1);
    }
    if (io) {
        *(u32 *)(io + ZO_IORequest_io_Device) = 0;
        io[ZO_IORequest_io_Error] = 0xFF;
    }
    return (u32)-1;
}

void c_CloseDevice(u8 *io)
{
    if (io && *(u32 *)(io + ZO_IORequest_io_Device) == zb_audio_base)
        zb_audio_close(io);
    else if (io && zb_con_base && *(u32 *)(io + ZO_IORequest_io_Device) == zb_con_base)
        zb_con_close(io);
    else if (io && is_zi(io))
        zi_close(io);
    else if (io && zb_td_base && *(u32 *)(io + ZO_IORequest_io_Device) == zb_td_base)
        zb_td_close(io);
}

u32 c_SetFunction(u8 *lib, s32 off, u32 fn)
{
    u8 *slot = lib + (s16)off;
    u32 old = *(u32 *)(slot + 2);
    extern u32 zb_tracing, ztr_n, ztr_tab[];
    if (zb_tracing && *(u16 *)slot == 0x4EB9)           /* the trace build's slot calls the tracer, which wants the slot */
        for (u32 i = 0; i < ztr_n; i++)                 /* as its return address: the function itself is the old one */
            if (ztr_tab[2 * i] == (u32)slot)
                old = ztr_tab[2 * i + 1];
    *(u16 *)slot = 0x4EF9;
    *(u32 *)(slot + 2) = fn;
    extern void zx_CacheClearU(void);
    zx_CacheClearU();
    return old;
}

/* the instruction cache stays as Zenix had it, the data cache off (10.1): the answer says so; changes are not made */
/* CacheControl (exec): the old bits; the instruction cache switched as asked (old programs that change their own code
 * switch it off; the 68040's 4 KB one and Emu68's translations would run the old code). The 020/030's CACR has
 * exec's layout (EnableI 0, FreezeI 1, IBE 4); the 040/060's IE is bit 15. The data cache stays off as the kernel
 * hands the machine over (zine_enter; kernel/zine.c, DESIGN D37): only Zenix's own fast RAM is set up to be cached,
 * the program's chip RAM DMA would not be seen if its writes stayed in the cache. Both caches are cleared after
 * (CACRF_ClearI/ClearD always). Supervisor mode (zs_CacheControl, blobs.S). */
u32 zb_cachectl(u32 bits, u32 mask);
u32 zb_cachectl(u32 bits, u32 mask)
{
    extern u32 zb_attn;
    int big = (zb_attn & 0x0088) != 0;
    u32 c;
    __asm__ volatile("movec %%cacr,%0" : "=d"(c));
    u32 old = big ? (c >> 15 & 1) | (c >> 31 & 1) << 8 : c & 0x3313;
    u32 nw = (old & ~mask) | (bits & mask);
    if (big) {
        c = (c & ~0x80008000u) | (nw & 1 ? 0x8000u : 0) | (old & 0x100 ? 0x80000000u : 0);
        __asm__ volatile(".word 0xF4F8\n\tmovec %0,%%cacr\n\t.word 0xF4F8" : : "d"(c) : "memory");
    } else {
        c = (c & ~0x13u) | (nw & 0x13) | 0x0808;
        __asm__ volatile("movec %0,%%cacr" : : "d"(c) : "memory");
    }
    return old;
}

/* ---- dos (5.4, the first set): the output into the ring `zine` shows after the session ---- */
u32 zb_out(const char *s, u32 n)
{
    extern u32 zb_tracing;
    for (u32 i = 0; zb_tracing && i < n; i++) {     /* the trace build: the output on the serial line as it comes */
        while (!(CUSTOM(0x018) & 0x2000))
            ;
        CUSTOM(0x030) = (u16)(0x100 | (u8)s[i]);
    }
    struct zine_blk *b = Z.blk;
    u32 k = n < ZB_OUTMAX - b->outlen ? n : ZB_OUTMAX - b->outlen;
    zmemcpy(b->out + b->outlen, s, k);
    b->outlen += k;
    b->outlost += n - k;
    return n;
}

static void out_put(void *u, u32 c)
{
    char ch = (char)c;
    (void)u;
    zb_text(&ch, 1);
}

/* a command Execute runs (16.11) may have its own: Z.cur_in, Z.cur_out (0: the console's) */
u32 c_Output(void) { return Z.cur_out ? Z.cur_out : Z.out_fh; }
u32 c_Input(void) { return Z.cur_in ? Z.cur_in : Z.in_fh; }
/* SelectInput(fh d1) (-294), SelectOutput(fh d1) (-300), V36 (16.50): the one until now answered */
u32 c_SelectInput(u32 fh)
{
    u32 old = c_Input();
    Z.cur_in = fh == Z.in_fh ? 0 : fh;
    return old;
}
u32 c_SelectOutput(u32 fh)
{
    u32 old = c_Output();
    Z.cur_out = fh == Z.out_fh ? 0 : fh;
    return old;
}
u32 c_IoErr(void) { return Z.ioerr; }

u32 c_SetIoErr(u32 e)
{
    u32 o = Z.ioerr;
    Z.ioerr = e;
    return o;
}

/* ---- dos's files (5.6): the program's directory as the volume zine made (user/zine/zvol.h), never written; a file
 * written on any path is one of ZINE's memory files (16.9, below), gone with the session (owner answer 3); NIL:
 * takes the bytes and keeps none. A FileHandle (44 bytes) is given, its fh_Args the slot here. ---- */
#define NFILES 64                       /* 16.19: was 16; Hexel keeps more open (it closes not every file it reads) */
static struct { u8 used, sink, ram; u32 ent, pos, fh; } files[NFILES];     /* ram: a memory file's index + 1 */
static void say_at(const char *a, u32 v, const char *c);
#define MODE_OLDFILE 1005
#define MODE_NEWFILE 1006
#define MODE_READWRITE 1004

static int slot_of(u32 fh)
{
    if (!fh || fh == Z.in_fh || fh == Z.out_fh)
        return -1;
    u32 a = fh << 2;
    for (int i = 0; i < NFILES; i++)
        if (files[i].used && files[i].fh == a)
            return i;
    return -1;
}

/* ---- ZINE's memory files and the assigns (docs/d29-zine.md 16.8, 16.9). Every file a program writes, on any path
 * (RAM:, T:, ENV:, its own folder, SYS:, DH0:), is kept in its own memory (AllocMem) under the path's key (zpath.h
 * za_key: "PROGDIR:x" and "x" are one file), read back by that path, loaded (LoadSeg, OpenLibrary) and deleted, and
 * gone with the session (owner answers 3 and of 2026-11-04): nothing reaches a disk. A memory file stands in front of
 * the volume's file of the same path for reads and deletes; deleting a volume file leaves a memory file marked gone,
 * which hides it for the rest of the session. Names compare without case. The assigns are zpath.h's: Open, LoadSeg,
 * DeleteFile and OpenLibrary follow them. ---- */
static void say3(const char *a, const char *b, const char *c);
#define NRAM 32
#define ZPATH 200                       /* bytes of a path with its assigns followed */
static struct { char *name; u32 nlen, buf, cap, size, open, gone, dir; } ramf[NRAM];     /* name (the key) 0: free; dir: a folder */
static struct za_table assigns;

static int ram_find(const char *n)
{
    for (int i = 0; i < NRAM; i++)
        if (ramf[i].name && zv_same(n, slen(n), ramf[i].name))
            return i;
    return -1;
}

/* a new, empty memory file of key n: its index, or -1 and IoErr */
static int ram_new(const char *n)
{
    u32 l = slen(n);
    if (!l || n[l - 1] == ':') {
        Z.ioerr = 212;                  /* ERROR_OBJECT_WRONG_TYPE: a device itself ("RAM:") */
        return -1;
    }
    for (int i = 0; i < NRAM; i++)
        if (!ramf[i].name) {
            char *m = (char *)zx_AllocMem(l + 1, MEMF_PUBLIC);
            if (!m)
                break;
            zmemcpy(m, n, l + 1);
            ramf[i].name = m, ramf[i].nlen = l, ramf[i].buf = ramf[i].cap = ramf[i].size = ramf[i].open = 0;
            ramf[i].gone = ramf[i].dir = 0;
            return i;
        }
    say3("ZINE: the program's written files are full (ZINE keeps 32, in the program's memory): no room for ", n, "\n");
    Z.ioerr = 221;                      /* ERROR_DISK_FULL */
    return -1;
}

static void ram_free(int r)
{
    if (ramf[r].buf)
        zx_FreeMem(ramf[r].buf, ramf[r].cap);
    zx_FreeMem((u32)ramf[r].name, ramf[r].nlen + 1);
    ramf[r].name = 0;
}

/* n bytes at pos of RAM: file r, the file grown as needed: n, or -1 and IoErr */
static u32 ram_write(int r, u32 pos, const char *s, u32 n)
{
    u32 end = pos + n;
    if (end < pos) {
        Z.ioerr = 221;
        return (u32)-1;
    }
    if (end > ramf[r].cap) {
        u32 cap = ramf[r].cap * 2 > end ? ramf[r].cap * 2 : end;
        cap = (cap + 4095) & ~4095u;
        u32 nb = cap > end ? zx_AllocMem(cap, MEMF_PUBLIC) : 0;
        if (!nb)                        /* overflowed, or no room for the doubled size: just what is needed */
            nb = zx_AllocMem(cap = end, MEMF_PUBLIC);
        if (!nb) {
            say3("ZINE: no memory left in the program's to keep what it writes: ", ramf[r].name, " not written\n");
            Z.ioerr = 221;              /* ERROR_DISK_FULL */
            return (u32)-1;
        }
        if (ramf[r].buf) {
            zmemcpy((void *)nb, (const void *)ramf[r].buf, ramf[r].size);
            zx_FreeMem(ramf[r].buf, ramf[r].cap);
        }
        ramf[r].buf = nb, ramf[r].cap = cap;
    }
    zmemcpy((u8 *)ramf[r].buf + pos, s, n);
    if (end > ramf[r].size)
        ramf[r].size = end;
    return n;
}

/* 1 when path is on a device that is a stream, not a disk (NIL:, CONSOLE:, PRT:, SER:, PAR:, AUX:): what is written
 * goes and nothing is kept, a read is at its end at once; everything else is a disk, its writes kept in memory */
static int stream_dev(const char *path)
{
    static const char *const dev[] = { "NIL", "CONSOLE", "PRT", "SER", "PAR", "AUX" };
    const char *c = path;
    while (*c && *c != ':')
        c++;
    if (*c)
        for (u32 i = 0; i < sizeof dev / sizeof dev[0]; i++)
            if (zv_same(path, (u32)(c - path), dev[i]))
                return 1;
    return 0;
}

/* disk k of a set by the name it has inside ZINE ("SYS:" the first, "DFk:"), into o (6 bytes and the end): its length */
static u32 disk_name(u32 k, char *o)
{
    if (!k) {
        zmemcpy(o, "SYS:", 5);
        return 4;
    }
    u32 n = 0;
    o[n++] = 'D', o[n++] = 'F';
    if (k > 9)
        o[n++] = '1', k -= 10;
    o[n++] = (char)('0' + k), o[n++] = ':';
    o[n] = 0;
    return n;
}

/* path's key (zpath.h) in k: 1, or 0 when it has none (too long, above a device's top) */
static int key_of(const char *path, char *k)
{
    const struct zv_hdr *h = (const struct zv_hdr *)Z.a.vol;
    const char *c = path;
    char t[ZPATH + 8];
    while (h->ndisk && *c && *c != ':')
        c++;
    int d = h->ndisk && *c == ':' ? zv_named(h, path, (u32)(c - path)) : -1;
    if (d >= 0) {                       /* (d138) one name stands for a disk of a set: SYS: or "DFk:" */
        u32 n = disk_name((u32)d, t), l = slen(c + 1);
        if (n + l + 1 > sizeof t)
            return 0;
        zmemcpy(t + n, c + 1, l + 1);
        path = t;
    }
    return za_key(path, h->volname, k, ZPATH);
}

/* dos CurrentDir (16.13): a name without a device is relative to the current directory, which a program may set
 * with CurrentDir to one of the volume's directories or to RAM:. Such a name is turned into one from the volume's top
 * ("SYS:dir/sub/name", or "RAM:name") before anything else looks at it; 0 the volume's top, as ZINE starts. */
static u32 cd_ent;                      /* the volume's directory entry, or CD_RAM */
#define CD_RAM 0xFFFFFFFFu
#define CD_DIR 0x80000000u              /* + ramf's index: a folder CreateDir made */
static char cdbuf[ZPATH];
static const char *cd_path(const char *name)
{
    if (!cd_ent || !name)
        return name;
    int top = *name == ':';             /* ":x": from the top of the disk the current directory is on */
    if (top && !((const struct zv_hdr *)Z.a.vol)->ndisk)
        return name;
    for (const char *c = name + top; *c; c++)
        if (*c == ':')
            return name;
    name += top;
    char t[ZPATH];
    u32 n = 0, k = slen(name);
    if (cd_ent == CD_RAM) {
        zmemcpy(t, "RAM:", 4);
        n = 4;
    } else if (cd_ent & CD_DIR) {
        const char *d = ramf[cd_ent & (NRAM - 1)].name;
        if (!d)
            return name;                /* deleted since */
        n = slen(d);
        zmemcpy(t, d, n);
        t[n++] = '/';
    } else {
        const void *vol = (const void *)Z.a.vol;
        u32 pos = ZPATH;                /* the directories' names from the back */
        for (u32 e = cd_ent, d = 0; !top && e && d < 64 && zv_ent(vol, e)->dir != 2; e = zv_ent(vol, e)->parent, d++) {
            const struct zv_ent *en = zv_ent(vol, e);
            if (en->namelen + 1u > pos)
                return name;
            pos -= en->namelen + 1;
            zmemcpy(t + pos, en->name, en->namelen);
            t[pos + en->namelen] = '/';
        }
        if (pos < 5)
            return name;
        n = disk_name(zv_disk(vol, cd_ent), t);
        for (u32 i = pos; i < ZPATH; i++)
            t[n++] = t[i];
    }
    if (n + k + 1 > ZPATH)
        return name;
    zmemcpy(t + n, name, k + 1);
    zmemcpy(cdbuf, t, n + k + 1);
    return cdbuf;
}

/* where a path names a file now: 1 a memory file (*r), 2 a volume entry (*ent: a file or a directory), 0 none, with
 * *nodev 1 when every path it stands for lies on a device ZINE has not (NIL:, DH0:) and holds no memory file; *r a
 * memory file marked gone that hid the path (else -1) */
static char hit[ZPATH];                 /* the path locate found its file as */
/* memory file r lies directly in the folder d (its key; 0: RAM:'s top) */
static int ram_in(int r, const char *d)
{
    const char *c = ramf[r].name;
    if (!c || ramf[r].gone)
        return 0;
    if (!d) {
        if (!(c = za_ram(c)))
            return 0;
    } else {
        u32 n = slen(d);
        if (slen(c) <= n + 1 || c[n] != '/' || !zv_same(c, n, d))
            return 0;
        c += n + 1;
    }
    while (*c && *c != '/')
        c++;
    return !*c;
}
static int locate1(const char *name, u32 *ent, int *r, int *nodev)
{
    int dev = 0, seen = 0, g = -1;
    char k[ZPATH];
    *nodev = 0;
    name = cd_path(name);
    for (u32 i = 0; za_expand(&assigns, name, i, hit, sizeof hit); i++) {
        seen = 1;
        int m = key_of(hit, k) ? ram_find(k) : -1;
        if (m >= 0 && !ramf[m].gone) {
            *r = m;
            return 1;
        }
        if (m >= 0 || za_ram(hit)) {    /* deleted this session (hides the volume's file), or on RAM: */
            dev = 1;
            if (m >= 0 && g < 0)
                g = m;
            continue;
        }
        int e = zv_find((const void *)Z.a.vol, 0, hit, ent);
        if (e != -ZE_NODEV)
            dev = 1;
        if (!e)
            return 2;
    }
    *nodev = seen && !dev;
    *r = g;
    return 0;
}

/* d138 8.5: a name not found on the set's first disk (DF0:, or no device at all), or on a volume no disk has, is looked
 * for on the others in order: the game has asked for the next disk in DF0:, or its disk was renamed. Said once a disk */
static u8 one_disk;                     /* (a command's lookup: C: comes before the other disks) */
static int other_disk(const char *name, u32 *ent, int *r, int *nodev)
{
    const struct zv_hdr *h = (const struct zv_hdr *)Z.a.vol;
    static char p[ZPATH + 8];
    static u16 told;
    if (one_disk)
        return 0;
    const char *full = cd_path(name), *c = full;
    while (*c && *c != ':')
        c++;
    u32 d = (u32)(c - full);
    if (*c && !zv_same(full, d, "DF0") && !(full == cdbuf && zv_same(full, d, "SYS")) &&
        !(*nodev && zv_named(h, full, d) < 0 && !stream_dev(full)))
        return 0;
    const char *rest = *c ? c + 1 : full;
    u32 l = slen(rest);
    if (!l || l >= ZPATH)
        return 0;
    zmemcpy(p + 5, rest, l + 1);        /* (it may lie in cdbuf, which locate1 writes; "DFk:" goes before it) */
    for (u32 k = 1; k < h->ndisk; k++) {
        char dn[6];
        u32 n = disk_name(k, dn);
        char *q = p + 5 - n;
        int nd, qr, w;
        zmemcpy(q, dn, n);
        if ((w = locate1(q, ent, &qr, &nd))) {
            if (!(told & 1u << k)) {
                told |= (u16)(1u << k);
                say3("ZINE: ", q, " taken for the same name on the first disk\n");
            }
            *r = qr, *nodev = 0;
            return w;
        }
    }
    return 0;
}

/* 16.13: a volume or device ZINE does not have ("Love:FLT-Lve2.Skl": the name of the disk the demo came on) is taken as
 * the program's own folder when the path is there, as the user's "Assign Love: <its folder>" would make it under
 * AmigaOS (Virtual Dreams' Love and sumea wait for their disk forever otherwise); said once a name. Not for the
 * devices that are not a disk of the program's (T:, ENV:, ENVARC:, CLIPS:, the streams). */
static int locate(const char *name, u32 *ent, int *r, int *nodev)
{
    int w = locate1(name, ent, r, nodev);
    if (!w && ((const struct zv_hdr *)Z.a.vol)->ndisk > 1)
        w = other_disk(name, ent, r, nodev);
    if (w || !*nodev)
        return w;
    const char *c = name;
    while (*c && *c != ':')
        c++;
    u32 dl = (u32)(c - name);
    static const char *const keep[] = { "T", "ENV", "ENVARC", "CLIPS" };
    if (!*c || !dl || stream_dev(name))
        return 0;
    for (u32 i = 0; i < sizeof keep / sizeof keep[0]; i++)
        if (zv_same(name, dl, keep[i]))
            return 0;
    char p[ZPATH];
    u32 n = slen(c + 1);
    if (4 + n + 1 > ZPATH)
        return 0;
    zmemcpy(p, "SYS:", 4);
    zmemcpy(p + 4, c + 1, n + 1);
    int nd;
    w = locate1(p, ent, r, &nd);
    static char said[4][32];
    if (w && dl < 31) {
        int i = 0;
        while (i < 4 && said[i][0] && !zv_same(name, dl, said[i]))
            i++;
        if (i < 4 && !said[i][0]) {
            zmemcpy(said[i], name, dl);
            said[i][dl] = 0;
            say3("ZINE: ", Z.blk->name, " asks for the volume ");
            say3(said[i], ":, which ZINE takes as the program's own folder (as \"Assign ", said[i]);
            say3(": <its folder>\" would)\n", "", "");
        }
    }
    if (w)
        *nodev = 0;
    return w;
}

/* ---- d29 16.23: the files zine left on the disk (struct zv_ent nx), read from the IDE drive as the program asks ----
 * The drive's registers as the kernel gave them (Z.a.ide: kernel/ide.c ide_zine_port). Zenix is paused and the
 * program has the machine: polled (the drive raises no interrupt: nIEN, as Zenix left it; Gayle's latch is cleared by
 * the kernel on the way back), the status register and the program's interrupts left alone, every wait timed by the
 * beam's frames (CIA-B's counter may be the program's): 1,600 frames, about 30 s, as the kernel's 30 s. LBA28, the
 * master, the kernel's sectors per command, its long or word moves. A cache of 8 sectors serves short reads. */
#define IDEREG(n) (*(volatile u8 *)(Z.a.ide[0] + ((u32)(n) << 2) + 2))
#define IDECTL    (*(volatile u8 *)(Z.a.ide[0] + 0x101A))   /* device control (kernel/ide.c IDE_CTL) */
/* (status & mask) == want with BSY clear; err: ERR fails it (not before a command: an earlier command's ERR stays
 * until the next is written). The beam's line counter wraps once a frame; 1,600 frames (32 s PAL, 27 s NTSC), and
 * 50 million looks besides (a program that rewrote the beam's counter, or stopped it) */
static int ide_wait(u8 mask, u8 want, int err)
{
    u32 frames = 0, looks = 0, line = zb_line();
    for (;;) {
        u8 st = IDEREG(7);
        if (!(st & 0x80)) {
            if (err && (st & 0x01))
                return -1;
            if ((st & mask) == want)
                return 0;
        }
        u32 l = zb_line();
        if ((l < line && ++frames > 1600) || ++looks > 50000000u)
            return -1;
        line = l;
    }
}
static void ide_settle(void)            /* 400 ns: two CIA reads (each waits for the E-clock) */
{
    (void)*(volatile u8 *)0xBFE001;
    (void)*(volatile u8 *)0xBFE001;
}
/* after a failed command: a software reset (SRST with nIEN, then nIEN alone, as Zenix keeps it), so the next
 * command, the session's or Zenix's after it, meets a drive at rest */
static void ide_reset(void)
{
    IDECTL = 0x06;
    for (int i = 0; i < 8; i++)         /* at least 5 us: 16 E-clock reads */
        ide_settle();
    IDECTL = 0x02;
    ide_settle();
    (void)ide_wait(0x80, 0, 0);
}
static u8 ide_busy;                     /* a command is under way */
void zb_ide_rest(void)
{
    if (ide_busy)
        ide_reset();
    ide_busy = 0;
}
static int ide_read(u32 lba, u32 count, u8 *buf)
{
    u32 per = Z.a.ide[3] & 0xFFFF, lng = Z.a.ide[3] >> 16;
    if (!Z.a.ide[0] || !per || lba >= Z.a.ide[2] || count > Z.a.ide[2] - lba)
        return -1;
    while (count) {
        u32 n = count > per ? per : count;
        if (ide_wait(0x80, 0, 0))
            goto bad;
        IDEREG(6) = (u8)(0xE0 | ((lba >> 24) & 0x0F));
        IDEREG(2) = (u8)n;              /* 256 is written as 0 */
        IDEREG(3) = (u8)lba;
        IDEREG(4) = (u8)(lba >> 8);
        IDEREG(5) = (u8)(lba >> 16);
        ide_busy = 1;
        IDEREG(7) = 0x20;               /* READ SECTORS */
        ide_settle();
        for (u32 k = 0; k < n; k++) {
            if (ide_wait(0x88, 0x08, 1))    /* DRQ */
                goto bad;
            volatile u32 *pl = (volatile u32 *)Z.a.ide[1];
            volatile u16 *pw = (volatile u16 *)Z.a.ide[1];
            if (lng)
                for (u32 *d = (u32 *)buf, i = 0; i < 128; i++)
                    *d++ = *pl;
            else
                for (u16 *d = (u16 *)buf, i = 0; i < 256; i++)
                    *d++ = *pw;
            buf += 512;
            ide_settle();
        }
        (void)IDEREG(7);
        ide_busy = 0;
        lba += n;
        count -= n;
    }
    return 0;
bad:
    ide_reset();
    return -1;
}
static u8 dcache[8 * 512];
static u32 dc_lba = ~0u, dc_n;
/* n bytes of entry e from byte pos (inside the file) into buf: 0, or -1 (a read failed: said once) */
static int disk_bytes(const struct zv_ent *e, u32 pos, u8 *buf, u32 n)
{
    const struct zv_run *run = (const struct zv_run *)((const u8 *)Z.a.vol + e->off);
    while (n) {
        u32 sec = pos >> 9, off = pos & 511, i = 0, s0 = 0, k;
        while (i < e->nx && s0 + run[i].count <= sec)
            s0 += run[i++].count;
        if (i == e->nx)
            goto bad;
        u32 lba = run[i].lba, left = run[i].count - (sec - s0);
        if (lba == ZV_HOLE) {
            k = left >= (n + off + 511) >> 9 ? n : left * 512 - off;
            zmemset(buf, 0, k);
        } else if (lba += sec - s0, !off && n >= 512) {
            u32 c = n >> 9 < left ? n >> 9 : left;
            c = c > 128 ? 128 : c;
            if (ide_read(lba, c, buf))
                goto bad;
            k = c * 512;
        } else {
            if (lba < dc_lba || lba >= dc_lba + dc_n) {
                dc_lba = ~0u;
                u32 c = left < 8 ? left : 8;
                if (ide_read(lba, c, dcache))
                    goto bad;
                dc_lba = lba, dc_n = c;
            }
            u32 have = (dc_lba + dc_n - lba) * 512 - off;
            k = have < n ? have : n;
            zmemcpy(buf, dcache + (lba - dc_lba) * 512 + off, k);
        }
        pos += k, buf += k, n -= k;
    }
    return 0;
bad:;
    static u8 said;
    if (!said) {
        said = 1;
        say3("ZINE: a read of ", e->name, " from the disk failed\n");
    }
    return -1;
}
int zb_img_read(u32 off, u32 nx, u32 pos, u8 *buf, u32 n)   /* (d138) an image that stayed on the disk: btrack.c */
{
    struct zv_ent e = { .off = off, .nx = nx, .name = "a disk's image" };
    return disk_bytes(&e, pos, buf, n);
}
/* a file's bytes for loading: 0 and *f, *size, *ent (~0 for a RAM: file), or -ZE_NOENT; with f &probe only whether
 * it is there (a file on the disk is not read) */
static const zu8 *probe;
static int file_bytes(const char *name, const zu8 **f, u32 *size, u32 *ent)
{
    int r, nodev;
    int w = locate(name, ent, &r, &nodev);
    if (w == 1) {
        *f = (const zu8 *)ramf[r].buf, *size = ramf[r].size, *ent = ~0u;
        return *size ? 0 : -ZE_NOENT;
    }
    if (w == 2 && !zv_ent((const void *)Z.a.vol, *ent)->dir) {
        const struct zv_ent *e = zv_ent((const void *)Z.a.vol, *ent);
        *f = (const zu8 *)Z.a.vol + e->off, *size = e->size;
        if (e->nx && f != &probe) {     /* 16.23: a data file zine left on the disk is not loaded as a whole (zine
                                         * keeps program files and fonts in memory) */
            say3("ZINE: ", e->name, " stays on the disk (a data file): not loaded as a program, library or font\n");
            return -ZE_NOENT;
        }
        return 0;
    }
    return -ZE_NOENT;
}

/* 16.62: a program file that stayed on the disk (the volume had no room for it), whole in the program's memory while it is
 * loaded, at the far end of it so that no hole is left between its hunks; c_LoadSeg frees it (prog_done) */
static void say_at(const char *a, u32 v, const char *c);
static u8 *ld_buf;
static u32 ld_size, ld_ent;
static void prog_done(void)
{
    if (ld_buf)
        zx_FreeMem((u32)ld_buf, ld_size);
    ld_buf = 0;
}
static int prog_read(u32 ent, const zu8 **f)
{
    const struct zv_ent *e = zv_ent((const void *)Z.a.vol, ent);
    if (!ld_buf || ld_ent != ent) {
        prog_done();
        ld_buf = (u8 *)zx_AllocMem(ld_size = e->size, MEMF_PUBLIC | MEMF_REVERSE);
        ld_ent = ent;
        if (!ld_buf) {
            say_at("ZINE: not enough memory to read ", e->size, " bytes of ");
            say3(e->name, " from the disk\n", "");
            return -ZE_NOMEM;
        }
        if (disk_bytes(e, 0, ld_buf, e->size)) {
            prog_done();
            return -ZE_NOENT;
        }
    }
    *f = ld_buf;
    return 0;
}
/* as file_bytes, and a program file on the disk is read */
static int prog_bytes(const char *name, const zu8 **f, u32 *size, u32 *ent)
{
    u32 magic;
    if (!file_bytes(name, &probe, size, ent) && *ent != ~0u) {
        const struct zv_ent *e = zv_ent((const void *)Z.a.vol, *ent);
        if (e->nx && e->size >= 4 && !disk_bytes(e, 0, (u8 *)&magic, 4) && magic == 0x3F3)
            return prog_read(*ent, f);
    }
    return file_bytes(name, f, size, ent);
}

/* (bfont.c, 16.13) a file's bytes by its name, assigns and the current directory followed: 0, or -ZE_NOENT */
int zb_file_bytes(const char *name, const u8 **f, u32 *size)
{
    u32 ent;
    return file_bytes(name, f, size, &ent);
}
/* a directory of the volume by its name: 1 and its entry */
int zb_dir_ent(const char *name, u32 *ent)
{
    int r, nodev;
    return locate(name, ent, &r, &nodev) == 2 && zv_ent((const void *)Z.a.vol, *ent)->dir;
}

int zb_file_exists(const char *name, char *where, u32 max)
{
    u32 size, ent;
    if (file_bytes(name, &probe, &size, &ent))
        return 0;
    u32 n = slen(hit) < max ? slen(hit) : max - 1;
    zmemcpy(where, hit, n);
    where[n] = 0;
    return 1;
}

/* a FileHandle on volume entry ent, a RAM: file (ram its index + 1) or a sink: its BPTR, or 0 and IoErr */
static u32 fh_new(u32 ent, int sink, int ram)
{
    for (int i = 0; i < NFILES; i++)
        if (!files[i].used) {
            u32 fh = zx_AllocMem(44, 1 << 16);
            if (!fh)
                break;
            files[i].used = 1, files[i].sink = (u8)sink, files[i].ram = (u8)ram, files[i].ent = ent;
            files[i].pos = 0, files[i].fh = fh;
            if (ram)
                ramf[ram - 1].open++;
            *(u32 *)(fh + 36) = (u32)i; /* fh_Args: what a packet's dp_Arg1 names (packet() below) */
            *(u32 *)(fh + 24) = (u32)-1;
            *(u32 *)(fh + 8) = Z.hport; /* fh_Type: the port a program may send its packets to */
            return fh >> 2;
        }
    static u8 said;
    if (!said) {                        /* said once: every slot taken (or no memory for the handle) */
        said = 1;
        say_at("ZINE: a file could not be opened: ", NFILES, " files are open at once, ZINE's most (or no memory)\n");
    }
    Z.ioerr = 103;                      /* ERROR_NO_FREE_STORE */
    return 0;
}

u32 c_Open(const char *name, s32 mode)
{
    extern u32 zb_tracing;
    if (zb_tracing && name && c_TypeOfMem((u32)name)) {     /* the trace build: what is opened (16.13) */
        u32 n = 0;
        while (n < 60 && name[n] >= 32 && name[n] < 127)
            n++;
        for (u32 k = 0; k <= n; k++) {
            while (!(CUSTOM(0x018) & 0x2000))
                ;
            CUSTOM(0x030) = (u16)(0x100 | (u8)(k == 0 ? 'O' : name[k - 1]));
        }
        while (!(CUSTOM(0x018) & 0x2000))
            ;
        CUSTOM(0x030) = 0x10A;
    }
    if (!name) {
        Z.ioerr = 205;                  /* ERROR_OBJECT_NOT_FOUND */
        return 0;
    }
    if ((name[0] == '*' && !name[1]) || zv_same(name, 4, "CON:") || zv_same(name, 4, "RAW:"))
        return mode == MODE_OLDFILE ? Z.in_fh : Z.out_fh;
    char cdn[ZPATH];
    const char *cdp = cd_path(name);
    if (cdp != name) {
        zmemcpy(cdn, cdp, slen(cdp) + 1);
        name = cdn;
    }
    u32 ent = 0;
    int r = -1, nodev = 0;
    int w = locate(name, &ent, &r, &nodev);
    if (w == 1 && ramf[r].dir) {
        Z.ioerr = 212;                  /* ERROR_OBJECT_WRONG_TYPE: a folder */
        return 0;
    }
    if (mode == MODE_NEWFILE || (mode == MODE_READWRITE && w != 1)) {
        /* every path keeps what is written, in memory (16.9): a new file, an old one emptied, or (MODE_READWRITE) a
         * copy of the volume's file to change; at the path it was found as, else the name's first meaning */
        char p[ZPATH], k[ZPATH];
        if (w == 2)
            zmemcpy(p, hit, sizeof p);
        else if (!za_expand(&assigns, name, 0, p, sizeof p)) {
            Z.ioerr = 210;              /* ERROR_INVALID_COMPONENT_NAME: too long */
            return 0;
        }
        if (stream_dev(p))
            return fh_new(0, 1, 0);     /* NIL: and the like take the bytes and keep none */
        if (w == 2 && zv_ent((const void *)Z.a.vol, ent)->dir) {
            Z.ioerr = 212;              /* ERROR_OBJECT_WRONG_TYPE: a directory */
            return 0;
        }
        if (!key_of(p, k)) {
            Z.ioerr = 210;
            return 0;
        }
        int m = w == 1 ? r : ram_find(k);
        if (m < 0 && (m = ram_new(k)) < 0)
            return 0;
        if (mode == MODE_NEWFILE || ramf[m].gone)
            ramf[m].size = 0;
        ramf[m].gone = ramf[m].dir = 0;
        if (w == 2 && mode == MODE_READWRITE) {
            const struct zv_ent *e = zv_ent((const void *)Z.a.vol, ent);
            ramf[m].size = 0;
            if (!e->nx) {
                if (e->size && ram_write(m, 0, (const char *)Z.a.vol + e->off, e->size) == (u32)-1)
                    return 0;
            } else {                    /* 16.23: from the disk, 2 KB at a time */
                static u8 bounce[2048];
                for (u32 at = 0; at < e->size;) {
                    u32 k = e->size - at < sizeof bounce ? e->size - at : sizeof bounce;
                    if (disk_bytes(e, at, bounce, k)) {
                        Z.ioerr = 226;  /* ERROR_NO_DISK */
                        return 0;
                    }
                    if (ram_write(m, at, (const char *)bounce, k) == (u32)-1)
                        return 0;
                    at += k;
                }
            }
        }
        return fh_new(0, 0, m + 1);
    }
    if (w == 1)
        return fh_new(0, 0, r + 1);
    if (w == 2 && !zv_ent((const void *)Z.a.vol, ent)->dir)
        return fh_new(ent, 0, 0);
    if (!w && stream_dev(name))
        return fh_new(0, 1, 0);         /* NIL: and the like: at the end at once (any other missing file: not found) */
    static const char msg[] = "ZINE: no file ";
    zb_out(msg, sizeof msg - 1);
    zb_out(name, slen(name));
    zb_out("\n", 1);
    Z.ioerr = w ? 212 : 205;            /* ERROR_OBJECT_WRONG_TYPE, ERROR_OBJECT_NOT_FOUND */
    return 0;
}

u32 c_Close(u32 fh)
{
    int i = slot_of(fh);
    if (i < 0)
        return 1;
    if (files[i].ram)
        ramf[files[i].ram - 1].open--;
    zx_FreeMem(files[i].fh, 44);
    files[i].used = 0;
    return 1;
}

/* the bytes of slot i's file and its size */
static const u8 *slot_data(int i, u32 *size)
{
    if (files[i].sink) {
        *size = 0;
        return 0;
    }
    if (files[i].ram) {
        *size = ramf[files[i].ram - 1].size;
        return (const u8 *)ramf[files[i].ram - 1].buf;
    }
    const void *vol = (const void *)Z.a.vol;
    const struct zv_ent *en = zv_ent(vol, files[i].ent);
    *size = en->size;
    return (const u8 *)vol + en->off;
}

u32 c_Read(u32 fh, char *buf, s32 n)
{
    if (fh == Z.in_fh)
        return 0;                       /* the input is empty: end of file */
    int i = slot_of(fh);
    if (i < 0 || n < 0) {
        Z.ioerr = 114;
        return (u32)-1;
    }
    u32 size;
    const u8 *d = slot_data(i, &size);
    u32 left = size > files[i].pos ? size - files[i].pos : 0, k = (u32)n < left ? (u32)n : left;
    const struct zv_ent *e = files[i].ram || files[i].sink ? 0 : zv_ent((const void *)Z.a.vol, files[i].ent);
    if (k && e && e->nx) {              /* 16.23: from the disk */
        if (disk_bytes(e, files[i].pos, (u8 *)buf, k)) {
            Z.ioerr = 226;              /* ERROR_NO_DISK: the drive did not answer */
            return (u32)-1;
        }
    } else if (k)
        zmemcpy(buf, d + files[i].pos, k);
    files[i].pos += k;
    return k;
}

s32 c_Seek(u32 fh, s32 pos, s32 mode)
{
    int i = slot_of(fh);
    if (i < 0) {
        Z.ioerr = 114;
        return -1;
    }
    u32 size;
    slot_data(i, &size);
    s32 old = (s32)files[i].pos, base = mode < 0 ? 0 : mode > 0 ? (s32)size : old;   /* BEGINNING -1, END 1 */
    s32 np = base + pos;
    if (np < 0 || (u32)np > size) {
        Z.ioerr = 219;                  /* ERROR_SEEK_ERROR */
        return -1;
    }
    files[i].pos = (u32)np;
    return old;
}

/* GetVar(name d1, buffer d2, size d3, flags d4) (-906) (the autodoc; the guest's is g_GetVar, gdos.c): with the whole machine
 * a local variable is one the program set (SetVar), a global one is ENV:'s file of that name, written by the program itself. Up to the first
 * newline unless GVF_BINARY_VAR (0x400), 0-ended unless GVF_DONT_NULL_TERM (0x800) goes with it; the characters stored, IoErr the
 * variable's size; -1 with 205 when there is none, 115 for a size of 0 (16.65) */
/* the process's local variables (pr_LocalVars: struct LocalVar is a Node, lv_Flags 14, lv_Value 16, lv_Len 20): FindVar(name d1,
 * type d2) (-918), SetVar(name d1, buffer d2, size d3, flags d4) (-900), DeleteVar(name d1, flags d2) (-912), as the autodocs say: a
 * local one unless GVF_GLOBAL_ONLY (0x100), which is ENV:'s file */
u32 c_DeleteFile(const char *name);
static u32 *lvars(void)
{
    u32 *l = (u32 *)(EB(ZO_ExecBase_ThisTask, u32) + ZO_Process_pr_LocalVars);
    if (((u8 *)l)[8 - ZO_Process_pr_LocalVars] != 13)       /* (NT_PROCESS) */
        return 0;
    if (!l[0])
        l[0] = (u32)(l + 1), l[2] = (u32)l;
    return l;
}
u32 *c_FindVar(const char *name, u32 type)
{
    u32 *l = lvars(), *v = l && name ? (u32 *)l[0] : 0;
    for (; v && v[0]; v = (u32 *)v[0]) {
        const char *a = *(const char **)((u8 *)v + 10), *b = name;
        while (*a && zu_up1((u8)*a) == zu_up1((u8)*b))
            a++, b++;
        if (!*a && !*b && ((u8 *)v)[8] == (type & 0x7F))
            return v;
    }
    Z.ioerr = 205;
    return 0;
}
static u32 envfile(char *p, const char *name)
{
    u32 n = name ? slen(name) : 0;
    if (!n || n + 5 > ZPATH)
        return 0;
    zmemcpy(p, "ENV:", 4);
    zmemcpy(p + 4, name, n + 1);
    return n;
}
u32 c_DeleteVar(const char *name, u32 fl)
{
    char p[ZPATH];
    u32 *v = fl & 0x100 ? 0 : c_FindVar(name, fl & 0xFF);
    if (v) {
        *(u32 *)v[1] = v[0], *(u32 *)(v[0] + 4) = v[1];
        zx_FreeMem((u32)v, *(u32 *)((u8 *)v + 24));
        return (u32)-1;
    }
    return fl & 0x200 || !envfile(p, name) ? 0 : c_DeleteFile(p);
}
u32 c_SetVar(const char *name, const char *buf, s32 size, u32 fl)
{
    char p[ZPATH];
    u32 n = envfile(p, name), len = !buf ? 0 : size < 0 ? slen(buf) : (u32)size, *l;
    if (!buf || !n)
        return n ? c_DeleteVar(name, fl) : 0;
    if (fl & 0x100) {
        u32 fh = c_Open(p, MODE_NEWFILE);
        s32 got = fh ? (s32)c_Write(fh, buf, (s32)len) : -1;
        if (fh)
            c_Close(fh);
        return got == (s32)len ? (u32)-1 : 0;
    }
    u32 all = 28 + len + 1 + n + 1, *v = (l = lvars()) ? (u32 *)zx_AllocMem(all, 1 << 16) : 0;
    if (!v) {
        Z.ioerr = 103;
        return 0;
    }
    char *t = (char *)(v + 7);
    zmemcpy(t, buf, len), zmemcpy(t + len + 1, name, n + 1);
    if (c_FindVar(name, fl & 0xFF))     /* (buf may be its value) */
        c_DeleteVar(name, (fl & 0xFF) | 0x200);
    ((u8 *)v)[8] = (u8)(fl & 0x7F), *(u32 *)((u8 *)v + 10) = (u32)(t + len + 1);
    v[4] = (u32)t, v[5] = len, v[6] = all;
    v[0] = l[0], v[1] = (u32)l, *(u32 *)(l[0] + 4) = (u32)v, l[0] = (u32)v;
    return (u32)-1;
}
/* StrToLong(string d1, value d2) (-816): the characters used, -1 when there is no number; Cli() (-492) */
s32 c_StrToLong(const char *s, s32 *v)
{
    const char *p = s;
    u32 x = 0;
    while (p && (*p == ' ' || *p == '\t'))
        p++;
    int neg = p && *p == '-';
    if (p && (*p == '-' || *p == '+'))
        p++;
    if (!p || *p < '0' || *p > '9')
        return -1;
    while (*p >= '0' && *p <= '9')
        x = x * 10 + (u32)(*p++ - '0');
    *v = (s32)(neg ? 0 - x : x);
    return (s32)(p - s);
}
u32 c_Cli(void)
{
    u32 t = EB(ZO_ExecBase_ThisTask, u32);
    return ((u8 *)t)[8] == 13 ? *(u32 *)(t + ZO_Process_pr_CLI) << 2 : 0;
}

s32 c_GetVar(const char *name, char *buf, s32 size, u32 fl)
{
    char p[ZPATH];
    u32 n = name ? slen(name) : 0, fh = 0;
    if (name && buf && size < 1) {
        Z.ioerr = 115;                  /* ERROR_BAD_NUMBER */
        return -1;
    }
    u32 *v = name && buf && !(fl & 0x100) ? c_FindVar(name, fl & 0xFF) : 0;     /* (not GVF_GLOBAL_ONLY) */
    if (v) {
        u32 len = v[5], k = 0;
        int bin = (fl & 0x400) != 0, nul = !(bin && (fl & 0x800));
        for (; k < len && k < (u32)(size - nul) && (bin || ((char *)v[4])[k] != '\n'); k++)
            buf[k] = ((char *)v[4])[k];
        if (nul)
            buf[k] = 0;
        Z.ioerr = len;
        return (s32)k;
    }
    if (n && buf && n + 5 <= sizeof p && !(fl & 0x200)) {   /* GVF_LOCAL_ONLY */
        zmemcpy(p, "ENV:", 4);
        zmemcpy(p + 4, name, n + 1);
        fh = c_Open(p, MODE_OLDFILE);
    }
    if (!fh) {
        Z.ioerr = 205;                  /* ERROR_OBJECT_NOT_FOUND */
        return -1;
    }
    c_Seek(fh, 0, 1);
    u32 len = (u32)c_Seek(fh, 0, -1);   /* the place at the end: its size */
    int bin = (fl & 0x400) != 0, nul = !(bin && (fl & 0x800));
    s32 got = (s32)c_Read(fh, buf, size - nul), k = 0;
    c_Close(fh);
    while (k < got && (bin || buf[k] != '\n'))
        k++;
    if (nul)
        buf[k] = 0;
    Z.ioerr = len;
    return k;
}

/* dos DeleteFile (-72), in memory only (16.9): a memory file goes (not while it is open: ERROR_OBJECT_IN_USE, as
 * RAM: answers); one of the volume (the program's own files), or a memory file in front of one, is marked gone, so
 * the path finds nothing for the rest of the session while the disk keeps the file. A directory of the volume is
 * refused, said in the output. */
u32 c_DeleteFile(const char *name)
{
    char cdn[ZPATH];
    const char *cdp = cd_path(name);
    if (cdp != name) {
        zmemcpy(cdn, cdp, slen(cdp) + 1);
        name = cdn;
    }
    u32 ent = 0;
    int r = -1, nodev = 0;
    int w = name ? locate(name, &ent, &r, &nodev) : 0;
    char k[ZPATH];
    if (w == 1) {
        if (ramf[r].open) {
            Z.ioerr = 202;              /* ERROR_OBJECT_IN_USE */
            return 0;
        }
        for (int i = 0; ramf[r].dir && i < NRAM; i++)
            if (ram_in(i, ramf[r].name)) {
                Z.ioerr = 216;          /* ERROR_DIRECTORY_NOT_EMPTY */
                return 0;
            }
        u32 e;
        if (zv_find((const void *)Z.a.vol, 0, ramf[r].name, &e)) {
            ram_free(r);                /* nothing of the volume behind it */
            return (u32)-1;
        }
        if (ramf[r].buf)                /* in front of a volume file: kept, marked gone */
            zx_FreeMem(ramf[r].buf, ramf[r].cap);
        ramf[r].buf = ramf[r].cap = ramf[r].size = ramf[r].dir = 0, ramf[r].gone = 1;
        return (u32)-1;
    }
    if (w == 2) {
        if (zv_ent((const void *)Z.a.vol, ent)->dir) {
            say3("ZINE: ", Z.blk->name, " asked to delete ");
            say3(name, ", a directory of its own: ZINE deletes files only, nothing deleted\n", "");
            Z.ioerr = 214;              /* ERROR_DISK_WRITE_PROTECTED */
            return 0;
        }
        int m = key_of(hit, k) ? ram_new(k) : -1;
        if (m < 0)
            return 0;
        ramf[m].gone = 1;               /* the volume's file hidden for the session; the disk keeps it */
        return (u32)-1;
    }
    Z.ioerr = 205;                      /* ERROR_OBJECT_NOT_FOUND */
    return 0;
}

/* Rename(old d1, new d2) (-78; d138 8.6: a game's saved file put in place of the old one): a file under another name,
 * never over a file that is there (ERROR_OBJECT_EXISTS); no directory */
u32 c_Rename(const char *old, const char *new)
{
    char p[ZPATH], k[ZPATH];
    u32 ent = 0, e;
    int r = -1, nodev = 0, q;
    int w = old && new ? locate(old, &ent, &r, &nodev) : 0;
    if (!w) {
        Z.ioerr = 205;
        return 0;
    }
    if (w == 1 ? ramf[r].dir : zv_ent((const void *)Z.a.vol, ent)->dir) {
        say3("ZINE: ", Z.blk->name, " asked to rename ");
        say3(old, ", a directory: ZINE renames files only, nothing renamed\n", "");
        Z.ioerr = 209;                  /* ERROR_ACTION_NOT_KNOWN */
        return 0;
    }
    if (w == 2) {                       /* the volume's: a copy of it in memory first */
        u32 fh = c_Open(old, MODE_READWRITE);
        if (!fh)
            return 0;
        c_Close(fh);
        if (locate(old, &ent, &r, &nodev) != 1)
            return 0;
    }
    if (ramf[r].open) {
        Z.ioerr = 202;
        return 0;
    }
    if (!za_expand(&assigns, cd_path(new), 0, p, sizeof p) || !key_of(p, k) || stream_dev(p)) {
        Z.ioerr = 210;
        return 0;
    }
    one_disk = 1;
    int w2 = locate(k, &e, &q, &nodev);
    one_disk = 0;
    if (w2 && !(w2 == 1 && q == r)) {
        Z.ioerr = 203;
        return 0;
    }
    if (w2)
        return (u32)-1;                 /* (to its own name) */
    int m = ram_find(k);                /* (one marked gone) */
    if (m < 0 && (m = ram_new(k)) < 0)
        return 0;
    ramf[m].buf = ramf[r].buf, ramf[m].cap = ramf[r].cap, ramf[m].size = ramf[r].size, ramf[m].gone = 0;
    ramf[r].buf = ramf[r].cap = ramf[r].size = 0;
    if (zv_find((const void *)Z.a.vol, 0, ramf[r].name, &e))
        ram_free(r);
    else
        ramf[r].gone = 1;
    return (u32)-1;
}

/* d138 8.6: called when the program has ended well, before Zenix's memory comes back: what it wrote on the disks of its set,
 * as records in the volume's block, which nothing reads any more (struct zv_save) */
void zb_saves(void)
{
    struct zv_hdr *h = (struct zv_hdr *)Z.a.vol;
    if (!h->ndisk)
        return;
    u32 at = (sizeof *h + 3) & ~3u, end = h->save_end;
    for (int i = 0; i < NRAM; i++) {
        const char *n = ramf[i].name;
        u32 c = 0;
        if (!n || !c_TypeOfMem((u32)n))
            continue;
        while (c < ramf[i].nlen && n[c] != ':')
            c++;
        int d = zv_same(n, c, "SYS") ? 0 : zv_named(h, n, c);
        if (c >= ramf[i].nlen || d < 0)
            continue;                   /* RAM:, ENV:, ... */
        struct zv_save s = { (u16)d, ramf[i].gone ? ZVS_GONE : ramf[i].dir ? ZVS_DIR : ZVS_FILE, ramf[i].nlen - c - 1,
                             ramf[i].gone || ramf[i].dir ? 0 : ramf[i].size };
        u32 room = end - at, half = 0;
        for (int k = 0; zr_how == ZH_STOPPED && k < NFILES; k++)
            half |= files[k].used && files[k].ram == i + 1;     /* open when it was stopped: maybe half written */
        if (half || room < sizeof s + s.nlen + 8 || s.size > room - sizeof s - s.nlen - 8 ||
            (s.size && (!c_TypeOfMem(ramf[i].buf) || !c_TypeOfMem(ramf[i].buf + s.size - 1)))) {
            h->lost++;
            say3("ZINE: ", n, ", written by the program, could not be kept\n");
            continue;
        }
        u8 *p = (u8 *)h + at;
        zmemcpy(p, &s, sizeof s);
        zmemcpy(p + sizeof s, n + c + 1, s.nlen);
        zmemcpy(p + sizeof s + s.nlen, (const void *)ramf[i].buf, s.size);
        at += (sizeof s + s.nlen + s.size + 3) & ~3u;
        h->nsave++;
    }
}

/* SetProtection(name, mask), SetComment(name, comment), SetFileDate(name, date) (d29 16.24): a file's attributes. The
 * session's files are its own copies and nothing goes back to the disk (16.9), so the attribute is not kept: DOSTRUE
 * when the file (or directory) is there, else 0 with ERROR_OBJECT_NOT_FOUND. Elude's Shake Off The Dust saves its
 * settings at its end and protects the file. */
u32 c_SetAttr(const char *name)
{
    u32 ent = 0;
    int r = -1, nodev = 0;
    if (name && locate(name, &ent, &r, &nodev))
        return (u32)-1;
    Z.ioerr = 205;                      /* ERROR_OBJECT_NOT_FOUND */
    return 0;
}

/* ---- dos locks and directories (16.13): Lock, UnLock, DupLock, Examine, ExNext, Info, CurrentDir, ParentDir,
 * DupLockFromFH, OpenFromLock, ExamineFH, NameFromLock, SameLock, ParentOfFH, on the volume's files and directories,
 * ZINE's memory files and RAM:'s top (the autodocs; FileLock 20 bytes, FileInfoBlock 260, InfoData 36). A lock is a
 * FileLock in the program's memory, its BPTR given; ZINE keeps which are its own, so a lock it never gave is refused
 * (ERROR_INVALID_LOCK). ExNext lists a directory of the volume as it was at the start (a file written during the
 * session into it is not listed; RAM:'s top and a folder CreateDir made list the memory files written there). ---- */
#define NLOCK 64
#define LK_VOL 1                        /* a volume entry (a file or a directory) */
#define LK_RAM 2                        /* a memory file */
#define LK_RAMDIR 3                     /* RAM:'s top */
#define ERROR_INVALID_LOCK 211
#define ERROR_NO_MORE_ENTRIES 232
#define ERROR_OBJECT_WRONG_TYPE 212
#define ERROR_OBJECT_NOT_FOUND 205
u32 zb_volnode(u32 k);                  /* bnext.c: disk k's volume in the DOS list, a BPTR */
static struct { u32 fl; u8 kind; u32 ent; } locks[NLOCK];       /* fl: the FileLock's address, 0 free */

static int lock_of(u32 lock)
{
    u32 a = lock << 2;
    for (int i = 0; lock && i < NLOCK; i++)
        if (locks[i].fl == a)
            return i;
    return -1;
}

static u32 lock_new(u8 kind, u32 ent, s32 mode)
{
    for (int i = 0; i < NLOCK; i++)
        if (!locks[i].fl) {
            u32 fl = zx_AllocMem(ZO_FileLock_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);
            if (!fl)
                break;
            *(u32 *)(fl + ZO_FileLock_fl_Key) = kind == LK_RAMDIR ? 0 : ent;
            *(s32 *)(fl + ZO_FileLock_fl_Access) = mode == -1 ? -1 : -2;    /* EXCLUSIVE_LOCK, else SHARED_LOCK */
            *(u32 *)(fl + ZO_FileLock_fl_Task) = Z.hport;
            if (((const struct zv_hdr *)Z.a.vol)->ndisk && kind == LK_VOL)
                *(u32 *)(fl + ZO_FileLock_fl_Volume) = zb_volnode(zv_disk((const void *)Z.a.vol, ent));
            locks[i].fl = fl, locks[i].kind = kind, locks[i].ent = ent;
            if (kind == LK_RAM)
                ramf[ent].open++;       /* not deleted while locked (ERROR_OBJECT_IN_USE) */
            return fl >> 2;
        }
    say3("ZINE: the program holds more than 64 locks at once (ZINE keeps 64): a Lock answered 0\n", "", "");
    Z.ioerr = 103;                      /* ERROR_NO_FREE_STORE */
    return 0;
}

static int is_ramdir(const char *name)
{
    const char *r = za_ram(name);
    return r && !*r;
}

/* Lock(name d1, mode d2) (-84) */
u32 c_Lock(const char *name, s32 mode)
{
    if (!name || !c_TypeOfMem((u32)name)) {
        Z.ioerr = ERROR_OBJECT_NOT_FOUND;
        return 0;
    }
    if (!*name)                         /* "": the current directory */
        return cd_ent == CD_RAM ? lock_new(LK_RAMDIR, 0, mode) :
               cd_ent & CD_DIR ? lock_new(LK_RAM, cd_ent & (NRAM - 1), mode) : lock_new(LK_VOL, cd_ent, mode);
    if (is_ramdir(cd_path(name)))
        return lock_new(LK_RAMDIR, 0, mode);
    u32 ent = 0;
    int r = -1, nodev = 0;
    int w = locate(name, &ent, &r, &nodev);
    if (w == 1)
        return lock_new(LK_RAM, (u32)r, mode);
    if (w == 2)
        return lock_new(LK_VOL, ent, mode);
    Z.ioerr = ERROR_OBJECT_NOT_FOUND;
    return 0;
}

/* CreateDir(name d1) (-120): a folder in memory, as the files a program writes (16.9), an exclusive lock on it; the
 * folder it lies in is not asked for, as Open asks for none */
u32 c_CreateDir(const char *name)
{
    char p[ZPATH], k[ZPATH];
    u32 ent;
    int r = -1, nodev = 0, m = -1;
    if (!name || !c_TypeOfMem((u32)name) || !*name) {
        Z.ioerr = 210;                  /* ERROR_INVALID_COMPONENT_NAME */
        return 0;
    }
    if (is_ramdir(cd_path(name)) || locate(name, &ent, &r, &nodev)) {
        Z.ioerr = 203;                  /* ERROR_OBJECT_EXISTS */
        return 0;
    }
    if (!za_expand(&assigns, cd_path(name), 0, p, sizeof p) || !key_of(p, k)) {
        Z.ioerr = 210;
        return 0;
    }
    if (stream_dev(p)) {
        Z.ioerr = 209;                  /* ERROR_ACTION_NOT_KNOWN: no disk */
        return 0;
    }
    if ((m = ram_find(k)) < 0 && (m = ram_new(k)) < 0)
        return 0;
    ramf[m].gone = 0, ramf[m].dir = 1;
    return lock_new(LK_RAM, (u32)m, -1);
}

/* UnLock(lock d1) (-90) */
void c_UnLock(u32 lock)
{
    int i = lock_of(lock);
    if (i < 0)
        return;
    if (locks[i].kind == LK_RAM && ramf[locks[i].ent].open)
        ramf[locks[i].ent].open--;
    if (Z.proc && *(u32 *)(Z.proc + ZO_Process_pr_CurrentDir) == lock)
        *(u32 *)(Z.proc + ZO_Process_pr_CurrentDir) = 0;    /* stays the current directory, as a name */
    zx_FreeMem(locks[i].fl, ZO_FileLock_SIZEOF);
    locks[i].fl = 0;
}

/* DupLock(lock d1) (-96): 0 duplicates to 0 (the volume's top, as AmigaDOS's 0 lock) */
u32 c_DupLock(u32 lock)
{
    if (!lock)
        return 0;
    int i = lock_of(lock);
    if (i < 0) {
        Z.ioerr = ERROR_INVALID_LOCK;
        return 0;
    }
    return lock_new(locks[i].kind, locks[i].ent, -2);
}

/* a FileInfoBlock for a lock's kind and entry */
static void fib_fill(u8 *fib, u8 kind, u32 ent)
{
    zmemset(fib, 0, ZO_FileInfoBlock_SIZEOF);
    const void *vol = (const void *)Z.a.vol;
    char *nm = (char *)fib + ZO_FileInfoBlock_fib_FileName;
    s32 type = -3;                      /* ST_FILE */
    u32 size = 0, prot = 0, *date = (u32 *)(fib + ZO_FileInfoBlock_fib_Date);
    if (kind == LK_VOL) {
        const struct zv_ent *e = zv_ent(vol, ent);
        int top = !ent || e->dir == 2;
        const char *src = ent ? e->name : ((const struct zv_hdr *)vol)->volname;
        u32 n = slen(src) < 107 ? slen(src) : 107;
        zmemcpy(nm, src, n);
        type = e->dir ? (top ? 1 : 2) : -3;     /* ST_USERDIR, ST_ROOT */
        size = e->size, prot = e->prot;
        date[0] = e->days, date[1] = e->mins, date[2] = e->ticks;
    } else {
        const char *src = "Ram Disk";
        if (kind == LK_RAM) {
            src = ramf[ent].name;
            for (const char *c = ramf[ent].name; *c; c++)
                if (*c == ':' || *c == '/')
                    src = c + 1;
            size = ramf[ent].size;
            type = ramf[ent].dir ? 2 : -3;      /* ST_USERDIR */
        } else
            type = 1;
        u32 n = slen(src) < 107 ? slen(src) : 107;
        zmemcpy(nm, src, n);
        c_DateStamp(date);
    }
    *(u32 *)(fib + ZO_FileInfoBlock_fib_DiskKey) = kind == LK_RAMDIR || (kind == LK_RAM && ramf[ent].dir) ? 0 : ent;
    *(s32 *)(fib + ZO_FileInfoBlock_fib_DirEntryType) = type;
    *(s32 *)(fib + ZO_FileInfoBlock_fib_EntryType) = type;
    *(u32 *)(fib + ZO_FileInfoBlock_fib_Protection) = prot;
    *(u32 *)(fib + ZO_FileInfoBlock_fib_Size) = size;
    *(u32 *)(fib + ZO_FileInfoBlock_fib_NumBlocks) = (size + 511) / 512;
}

/* Examine(lock d1, fib d2) (-102); a 0 lock is the volume's top */
u32 c_Examine(u32 lock, u8 *fib)
{
    int i = lock_of(lock);
    if ((lock && i < 0) || !fib || !c_TypeOfMem((u32)fib)) {
        Z.ioerr = ERROR_INVALID_LOCK;
        return 0;
    }
    fib_fill(fib, lock ? locks[i].kind : LK_VOL, lock ? locks[i].ent : 0);
    return (u32)-1;
}

/* ExNext(lock d1, fib d2) (-108): the entry after the one fib_DiskKey names (Examine leaves the directory's own key:
 * the first one then); ERROR_NO_MORE_ENTRIES at the end */
u32 c_ExNext(u32 lock, u8 *fib)
{
    int i = lock_of(lock);
    if ((lock && i < 0) || !fib || !c_TypeOfMem((u32)fib)) {
        Z.ioerr = ERROR_INVALID_LOCK;
        return 0;
    }
    u8 kind = lock ? locks[i].kind : LK_VOL;
    u32 dir = lock ? locks[i].ent : 0, key = *(u32 *)(fib + ZO_FileInfoBlock_fib_DiskKey);
    if (kind == LK_VOL) {
        const void *vol = (const void *)Z.a.vol;
        if (!zv_ent(vol, dir)->dir) {
            Z.ioerr = ERROR_OBJECT_WRONG_TYPE;
            return 0;
        }
        u32 after = key && key < ((const struct zv_hdr *)vol)->nent && zv_ent(vol, key)->parent == dir && key != dir ?
                    key : 0;
        u32 n = zv_next(vol, dir, after);
        if (n) {
            fib_fill(fib, LK_VOL, n);
            return (u32)-1;
        }
    } else if (kind == LK_RAM && !ramf[dir].dir) {
        Z.ioerr = ERROR_OBJECT_WRONG_TYPE;
        return 0;
    } else                              /* the memory files on RAM:'s top or in a folder; the key their index + 1 */
        for (u32 r = key; r < NRAM; r++)
            if (ram_in((int)r, kind == LK_RAM ? ramf[dir].name : 0)) {
                fib_fill(fib, LK_RAM, r);
                *(u32 *)(fib + ZO_FileInfoBlock_fib_DiskKey) = r + 1;
                return (u32)-1;
            }
    Z.ioerr = ERROR_NO_MORE_ENTRIES;
    return 0;
}

/* Info(lock d1, infoData d2) (-114): the volume, write-protected (writes go to memory), its blocks of 512 bytes */
u32 c_Info(u32 lock, u32 *id)
{
    if ((lock && lock_of(lock) < 0) || !id || !c_TypeOfMem((u32)id)) {
        Z.ioerr = ERROR_INVALID_LOCK;
        return 0;
    }
    const struct zv_hdr *h = (const struct zv_hdr *)Z.a.vol;
    zmemset(id, 0, 36);
    id[2] = 80;                         /* id_DiskState: ID_WRITE_PROTECTED */
    id[3] = h->size / 512;
    id[4] = h->size / 512;
    id[5] = 512;
    id[6] = 0x444F5300;                 /* ID_DOS_DISK */
    if (h->ndisk) {                     /* (d138) a floppy of a set: writes are kept */
        int i = lock_of(lock);
        u32 k = i >= 0 && locks[i].kind == LK_VOL ? zv_disk(h, locks[i].ent) : 0;
        id[1] = k, id[2] = 82;          /* id_UnitNumber; ID_VALIDATED */
        id[3] = 1758, id[4] = 1200;
        id[7] = zb_volnode(k);
    }
    return (u32)-1;
}

/* CurrentDir(lock d1) (-126): the old one back; 0 is the volume's top */
u32 c_CurrentDir(u32 lock)
{
    u32 old = *(u32 *)(Z.proc + ZO_Process_pr_CurrentDir);
    int i = lock_of(lock);
    if (!lock)
        cd_ent = 0;
    else if (i >= 0 && locks[i].kind == LK_RAMDIR)
        cd_ent = CD_RAM;
    else if (i >= 0 && locks[i].kind == LK_VOL && zv_ent((const void *)Z.a.vol, locks[i].ent)->dir)
        cd_ent = locks[i].ent;
    else if (i >= 0 && locks[i].kind == LK_RAM && ramf[locks[i].ent].dir)
        cd_ent = CD_DIR | locks[i].ent;
    else
        return old;                     /* not a directory ZINE gave: nothing changes */
    *(u32 *)(Z.proc + ZO_Process_pr_CurrentDir) = lock;
    return old;
}

/* ParentDir(lock d1) (-210): the directory it is in; 0 (IoErr 0) for the volume's top */
u32 c_ParentDir(u32 lock)
{
    int i = lock_of(lock);
    Z.ioerr = 0;
    if (!lock || i < 0) {
        if (lock)
            Z.ioerr = ERROR_INVALID_LOCK;
        return 0;
    }
    if (locks[i].kind == LK_VOL)
        return locks[i].ent && zv_ent((const void *)Z.a.vol, locks[i].ent)->dir != 2 ?
               lock_new(LK_VOL, zv_ent((const void *)Z.a.vol, locks[i].ent)->parent, -2) : 0;
    if (locks[i].kind == LK_RAM) {
        for (int d = 0; d < NRAM; d++)  /* in a folder CreateDir made */
            if (ramf[d].name && ramf[d].dir && ram_in((int)locks[i].ent, ramf[d].name))
                return lock_new(LK_RAM, (u32)d, -2);
        if (za_ram(ramf[locks[i].ent].name))
            return lock_new(LK_RAMDIR, 0, -2);
    }
    return locks[i].kind == LK_RAM ? lock_new(LK_VOL, 0, -2) : 0;
}

/* the lock kind and entry of an open file */
static int fh_obj(u32 fh, u8 *kind, u32 *ent)
{
    int s = slot_of(fh);
    if (s < 0 || files[s].sink)
        return 0;
    *kind = files[s].ram ? LK_RAM : LK_VOL;
    *ent = files[s].ram ? files[s].ram - 1u : files[s].ent;
    return 1;
}

/* DupLockFromFH(fh d1) (-372), ParentOfFH(fh d1) (-384), ExamineFH(fh d1, fib d2) (-390) */
u32 c_DupLockFromFH(u32 fh)
{
    u8 k;
    u32 e;
    return fh_obj(fh, &k, &e) ? lock_new(k, e, -2) : 0;
}
u32 c_ParentOfFH(u32 fh)
{
    u32 l = c_DupLockFromFH(fh), p = l ? c_ParentDir(l) : 0;
    c_UnLock(l);
    return p;
}
u32 c_ExamineFH(u32 fh, u8 *fib)
{
    u8 k;
    u32 e;
    if (!fh_obj(fh, &k, &e) || !fib || !c_TypeOfMem((u32)fib)) {
        Z.ioerr = ERROR_OBJECT_WRONG_TYPE;
        return 0;
    }
    fib_fill(fib, k, e);
    return (u32)-1;
}

/* OpenFromLock(lock d1) (-378): the file opened, the lock taken over (gone) */
u32 c_OpenFromLock(u32 lock)
{
    int i = lock_of(lock);
    if (i < 0 || locks[i].kind == LK_RAMDIR || (locks[i].kind == LK_RAM && ramf[locks[i].ent].dir) ||
        (locks[i].kind == LK_VOL && zv_ent((const void *)Z.a.vol, locks[i].ent)->dir)) {
        Z.ioerr = i < 0 ? ERROR_INVALID_LOCK : ERROR_OBJECT_WRONG_TYPE;
        return 0;
    }
    u32 fh = locks[i].kind == LK_RAM ? fh_new(0, 0, (int)locks[i].ent + 1) : fh_new(locks[i].ent, 0, 0);
    if (fh)
        c_UnLock(lock);
    return fh;
}

/* NameFromLock(lock d1, buffer d2, len d3) (-402): "VOLUME:dir/name", a memory file by its path, "Ram Disk:" */
u32 c_NameFromLock(u32 lock, char *buf, u32 len)
{
    int i = lock_of(lock);
    if ((lock && i < 0) || !buf || !len) {
        Z.ioerr = ERROR_INVALID_LOCK;
        return 0;
    }
    char t[ZPATH];
    u32 n = 0;
    u8 kind = lock ? locks[i].kind : LK_VOL;
    if (kind == LK_VOL) {
        const void *vol = (const void *)Z.a.vol;
        u32 pos = ZPATH - 1;
        t[pos] = 0;
        for (u32 e = lock ? locks[i].ent : 0, d = 0; e && d < 64 && zv_ent(vol, e)->dir != 2; e = zv_ent(vol, e)->parent, d++) {
            const struct zv_ent *en = zv_ent(vol, e);
            if (en->namelen + 1u > pos)
                goto long_;
            if (t[pos])
                t[--pos] = '/';
            pos -= en->namelen;
            zmemcpy(t + pos, en->name, en->namelen);
        }
        u32 dk = lock ? ((const struct zv_hdr *)vol)->root[zv_disk(vol, locks[i].ent)] : 0;
        const char *vn = dk ? zv_ent(vol, dk)->name : ((const struct zv_hdr *)vol)->volname;
        u32 vl = slen(vn);
        if (vl + 2 + (ZPATH - 1 - pos) > ZPATH)
            goto long_;
        char u[ZPATH];
        zmemcpy(u, vn, vl);
        u[vl] = ':';
        zmemcpy(u + vl + 1, t + pos, ZPATH - pos);
        n = slen(u);
        zmemcpy(t, u, n + 1);
    } else {
        const char *src = kind == LK_RAM ? ramf[locks[i].ent].name : "Ram Disk:";
        n = slen(src);
        if (n + 1 > ZPATH)
            goto long_;
        zmemcpy(t, src, n + 1);
    }
    if (n + 1 > len)
        goto long_;
    zmemcpy(buf, t, n + 1);
    return (u32)-1;
long_:
    Z.ioerr = 120;                      /* ERROR_LINE_TOO_LONG */
    if (len)
        buf[0] = 0;
    return 0;
}

/* SameLock(l1 d1, l2 d2) (-420): LOCK_SAME 0, LOCK_SAME_VOLUME 1, LOCK_DIFFERENT -1 */
s32 c_SameLock(u32 a, u32 b)
{
    int i = lock_of(a), j = lock_of(b);
    if (i < 0 || j < 0)
        return -1;
    if (locks[i].kind == locks[j].kind && locks[i].ent == locks[j].ent)
        return 0;
    if (locks[i].kind == LK_VOL && locks[j].kind == LK_VOL)     /* (d138: the disks of a set are volumes apart) */
        return zv_disk((const void *)Z.a.vol, locks[i].ent) == zv_disk((const void *)Z.a.vol, locks[j].ent) ? 1 : -1;
    return (locks[i].kind == LK_VOL) == (locks[j].kind == LK_VOL) ? 1 : -1;
}

/* AssignLock(name d1, lock d2) (-612), AssignLate and AssignPath(name d1, path d2) (-618, -624), AssignAdd(name d1,
 * lock d2) (-630), RemAssignList(name d1, lock d2) (-636): the assigns Execute's Assign sets (16.8), for this session.
 * A lock given to the first and the fourth is the assign's from then on (its path is kept, so it is unlocked here); a
 * path is taken as it is. No room or no such assign: FALSE, and the lock stays the caller's (16.26) */
static u32 as_set(const char *name, const char *path, int add)
{
    u32 n = name ? slen(name) : 0;
    if (n && name[n - 1] == ':')
        n--;
    if (path && slen(path) > ZA_PATHMAX) {
        Z.ioerr = 120;                  /* ERROR_LINE_TOO_LONG */
        return 0;
    }
    int e = za_set(&assigns, name, n, &path, path ? 1 : 0, add);
    if (e) {
        Z.ioerr = e == -ZE_NOSPC ? 103 : 120;   /* ERROR_NO_FREE_STORE */
        if (e == -ZE_NOSPC)
            say3("ZINE: no room for the assign ", name, " (8 names, 5 directories each)\n");
    }
    return e ? 0 : (u32)-1;
}
static struct za_assign *as_find(const char *name)
{
    u32 n = name ? slen(name) : 0;
    if (n && name[n - 1] == ':')
        n--;
    for (int i = 0; n && i < ZA_MAX; i++)
        if (assigns.a[i].name[0] && zv_same(name, n, assigns.a[i].name))
            return &assigns.a[i];
    Z.ioerr = ERROR_OBJECT_NOT_FOUND;
    return 0;
}
static u32 as_lock(const char *name, u32 lock, int add)
{
    char p[ZPATH];
    if (!c_NameFromLock(lock, p, sizeof p) || !as_set(name, p, add))
        return 0;
    c_UnLock(lock);
    return (u32)-1;
}
u32 c_AssignLock(const char *name, u32 lock) { return lock ? as_lock(name, lock, 0) : as_set(name, 0, 0); }
u32 c_AssignPath(const char *name, const char *path) { return path ? as_set(name, path, 0) : 0; }
u32 c_AssignAdd(const char *name, u32 lock) { return lock && as_find(name) ? as_lock(name, lock, 1) : 0; }
u32 c_RemAssignList(const char *name, u32 lock)
{
    struct za_assign *a = as_find(name);
    for (u32 i = 0; a && lock && i < a->n; i++) {
        u32 l = c_Lock(a->tgt[i], -2);
        int hit = l && !c_SameLock(l, lock);
        c_UnLock(l);
        if (!hit)
            continue;
        for (a->n--; i < a->n; i++)
            zmemcpy(a->tgt[i], a->tgt[i + 1], sizeof a->tgt[i]);
        if (!a->n)
            a->name[0] = 0;
        return (u32)-1;
    }
    return 0;
}

/* ---- LoadSeg and overlays (docs/d29-zine.md 16.6; the Guru Book 17.1.76, 19.3.2.2, 22.2.10; the AmigaDOS Manual's
 * "hunk_overlay"). LoadSeg(name) loads a program of the volume. An overlaid one (its root, then HUNK_OVERLAY) is
 * loaded as AmigaOS leaves it for its overlay supervisor: the root's hunks, a hunk table (its header's table size +
 * 1 longwords, the root's segments in it, the rest 0), a copy of the overlay block from its third longword, and the
 * file kept open at the first byte after the block (where AmigaOS 1.x's loader, reading in order, stopped). With the
 * overlay mark $0000ABCD at the first hunk's offset 4, offsets 8, 12, 16 and 20 of its data get the handle (BPTR), the
 * table copy (APTR), the hunk table (BPTR) and the process's global vector. LoadSeg(NULL, table, handle) loads the
 * node at the handle's position into the table (zh_load_node) and leaves the handle after its HUNK_BREAK. The file
 * is the volume's copy (the whole program is in memory), so a node loads from memory. ---- */
#define NOVL 4                          /* overlaid programs at once (the program, and what it loads itself) */
static struct { u32 root, tab, tabn, ovl, ovlsize, fh, slot, ent; } ovls[NOVL];
#define ERROR_FILE_NOT_OBJECT 121       /* dos/dos.h (NDK 3.2) */
#define ERROR_BAD_HUNK 235

static void say3(const char *a, const char *b, const char *c)
{
    zb_out(a, slen(a));
    zb_out(b, slen(b));
    zb_out(c, slen(c));
}

static void say_at(const char *a, u32 v, const char *c)
{
    char n[11];
    int i = 10;
    n[10] = 0;
    do
        n[--i] = (char)('0' + v % 10), v /= 10;
    while (v && i);
    say3(a, n + i, c);
}

static u32 unload(u32 seg)
{
    for (int k = 0; k < NOVL; k++)
        if (seg && ovls[k].root == seg) {
            u32 sl = ovls[k].slot;      /* closed only if the program has not closed it (the slot reused) */
            if (files[sl].used && files[sl].fh == ovls[k].fh << 2 && files[sl].ent == ovls[k].ent)
                c_Close(ovls[k].fh);
            zx_FreeMem(ovls[k].tab, ovls[k].tabn * 4);
            zx_FreeMem(ovls[k].ovl, ovls[k].ovlsize);
            ovls[k].root = 0;
        }
    for (u32 n = 0; seg && n < 65536; n++) {   /* bounded: a looped list ends here */
        u32 a = (seg << 2) - 4, next = *(u32 *)(a + 4);
        zx_FreeMem(a, *(u32 *)a);
        seg = next;
    }
    return 1;
}

int zb_ovl_root(u32 ent, const u8 *f, const struct zh_info *inf, const struct zh_seg *work, u32 seg,
                const char *name)
{
    int k = 0;
    while (k < NOVL && ovls[k].root)
        k++;
    if (k == NOVL) {
        say3("ZINE: ", name, " is a fifth overlaid program loaded at once: ZINE keeps 4\n");
        return -ZE_NOMEM;
    }
    u32 tabn = inf->tabsize + 1, osz = inf->ovl_words * 4;     /* tabsize <= ZH_MAXTAB: no wrap */
    u32 tab = zx_AllocMem(tabn * 4, MEMF_PUBLIC | MEMF_CLEAR);
    u32 ov = tab ? zx_AllocMem(osz, MEMF_PUBLIC) : 0;
    u32 fh = ov ? fh_new(ent, 0, 0) : 0;
    if (!fh) {
        if (ov)
            zx_FreeMem(ov, osz);
        if (tab)
            zx_FreeMem(tab, tabn * 4);
        say3("ZINE: ", name, ov ? "'s overlay file: no free file handle (ZINE has 16)\n"
                                : "'s overlay tables: not enough memory\n");
        return -ZE_NOMEM;
    }
    zh_table(inf, work, (zu8 *)tab, tabn);
    zmemcpy((void *)ov, f + inf->ovl, osz);
    files[*(u32 *)((fh << 2) + 36)].pos = inf->end;
    ovls[k].root = seg, ovls[k].tab = tab, ovls[k].tabn = tabn, ovls[k].ovl = ov, ovls[k].ovlsize = osz;
    ovls[k].fh = fh, ovls[k].slot = *(u32 *)((fh << 2) + 36), ovls[k].ent = ent;
    u32 code = work[0].addr + 8;
    if (work[0].size >= 8 + 24 && *(u32 *)(code + 4) == 0xABCDu) {
        *(u32 *)(code + 8) = fh;
        *(u32 *)(code + 12) = ov;
        *(u32 *)(code + 16) = tab >> 2;
        *(u32 *)(code + 20) = *(u32 *)((u32)Z.proc + ZO_Process_pr_GlobVec);
    } else
        say3("ZINE: ", name, " has overlays but no overlay header ($0000ABCD at its start + 4): its overlay "
             "handle and tables were not written into it\n");
    return 0;
}

static u32 load_seg(const char *name, u32 tab, u32 fh)
{
    const void *vol = (const void *)Z.a.vol;
    u32 ent = 0, start = 0, fsize = 0;
    const zu8 *f = 0;
    int i = -1, k = 0;
    if (name) {                         /* a file of the volume or of RAM: (16.8), assigns followed */
        int e = prog_bytes(name, &f, &fsize, &ent);
        if (e) {
            if (e != -ZE_NOMEM)         /* (else said) */
                say3("ZINE: no file ", name, "\n");
            Z.ioerr = e == -ZE_NOMEM ? 103 : 205;       /* ERROR_OBJECT_NOT_FOUND */
            return 0;
        }
    } else {
        while (k < NOVL && !(ovls[k].root && tab - (ovls[k].tab >> 2) < ovls[k].tabn))
            k++;                        /* (from a later entry on: a packed program's, d57 29.35) */
        i = slot_of(fh);
        if (k == NOVL || i < 0 || files[i].sink) {
            say3("ZINE: ", Z.blk->name, " loads an overlay part with a hunk table or file ZINE did not give it\n");
            Z.ioerr = ERROR_BAD_HUNK;
            return 0;
        }
        ent = files[i].ent, start = files[i].pos;
        const struct zv_ent *e = zv_ent(vol, ent);
        f = (const zu8 *)vol + e->off, fsize = e->size;
        if (e->nx && prog_read(ent, &f)) {      /* (16.62: a part of a program that stayed on the disk) */
            Z.ioerr = 103;
            return 0;
        }
    }
    const char *who = name ? name : Z.blk->name;
    struct zh_info inf;
    char msg[160];
    if (name ? zh_check(f, fsize, who, &inf, msg, sizeof msg) : zh_node(f, fsize, start, who, &inf, msg, sizeof msg)) {
        say3("ZINE: ", msg, "");
        if (!name)
            say_at(" (the overlay part at byte ", start, ")");
        say3("\n", "", "");
        Z.ioerr = name ? ERROR_FILE_NOT_OBJECT : ERROR_BAD_HUNK;
        return 0;
    }
    u32 wsize = inf.nhunks * sizeof(struct zh_seg) + 8, seg = 0;
    struct zh_seg *work = (struct zh_seg *)zx_AllocMem(wsize, MEMF_PUBLIC);
    struct zh_ops ops = { zb_hunk_alloc, zb_hunk_free, 0 };
    if (name && inf.ovl && ent == ~0u) {    /* the overlay handle is a volume file's: not a memory file's */
        say3("ZINE: ", name, " is overlaid: ZINE loads overlaid programs from the program's own files, not from ones it wrote\n");
        if (work)
            zx_FreeMem((u32)work, wsize);
        Z.ioerr = ERROR_FILE_NOT_OBJECT;
        return 0;
    }
    int r = !work ? -ZE_NOMEM : name ? zh_load(f, fsize, &inf, &ops, work, &seg)
          : zh_load_node(f, fsize, &inf, &ops, work, (zu8 *)(tab << 2), ovls[k].tabn - (tab - (ovls[k].tab >> 2)), &seg);
    if (!r && name && inf.ovl && zb_ovl_root(ent, f, &inf, work, seg, name)) {
        unload(seg);
        if (work)
            zx_FreeMem((u32)work, wsize);
        Z.ioerr = 103;
        return 0;                       /* zb_ovl_root said why */
    }
    if (work)
        zx_FreeMem((u32)work, wsize);
    if (r) {
        u32 need = inf.bytes[0] + inf.bytes[1] + inf.bytes[2];
        if (r == -ZE_NOMEM)
            say_at("ZINE: not enough memory to load ", need, " bytes of ");
        else
            say3("ZINE: cannot load ", "", "");
        say3(who, name ? "" : "'s overlay part", "");
        if (!name)
            say_at(" at byte ", start, "");
        say3(r == -ZE_NOMEM ? "\n" : " (it relocates to a hunk not loaded, or lies outside its hunk table)\n", "", "");
        Z.ioerr = r == -ZE_NOMEM ? 103 : ERROR_BAD_HUNK;
        return 0;
    }
    if (!name)
        files[i].pos = inf.end;
    extern void zx_CacheClearU(void);
    zx_CacheClearU();                   /* code was written (CLAUDE.md) */
    return seg;
}

u32 c_LoadSeg(const char *name, u32 tab, u32 fh)
{
    u32 seg = load_seg(name, tab, fh);
    prog_done();
    return seg;
}

u32 c_UnLoadSeg(u32 seg)
{
    return seg ? unload(seg) : 0;
}

u32 c_Write(u32 fh, const char *buf, s32 n)
{
    int fs = slot_of(fh);
    if (fs >= 0 && n >= 0) {
        if (files[fs].ram) {            /* a memory file keeps it (16.8, 16.9) */
            u32 k = ram_write(files[fs].ram - 1, files[fs].pos, buf, (u32)n);
            if (k != (u32)-1)
                files[fs].pos += k;
            return k;
        }
        if (files[fs].sink)
            return (u32)n;              /* NIL: */
        Z.ioerr = 223;                  /* ERROR_WRITE_PROTECTED: a volume file opened to be read */
        return (u32)-1;
    }
    if (fh != Z.out_fh || n < 0) {
        Z.ioerr = 114;                  /* ERROR_OBJECT_WRONG_TYPE: not a handle ZINE gave */
        return (u32)-1;
    }
    return zb_text(buf, (u32)n);
}



/* a program's text (a command, a name) in the output: at most 100 bytes, up to its 0, from the program's own memory
 * only; a byte outside the printable ones as '?'. 0 when p is no text ZINE can read (outside the program's memory) */
int zb_say_text(const char *pre, u32 p, const char *post)
{
    if (!p || !c_TypeOfMem(p))
        return 0;
    zb_out(pre, slen(pre));
    const u8 *t = (const u8 *)p;
    u32 n = 0;
    for (; n < 100 && t[n] && c_TypeOfMem(p + n); n++) {
        char c = t[n] >= 32 && t[n] < 127 ? (char)t[n] : t[n] >= 160 ? (char)t[n] : '?';
        zb_out(&c, 1);
    }
    if (n == 100 && t[n])
        zb_out("...", 3);
    zb_out(post, slen(post));
    return 1;
}

/* ---- dos Execute (-222; docs/d29-zine.md 16.7, 16.8, 16.11). ZINE has no shell. A command that names a program
 * file (the program's folder and its subfolders, C:, the assigns; any case) is run for real, on the same task as the
 * Shell would (synchronously, also after "run": ZINE runs one task): loaded, its arguments in a0/d0, its own stack
 * (a "$STACK:" cookie in the file, else the CLI's default), pr_CLI's fields its own, its Input() and Output() the
 * redirections, unloaded after; Execute answers DOSTRUE and the return code is IoErr() and cli_ReturnCode (cli_Result2
 * the command's IoErr). An Assign ZINE does itself (zpath.h). A command of AmigaOS's Shell or C: (zx_known) is not run
 * and answered as done (demos Execute side jobs: "run >nil: setpatch", "stack"); a name that is no file: DOSFALSE and
 * ERROR_OBJECT_NOT_FOUND, as the autodoc's "successful in finding and starting the specified program". ---- */
#define ZX_DEPTH 8                      /* commands running inside one another at once */
#define ZX_STACKMIN 8192u               /* ZINE's own calls run on the program's stack too */
#define ZX_STACKMAX (1u << 20)
u32 zb_segsp, zb_depth;                 /* blobs.S: the stack of the innermost command's caller; commands running */
u32 zb_runseg(u32 pc, u32 usp, u32 d0, u32 a0, u32 a3);    /* blobs.S: d0 the command's return code */
extern const u8 zb_segret[];
static const char *cur_name;            /* the program now running (the one whose Execute is answered) */

static void say_n(const char *t, u32 n)     /* n bytes of a text in the program's memory, at most 100 */
{
    for (u32 i = 0; i < n && i < 100; i++) {
        u8 b = (u8)t[i];
        char c = b >= 32 && b < 127 ? (char)b : b >= 160 ? (char)b : '?';
        zb_out(&c, 1);
    }
    if (n > 100)
        zb_out("...", 3);
}

/* a "$STACK:n" cookie in the program's file (the form later Shells read): n bytes, else 0 */
static u32 stack_cookie(const zu8 *f, u32 n)
{
    static const char k[] = "$STACK:";
    for (u32 i = 0; i + 8 <= n; i++) {
        u32 j = 0;
        while (j < 7 && f[i + j] == (zu8)k[j])
            j++;
        if (j < 7)
            continue;
        u32 v = 0, d = 0;
        for (i += 7; i < n && d < 8 && f[i] >= '0' && f[i] <= '9'; i++, d++)
            v = v * 10 + (f[i] - '0');
        return d ? v : 0;
    }
    return 0;
}

/* the process's fields a command gets its own of, saved and put back around it */
static const u16 pofs[] = { ZO_Process_pr_Task + ZO_Task_tc_SPLower, ZO_Process_pr_Task + ZO_Task_tc_SPUpper,
    ZO_Process_pr_Task + ZO_Task_tc_SPReg, ZO_Process_pr_StackSize, ZO_Process_pr_StackBase, ZO_Process_pr_ReturnAddr,
    ZO_Process_pr_Arguments, ZO_Process_pr_CIS, ZO_Process_pr_COS };
static const u8 cofs[] = { ZO_CommandLineInterface_cli_Module, ZO_CommandLineInterface_cli_CommandName,
    ZO_CommandLineInterface_cli_CurrentInput, ZO_CommandLineInterface_cli_CurrentOutput };
#define NPOFS (sizeof pofs / sizeof pofs[0])
#define NCOFS (sizeof cofs / sizeof cofs[0])

/* the program file c names, run (found as where): DOSTRUE with its return code in *rc, or DOSFALSE (said) */
static u32 run_file(const struct zx_cmd *c, const char *line, const char *where, u32 out, u32 *rc)
{
    const zu8 *f;
    u32 fsize, ent;
    u8 *pr = (u8 *)Z.proc;
    u32 cli = *(u32 *)(pr + ZO_Process_pr_CLI) << 2;
    u32 size = prog_bytes(where, &f, &fsize, &ent) ? 0 : stack_cookie(f, fsize);
    if (!size)
        size = *(u32 *)(cli + ZO_CommandLineInterface_cli_DefaultStack) * 4;
    size = size < ZX_STACKMIN ? ZX_STACKMIN : size > ZX_STACKMAX ? ZX_STACKMAX : (size + 3) & ~3u;
    u32 seg = c_LoadSeg(where, 0, 0);   /* says why when it cannot */
    if (!seg)
        return 0;
    u32 fin = 0, fout = 0;
    if (c->in[0] && !(fin = c_Open(c->in, MODE_OLDFILE)))
        say3("ZINE: the command's input ", c->in, " cannot be opened\n");
    else if (c->out[0] && !(fout = c_Open(c->out, c->append ? MODE_READWRITE : MODE_NEWFILE)))
        say3("ZINE: the command's output ", c->out, " cannot be opened\n");
    u32 sp = (!c->in[0] || fin) && (!c->out[0] || fout) ? zx_AllocMem(size, MEMF_PUBLIC) : 0;
    u32 blk = sp ? zx_AllocMem(256 + c->arglen + 2, MEMF_PUBLIC | MEMF_CLEAR) : 0;
    if (!blk) {
        if (sp)
            zx_FreeMem(sp, size);
        if ((!c->in[0] || fin) && (!c->out[0] || fout))
            say_at("ZINE: no memory for the command's stack of ", size, " bytes\n");
        if (fin)
            c_Close(fin);
        if (fout)
            c_Close(fout);
        c_UnLoadSeg(seg);
        Z.ioerr = 103;                  /* ERROR_NO_FREE_STORE */
        return 0;
    }
    if (fout && c->append)
        c_Seek(fout, 0, 1);             /* ">>": at the end (OFFSET_END) */
    u8 *bs = (u8 *)blk;                 /* the command's name as a BSTR, then its arguments ending in "\n" */
    u32 nl = slen(c->name) > 255 ? 255 : slen(c->name);
    bs[0] = (u8)nl;
    zmemcpy(bs + 1, c->name, nl);
    char *args = (char *)blk + 256;
    zmemcpy(args, line + c->args, c->arglen);
    args[c->arglen] = '\n';
    u32 sv[NPOFS + NCOFS + 4];
    for (u32 i = 0; i < NPOFS; i++)
        sv[i] = *(u32 *)(pr + pofs[i]);
    for (u32 i = 0; i < NCOFS; i++)
        sv[NPOFS + i] = *(u32 *)(cli + cofs[i]);
    sv[NPOFS + NCOFS] = Z.cur_in, sv[NPOFS + NCOFS + 1] = Z.cur_out;
    u32 cin = fin ? fin : c_Input(), cout = fout ? fout : out ? out : c_Output();
    Z.cur_in = cin == Z.in_fh ? 0 : cin, Z.cur_out = cout == Z.out_fh ? 0 : cout;
    /* PROGDIR: the command's own folder while it runs (where's part before its name) */
    int pi = -1;
    for (int i = 0; i < ZA_MAX; i++)
        if (assigns.a[i].name[0] && zv_same(assigns.a[i].name, slen(assigns.a[i].name), "PROGDIR"))
            pi = i;
    struct za_assign old;
    if (pi >= 0)
        zmemcpy(&old, &assigns.a[pi], sizeof old);
    char dir[ZA_PATHMAX + 1];
    u32 dl = 0;
    for (u32 i = 0; where[i]; i++)
        if (where[i] == '/' || where[i] == ':')
            dl = where[i] == ':' ? i + 1 : i;
    if (dl > ZA_PATHMAX)
        dl = 0;
    zmemcpy(dir, dl ? where : "SYS:", dl ? dl : 5);
    dir[dl ? dl : 4] = 0;
    const char *dp = dir;
    if (za_set(&assigns, "PROGDIR", 7, &dp, 1, 0))
        say3("ZINE: no room for PROGDIR: as the command's folder (ZINE keeps 8 assigns): it stays ", Z.blk->name,
             "'s\n");
    u32 usp = sp + size - 8;
    ((u32 *)usp)[0] = (u32)zb_segret;   /* the command's rts comes back here; 4(sp) the stack's size */
    ((u32 *)usp)[1] = size;
    *(u32 *)(pr + pofs[0]) = sp, *(u32 *)(pr + pofs[1]) = sp + size, *(u32 *)(pr + pofs[2]) = usp;
    *(u32 *)(pr + ZO_Process_pr_StackSize) = size;
    *(u32 *)(pr + ZO_Process_pr_StackBase) = (sp + size) >> 2;
    *(u32 *)(pr + ZO_Process_pr_ReturnAddr) = usp + 4;
    *(u32 *)(pr + ZO_Process_pr_Arguments) = (u32)args;
    *(u32 *)(pr + ZO_Process_pr_CIS) = cin, *(u32 *)(pr + ZO_Process_pr_COS) = cout;
    *(u32 *)(cli + ZO_CommandLineInterface_cli_Module) = seg;
    *(u32 *)(cli + ZO_CommandLineInterface_cli_CommandName) = blk >> 2;
    *(u32 *)(cli + ZO_CommandLineInterface_cli_CurrentInput) = cin;
    *(u32 *)(cli + ZO_CommandLineInterface_cli_CurrentOutput) = cout;
    const char *caller = cur_name;
    cur_name = c->name;
    u32 osp = zb_segsp;
    Z.ioerr = 0;
    zb_depth++;
    *rc = zb_runseg((seg << 2) + 4, usp, c->arglen + 1, (u32)args, seg << 2);
    zb_depth--;
    zb_segsp = osp;
    cur_name = caller;
    u32 res2 = Z.ioerr;
    /* as the Shell: what cli_Module holds now is unloaded, not the seglist loaded. A decruncher hands its unpacked
     * hunks over there and unlinks its own first hunk (CrunchMania's, The Black Lotus' Tint and Captured Dreams: their
     * parts' hunks stayed and the fourth found no chip RAM); 0 when the command keeps itself */
    u32 mod = *(u32 *)(cli + ZO_CommandLineInterface_cli_Module);
    for (u32 i = 0; i < NPOFS; i++)
        *(u32 *)(pr + pofs[i]) = sv[i];
    for (u32 i = 0; i < NCOFS; i++)
        *(u32 *)(cli + cofs[i]) = sv[NPOFS + i];
    Z.cur_in = sv[NPOFS + NCOFS], Z.cur_out = sv[NPOFS + NCOFS + 1];
    if (pi >= 0)
        zmemcpy(&assigns.a[pi], &old, sizeof old);
    else
        za_set(&assigns, "PROGDIR", 7, 0, 0, 0);
    if (mod && c_TypeOfMem(mod << 2))
        c_UnLoadSeg(mod);
    zx_FreeMem(sp, size);
    zx_FreeMem(blk, 256 + c->arglen + 2);
    if (fin)
        c_Close(fin);
    if (fout)
        c_Close(fout);
    *(u32 *)(cli + ZO_CommandLineInterface_cli_ReturnCode) = *rc;
    *(u32 *)(cli + ZO_CommandLineInterface_cli_Result2) = res2;
    Z.ioerr = *rc;
    return (u32)-1;
}

/* RunCommand(seg d1, stack d2, args d3, len d4) (-504; 16.70): a program loaded by the caller, on a stack of its own in the
 * caller's process; the CLI, PROGDIR: and the segments stay the caller's business. Its return code; -1 when there is no
 * memory for the stack (or too many run inside one another) */
u32 c_RunCommand(u32 seg, u32 stack, u32 args, u32 len)
{
    u8 *pr = (u8 *)Z.proc;
    u32 size = stack < ZX_STACKMIN ? ZX_STACKMIN : stack > ZX_STACKMAX ? ZX_STACKMAX : (stack + 3) & ~3u;
    u32 sp = seg && zb_depth < ZX_DEPTH ? zx_AllocMem(size, MEMF_PUBLIC) : 0;
    if (!sp) {
        Z.ioerr = 103;                  /* ERROR_NO_FREE_STORE */
        return (u32)-1;
    }
    u32 sv[NPOFS], usp = sp + size - 8, osp = zb_segsp;
    for (u32 i = 0; i < NPOFS; i++)
        sv[i] = *(u32 *)(pr + pofs[i]);
    ((u32 *)usp)[0] = (u32)zb_segret;
    ((u32 *)usp)[1] = size;
    *(u32 *)(pr + pofs[0]) = sp, *(u32 *)(pr + pofs[1]) = sp + size, *(u32 *)(pr + pofs[2]) = usp;
    *(u32 *)(pr + ZO_Process_pr_StackSize) = size;
    *(u32 *)(pr + ZO_Process_pr_StackBase) = (sp + size) >> 2;
    *(u32 *)(pr + ZO_Process_pr_ReturnAddr) = usp + 4;
    *(u32 *)(pr + ZO_Process_pr_Arguments) = args;
    zb_depth++;
    u32 rc = zb_runseg((seg << 2) + 4, usp, len, args, seg << 2);
    zb_depth--;
    zb_segsp = osp;
    for (u32 i = 0; i < NPOFS; i++)
        *(u32 *)(pr + pofs[i]) = sv[i];
    zx_FreeMem(sp, size);
    return rc;
}

/* one line of an Execute: DOSTRUE (done, run, or answered as done) or DOSFALSE; *stop when the rest is not run,
 * *next where the next line starts */
static u32 exec_rc;                     /* the last command's return code (SystemTagList's answer) */
static u32 exec_line(const char *line, u32 n, u32 out, int *stop, u32 *next)
{
    struct zx_cmd c;
    int r = zx_parse(line, n, &c);
    *next = c.next ? c.next : n;
    u32 ln = c.next && line[c.next - 1] == '\n' ? c.next - 1 : c.next;
    if (!r)
        return (u32)-1;                 /* blanks, a comment */
    say3("ZINE: ", cur_name, " asked dos Execute to run \"");
    say_n(line, ln);
    say3("\"", "", "");
    if (r < 0) {
        say3(": a name or file longer than 95 bytes, or a < or > with no file: answered as failed\n", "", "");
        Z.ioerr = 120;                  /* ERROR_LINE_TOO_LONG */
        *stop = 1;
        return 0;
    }
    struct za_cmd ac;
    int a = za_parse(line + c.at, ln - c.at, &ac);
    if (a > 0 && !za_apply(&assigns, &ac)) {
        say3(": done by ZINE itself (", ac.name, ":");
        if (!ac.n)
            say3(" removed)\n", "", "");
        else {
            say3(ac.add ? " also " : " is now ", "", "");
            for (u32 i = 0; i < ac.n; i++)
                say3(i ? ", " : "", ac.dir[i], "");
            say3(")\n", "", "");
        }
        return (u32)-1;
    }
    if (a) {
        say3(a > 0 ? ": an Assign ZINE has no room for (8 names, 5 directories each), answered as done\n"
                   : ": an Assign ZINE does not do (it does NAME: DIR..., ADD and REMOVE), answered as done\n", "", "");
        return (u32)-1;
    }
    if (zx_known(c.name)) {
        say3(": not run (ZINE has no shell), answered as done\n", "", "");
        return (u32)-1;
    }
    char where[ZPATH];
    one_disk = 1;
    int found = zb_file_exists(c.name, where, sizeof where);
    int sep = 0;
    for (const char *s = c.name; *s; s++)
        sep |= *s == ':' || *s == '/';
    if (!found && !sep) {               /* a plain name: the current folder (the program's), then C: */
        char p[ZPATH];
        zmemcpy(p, "C:", 2);
        zmemcpy(p + 2, c.name, slen(c.name) + 1);
        found = zb_file_exists(p, where, sizeof where);
    }
    one_disk = 0;
    if (!found)
        found = zb_file_exists(c.name, where, sizeof where);
    if (!found) {
        say3(": no program ", c.name, sep ? " (a Shell says \"" : " in its folder or C: (a Shell says \"");
        say3(c.name, ": Unknown command\"), answered as failed\n", "");
        Z.ioerr = 205;                  /* ERROR_OBJECT_NOT_FOUND */
        *stop = 1;
        return 0;
    }
    if (zb_depth >= ZX_DEPTH) {
        say3(": ZINE runs at most 8 commands inside one another, answered as failed\n", "", "");
        Z.ioerr = 103;
        *stop = 1;
        return 0;
    }
    say3(": runs ", where, c.run ? " (after run, but to its end before the program goes on: ZINE runs one task)\n"
                                 : "\n");
    u32 rc = 0;
    if (!run_file(&c, line, where, out, &rc)) {
        say3("ZINE: ", c.name, " not started: answered as failed\n");
        *stop = 1;
        return 0;
    }
    exec_rc = rc;
    say3("ZINE: the command ", c.name, " ended with return code ");
    say_at("", rc, "; ");
    say3(cur_name, " goes on\n", "");
    if ((s32)rc >= (s32)*(u32 *)((*(u32 *)((u8 *)Z.proc + ZO_Process_pr_CLI) << 2) + ZO_CommandLineInterface_cli_FailLevel))
        *stop = 1;                      /* as the Shell: a return code at the fail level ends the commands */
    return (u32)-1;
}

u32 c_Execute(u32 cmd, u32 in, u32 out)
{
    if (!cur_name)
        cur_name = Z.blk->name;
    u32 n = 0;                          /* the text within the program's memory only */
    if (cmd && c_TypeOfMem(cmd))
        while (n < 512 && c_TypeOfMem(cmd + n) && ((const u8 *)cmd)[n])
            n++;
    if (!n) {
        say3("ZINE: ", cur_name, " asked dos Execute to run ");
        if (!zb_say_text("\"", cmd, "\""))
            say3("no text it could read", "", "");
        if (in)
            say3(" (its commands from a file)", "", "");
        say3(": not run (ZINE has no shell), answered as done\n", "", "");
        return (u32)-1;
    }
    u32 ok = (u32)-1;
    int stop = 0;
    for (u32 at = 0; at < n && !stop;) {
        u32 next;
        ok = exec_line((const char *)cmd + at, n - at, out, &stop, &next);
        at += next;
    }
    if (in && !stop)
        say3("ZINE: ", cur_name, "'s Execute names a file to read more commands from: not read (ZINE has no shell)\n");
    return ok;
}

/* SystemTagList(command d1, tags d2) (-606; 16.28): Execute's way, but the answer is the command's return code, -1 when it did
 * not start. SYS_Asynch (0x80000023) runs to its end as well, and closes SYS_Input and SYS_Output */
u32 c_SystemTagList(u32 cmd, zu32 *tags)
{
    u32 in = c_GetTagData(0x80000021u, 0, tags), out = c_GetTagData(0x80000022u, 0, tags);
    exec_rc = 0;
    u32 ok = c_Execute(cmd, 0, out);
    if (ok && c_GetTagData(0x80000023u, 0, tags)) {
        if (in)
            c_Close(in);
        if (out && out != in)
            c_Close(out);
    }
    return ok ? exec_rc : (u32)-1;
}

/* dos CreateNewProc and CreateProc: btask.c (d29 16.16) */
u32 zb_ioerr_set(u32 e) { return Z.ioerr = e; }

u32 c_PutStr(const char *s)
{
    if (Z.cur_out)                      /* a command's redirected output (16.11) */
        return c_Write(Z.cur_out, s, (s32)slen(s)) == (u32)-1 ? (u32)-1 : 0;
    zb_text(s, slen(s));
    return 0;
}

u32 c_FPuts(u32 fh, const char *s)
{
    return c_Write(fh, s, (s32)slen(s)) == (u32)-1 ? (u32)-1 : 0;
}

u32 c_FPutC(u32 fh, u32 c)
{
    char ch = (char)c;
    return c_Write(fh, &ch, 1) == (u32)-1 ? (u32)-1 : (c & 0xFF);
}

/* FGetC, UnGetC, FGets (d29 16.24): ZINE's files have no buffer of their own, so these read through Read (a byte at a
 * time) and UnGetC steps the file back by one (Seek): enough for a program that reads a text file a line at a time
 * (Nature's Jesus Christ Motocross). FGetC: the byte, or -1 at the end or on an error. UnGetC(fh, -1) (the last byte
 * again) and UnGetC(fh, c) both step back one; it answers the character, or 0 when the file cannot step back. FGets:
 * up to len - 1 bytes, to and with a newline, ended by a 0; buf, or 0 when nothing was read. */
u32 c_FGetC(u32 fh)
{
    u8 ch;
    return c_Read(fh, (char *)&ch, 1) == 1 ? ch : (u32)-1;
}

u32 c_UnGetC(u32 fh, u32 c)
{
    if (c_Seek(fh, -1, 0) < 0)          /* OFFSET_CURRENT */
        return 0;
    return c == (u32)-1 ? (u32)-1 : c & 0xFF;
}

u32 c_FGets(u32 fh, char *buf, u32 len)
{
    u32 n = 0;
    if (!buf || !len)
        return 0;
    while (n + 1 < len) {
        u8 ch;
        if (c_Read(fh, (char *)&ch, 1) != 1)
            break;
        buf[n++] = (char)ch;
        if (ch == '\n')
            break;
    }
    buf[n] = 0;
    return n ? (u32)buf : 0;
}

struct fput { u32 fh, n, err; };
static void file_put(void *u, u32 c)
{
    struct fput *p = (struct fput *)u;
    char ch = (char)c;
    if (c_Write(p->fh, &ch, 1) == (u32)-1)
        p->err = 1;
    else
        p->n++;
}

u32 c_VFPrintf(u32 fh, const char *f, const u8 *argv)
{
    if (fh == Z.out_fh) {
        u32 before = Z.blk->outlen + Z.blk->outlost;
        zl_fmt(f, argv, out_put, 0);
        return Z.blk->outlen + Z.blk->outlost - before;
    }
    if (slot_of(fh) < 0) {
        Z.ioerr = 114;
        return (u32)-1;
    }
    struct fput p = { fh, 0, 0 };       /* one of ZINE's files (a command's redirected output, 16.11) */
    zl_fmt(f, argv, file_put, &p);
    return p.err ? (u32)-1 : p.n;
}

u32 c_VPrintf(const char *f, const u8 *argv)
{
    return c_VFPrintf(c_Output(), f, argv);
}

u32 c_WriteChars(const char *b, u32 n) { return c_Write(c_Output(), b, (s32)n); }
u32 c_SetVBuf(void) { return 0; }       /* done: nothing is buffered */
u32 c_Flush(u32 fh) { (void)fh; return 1; }

/* Delay: 50 ticks a second, counted in beam lines (313 a tick: 15,625 lines a second on PAL, 15,734 on NTSC) */
void c_Delay(u32 ticks)
{
    if (!zt_sleep(Z.pal ? ticks : ticks * 6 / 5))      /* more than one task: the caller sleeps (16.16) */
        zb_wait_lines(ticks * 313);
}

/* ---- graphics (5.3, the first set) ---- */
void c_WaitBlit(void) { zb_waitblit(); }

void c_OwnBlitter(void)
{
    zb_waitblit();
    Z.blitter = 1;
}

void zb_qblit_run(void);
void c_DisownBlitter(void)
{
    Z.blitter = 0;
    zb_qblit_run();                     /* the blits QBlit got meanwhile (bnext.c, 16.50) */
}

u32 c_VBeamPos(void)
{
    return zb_line();
}

/* the next vertical blank, by the beam (works with interrupts off): the line number goes down; 100 ms at most */
void c_WaitTOF(void)
{
    if (zt_sleep(1))                    /* more than one task: the caller sleeps to the next frame (16.16) */
        return;
    u32 last = c_VBeamPos(), seen = 0;
    for (u32 it = 0; it < 4000000u && seen < 1600; it++) {
        u32 l = c_VBeamPos();
        if (l < last)
            return;
        if (l != last)
            seen++;
        last = l;
    }
}

static int view_show(const u8 *view);
static void show_screen(u8 *sc);
static int lord_show(const u8 *view);
/* LoadView: a View of the program's own (16.13): its first ViewPort shown. Intuition's View (ViewAddress, 16.17):
 * the front screen again, from its RasInfo as it is now (The Juggler flips its HAM screen's BitMap and the View's
 * Copper lists and calls LoadView each frame), or a ViewPort of the program's own put there; else the blank display. */
void c_LoadView(u32 view)
{
    *(u32 *)(Z.lib[1] + ZO_GfxBase_ActiView) = view;
    if (view && view != IB_VIEWLORD(Z.lib[3]) && view_show((const u8 *)view))
        return;
    if (view && view == IB_VIEWLORD(Z.lib[3]) && lord_show((const u8 *)view))
        return;
    zb_blank_view();
    zb_text_show();
}

/* graphics' bitmaps (the RKRM autodocs; offsets amigaofs.h): plain data, and planes in chip RAM */
void c_InitBitMap(u8 *bm, u8 depth, u16 width, u16 height)
{
    *(u16 *)(bm + ZO_BitMap_BytesPerRow) = (u16)(((width + 15) >> 4) * 2);
    *(u16 *)(bm + ZO_BitMap_Rows) = (u16)height;
    bm[ZO_BitMap_Flags] = 0;
    bm[ZO_BitMap_Depth] = (u8)depth;
    *(u16 *)(bm + ZO_BitMap_pad) = 0;
}

#define RASSIZE(w, h) ((u32)(h) * (((u32)(w) + 15) >> 3 & ~1u))
/* MEMF_CHIP, and cleared: AmigaOS's AllocRaster does not promise it, but after a boot its chip RAM is mostly zeros and
 * programs show rows they never draw; ZINE's chip RAM still holds Zenix's old data */
u32 c_AllocRaster(u16 w, u16 h) { return zx_AllocMem(RASSIZE(w, h), 2 | 1 << 16); }
void c_FreeRaster(u32 p, u16 w, u16 h) { if (p) zx_FreeMem(p, RASSIZE(w, h)); }

/* InitRastPort: the RKRM's defaults (all pens and pointers 0 but Mask 0xFF, FgPen and AOlPen -1, JAM2, a solid line
 * pattern; RastPort 100 bytes: Mask 24, FgPen 25, AOlPen 27, DrawMode 28, linpatcnt 30, Flags 32, LinePtrn 34) */
void c_InitRastPort(u8 *rp)
{
    zmemset(rp, 0, 100);
    rp[24] = 0xFF;
    rp[25] = rp[27] = 0xFF;             /* (measured on 3.1, a screen's own too: 16.68) */
    rp[28] = 1;
    rp[30] = 15;
    *(u16 *)(rp + 32) = 1;              /* FRST_DOT */
    *(u16 *)(rp + 34) = 0xFFFF;
    zb_rp_font(rp);                     /* the default font, topaz 8 (16.12) */
}

/* a BitMap's planes, in chip RAM and cleared, its rows a fetch of the chips' own (8 bytes on AGA) when it is to be
 * shown; interleaved (16.49): a row of each plane in turn, in one block, BytesPerRow counting them all (3.1's
 * answers); without the room for that, or with rows too long for it, plane after plane. 0: no memory */
static int planes_new(u8 *bm, u32 w, u32 h, u32 depth, int show, int il)
{
    u32 row = ((w + 15) >> 4) * 2, *pl = (u32 *)(bm + ZO_BitMap_Planes);
    if (show && Z.aga)
        row = (row + 7) & ~7u;
    c_InitBitMap(bm, depth, row * 8, h);
    if (il && depth > 1 && row * depth <= 0xFFFF) {
        u32 p = zx_AllocMem(row * depth * h, 2 | 1 << 16);
        if (p) {
            *(u16 *)(bm + ZO_BitMap_BytesPerRow) = (u16)(row * depth);
            for (u32 i = 0; i < depth; i++)
                pl[i] = p + i * row;
            return 1;
        }
    }
    for (u32 i = 0; i < depth; i++) {
        pl[i] = zx_AllocMem(row * h, 2 | 1 << 16);
        if (!pl[i]) {
            while (i--)
                zx_FreeMem(pl[i], row * h);
            return 0;
        }
    }
    return 1;
}
static void planes_free(u8 *bm)
{
    u32 n = *(u16 *)(bm + ZO_BitMap_BytesPerRow) * (u32)*(u16 *)(bm + ZO_BitMap_Rows), *pl = (u32 *)(bm + ZO_BitMap_Planes);
    if (zbm_il(bm)) {                   /* (n: every plane) */
        zx_FreeMem(pl[0], n);
        return;
    }
    for (u32 i = 0; i < bm[ZO_BitMap_Depth]; i++)
        if (pl[i])
            zx_FreeMem(pl[i], n);
}

/* AllocBitMap (V39): the struct and its planes (cleared with BMF_CLEAR or not); BMF_DISPLAYABLE (2) and
 * BMF_INTERLEAVED (4), which a friend that is interleaved asks for too */
u32 c_AllocBitMap(u32 w, u32 h, u32 depth, u32 flags, u32 friend)
{
    if (depth > 8)
        return 0;
    u8 *bm = (u8 *)zx_AllocMem(ZO_BitMap_SIZEOF, 1 << 16);     /* MEMF_CLEAR */
    if (!bm)
        return 0;
    if (!planes_new(bm, w, h, depth, (flags & 2) != 0,
                    (flags & 4) || (friend && c_TypeOfMem(friend) && zbm_il((const u8 *)friend)))) {
        zx_FreeMem((u32)bm, ZO_BitMap_SIZEOF);
        return 0;
    }
    return (u32)bm;
}

void c_FreeBitMap(u8 *bm)
{
    if (!bm)
        return;
    planes_free(bm);
    zx_FreeMem((u32)bm, ZO_BitMap_SIZEOF);
}

/* ---- intuition's screens (5.5): a screen ZINE never shows. OpenScreenTagList gives the program a Screen with its
 * BitMap (planes in chip RAM, cleared, or the program's own with CUSTOMBITMAP / SA_BitMap), a RastPort on it and a
 * ViewPort with a RasInfo and a ColorMap; demos then put up their own Copper list. The offsets are the NDK 3.2's
 * intuition/screens.h, graphics/view.h and rastport.h (sizes 346, 40, 100) ---- */
#define SC_Width 12
#define SC_Flags 20
#define SC_Height 14
#define SC_ViewPort 44
#define SC_RastPort 84
#define SC_BitMap 184
#define SC_DetailPen 330
#define SC_SIZEOF 346
#define VP_ColorMap 4
#define VP_DWidth 24
#define VP_DHeight 26
#define VP_RasInfo 36
#define RP_BitMap 4
#define RP_Mask 24
#define RP_FgPen 25
#define RP_DrawMode 28
#define CM_Count 2
#define CM_ColorTable 4
#define SC_TopEdge 10
#define ZSCR_EXTRA 92                   /* after the Screen: a flag, the RasInfo (12), the ColorMap (52), the Copper
                                         * list (+68), its plane pointers (+72), the program's own BitMap (+76), the
                                         * BitMap a Copper list chosen by LoadView shows (+80, 16.17), the Copper
                                         * list's size (+84, 16.18: with the ViewPort's user Copper list), the
                                         * ColorMap's tables (+88, 16.32) */

/* the screen shown (5.5, the screens' first form): its BitMap's planes from the top, the standard display window
 * (320 or 640 wide, 256 or 200 lines), lowres, hires, HAM or EHB from its mode; colours stay what the program set */
#define VP_Modes 32
static u16 vc_con2 = 0x0024, vc_con3 = 0x0C00, vc_con4 = 0x0011;   /* BPLCON2-4 as VideoControl leaves them */
static u8 vc_full;                      /* VTAG_FULLPALETTE */
static u8 *vscr;                        /* the screen made for a View */
static struct { s32 px, py, x0, x1, y0, y1; } win;     /* where the shown ViewPort lies: win_set */
/* DOUBLESCAN (LORESSDBL_KEY and its kin, AGA): every row twice (16.68) */
static int mode_dbl(u16 modes) { return Z.aga && (modes & 0x800C) == 0x0008; }
static u32 shown_depth;                 /* plane pointers in the shown screen's Copper list */
/* the screens in depth order (16.17), as intuition keeps them: IntuitionBase FirstScreen, each Screen's NextScreen
 * (0). Intuition's View's ViewPort stays 0 (with it set, Elude's demos ask GetDisplayInfoData). Ephidrena's J waits for its screen to be the FirstScreen; The
 * Juggler shows its movie by LoadView of intuition's View once its text screen is closed. */
#define FIRST (*(u32 *)(Z.lib[3] + ZO_IntuitionBase_FirstScreen))
static void scr_unlink(u8 *sc)
{
    for (u32 *pp = &FIRST; *pp; pp = (u32 *)*pp)
        if (*pp == (u32)sc) {
            *pp = *(u32 *)sc;
            break;
        }
    *(u32 *)sc = 0;
}
/* ---- colours (16.32). Each ViewPort's ColorMap keeps its own; the hardware's registers get those of what is shown: a
 * screen of ZINE's that is not shown only keeps them, any other ViewPort is taken as shown (a program puts it up by a
 * Copper list of its own, or has not yet). LoadRGB32's table is {count << 16 | first, r, g, b ... , 0}; the top 8 bits of
 * each component go to AGA's registers through BPLCON3's LOCT (the low nibbles), on other chips the top 4 bits. ---- */
#include "defcol.h"
static u16 *cm_tab(const u8 *cm, u32 i, int low)
{
    if (!cm || !c_TypeOfMem((u32)cm) || i >= *(const u16 *)(cm + CM_Count))
        return 0;
    u16 *t = *(u16 *const *)(cm + (low ? 12 : CM_ColorTable));
    return t && c_TypeOfMem((u32)t) && (!low || cm[1] >= 2) ? t + i : 0;
}
static void col_hw(u32 n, u16 hi, u16 lo)
{
    if (n < 32 && hi == lo)
        COLOR(n) = hi;                  /* (both nibbles, on AGA too) */
    else if (Z.aga && n < 256) {
        u16 bank = (u16)((n >> 5) << 13);
        BPLCON3 = bank;
        COLOR(n & 31) = hi;
        BPLCON3 = bank | 0x0200;
        COLOR(n & 31) = lo;
        BPLCON3 = 0;
    } else if (n < 32)
        COLOR(n) = hi;
}
static u8 *vp_cm(const u8 *vp) { return vp && c_TypeOfMem((u32)vp) ? *(u8 *const *)(vp + VP_ColorMap) : 0; }
static int vp_hidden(const u8 *vp)
{
    for (u32 sc = FIRST; sc; sc = *(u32 *)sc)
        if (vp == (u8 *)sc + SC_ViewPort)
            return sc != Z.shown;
    return 0;
}
static void col_set(const u8 *cm, int hidden, u32 n, u16 hi, u16 lo)
{
    u16 *t = cm_tab(cm, n, 0), *l = cm_tab(cm, n, 1);
    if (t)
        *t = hi;
    if (l)
        *l = lo;
    if (!hidden)
        col_hw(n, hi, lo);
}
static void col_show(const u8 *cm)      /* a ColorMap's colours into the registers */
{
    for (u32 i = 0, n = Z.aga ? 256 : 32; i < n; i++) {
        const u16 *t = cm_tab(cm, i, 0), *l = cm_tab(cm, i, 1);
        if (!t)
            break;
        col_hw(i, *t & 0xFFF, (l ? *l : *t) & 0xFFF);
    }
}
void c_SetRGB4(const u8 *vp, u16 n, u8 r, u8 g, u8 b)
{
    u16 v = (u16)(((r | r >> 4) & 15) << 8 | ((g | g >> 4) & 15) << 4 | ((b | b >> 4) & 15));   /* (23.46) */
    col_set(vp_cm(vp), vp_hidden(vp), n, v, v);
}
void c_LoadRGB4(const u8 *vp, const u16 *c, u16 n)
{
    const u8 *cm = vp_cm(vp);
    int hid = vp_hidden(vp);
    for (u32 i = 0; i < n && i < 256; i++)
        col_set(cm, hid, i, c[i] & 0xFFF, c[i] & 0xFFF);
}
static void rgb32(const u8 *cm, int hid, u32 n, u32 r, u32 g, u32 b)
{
    col_set(cm, hid, n, (u16)((r >> 28) << 8 | (g >> 28) << 4 | b >> 28),
            (u16)((r >> 24 & 15) << 8 | (g >> 24 & 15) << 4 | (b >> 24 & 15)));
}
void c_LoadRGB32(const u8 *vp, const u32 *t)
{
    const u8 *cm = vp_cm(vp);
    int hid = vp_hidden(vp);
    while (t && *t) {
        u32 cnt = *t >> 16, first = *t & 0xFFFF;
        t++;
        for (u32 i = 0; i < cnt; i++, t += 3)
            rgb32(cm, hid, first + i, t[0], t[1], t[2]);
    }
}
void c_SetRGB32(const u8 *vp, u32 n, u32 r, u32 g, u32 b) { rgb32(vp_cm(vp), vp_hidden(vp), n, r, g, b); }

/* the screen that is seen (16.32): the front one, or the first behind it when that one's top edge is in the display's lower
 * half (a panel or a screen pulled down, with the game's behind it; ZINE shows one screen at a time) */
static u32 scr_top(void)
{
    s32 half = Z.pal ? 128 : 100;
    for (u32 sc = FIRST; sc; sc = *(u32 *)sc)
        if (*(s16 *)(sc + SC_TopEdge) < half)
            return sc;
    return FIRST;
}
static void scr_fresh(void)             /* the screens' order or places changed: show another one? */
{
    u32 t = scr_top();
    if (t && t != Z.shown)
        show_screen((u8 *)t);
}

static void scr_place(u8 *sc, int front)
{
    scr_unlink(sc);
    if (front) {
        *(u32 *)sc = FIRST;
        FIRST = (u32)sc;
    } else {
        u32 *pp = &FIRST;
        while (*pp)
            pp = (u32 *)*pp;
        *pp = (u32)sc;
    }
}

/* ---- user Copper lists (16.18): ucop.h, shared with the guest's zscreen.library. The ViewPort's UCopIns (+20) list is
 * put after the screen's own instructions when it is shown: a MOVE as it is, a WAIT at the ViewPort's line v (its DyOffset
 * and the display window's first line $2C added; past line 255 after the copper's wait for the end of line 255), h as the
 * copper's horizontal position ---- */
#include "ucop.h"
/* the instructions of the ViewPort's user Copper list (each block's Count), 4096 at most */
static u32 ucop_count(const u8 *vp)
{
    const u8 *ucl = *(const u8 *const *)(vp + 20);
    u32 n = 0;
    for (; ucl && c_TypeOfMem((u32)ucl) && n < 4096; ucl = *(const u8 *const *)ucl)
        for (const u8 *cl = *(const u8 *const *)(ucl + 4); cl_mine(cl) && n < 4096; cl = *(const u8 *const *)cl)
            n += *(const u16 *)(cl + 28);
    return n < 4096 ? n + 1 : 4096;     /* and the wait for the end of line 255 */
}
static u16 *ucop_emit(const u8 *vp, u16 *l, const u16 *end)
{
    const u8 *ucl = *(const u8 *const *)(vp + 20);
    int wrapped = 0;
    for (u32 k = 0; ucl && c_TypeOfMem((u32)ucl) && k < 64; ucl = *(const u8 *const *)ucl, k++)
        for (const u8 *cl = *(const u8 *const *)(ucl + 4); cl_mine(cl); cl = *(const u8 *const *)cl) {
            const u8 *i = *(const u8 *const *)(cl + 12);
            for (u32 n = *(const u16 *)(cl + 28); n--; i += 6) {
                if (l + 4 > end)
                    return l;
                u16 op = *(const u16 *)i & 3, a = *(const u16 *)(i + 2), b = *(const u16 *)(i + 4);
                if (op == 0 && a >= 0x40 && a < 0x200) {    /* MOVE: the copper's own registers and below left out */
                    *l++ = a & 0x1FE, *l++ = b;
                } else if (op == 1) {
                    s32 y = win.py + (s16)a * (1 << mode_dbl(zb_vp_modes(vp)));
                    if (y < 0)
                        y = 0;
                    if (y > 255 && !wrapped) {
                        *l++ = 0xFFDF, *l++ = 0xFFFE;
                        wrapped = 1;
                    }
                    if (y > 255 + 63)
                        y = 255 + 63;
                    *l++ = (u16)((y & 0xFF) << 8 | (b & 0xFE) | 1), *l++ = 0xFFFE;
                }
            }
        }
    return l;
}

/* 16.19: the sprite pointers: the program's sprites (zg_spr, bnext.c), else the null sprite */
void zg_spr_ptrs(u16 *l)
{
    for (int i = 0; i < 8; i++) {
        u32 p = zg_spr[i] ? zg_spr[i] : ZNULLSPR;
        *l++ = (u16)(0x120 + 4 * i), *l++ = (u16)(p >> 16);
        *l++ = (u16)(0x122 + 4 * i), *l++ = (u16)p;
    }
}
void zg_spr_show(void)                  /* the shown lists begin with the eight pointers: renewed in place */
{
    zg_spr_ptrs((u16 *)ZBLANK);
    u16 *c = Z.shown ? *(u16 **)(Z.shown + SC_SIZEOF + 68) : 0;
    if (c && c[0] == 0x120)
        zg_spr_ptrs(c);
}
void zg_spr_mode(void)
{
    if (Z.shown)
        show_screen((u8 *)Z.shown);
    else if (Z.aga)
        FMODE = zg_sprfm;
}

/* GfxBase's LOFlist is the Copper list of the screen shown, as AmigaOS has it: small intros look their screen's list up there
 * and change its window (Piramida). A list the program put there itself stays; lof_ours: what this file put there, lof_was:
 * what zb_lof_frame saw last */
static u32 lof_ours = ZBLANK, lof_was = ZBLANK;
static void lof_set(u32 c)
{
    u32 *l = (u32 *)(Z.lib[1] + ZO_GfxBase_LOFlist);
    if (*l == lof_ours)
        *l = lof_was = c;
    lof_ours = c;
}

/* hardware plane i's plane in the BitMap: HAM with 8 planes has its two control bits in the chips' planes 1 and 2 and in the
 * BitMap's last two, as AmigaOS shows it (16.63, measured on 3.1) */
static u32 plane_at(const u8 *bm, u32 i, u32 con0)
{
    return *(const u32 *)(bm + ZO_BitMap_Planes + 4 * ((con0 & 0x0810) == 0x0810 ? (i + 6) & 7 : i));
}
/* where the shown ViewPort lies (16.66, as measured on 3.1): the View's offsets (a screen's: the standard $81, $2C) and the
 * ViewPort's own, halved where it is hires or interlaced (a quarter: superhires), as wide and high as it says, and then
 * only what the beam shows: lines $1D to $139 on PAL. px, py: its corner, also when that is outside; x0-x1, y0-y1:
 * the window, in lores pixels and lines. A screen wider or higher than the standard one shows that much of itself. */
static s16 view_dx = 0x81, view_dy = 0x2C;
/* what zb_screen_frame last made the shown list from (16.71); sc 0: nothing */
static struct { const u8 *sc, *ri, *bm; const u16 *c; u32 rb, off, lb, vb, con0, fm, n, bpr, p[8]; } sf;
static void win_set(const u8 *sc, u16 modes, u32 bmrows)
{
    const u8 *vp = sc + SC_ViewPort;
    int sh = modes & 0x0020 ? 2 : modes & 0x8000 ? 1 : 0, lace = modes >> 2 & 1, own = sc == vscr, dbl = mode_dbl(modes);
    s32 w = *(const u16 *)(vp + VP_DWidth), h = *(const u16 *)(sc + SC_Height), most = Z.pal ? 256 : 200;
    if (!w || (!own && w > 320 << sh))
        w = 320 << sh;
    if (!own && (!h || h > (s32)bmrows))
        h = (s32)bmrows;
    h = h << dbl >> lace;               /* an interlaced screen: two fields of half the rows each */
    if (!h || (!own && h > most))
        h = most;
    win.px = (own ? view_dx : 0x81) + (*(const s16 *)(vp + 28) >> sh);
    win.py = (own ? view_dy : 0x2C) + (*(const s16 *)(vp + 30) * (1 << dbl) >> lace);
    win.x0 = win.px < 0x5D ? 0x5D : win.px;
    win.x1 = win.px + (w >> sh);
    win.y0 = win.py < (Z.pal ? 0x1D : 0x15) ? (Z.pal ? 0x1D : 0x15) : win.py;
    win.y1 = win.py + h;
    if (win.x1 > 0x1C7) win.x1 = 0x1C7;
    if (win.y1 > (Z.pal ? 0x139 : 0x107)) win.y1 = Z.pal ? 0x139 : 0x107;
    if (win.x1 <= win.x0) win.x1 = win.x0 + 1;      /* (nothing of it is on the display: one pixel, one line) */
    if (win.y1 <= win.y0) win.y1 = win.y0 + 1;
}
static void show_screen(u8 *sc)
{
    u8 *bm = *(u8 **)(sc + SC_SIZEOF + 76) ? *(u8 **)(sc + SC_SIZEOF + 76) : sc + SC_BitMap;
    u16 modes = zb_vp_modes(sc + SC_ViewPort);
    u32 depth = bm[ZO_BitMap_Depth], bpr = *(u16 *)(bm + ZO_BitMap_BytesPerRow);
    int shres = (modes & 0x0020) != 0, hires = !shres && (modes & 0x8000);
    u32 need = 400 + 8 * ucop_count(sc + SC_ViewPort);   /* the system part, then the user Copper list (16.18) */
    u16 *c = *(u16 **)(sc + SC_SIZEOF + 68);
    if (c && *(u32 *)(sc + SC_SIZEOF + 84) < need) {
        zx_FreeMem((u32)c, *(u32 *)(sc + SC_SIZEOF + 84));
        c = 0;
    }
    if (!c) {
        c = (u16 *)zx_AllocMem(need, 2);
        if (!c && need > 400)
            c = (u16 *)zx_AllocMem(need = 400, 2);  /* no room for the user list: the screen without it */
        if (!c)
            return;
        *(u16 **)(sc + SC_SIZEOF + 68) = c;
        *(u32 *)(sc + SC_SIZEOF + 84) = need;
    }
    u32 room = *(u32 *)(sc + SC_SIZEOF + 84);
    u16 *l = c;
    zg_spr_ptrs(l);                     /* the sprites the program shows (16.19), else the null sprite */
    l += 32;
    win_set(sc, modes, *(u16 *)(bm + ZO_BitMap_Rows));
    *l++ = 0x8E, *l++ = (u16)(win.y0 << 8 | (win.x0 & 0xFF));
    *l++ = 0x90, *l++ = (u16)(win.y1 << 8 | (win.x1 & 0xFF));           /* the window's end: the screen's rows only */
    /* AGA, rows and planes on 8-byte boundaries: 64-bit fetches (FMODE 3; DDFSTOP $B0 for 320 pixels, proven on a
     * real A1200, $C0 for 640, as Zenix's own console), which 7 and 8 planes need, hires from 5 on (16.46) and one that
     * reaches the display's right end; else 16-bit as OCS. DDFSTRT, DDFSTOP, BPLCON1, the modulos: zb_screen_frame's */
    int f3 = 0;
    if (Z.aga && (!hires || depth > 4 || win.x1 > 0x1C1) && !(bpr & 7)) {
        f3 = 1;
        for (u32 i = 0; i < depth && i < 8; i++)
            if (*(u32 *)(bm + ZO_BitMap_Planes + 4 * i) & 7)
                f3 = 0;
    }
    *l++ = 0x92, *l++ = 0x38;
    *l++ = 0x94, *l++ = 0xD0;
    u16 con0 = (u16)(0x0200 | (depth & 7) << 12 | (depth == 8 ? 0x0010 : 0) | (hires ? 0x8000 : shres ? 0x0040 : 0) |
                     (modes & 0x0800) | (modes & 0x0004));             /* HAM, LACE as the mode asks */
    *l++ = 0x100, *l++ = con0;
    *l++ = 0x102, *l++ = 0;
    *l++ = 0x104, *l++ = vc_con2;
    *l++ = 0x108, *l++ = 0;
    *l++ = 0x10A, *l++ = 0;
    if (Z.aga) {
        *l++ = 0x1FC, *l++ = (u16)((f3 ? 3 : 0) | (mode_dbl(modes) ? 0x4000 : 0) | zg_sprfm);   /* BSCAN2 */
        *l++ = 0x106, *l++ = vc_con3;
        *l++ = 0x10C, *l++ = vc_con4;
        /* DIWHIGH only for a window the two registers alone cannot say (a program may change those two in the list) */
        if (win.x0 > 0xFF || win.x1 < 0x100 || (win.y1 >> 8 & 1) == (win.y1 >> 7 & 1))
            *l++ = 0x1E4, *l++ = (u16)((win.x1 >> 8 & 1) << 13 | (win.y1 >> 8 & 1) << 8 | (win.x0 >> 8 & 1) << 5 | (win.y0 >> 8 & 1));
    }
    *(u16 **)(sc + SC_SIZEOF + 72) = l;  /* where the plane pointers are: zb_screen_frame renews them */
    shown_depth = depth < 8 ? depth : 8;
    for (u32 i = 0; i < depth && i < 8; i++) {
        u32 p = plane_at(bm, i, con0);
        *l++ = (u16)(0xE0 + 4 * i), *l++ = (u16)(p >> 16);
        *l++ = (u16)(0xE2 + 4 * i), *l++ = (u16)p;
    }
    if (room > 400)
        l = ucop_emit(sc + SC_ViewPort, l, c + (room - 8) / 2);
    *l++ = 0xFFFF, *l++ = 0xFFFE;
    if (Z.shown != (u32)sc && sc != vscr)
        col_show(*(u8 **)(sc + SC_ViewPort + VP_ColorMap));     /* its own colours (a View's: view_show) */
    Z.shown = (u32)sc;
    zb_screen_frame();                  /* the RasInfo's offsets and BitMap (16.13) */
    lof_set((u32)c);
    COP2LC = (u32)c;                    /* from the next frame on; a program's own list 1 stays (16.45) */
}

u32 c_VideoControl(u8 *cm, u32 *tags);
u32 c_OpenScreenTagList(const u8 *ns, const u32 *tags)
{
    u32 w = 0, h = 0, depth = 1, custom = 0, modes = 0, behind = 0, id = ~0u, top = 0, *err = 0, *vct = 0, dpens = 0, pens = 1;  /* DetailPen 0, BlockPen 1 */
    const s16 *cols = 0;
    const u32 *cols32 = 0;
    int il = 0;
    if (ns) {
        top = (u32)*(const s16 *)(ns + 2);
        if (*(const s16 *)(ns + 4) > 0) w = (u32)*(const s16 *)(ns + 4);
        if (*(const s16 *)(ns + 6) > 0) h = (u32)*(const s16 *)(ns + 6);
        depth = *(const u16 *)(ns + 8);
        pens = *(const u16 *)(ns + 10);
        modes = *(const u16 *)(ns + 12);
        if (*(const u16 *)(ns + 14) & 0x0040)       /* CUSTOMBITMAP */
            custom = *(const u32 *)(ns + 28);
    }
    for (const u32 *t = tags; t; t += 2) {
        u32 tag = t[0], d = t[1];
        if (tag == 0)
            break;
        if (tag == 2) {                 /* TAG_MORE */
            t = (const u32 *)d - 2;
            if (!d)
                break;
            continue;
        }
        if (tag == 3) {                 /* TAG_SKIP */
            t += 2 * d;
            continue;
        }
        if (tag == 0x80000022) top = d;             /* SA_Top */
        if (tag == 0x80000023 && (s32)d > 0) w = d;
        if (tag == 0x80000024 && (s32)d > 0) h = d;
        if (tag == 0x80000025) depth = d;
        if (tag == 0x80000026) pens = (pens & 0xFF) | (d & 0xFF) << 8;  /* SA_DetailPen, SA_BlockPen */
        if (tag == 0x80000027) pens = (pens & 0xFF00) | (d & 0xFF);
        if (tag == 0x8000003A) dpens = d;           /* SA_Pens */
        if (tag == 0x80000029) cols = (const s16 *)d;       /* SA_Colors, SA_Colors32, SA_VideoControl (16.68) */
        if (tag == 0x80000043) cols32 = (const u32 *)d;
        if (tag == 0x80000044) vct = (u32 *)d;
        if (tag == 0x8000002A) err = (u32 *)d;              /* SA_ErrorCode: written when there is no screen */
        if (tag == 0x8000002E) custom = d;
        if (tag == 0x80000032) modes = id = d;      /* SA_DisplayID: the mode bits ViewPort.Modes has too */
        if (tag == 0x80000037) behind = d;          /* SA_Behind */
        if (tag == 0x80000042) il = d != 0;         /* SA_Interleaved */
    }
    if (!w) w = modes & 0x8000 ? 640 : 320;         /* none, or STDSCREENWIDTH and -HEIGHT: the mode's own (16.47) */
    if (!h) h = (Z.pal ? 256u : 200u) << (modes & 0x0004 ? 1 : 0) >> mode_dbl((u16)modes);
    extern u32 zb_tracing;
    if (zb_tracing) {                   /* the trace build: what was asked, in the program's output */
        char t[64];
        static const char hx[] = "0123456789abcdef";
        u32 v[5] = { w, h, depth, modes, custom }, n = 0;
        static const char lead[] = "ZINE: screen";
        zmemcpy(t, lead, sizeof lead - 1);
        n = sizeof lead - 1;
        for (int i = 0; i < 5; i++) {
            t[n++] = ' ';
            for (int k = 0; k < 8; k++)
                t[n++] = hx[v[i] >> (28 - 4 * k) & 15];
        }
        t[n++] = '\n';
        zb_out(t, n);
    }
    if (depth < 1 || depth > 8)
        depth = depth > 8 ? 8 : 1;
    u8 *sc = (u8 *)zx_AllocMem(SC_SIZEOF + ZSCR_EXTRA, 1 << 16);
    if (!sc) {
        if (err && c_TypeOfMem((u32)err))
            *err = 3;                   /* OSERR_NOMEM */
        return 0;
    }
    u8 *bm = sc + SC_BitMap;
    if (custom) {
        zmemcpy(bm, (const void *)custom, ZO_BitMap_SIZEOF);
        *(u32 *)(sc + SC_SIZEOF + 76) = custom;    /* shown from the program's own struct: its planes may come later */
    }
    else {
        if (!planes_new(bm, w, h, depth, 1, il)) {
            zx_FreeMem((u32)sc, SC_SIZEOF + ZSCR_EXTRA);
            if (err && c_TypeOfMem((u32)err))
                *err = 4;               /* OSERR_NOCHIPMEM */
            return 0;
        }
    }
    u32 count = depth > 5 ? 1u << depth : 32;
    u16 *ct = (u16 *)zx_AllocMem(4 * count, 0);     /* the ColorMap's two tables (none: the colours only in the registers) */
    *(u16 *)(sc + SC_TopEdge) = (u16)top;
    *(u16 *)(sc + SC_Width) = (u16)w;
    *(u16 *)(sc + SC_Height) = (u16)h;
    *(u16 *)(sc + SC_ViewPort + VP_DWidth) = (u16)w;
    *(u16 *)(sc + SC_ViewPort + VP_DHeight) = (u16)h;
    u8 *ri = sc + SC_SIZEOF + 2, *cm = ri + 12;
    if (custom)
        bm = (u8 *)custom;
    *(u32 *)(ri + 4) = (u32)bm;
    *(u32 *)(sc + SC_ViewPort + VP_RasInfo) = (u32)ri;
    *(u16 *)(cm + CM_Count) = (u16)count;
    *(u32 *)(sc + SC_SIZEOF + 88) = (u32)ct;
    if (ct) {
        *(u32 *)(cm + CM_ColorTable) = (u32)ct, *(u32 *)(cm + 12) = (u32)(ct + count);
        for (u32 i = 0; i < count; i++)
            ct[i] = ct[count + i] = (u16)def_scr(i);
    }
    cm[1] = 2;                          /* cm_Type COLORMAP_TYPE_V39: cm_vp (20) and cm_VPModeID (36) hold (16.13) */
    *(u32 *)(cm + 20) = (u32)(sc + SC_ViewPort);
    *(u32 *)(cm + 36) = id != ~0u ? id : zb_mode_id(modes);
    *(u32 *)(sc + SC_ViewPort + VP_ColorMap) = (u32)cm;
    *(u32 *)(sc + SC_RastPort + RP_BitMap) = (u32)bm;
    sc[SC_RastPort + RP_Mask] = 0xFF;
    *(u16 *)(sc + SC_RastPort + 34) = 0xFFFF;   /* LinePtrn: a solid line */
    sc[SC_RastPort + RP_FgPen] = sc[SC_RastPort + 27] = 0xFF;       /* and AOlPen (16.68) */
    *(u16 *)(sc + SC_DetailPen) = (u16)pens;
    *(u32 *)(sc + TT_PENS) = dpens;     /* (for a window's frame: 16.73) */
    sc[SC_RastPort + RP_DrawMode] = 1;  /* JAM2 */
    zb_rp_font(sc + SC_RastPort);
    sc[SC_SIZEOF] = custom ? 1 : 0;     /* CloseScreen frees only planes it allocated */
    *(u16 *)(sc + SC_ViewPort + VP_Modes) = (u16)modes;
    scr_place(sc, !behind);             /* (in the list and not shown yet: the colours go into its ColorMap) */
    for (u32 i = 0; cols && c_TypeOfMem((u32)cols) && cols[0] >= 0 && i < 256; i++, cols += 4)
        c_SetRGB4(sc + SC_ViewPort, (u16)cols[0], (u8)(cols[1] & 15), (u8)(cols[2] & 15), (u8)(cols[3] & 15));
    if (cols32 && c_TypeOfMem((u32)cols32))
        c_LoadRGB32(sc + SC_ViewPort, cols32);
    if (vct && c_TypeOfMem((u32)vct))
        c_VideoControl(cm, vct);
    if (!behind && scr_top() == (u32)sc)
        show_screen(sc);
    return (u32)sc;
}

u32 c_OpenScreen(const u8 *ns) { return c_OpenScreenTagList(ns, 0); }

void zb_screen_report(void);
u32 c_CloseScreen(u8 *sc)
{
    if (!sc)
        return 0;
    u8 *bm = sc + SC_BitMap;
    if (!sc[SC_SIZEOF])
        planes_free(bm);
    extern u32 zb_tracing;
    if (zb_tracing && Z.shown == (u32)sc)
        zb_screen_report();
    scr_unlink(sc);
    if (Z.shown == (u32)sc) {           /* the next screen shown, as intuition does (16.17), or the blank display */
        zb_blank_view();
        lof_set(ZBLANK);
        Z.shown = 0;
        scr_fresh();
        zb_text_show();
    }

    if (*(u32 *)(sc + SC_SIZEOF + 68))
        zx_FreeMem(*(u32 *)(sc + SC_SIZEOF + 68), *(u32 *)(sc + SC_SIZEOF + 84));
    if (*(u32 *)(sc + SC_SIZEOF + 88))
        zx_FreeMem(*(u32 *)(sc + SC_SIZEOF + 88), 4 * *(u16 *)(sc + SC_SIZEOF + 2 + 12 + CM_Count));
    zx_FreeMem((u32)sc, SC_SIZEOF + ZSCR_EXTRA);
    return 1;
}

void c_ScreenToFront(u8 *sc)
{
    if (!sc)
        return;
    scr_place(sc, 1);
    if (scr_top() == (u32)sc)
        show_screen(sc);
}
/* ShowTitle(screen a0, showIt d0) (-282, 16.27): the flag kept; no title bar is drawn in this mode */
void c_ShowTitle(u8 *sc, u16 on)
{
    if (sc)
        *(u16 *)(sc + 20) = (u16)((*(u16 *)(sc + 20) & ~0x10) | (on ? 0x10 : 0));
}
/* ScreenToBack(screen a0) (-246, 16.17): behind the others; the one in front shown */
void c_ScreenToBack(u8 *sc)
{
    if (!sc)
        return;
    scr_place(sc, 0);
    scr_fresh();
}

/* ---- d29 16.13: the display calls the Top 100 asked for next. RethinkDisplay (-390), RemakeDisplay (-384),
 * MakeScreen(screen a0) (-378), graphics MrgCop(view a1) (-210) and MakeVPort(view a0, vp a1) (-216): the screen ZINE
 * shows is shown again from its BitMap, mode and RasInfo (as AmigaOS rebuilds its Copper lists); MoveScreen(screen
 * a0, dx d0, dy d1) (-162): its top edge, which says whether it is seen (scr_top): a shown one stays at the top; ScrollVPort(vp a0) (-588): the RasInfo's offsets and
 * BitMap taken at once (zb_screen_frame takes them every frame too). ---- */
/* RethinkDisplay and RemakeDisplay (16.17): intuition's View gets Copper lists as AmigaOS's do, so a program can keep
 * them: when the program has cleared the View's LOFCprList, a new record of ZINE's (a cprlist: cp_Next 0, start 4,
 * MaxCount 8; then "ZCPR", the screen and the BitMap its RasInfo shows now) is put there, else the record there is
 * renewed. LoadView of the View with such a record shows that BitMap (The Juggler's double buffer). */
#define ZCPR 0x5A435052u
#define CPRSZ 28                        /* (the last long: the offsets, for a View of the program's own, 16.56) */
static void cpr_record(void)
{
    u32 f = scr_top(), v = IB_VIEWLORD(Z.lib[3]);
    u32 *c = *(u32 **)(v + ZO_View_LOFCprList);
    if (!f)
        return;
    if (!c) {
        c = (u32 *)zx_AllocMem(CPRSZ, MEMF_PUBLIC | MEMF_CLEAR);
        if (!c)
            return;
        c[1] = ZBLANK;
        c[3] = ZCPR;
        *(u32 **)(v + ZO_View_LOFCprList) = c;
    }
    if (c_TypeOfMem((u32)c) && c[3] == ZCPR) {
        const u8 *ri = *(const u8 *const *)((u8 *)f + SC_ViewPort + VP_RasInfo);
        c[4] = f;
        c[5] = ri && c_TypeOfMem((u32)ri) ? *(const u32 *)(ri + 4) : 0;
    }
}

/* LoadView of intuition's View (16.17): the front screen, showing the BitMap of the Copper list record the View has
 * (cpr_record), else its RasInfo's (taken at the next vertical blank); a ViewPort of the program's own put there
 * shown as a View of its own; 1 when something is shown */
static int lord_show(const u8 *view)
{
    u32 vp = *(const u32 *)view, f = scr_top();
    const u32 *c = *(const u32 *const *)(view + ZO_View_LOFCprList);
    if (f && (!vp || vp == f + SC_ViewPort)) {
        u32 bm = c && c_TypeOfMem((u32)c) && c[3] == ZCPR && c[4] == f ? c[5] : 0;
        *(u32 *)(f + SC_SIZEOF + 80) = bm;
        if (Z.shown != f)
            show_screen((u8 *)f);
        return 1;
    }
    return vp && view_show(view);
}

/* graphics FreeCprList(cprlist a0) (-564): a record of ZINE's freed; any other (the View's first one) kept */
void c_FreeCprList(u32 *c)
{
    if (c && !((u32)c & 1) && c_TypeOfMem((u32)c) && c[3] == ZCPR) {
        u32 v = IB_VIEWLORD(Z.lib[3]);
        if (*(u32 **)(v + ZO_View_LOFCprList) == c)
            *(u32 **)(v + ZO_View_LOFCprList) = 0;
        c[3] = 0;
        zx_FreeMem((u32)c, CPRSZ);
    }
}

u32 c_RethinkDisplay(void)
{
    if (Z.shown) {
        *(u32 *)((u8 *)Z.shown + SC_SIZEOF + 80) = 0;
        show_screen((u8 *)Z.shown);
    }
    cpr_record();
    return 0;
}
void c_MakeScreen(u8 *sc)
{
    if (sc && (u32)sc == Z.shown) {
        *(u32 *)(sc + SC_SIZEOF + 80) = 0;  /* its RasInfo's BitMap again (16.17) */
        show_screen(sc);
    }
}
void c_MoveScreen(u8 *sc, s16 dx, s16 dy)
{
    (void)dx;
    if (!sc)
        return;
    *(s16 *)(sc + SC_TopEdge) += dy;
    scr_fresh();
}

/* a View of the program's own (graphics' InitView/InitVPort/MakeVPort/MrgCop/LoadView, 16.13): its first ViewPort shown
 * as ZINE shows a screen, from a screen of ZINE's own made for it (the ViewPort copied in: its Modes, DHeight; its
 * RasInfo as it was at MakeVPort or ScrollVPort, 16.40), its ColorMap's colours loaded; 0 when the View has no
 * ViewPort with a BitMap (the display blanked) */
static const u8 *vsrc;                  /* the ViewPort it shows */
/* a ViewPort's RasInfo as MakeVPort read it: AmigaOS reads it there and not again, so a program may have it on its
 * stack (Amiganitzu); the last 8 ViewPorts */
static struct vras { const u8 *vp; u32 ri[3]; } vras[8];
static u8 nvras;
static u32 *vras_of(const u8 *vp)
{
    for (int i = 0; i < 8; i++)
        if (vp && vras[i].vp == vp)
            return vras[i].ri;
    return 0;
}
static u32 *vras_take(const u8 *vp)
{
    const u32 *ri = vp && c_TypeOfMem((u32)vp) ? *(const u32 *const *)(vp + VP_RasInfo) : 0;
    if (!ri || ((u32)ri & 1) || !c_TypeOfMem((u32)ri) || !c_TypeOfMem(ri[1]))
        return 0;
    u32 *to = vras_of(vp);
    if (!to) {
        vras[nvras].vp = vp;
        to = vras[nvras].ri;
        nvras = (nvras + 1) & 7;
    }
    to[0] = ri[0], to[1] = ri[1], to[2] = ri[2];
    if (vscr && Z.shown == (u32)vscr && vp == vsrc)
        *(u32 *)(vscr + SC_SIZEOF + ZSCR_EXTRA + 8) = to[2];    /* the offsets, from the next frame on */
    return to;
}
/* the record in a View of the program's own (MrgCop's, below), or 0 */
static u32 *view_rec(const u8 *view)
{
    u32 *c = *(u32 *const *)(view + ZO_View_LOFCprList);
    return c && !((u32)c & 1) && c_TypeOfMem((u32)c) && c[3] == ZCPR && c[4] == (u32)view ? c : 0;
}
/* MrgCop's part for such a View (16.56): its LOFCprList, and SHFCprList when it is interlaced, get a record of what its
 * first ViewPort's MakeVPort read, as AmigaOS puts Copper lists there. Old programs look whether they are there, and
 * the RKRM's double buffering keeps two and puts the one to show into the View before LoadView. */
static void view_lists(u8 *view)
{
    const u32 *ri = vras_of(*(const u8 *const *)view);
    for (int i = 0; ri && i < (*(const u16 *)(view + 16) & 4 ? 2 : 1); i++) {
        u32 **at = (u32 **)(view + ZO_View_LOFCprList + 4 * i), *c = *at;
        if (!c && (c = (u32 *)zx_AllocMem(CPRSZ, MEMF_PUBLIC | MEMF_CLEAR))) {
            c[1] = ZBLANK;
            c[3] = ZCPR;
            c[4] = (u32)view;
            *at = c;
        }
        if (c && !((u32)c & 1) && c_TypeOfMem((u32)c) && c[3] == ZCPR && c[4] == (u32)view)
            c[5] = ri[1], c[6] = ri[2];
    }
}
static int view_show(const u8 *view)
{
    const u8 *vp = c_TypeOfMem((u32)view) ? *(const u8 *const *)view : 0;
    const u32 *ri = vp && c_TypeOfMem((u32)vp) ? vras_of(vp) : 0;
    if (!ri && vp && c_TypeOfMem((u32)vp))
        ri = *(const u32 *const *)(vp + VP_RasInfo);        /* (no MakeVPort: as it is now) */
    const u32 *c = view_rec(view);      /* the record MrgCop made: what was to be shown then (16.56) */
    u32 rec[3];
    if (c && ri && c_TypeOfMem(c[5]))
        rec[0] = 0, rec[1] = c[5], rec[2] = c[6], ri = rec;
    const u8 *bm = ri && (ri == rec || c_TypeOfMem((u32)ri)) ? (const u8 *)ri[1] : 0;
    if (!bm || !c_TypeOfMem((u32)bm))
        return 0;
    if (!vscr && !(vscr = (u8 *)zx_AllocMem(SC_SIZEOF + ZSCR_EXTRA + 12, MEMF_PUBLIC | MEMF_CLEAR)))
        return 0;
    zmemcpy(vscr + SC_ViewPort, vp, 40);
    zmemcpy(vscr + SC_SIZEOF + ZSCR_EXTRA, ri, 12);
    *(u32 *)(vscr + SC_ViewPort + VP_RasInfo) = (u32)vscr + SC_SIZEOF + ZSCR_EXTRA;
    *(u32 *)(vscr + SC_SIZEOF + 76) = (u32)bm;
    *(u16 *)(vscr + SC_Height) = *(const u16 *)(vp + VP_DHeight);
    vscr[SC_SIZEOF] = 1;                /* its BitMap is the program's */
    vsrc = vp;
    view_dy = *(const s16 *)(view + 12), view_dx = *(const s16 *)(view + 14);
    col_show(*(const u8 *const *)(vp + VP_ColorMap));
    show_screen(vscr);
    return 1;
}
/* DspIns (8), where AmigaOS keeps the ViewPort's part of the Copper list: an empty CopList of ZINE's own. MoviePlayer takes
 * 0 there for a display that could not be made (16.56). The answers of MakeVPort and MrgCop: 0, no error (V39) */
u32 c_MakeVPort(u32 view, u8 *vp)
{
    static u32 dsp[10];
    (void)view;
    vras_take(vp);
    if (vp && !((u32)vp & 1) && c_TypeOfMem((u32)vp) && !*(u32 *)(vp + 8))
        *(u32 *)(vp + 8) = (u32)dsp;
    if (vp && Z.shown && vp == (u8 *)Z.shown + SC_ViewPort)
        show_screen((u8 *)Z.shown);
    return 0;
}
u32 c_MrgCop(u32 view)
{
    if (view && !(view & 1) && view != IB_VIEWLORD(Z.lib[3]) && c_TypeOfMem(view))
        view_lists((u8 *)view);
    if (Z.shown && (u32)vscr == Z.shown && view == *(u32 *)(Z.lib[1] + ZO_GfxBase_ActiView))
        view_show((const u8 *)view);
    else
        c_RethinkDisplay();
    return 0;
}
void c_ScrollVPort(u8 *vp)
{
    u32 *ri = vras_take(vp), v = *(u32 *)(Z.lib[1] + ZO_GfxBase_ActiView), *c;
    if (ri && v && v != IB_VIEWLORD(Z.lib[3]) && c_TypeOfMem(v) && *(u32 *)v == (u32)vp && (c = view_rec((const u8 *)v)))
        c[5] = ri[1], c[6] = ri[2];     /* (the shown View's lists, as AmigaOS writes into them) */
    if (vp && Z.shown && (vp == (u8 *)Z.shown + SC_ViewPort || ((u32)vscr == Z.shown && vp == vsrc)))
        zb_screen_frame();
}

/* graphics' ColorMaps and ViewPorts (16.13): GetColorMap(entries d0) (-570) a V39 ColorMap (cm_Type 2) with its
 * colour table (12-bit) and the low nibbles' table, FreeColorMap(cm a0) (-576), GetRGB4(cm a0, entry d0) (-582),
 * SetRGB4CM(cm a0, n d0, r d1, g d2, b d3) (-630), GetRGB32(cm a0, first d0, n d1, table a1) (-900), SetRGB32CM(cm
 * a0, n d0, r d1, g d2, b d3) (-996); InitVPort(vp a0) (-204), InitView(view a1) (-360) cleared as the autodocs say */
s32 c_GetRGB4(const u8 *cm, u32 i)
{
    u16 *t = cm_tab(cm, i, 0);
    return t ? (s32)(*t & 0xFFF) : -1;
}
void c_SetRGB4CM(u8 *cm, u16 i, u8 r, u8 g, u8 b)
{
    u16 *t = cm_tab(cm, i, 0), *lo = cm_tab(cm, i, 1);
    if (t)
        *t = (u16)((r & 15) << 8 | (g & 15) << 4 | (b & 15));
    if (lo && t)
        *lo = *t;
}
void c_SetRGB32CM(u8 *cm, u32 i, u32 r, u32 g, u32 b)
{
    u16 *t = cm_tab(cm, i, 0), *lo = cm_tab(cm, i, 1);
    if (t)
        *t = (u16)((r >> 20 & 0xF00) | (g >> 24 & 0xF0) | (b >> 28));
    if (lo)
        *lo = (u16)((r >> 16 & 0xF00) | (g >> 20 & 0xF0) | (b >> 24 & 0xF));
}
void c_GetRGB32(const u8 *cm, u32 first, u32 n, u32 *out)
{
    for (u32 k = 0; out && c_TypeOfMem((u32)out) && k < n && k < 256; k++) {
        u16 *t = cm_tab(cm, first + k, 0), *lo = cm_tab(cm, first + k, 1);
        u32 hi = t ? *t : 0, lw = lo ? *lo : hi;
        for (int c = 0; c < 3; c++) {
            u32 v = (hi >> (8 - 4 * c) & 15) << 4 | (lw >> (8 - 4 * c) & 15);
            out[3 * k + c] = v * 0x01010101u;
        }
    }
}
void c_InitVPort(u8 *vp)
{
    if (vp && c_TypeOfMem((u32)vp))
        zmemset(vp, 0, 40);
}
void c_InitView(u8 *v)
{
    if (!v || !c_TypeOfMem((u32)v))
        return;
    zmemset(v, 0, 18);
    *(s16 *)(v + 12) = 0x2C;            /* DyOffset, DxOffset: the standard display's top left */
    *(s16 *)(v + 14) = 0x81;
}

/* VideoControl(colorMap a0, tags a1) (-708; graphics/videocontrol.h): the tags ZINE's display has (border blank and
 * border sprites, the sprite resolution, the playfields' priority against the sprites, the sprites' colour bases:
 * BPLCON2-4, from the next time the screen is shown, at once when the ColorMap is the shown screen's), the ColorMap's
 * ViewPort and mode ID, VTAG_IMMEDIATE's flag cleared (everything is immediate); a _GET tag's answer in its own
 * ti_Data. Genlock tags (chroma key, bitplane key) are taken and change nothing. 0: no error. */
static u32 pf2of(u32 base)              /* BPLCON3's PF2OF field for a colour base 0, 2, 4 ... 128 */
{
    u32 k = 0;
    while (k < 7 && (2u << k) <= base)
        k++;
    return base ? k : 0;
}
u32 c_VideoControl(u8 *cm, u32 *tags)
{
    int ok = cm && c_TypeOfMem((u32)cm), changed = 0;
    u32 *t = tags, *ti;
    for (u32 n = 0; n < 256 && (ti = (u32 *)c_NextTagItem(&t)); n++) {
        if (!c_TypeOfMem((u32)ti))
            break;
        u32 d = ti[1];
        u16 c2 = vc_con2, c3 = vc_con3, c4 = vc_con4;
        switch (ti[0]) {
        case 0x80000004: vc_con3 &= (u16)~0x20; break;                  /* VTAG_BORDERBLANK_CLR */
        case 0x80000005: vc_con3 |= 0x20; break;                        /* _SET */
        case 0x80000017: ti[1] = (vc_con3 & 0x20) != 0; break;          /* _GET */
        case 0x8000002E: ti[1] = (vc_con3 & 0x02) != 0; break;          /* VTAG_BORDERSPRITE_GET */
        case 0x8000002F: vc_con3 |= 0x02; break;
        case 0x80000030: vc_con3 &= (u16)~0x02; break;
        case 0x80000031:                                                /* VTAG_SPRITERESN_SET (-1: the default) */
            vc_con3 = (u16)((vc_con3 & ~0xC0) | ((s32)d < 0 ? 0 : (d & 3) << 6));
            if (ok)
                cm[17] = (u8)d;
            break;
        case 0x80000032: ti[1] = (vc_con3 >> 6) & 3; break;
        case 0x8000003B: if (ok) cm[18] = (u8)d; break;                 /* VTAG_DEFSPRITERESN_SET */
        case 0x8000003C: ti[1] = ok ? cm[18] : 0; break;
        case 0x80000033: vc_con2 = (u16)((vc_con2 & ~7) | (d & 7)); break;              /* PF1_TO_SPRITEPRI */
        case 0x80000034: ti[1] = vc_con2 & 7; break;
        case 0x80000035: vc_con2 = (u16)((vc_con2 & ~0x38) | (d & 7) << 3); break;      /* PF2_TO_SPRITEPRI */
        case 0x80000036: ti[1] = (vc_con2 >> 3) & 7; break;
        case 0x8000002B: vc_con3 = (u16)((vc_con3 & ~0x1C00) | pf2of(d) << 10); break; /* VTAG_PF2_BASE_SET */
        case 0x80000027: { u32 k = (vc_con3 >> 10) & 7; ti[1] = k ? 1u << k : 0; break; }
        case 0x80000026: ti[1] = 0; break;                              /* VTAG_PF1_BASE_GET */
        case 0x8000002C: vc_con4 = (u16)((vc_con4 & ~0xF0) | (d >> 4 & 15) << 4); break;    /* SPEVEN_BASE */
        case 0x8000002D: vc_con4 = (u16)((vc_con4 & ~0x0F) | (d >> 4 & 15)); break;         /* SPODD_BASE */
        case 0x80000028: ti[1] = (u32)(vc_con4 >> 4 & 15) << 4; break;
        case 0x80000029: ti[1] = (u32)(vc_con4 & 15) << 4; break;
        /* 16.63: VTAG_NORMAL_DISP_, COERCE_DISP_, VIEWPORTEXTRA_ GET and SET (the mode a View is shown in: zb_vp_modes) */
        case 0x8000000F: ti[1] = ok ? *(u32 *)(cm + 24) : 0; break;
        case 0x80000010: if (ok && cm[1] == 2) *(u32 *)(cm + 24) = d; break;
        case 0x80000011: ti[1] = ok ? *(u32 *)(cm + 28) : 0; break;
        case 0x80000012: if (ok && cm[1] == 2) *(u32 *)(cm + 28) = d; break;
        case 0x80000013: ti[1] = ok ? *(u32 *)(cm + 8) : 0; break;
        case 0x80000014: if (ok && cm[1] == 2) *(u32 *)(cm + 8) = d; break;
        case 0x8000000B: if (ok) *(u32 *)(cm + 20) = d; break;          /* VTAG_ATTACH_CM_SET */
        case 0x8000001B: ti[1] = ok ? *(u32 *)(cm + 20) : 0; break;
        case 0x80000021: if (ok && cm[1] == 2) *(u32 *)(cm + 36) = d; break;    /* VTAG_VPMODEID_SET */
        case 0x80000020: ti[1] = ok && cm[1] == 2 ? *(u32 *)(cm + 36) : ok ? c_GetVPModeID(*(u8 **)(cm + 20)) :
                                 ~0u; break;
        case 0x80000037: if (d && c_TypeOfMem(d)) *(u32 *)d = 0; break; /* VTAG_IMMEDIATE */
        case 0x80000038: vc_full = 1; break;
        case 0x8000003A: vc_full = 0; break;
        case 0x80000039: ti[1] = vc_full; break;
        }
        if (c2 != vc_con2 || c3 != vc_con3 || c4 != vc_con4)
            changed = 1;
    }
    if (changed && Z.shown && cm == *(u8 **)(Z.shown + SC_ViewPort + VP_ColorMap))
        show_screen((u8 *)Z.shown);
    return 0;
}

/* EasyRequestArgs(window a0, easyStruct a1, idcmp a2, args a3) (-588): the requester's title, text and gadgets (its
 * format strings filled from args as RawDoFmt does) in the program's output, and the leftmost gadget chosen (1; 0
 * when it has one gadget: the autodoc numbers them 1, 2 ... from the left and the rightmost 0) */
struct zbuf { char *b; u32 n, max; };
static void buf_put(void *u, u32 c)
{
    struct zbuf *z = u;
    if (c && z->n + 1 < z->max)
        z->b[z->n++] = (char)c;
}
static void say_fmt(const char *f, const u8 **args, char *b, u32 max)
{
    struct zbuf z = { b, 0, max };
    if (f && c_TypeOfMem((u32)f))
        *args = zl_fmt(f, *args, buf_put, &z);
    b[z.n] = 0;
    for (u32 i = 0; i < z.n; i++)
        if ((u8)b[i] < 32)
            b[i] = ' ';
}
u32 c_EasyRequestArgs(u32 win, const u8 *es, u32 idcmp, const u8 *args)
{
    if (!es || !c_TypeOfMem((u32)es))
        return 0;
    u32 r = zb_tui(TT_EASY, (const u32[]){ win, (u32)es, idcmp, (u32)args });
    if (r != TT_NO)
        return r;                       /* asked, and answered by the player (16.73) */
    char t[200];
    static const u8 none[8];
    const u8 *a = args && c_TypeOfMem((u32)args) ? args : none;
    zb_say("ZINE: the program asks (a requester)");
    const char *title = *(const char *const *)(es + 8);
    if (title && c_TypeOfMem((u32)title)) {
        zb_say(" \"");
        say_fmt(title, &(const u8 *){ none }, t, sizeof t);
        zb_say(t);
        zb_say("\"");
    }
    say_fmt(*(const char *const *)(es + 12), &a, t, sizeof t);
    zb_say(": ");
    zb_say(t);
    say_fmt(*(const char *const *)(es + 16), &a, t, sizeof t);
    u32 bars = 0;
    for (u32 i = 0; t[i]; i++)
        bars += t[i] == '|';
    zb_say(" [");
    zb_say(t);
    zb_say(bars ? "]: answered with the leftmost gadget\n" : "]: answered with its gadget\n");
    return bars ? 1 : 0;
}

/* AutoRequest(window a0, body a1, posText a2, negText a3, ...) (-348): said in the output as EasyRequest's, TRUE when there
 * is a choice on the left. An IntuiText's text is at 12, the next one at 16 */
const char *zb_itext(const u8 *it)
{
    const char *t = it && c_TypeOfMem((u32)it) ? *(const char *const *)(it + 12) : 0;
    return t && c_TypeOfMem((u32)t) ? t : 0;
}
static void say_it(const char *before, const u8 *it)
{
    char t[120];
    if (!zb_itext(it))
        return;
    say_fmt("%s", (const u8 *[]){ (const u8 *)(const char *[]){ zb_itext(it) } }, t, sizeof t);
    zb_say(before);
    zb_say(t);
}
u32 c_AutoRequest(u32 win, const u8 *body, const u8 *pos, const u8 *neg, u32 pf, u32 nf)
{
    u32 r = zb_tui(TT_AUTO, (const u32[]){ win, (u32)body, (u32)pos, (u32)neg, pf, nf });
    if (r != TT_NO)
        return r;
    zb_say("ZINE: the program asks (a requester):");
    for (u32 n = 0; zb_itext(body) && n < 20; n++, body = *(const u8 *const *)(body + 16))
        say_it(" ", body);
    say_it(" [", pos ? pos : neg);
    if (pos)
        say_it("|", neg);
    zb_say(pos ? "]: answered with the left one\n" : "]: answered\n");
    return pos != 0;
}

/* the trace build: the shown screen's BitMap at the end (bytes per row, rows, depth, the planes, a sum of plane 0) */
void zb_screen_report(void)
{
    u8 *sc = (u8 *)Z.shown;
    if (!sc)
        return;
    u8 *bm = *(u8 **)(sc + SC_SIZEOF + 76) ? *(u8 **)(sc + SC_SIZEOF + 76) : sc + SC_BitMap;
    u32 sum = 0, p0 = *(u32 *)(bm + ZO_BitMap_Planes);
    for (u32 i = 0; p0 && i < 4000; i++)
        sum += ((const u8 *)p0)[i];
    u32 v[12] = { *(u16 *)(bm + 0), *(u16 *)(bm + 2), bm[5], sum, (u32)bm };
    for (int i = 0; i < 7; i++)
        v[5 + i] = *(u32 *)(bm + ZO_BitMap_Planes + 4 * i);
    static const char hx[] = "0123456789abcdef";
    char t[12 * 9 + 20];
    u32 n = 0;
    static const char lead[] = "ZINE: bitmap";
    zmemcpy(t, lead, sizeof lead - 1);
    n = sizeof lead - 1;
    for (int i = 0; i < 12; i++) {
        t[n++] = ' ';
        for (int k = 0; k < 8; k++)
            t[n++] = hx[v[i] >> (28 - 4 * k) & 15];
    }
    t[n++] = '\n';
    zb_out(t, n);
}

/* every frame (the vertical blank, before the program's servers): the shown screen's plane pointers from its
 * BitMap as it is now (a program's own BitMap may get its planes after OpenScreen, or swap them) */
/* graphics' vertical blank server shows GfxBase's LOFlist: a program that puts a Copper list of its own there has it
 * from the next frame on, and the screen shown (or the blank display) when it puts ours back (PerOneMine4) */
void zb_lof_frame(void)
{
    u32 l = *(u32 *)(Z.lib[1] + ZO_GfxBase_LOFlist);
    if (l == lof_was)
        return;
    lof_was = l;
    int own = l != ZBLANK && l != lof_ours;
    if (Z.aga && own) {         /* (its list may know nothing of AGA: as it was before our screen's set them) */
        FMODE = zg_sprfm;
        BPLCON3 = 0x0C00;
        BPLCON4 = 0x0011;
    }
    COP2LC = own ? l : Z.shown ? *(u32 *)(Z.shown + SC_SIZEOF + 68) : ZBLANK;
}
/* the vertical blank's: the list is made again only when something it is made from changed. Done anew in every
 * frame, it kept a demo that waits for line 16 once a frame from ever seeing it (Nuance's Vendetta) */
void zb_screen_tick(void)
{
    const u8 *sc = (const u8 *)Z.shown;
    if (!sc)
        return;
    const u8 *ri = *(const u8 *const *)(sc + SC_ViewPort + VP_RasInfo);
    const u16 *c = *(const u16 *const *)(sc + SC_SIZEOF + 68);
    if (sc == sf.sc && c == sf.c && ri == sf.ri && !(c[41] & 0x0004) && c[41] == sf.con0 && *(const u32 *)(c + 50) == sf.fm &&
        *(const u32 *)(sc + SC_SIZEOF + 76) == sf.lb && *(const u32 *)(sc + SC_SIZEOF + 80) == sf.vb &&
        (!ri || (*(const u32 *)(ri + 4) == sf.rb && *(const u32 *)(ri + 8) == sf.off)) && *(const u16 *)sf.bm == sf.bpr) {
        const u32 *p = (const u32 *)(sf.bm + ZO_BitMap_Planes);
        u32 i = 0, n = sf.bm[ZO_BitMap_Depth] < 8 ? sf.bm[ZO_BitMap_Depth] : 8;
        while (i < n && p[i] == sf.p[i])
            i++;
        if (i == n && n == sf.n)
            return;
    }
    zb_screen_frame();
}
void zb_screen_frame(void)
{
    u8 *sc = (u8 *)Z.shown;
    sf.sc = 0;
    if (!sc)
        return;
    u16 *l = *(u16 **)(sc + SC_SIZEOF + 72);
    u8 *bm = *(u8 **)(sc + SC_SIZEOF + 76) ? *(u8 **)(sc + SC_SIZEOF + 76) : sc + SC_BitMap;
    /* the ViewPort's RasInfo (16.13: ScrollVPort, double buffers): its BitMap, if the program set another, and its
     * offsets. A Copper list's BitMap LoadView chose comes first (16.17) */
    const u8 *ri = *(const u8 *const *)(sc + SC_ViewPort + VP_RasInfo);
    u16 *c = *(u16 **)(sc + SC_SIZEOF + 68);
    s32 rx = 0, ry = 0, off = 0;
    int keep = c && !ri;
    if (ri && c_TypeOfMem((u32)ri)) {
        keep = c != 0;
        sf.rb = *(const u32 *)(ri + 4), sf.off = *(const u32 *)(ri + 8);
        const u8 *rb = *(const u8 *const *)(sc + SC_SIZEOF + 80) ? *(const u8 *const *)(sc + SC_SIZEOF + 80) :
                       *(const u8 *const *)(ri + 4);
        if (rb && c_TypeOfMem((u32)rb))
            bm = (u8 *)rb;
        rx = *(const s16 *)(ri + 8), ry = *(const s16 *)(ri + 10);
    }
    if (c) {                            /* show_screen's moves: DDFSTRT, DDFSTOP, BPLCON1 and the two modulos */
        /* 16.66: the fetch that puts the BitMap's pixel rx on the ViewPort's left edge and fills the window. In the
         * ViewPort's own pixels: du one fetch of a plane (16, 64 at FMODE 3), fu the least the chips start on (hires at the
         * 16-bit fetch: two words), 1 << cs colour clocks of it; at DDFSTRT ddf0 the data comes at $81. p: where the
         * BitMap's first fetched pixel belongs; what is left to the grid is BPLCON1's delay */
        int f3 = c[50] == 0x1FC && (c[51] & 3) == 3, sh = c[41] & 0x0040 ? 2 : c[41] & 0x8000 ? 1 : 0, ds = f3 ? 6 : 4,
            fs = f3 || sh == 2 ? 6 : sh ? 5 : 4, cs = fs - sh - 1;
        s32 bpr = *(u16 *)(bm + ZO_BitMap_BytesPerRow), lace = c[41] & 0x0004, x0 = win.x0 << sh, g = 0x81 << sh;
        s32 p = (win.px << sh) - rx, m = (x0 - p) >> ds, k, n, ddf0 = sh == 1 && !f3 ? 0x3C : 0x38;
        p += m << ds;
        k = (p - g) >> fs;
        u32 rem = (u32)(p - g) - ((u32)k << fs), fine = rem & ((1u << ds) - 1);
        m -= (s32)(rem >> ds);          /* (the fetch begins some words before p) */
        for (; ddf0 + k * (1 << cs) < 0x18; k++)
            m += 1 << (fs - ds);        /* (left of what the chips can fetch) */
        s32 ddf = ddf0 + k * (1 << cs);
        n = ((win.x1 << sh) - (g + k * (1 << fs) + (s32)fine) + (1 << fs) - 1) >> fs;
        while (n > 1 && ddf + ((n - 1) << cs) > 0xD8)
            n--;
        if (n < 1)
            n = 1;
        u32 d = fine >> sh;
        u32 con1 = (d & 15) | (Z.aga ? (d & 0x30) << 6 | (sh == 2 ? (fine & 3) << 8 : sh ? (fine & 1) << 9 : 0) : 0);
        c[37] = (u16)ddf;
        c[39] = (u16)(ddf + ((n - 1) << cs) - (cs > 3 && n > 1 ? 8 : 0));
        c[43] = (u16)(con1 | con1 << 4);
        int dbl = c[50] == 0x1FC && (c[51] & 0x4000);
        off = (ry + ((win.y0 - win.py) * (lace ? 2 : 1) >> (dbl ? 1 : 0))) * bpr + m * (1 << (ds - 3));
        /* interlaced (16.47): each field skips the other's rows; the list changed now is the next field's, and after
         * a long one (VPOSR's LOF, now) comes a short one, which shows rows 1, 3, 5... (HRM figure 2-1) */
        c[47] = c[49] = (u16)(bpr - (n << (fs - 3)) + (lace ? bpr : 0));
        if (dbl)                        /* BSCAN2: the first modulo after a row's first line, back to its start */
            c[47] = (u16)-(n << (fs - 3));
        if (lace && (VPOSR & 0x8000))
            off += bpr;
    }
    for (u32 i = 0; i < bm[ZO_BitMap_Depth] && i < shown_depth; i++, l += 4) {
        u32 p = plane_at(bm, i, c ? c[41] : 0) + (u32)off;
        l[1] = (u16)(p >> 16);
        l[3] = (u16)p;
    }
    if (!keep)
        return;
    sf.ri = ri, sf.bm = bm, sf.c = c, sf.con0 = c[41], sf.fm = *(const u32 *)(c + 50);
    sf.lb = *(const u32 *)(sc + SC_SIZEOF + 76), sf.vb = *(const u32 *)(sc + SC_SIZEOF + 80);
    sf.bpr = *(const u16 *)bm, sf.n = bm[ZO_BitMap_Depth] < 8 ? bm[ZO_BitMap_Depth] : 8;
    for (u32 i = 0; i < 8; i++)
        sf.p[i] = *(const u32 *)(bm + ZO_BitMap_Planes + 4 * i);
    sf.sc = sc;
}

/* ---- exec's message ports (the RKRM autodocs; offsets: MsgPort 34 bytes, mp_SigBit 15, mp_SigTask 16, mp_MsgList
 * 20, mp_Flags 14): PutMsg puts the message on the port and signals its task (PA_SIGNAL); WaitPort on an empty port
 * waits for a signal nothing can send (stopped, as Wait). The one port ZINE answers is its handler port (below). ---- */
#define MP_SigBit 15
#define MP_SigTask 16
#define MP_MsgList 20
#define MP_SIZEOF 34
static void initport(u8 *mp)
{
    zl_new((struct zlist *)(mp + MP_MsgList), 5);     /* NT_MESSAGE */
    mp[8] = 4;                          /* ln_Type NT_MSGPORT */
    mp[MP_SigBit] = 16;
    *(u32 *)(mp + MP_SigTask) = *(u32 *)(ZEXEC + ZO_ExecBase_ThisTask);
}

/* the message lists are changed with interrupts held off: the timer and audio.device reply from interrupts */
u32 c_GetMsg(u8 *mp)
{
    if (!mp)
        return 0;
    u16 s = zt_dis();
    u32 m = c_RemHead((struct zlist *)(mp + MP_MsgList));
    zt_en(s);
    return m;
}
/* mp_Flags (exec/ports.h): PA_SIGNAL 0 signals mp_SigTask, PA_SOFTINT 1 causes mp_SoftInt, PA_IGNORE 2 nothing */
void zb_port_put(u8 *mp, struct znode *m, u8 type)
{
    ((u8 *)m)[8] = type;                /* ln_Type */
    u16 s = zt_dis();
    c_AddTail((struct zlist *)(mp + MP_MsgList), m);
    zt_en(s);
    u32 st = *(u32 *)(mp + MP_SigTask);
    if ((mp[14] & 3) == 0 && st && mp[MP_SigBit] < 32)
        c_Signal(st, 1u << mp[MP_SigBit]);
    else if ((mp[14] & 3) == 1 && st)
        c_Cause((struct zint *)st);
}
#define port_put zb_port_put

/* ---- the handler port (docs/d29-zine.md 16.7): every file handle's fh_Type. ZINE has no handler process, but a
 * program may talk to "its file's handler" itself, as dos does: a StandardPacket (its message's ln_Name the
 * DosPacket: dp_Link 0, dp_Port 4, dp_Type 8, dp_Res1 12, dp_Res2 16, dp_Arg1.. 20; dos/dosextens.h, NDK 3.2) put
 * on fh_Type, dp_Arg1 the handle's fh_Arg1 (fh_Args). Spaceballs' Peek reads its packed data that way through its
 * overlay handle. PutMsg to this port answers at once, as the handler would: the action done by the dos call that
 * does it (Read, Write, Seek, Close), dp_Res1 and dp_Res2 set, dp_Port made this port and the message put on the
 * reply port the packet named (with its signal). An action ZINE does not know answers DOSFALSE and
 * ERROR_ACTION_NOT_KNOWN, named in the output (the first 4 times). ---- */
#define ACTION_FLUSH 27
#define ACTION_READ 82
#define ACTION_WRITE 87
#define ACTION_END 1007
#define ACTION_SEEK 1008
#define FH_IN 0x100u                    /* the fh_Args of Input() and Output() (files[] are 0-15) */
#define FH_OUT 0x101u
static u8 unknown_actions;

static u32 fh_of_arg(u32 a)
{
    return a == FH_IN ? Z.in_fh : a == FH_OUT ? Z.out_fh : a < NFILES && files[a].used ? files[a].fh >> 2 : 0;
}

/* 16.19: the actions on locks and the volume too (dos DoPkt sends them; the AmigaDOS manual's packet chapter and
 * dos/dosextens.h for their arguments): LOCATE_OBJECT 8 (lock, BSTR name, mode), FREE_LOCK 15, COPY_DIR 19,
 * EXAMINE_OBJECT 23 and EXAMINE_NEXT 24 (lock, BPTR FileInfoBlock), DISK_INFO 25 (BPTR InfoData), INFO 26 (lock, BPTR
 * InfoData), PARENT 29, CURRENT_VOLUME 7 (the volume's DOS list entry), IS_FILESYSTEM 1027 (yes) */
u32 c_FindDosEntry(u32 d, const char *name, u32 flags);
u32 c_LockDosList(u32 flags);
static u32 pkt_do(s32 type, const u32 *a, u32 *res2)
{
    u32 fh = fh_of_arg(a[0]), r1;
    Z.ioerr = 0;
    switch (type) {
    case ACTION_READ:
        r1 = c_Read(fh, (char *)a[1], (s32)a[2]);
        break;
    case ACTION_WRITE:
        r1 = c_Write(fh, (const char *)a[1], (s32)a[2]);
        break;
    case ACTION_SEEK:
        r1 = (u32)c_Seek(fh, (s32)a[1], (s32)a[2]);
        break;
    case ACTION_END:
        r1 = c_Close(fh) ? (u32)-1 : 0;
        break;
    case ACTION_FLUSH:
    case 1027:                          /* ACTION_IS_FILESYSTEM */
        r1 = (u32)-1;                   /* DOSTRUE: nothing is buffered; a filesystem */
        break;
    case 8: {                           /* ACTION_LOCATE_OBJECT */
        const u8 *b = (const u8 *)(a[1] << 2);
        char nm[256];
        u32 n = b && c_TypeOfMem((u32)b) ? b[0] : 0;
        for (u32 i = 0; i < n; i++)
            nm[i] = (char)b[1 + i];
        nm[n] = 0;
        u32 old = c_CurrentDir(a[0]);
        r1 = c_Lock(nm, (s32)a[2]);
        c_CurrentDir(old);
        break;
    }
    case 15:                            /* ACTION_FREE_LOCK */
        c_UnLock(a[0]);
        r1 = (u32)-1;
        break;
    case 19:                            /* ACTION_COPY_DIR */
        r1 = c_DupLock(a[0]);
        break;
    case 22: {                          /* ACTION_CREATE_DIR */
        const u8 *b = (const u8 *)(a[1] << 2);
        char nm[256];
        u32 n = b && c_TypeOfMem((u32)b) ? b[0] : 0;
        for (u32 i = 0; i < n; i++)
            nm[i] = (char)b[1 + i];
        nm[n] = 0;
        u32 old = c_CurrentDir(a[0]);
        r1 = c_CreateDir(nm);
        c_CurrentDir(old);
        break;
    }
    case 23:                            /* ACTION_EXAMINE_OBJECT */
        r1 = c_Examine(a[0], (u8 *)(a[1] << 2));
        break;
    case 24:                            /* ACTION_EXAMINE_NEXT */
        r1 = c_ExNext(a[0], (u8 *)(a[1] << 2));
        break;
    case 25:                            /* ACTION_DISK_INFO */
        r1 = c_Info(0, (u32 *)(a[0] << 2));
        break;
    case 26:                            /* ACTION_INFO */
        r1 = c_Info(a[0], (u32 *)(a[1] << 2));
        break;
    case 29:                            /* ACTION_PARENT */
        r1 = c_ParentDir(a[0]);
        break;
    case 7: {                           /* ACTION_CURRENT_VOLUME: the volume's entry as a BPTR */
        u32 d = c_LockDosList(8);
        r1 = d ? c_FindDosEntry(d, ((const struct zv_hdr *)Z.a.vol)->volname, 8) >> 2 : 0;
        break;
    }
    default:
        r1 = 0;
        Z.ioerr = 209;                  /* ERROR_ACTION_NOT_KNOWN */
        if (unknown_actions < 4) {
            unknown_actions++;
            say_at("ZINE: a packet of type ", (u32)type, " sent to a file's handler, which ZINE does not know: "
                   "answered with an error\n");
        }
    }
    *res2 = r1 == (u32)-1 || !r1 ? Z.ioerr : 0;
    return r1;
}

static void packet(struct znode *m)
{
    u32 *p = *(u32 **)((u8 *)m + 10);   /* ln_Name: the DosPacket */
    if (c_TypeOfMem((u32)p) == 0 || ((u32)p & 1))
        return;                         /* not a packet: nothing to answer, nowhere to reply */
    p[3] = pkt_do((s32)p[2], p + 5, &p[4]);
    u8 *rp = (u8 *)p[1];
    p[1] = Z.hport;
    if (rp && c_TypeOfMem((u32)rp))
        port_put(rp, m, 7);             /* NT_REPLYMSG */
}

/* DoPkt(port d1, action d2, arg1-5 d3-d7) (-240, V36; r the seven registers): the action done at once for ZINE's
 * handler port (every file handle's, lock's and DOS list entry's), dp_Res1 the answer and dp_Res2 IoErr(); any other
 * port is not a handler ZINE knows: DOSFALSE and ERROR_ACTION_NOT_KNOWN */
u32 c_DoPkt(const u32 *r)
{
    u32 res2 = 209;
    u32 r1 = r[0] == Z.hport ? pkt_do((s32)r[1], r + 2, &res2) : 0;
    Z.ioerr = res2;
    return r1;
}

void c_PutMsg(u8 *mp, struct znode *m)
{
    if (!mp || !m)
        return;
    if ((u32)mp == Z.hport)
        packet(m);
    else
        port_put(mp, m, 5);             /* NT_MESSAGE */
}
/* ReplyMsg: onto its mn_ReplyPort as NT_REPLYMSG; without one NT_FREEMSG (exec/nodes.h) */
void c_ReplyMsg(u8 *m)
{
    if (!m || !c_TypeOfMem((u32)m))
        return;
    u8 *rp = *(u8 **)(m + 14);
    if (!rp || (u32)rp == Z.hport || ((u32)rp & 1) || !c_TypeOfMem((u32)rp)) {
        m[8] = 6;
        return;
    }
    port_put(rp, (struct znode *)m, 7);
}
/* WaitPort: the port's signal waited for while its list is empty; with one task, an empty port nothing can fill (no
 * timer request or audio write under way) is a stop, as before */
u32 c_WaitPort(u8 *mp)
{
    if (!mp)
        zb_stop(ZH_STOP, ZS_WAIT);
    struct zlist *l = (struct zlist *)(mp + MP_MsgList);
    while (!l->head->succ) {
        if (!zt_on && !zb_timer_busy() && !zb_audio_busy() && !zi_live)
            zb_stop(ZH_STOP, ZS_WAIT);
        c_Wait(mp[MP_SigBit] < 32 ? 1u << mp[MP_SigBit] : 0);
    }
    return (u32)l->head;
}

u32 c_CreateMsgPort(void)
{
    u32 sig = c_AllocSignal(~0u);       /* a signal of its own (16.52), as the autodoc says: 0 when there is none */
    u8 *mp = sig < 32 ? (u8 *)zx_AllocMem(MP_SIZEOF, 1 << 16) : 0;
    if (mp) {
        initport(mp);
        mp[MP_SigBit] = (u8)sig;
    } else if (sig < 32)
        c_FreeSignal((s8)sig);
    return (u32)mp;
}

void c_DeleteMsgPort(u8 *mp)
{
    if (mp) {
        c_FreeSignal((s8)mp[MP_SigBit]);
        zx_FreeMem((u32)mp, MP_SIZEOF);
    }
}

/* ---- intuition's windows: a Window on the screen it names (or the first), its RastPort the screen's, an IDCMP
 * port with a signal of the task's own; the last one opened (or activated) gets the keys and the mouse (binput.c,
 * 16.17). Window 136 bytes: LeftEdge 4, TopEdge 6, Width 8, Height 10, Flags 24, IDCMPFlags 82, UserPort 86,
 * WScreen 46, RPort 50; NewWindow: LeftEdge 0, TopEdge 2, Width 4, Height 6, IDCMPFlags 10, Flags 14, Screen 30; WA_
 * tags 0x80000063 + n (WA_Left 1, WA_Top 2, WA_Flags 8, WA_ReportMouse 0x23, WA_RMBTrap 0x27) ---- */
#define WIN_SIZEOF 136
#define WIN_ALL (WIN_SIZEOF + MP_SIZEOF + 100 + 40 + 2)    /* its port; a RastPort and an empty BitMap for a window on no screen; which one it is */
_Static_assert(TT_WSEQ == WIN_ALL - 2, "ztui.h TT_WSEQ");
static u32 zb_wb_listed(void);
static u8 *pubscr, told_wb;
u32 c_OpenWindowTagList(const u8 *nw, const u32 *tags)
{
    static u16 count;
    u32 w = 0, h = 0, scr = 0, idcmp = 0, fl = 0, x = 0, y = 0, see = 0;        /* see: a title or gadgets */
    u8 pen[2] = { 255, 255 };           /* DetailPen, BlockPen; 255: the screen's */
    if (nw) {
        see = *(const u32 *)(nw + 18) | *(const u32 *)(nw + 26);
        pen[0] = nw[8], pen[1] = nw[9];
        x = *(const u16 *)nw;
        y = *(const u16 *)(nw + 2);
        w = *(const u16 *)(nw + 4);
        h = *(const u16 *)(nw + 6);
        idcmp = *(const u32 *)(nw + 10);
        fl = *(const u32 *)(nw + 14);
        scr = *(const u32 *)(nw + 30);
    }
    for (const u32 *t = tags; t; t += 2) {
        u32 tag = t[0], d = t[1];
        if (tag == 0)
            break;
        if (tag == 2) {
            if (!d)
                break;
            t = (const u32 *)d - 2;
            continue;
        }
        if (tag == 3) {
            t += 2 * d;
            continue;
        }
        if (tag == 0x8000006C || tag == 0x8000006E || tag - 0x80000081 < 4) see |= d;
        if (tag == 0x80000066) w = d;
        if (tag == 0x80000067) h = d;
        if (tag == 0x8000006A) idcmp = d;
        if (tag == 0x80000070) scr = d;
        if (tag == 0x80000064) x = d;
        if (tag == 0x80000065) y = d;
        if (tag == 0x8000006B) fl = d;
        if (tag - 0x80000068 < 2) pen[tag & 1] = (u8)d;
        if (tag == 0x80000086) fl = d ? fl | 0x200 : fl & ~0x200u;          /* WFLG_REPORTMOUSE */
        if (tag == 0x8000008A) fl = d ? fl | 0x10000 : fl & ~0x10000u;      /* WFLG_RMBTRAP */
    }
    u8 *win = (u8 *)zx_AllocMem(WIN_ALL, 1 << 16);
    if (!win)
        return 0;
    if (!scr)
        scr = zb_wb_listed();
    if (scr) {
        if (!w) w = *(const u16 *)((const u8 *)scr + SC_Width);
        if (!h) h = *(const u16 *)((const u8 *)scr + SC_Height);
        *(u32 *)(win + 50) = scr + SC_RastPort;
    } else {                            /* on the Workbench ZINE has not: a RastPort that draws nothing (16.56). With 0
                                         * there MoviePlayer set a flag in the CPU's vectors */
        u8 *rp = win + WIN_SIZEOF + MP_SIZEOF;
        c_InitRastPort(rp);
        c_InitBitMap(rp + 100, 0, (u16)(w ? w : 320), (u16)(h ? h : 200));
        *(u32 *)(rp + 4) = (u32)rp + 100;
        *(u32 *)(win + 50) = (u32)rp;
    }
    *(u16 *)(win + 8) = (u16)(w ? w : 320);
    *(u16 *)(win + 10) = (u16)(h ? h : 200);
    *(u16 *)(win + 4) = (u16)x;
    *(u16 *)(win + 6) = (u16)y;
    *(u32 *)(win + 24) = fl & ~0x2000u; /* WFLG_WINDOWACTIVE: binput.c's to set */
    *(u32 *)(win + 46) = scr;
    for (int i = 0; i < 2; i++)         /* an old proportional gadget is drawn with them */
        win[98 + i] = pen[i] != 255 ? pen[i] : scr ? ((const u8 *)scr)[SC_DetailPen + i] : (u8)i;
    *(u32 *)(win + 82) = idcmp;
    u8 *mp = win + WIN_SIZEOF;
    initport(mp);
    u32 sig = c_AllocSignal((u32)-1);   /* the port's own signal (a window's messages wake only its waiter) */
    mp[MP_SigBit] = (u8)(sig < 32 ? sig : 16);
    *(u32 *)(win + 86) = (u32)mp;
    *(u16 *)(win + TT_WSEQ) = ++count;
    zi_win_open(win);
    const u16 *sc = (const u16 *)(scr + SC_Width);
    see |= fl & 15;
    if (scr && scr != (u32)pubscr && (see || (zb_tt.open && (x | y || w < sc[0] || h < sc[1])))) {
        /* something to see, or smaller than its screen with the library there already: tintui.library finishes it (16.73) */
        zb_tui(~0u, 0);
        if (zb_tt.open)
            zb_tt.open(win, nw, tags);
    } else if (see && !told_wb++)
        say3("ZINE: ", Z.blk->name, " opens a window on the Workbench, which this mode has not: it is not seen\n");
    return (u32)win;
}

u32 c_OpenWindow(const u8 *nw) { return c_OpenWindowTagList(nw, 0); }
void c_CloseWindow(u8 *win)
{
    if (!win)
        return;
    zi_win_close(win);
    u8 *mp = win + WIN_SIZEOF;
    if (mp[MP_SigBit] != 16)
        c_FreeSignal(mp[MP_SigBit]);
    zx_FreeMem((u32)win, WIN_ALL);
}
/* SetMenuStrip(win a0, menu a1), ResetMenuStrip; ClearMenuStrip(win a0): the window keeps the strip, and nothing shows it */
u32 c_SetMenuStrip(u8 *win, u32 menu)
{
    static u8 said;
    if (win)
        *(u32 *)(win + 28) = menu;
    if (!said++)
        say3("ZINE: ", Z.blk->name, " has menus: this mode does not show them\n");
    return 1;
}
void c_ClearMenuStrip(u8 *win) { if (win) *(u32 *)(win + 28) = 0; }
u32 c_ModifyIDCMP(u8 *win, u32 f) { if (win) *(u32 *)(win + 82) = f; return 1; }
/* SetPointer(win a0, data a1, height d0, width d1, xoffset d2, yoffset d3), ClearPointer(win a0): kept in the Window; tintui.library
 * shows it (16.73) */
void c_SetPointer(u8 *w, u32 data, u8 h, u8 wd, u8 xo, u8 yo)
{
    if (w)
        *(u32 *)(w + 74) = data, w[78] = h, w[79] = wd, w[80] = xo, w[81] = yo;
}
void c_ClearPointer(u8 *w) { if (w) *(u32 *)(w + 74) = 0; }
/* ---- intuition: the public screen and screen buffers (16.12) ----
 * LockPubScreen(name a0) (-510): ZINE has no Workbench, but programs lock "the default public screen" to read its
 * size, mode and font before they open their own; NULL or "Workbench" gives a stand-in made once and never shown: a
 * hires screen of the display's width and height (640 x 256 PAL, 200 NTSC), 2 planes. Any other name: 0, said once.
 * UnlockPubScreen (-516) does nothing (the stand-in stays until the session ends). */
static u8 *pubscr;
static u8 wb_listed, wb_locked;         /* it is in the list of screens (16.31); the program has locked it */
u32 c_LockPubScreen(const char *name)
{
    if (name && !(name[0] == 'W' && streq(name, "Workbench"))) {
        static u8 said;
        if (!said++)
            zb_say_text("ZINE: no public screen \"", (u32)name, "\" (ZINE has only the Workbench stand-in)\n");
        return 0;
    }
    if (!pubscr) {
        u32 tags[] = { 0x80000023, 640, 0x80000024, Z.pal ? 256u : 200u, 0x80000025, 2, 0x80000032,
                       (Z.pal ? 0x00021000u : 0x00011000u) | 0x8000, 0x80000037, 1, 0 };
        pubscr = (u8 *)c_OpenScreenTagList(0, tags);
        if (pubscr) {
            *(u16 *)(pubscr + SC_ViewPort + VP_Modes) = 0x8000;    /* HIRES */
            scr_unlink(pubscr);         /* never shown: not one of the screens in depth order (16.17; with it there
                                         * Elude's demos went on to GetDisplayInfoData) */
        }
    }
    wb_locked = 1;
    return (u32)pubscr;
}
void c_UnlockPubScreen(const char *name, u32 scr) { (void)name, (void)scr; }
/* Blitz Basic's WbToScreen (d29 16.31) walks the screens from IntuitionBase FirstScreen for the Workbench's (sc_Flags
 * & 15 == 1) and ends the program when there is none. A Blitz program (its first instruction is jsr) with that
 * search in its code gets the stand-in in the list, behind; CloseWorkBench takes it out and frees it. Nobody else
 * pays its chip RAM. */
static u32 zb_wb_listed(void) { return wb_listed ? (u32)pubscr : 0; }
void zb_wb_for(u32 seg)
{
    if (*(const u16 *)((seg << 2) + 4) != 0x4EB9)
        return;
    for (int n = 0; seg && n < 256; seg = *(const u32 *)(seg << 2), n++) {
        const u16 *q = (const u16 *)((seg << 2) + 4);
        u32 size = ((const u32 *)(seg << 2))[-1];
        for (const u16 *e = q + (size > 16 ? size / 2 - 8 : 0); q < e; q++)
            if (*q == 0xC07C && q[1] == 15 && q[2] == 0x0C40 && q[3] == 1) {    /* and.w #15,d0; cmpi.w #1,d0 */
                u8 *sc = (u8 *)c_LockPubScreen(0);
                if (sc) {
                    *(u16 *)(sc + SC_Flags) = (*(u16 *)(sc + SC_Flags) & ~15u) | 1;
                    *(u32 *)(sc + 22) = *(u32 *)(sc + 26) = (u32)"Workbench Screen";     /* sc_Title, sc_DefaultTitle */
                    scr_place(sc, 0);
                    wb_listed = 1, wb_locked = 0;
                }
                return;
            }
    }
}
/* GetScreenData(buffer a0, size d0, type d1, screen a1) (-426): a copy of the screen's structure, at most the size asked:
 * the Workbench stand-in's (WBENCHSCREEN 1, PUBLICSCREEN 2) or the program's own (CUSTOMSCREEN 15) */
u32 c_GetScreenData(u8 *buf, u16 size, u16 type, const u8 *scr)
{
    if (type != 15)
        scr = (const u8 *)c_LockPubScreen(0);
    if (!buf || !scr)
        return 0;
    zmemcpy(buf, scr, size < SC_SIZEOF ? size : SC_SIZEOF);
    return 1;
}

/* AllocScreenBuffer(sc a0, bm a1, flags d0) (-768, V39; intuition/screens.h: struct ScreenBuffer { sb_BitMap,
 * sb_DBufInfo }, SB_SCREEN_BITMAP 1, SB_COPY_BITMAP 2): the screen's own BitMap, the program's, or a new one like the
 * screen's (its planes copied with SB_COPY_BITMAP); sb_DBufInfo a cleared DBufInfo (graphics/view.h, 84 bytes: its
 * dbi_SafeMessage at 8 and dbi_DispMessage at 40, which ChangeScreenBuffer replies at once to the ports the program
 * put in them). FreeScreenBuffer (-774) frees what AllocScreenBuffer made. ChangeScreenBuffer (-780) shows the
 * buffer's BitMap: the screen's RastPort and RasInfo take it and the shown screen's planes come from it. */
#define SB_SIZE 12                      /* sb_BitMap, sb_DBufInfo, then ZINE's: 1 when the BitMap is its own */
#define DBI_SIZE 84
u32 c_AllocScreenBuffer(u8 *sc, u32 bm, u32 flags)
{
    if (!sc)
        return 0;
    u8 *sbm = *(u8 **)(sc + SC_SIZEOF + 76) ? *(u8 **)(sc + SC_SIZEOF + 76) : sc + SC_BitMap;
    u32 *sb = (u32 *)zx_AllocMem(SB_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    u32 dbi = zx_AllocMem(DBI_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (!sb || !dbi) {
        if (sb) zx_FreeMem((u32)sb, SB_SIZE);
        if (dbi) zx_FreeMem(dbi, DBI_SIZE);
        return 0;
    }
    sb[1] = dbi;
    if (flags & 1)
        sb[0] = (u32)sbm;
    else if (bm)
        sb[0] = bm;
    else {
        u32 bpr = *(u16 *)(sbm + ZO_BitMap_BytesPerRow), h = *(u16 *)(sbm + ZO_BitMap_Rows), d = sbm[ZO_BitMap_Depth], row = zbm_row(sbm);
        u8 *nb = (u8 *)c_AllocBitMap(row * 8, h, d, 2, (u32)sbm);
        if (!nb) {
            zx_FreeMem((u32)sb, SB_SIZE);
            zx_FreeMem(dbi, DBI_SIZE);
            return 0;
        }
        if (flags & 2)
            for (u32 i = 0; i < d && i < 8; i++) {
                u8 *to = *(u8 **)(nb + ZO_BitMap_Planes + 4 * i), *from = *(u8 **)(sbm + ZO_BitMap_Planes + 4 * i);
                for (u32 y = 0; y < h; y++, to += *(u16 *)(nb + ZO_BitMap_BytesPerRow), from += bpr)
                    zmemcpy(to, from, row);
            }
        sb[0] = (u32)nb;
        sb[2] = 1;
    }
    return (u32)sb;
}
void c_FreeScreenBuffer(u8 *sc, u32 *sb)
{
    (void)sc;
    if (!sb)
        return;
    if (sb[2])
        c_FreeBitMap((u8 *)sb[0]);
    if (sb[1])
        zx_FreeMem(sb[1], DBI_SIZE);
    zx_FreeMem((u32)sb, SB_SIZE);
}
u32 c_ChangeScreenBuffer(u8 *sc, u32 *sb)
{
    if (!sc || !sb || !sb[0])
        return 0;
    *(u32 *)(sc + SC_SIZEOF + 76) = sb[0];
    *(u32 *)(sc + SC_RastPort + RP_BitMap) = sb[0];
    u8 *ri = *(u8 **)(sc + SC_ViewPort + VP_RasInfo);
    if (ri)
        *(u32 *)(ri + 4) = sb[0];
    if (vras_of(sc + SC_ViewPort))
        vras_take(sc + SC_ViewPort);
    if (Z.shown == (u32)sc)
        zb_screen_frame();              /* the planes from the new BitMap, from the next frame on */
    u8 *dbi = (u8 *)sb[1];
    for (u32 o = 8; dbi && o <= 40; o += 32) {
        u8 *rp = *(u8 **)(dbi + o + 14);    /* the message's mn_ReplyPort */
        if (rp && c_TypeOfMem((u32)rp))
            port_put(rp, (struct znode *)(dbi + o), 7);
    }
    return 1;
}

/* AllocDBufInfo(vp a0) (-966, V39), FreeDBufInfo(dbi a1) (-972), ChangeVPBitMap(vp a0, bm a1, dbi a2) (-942): the
 * ViewPort's RasInfo shows the BitMap (the shown screen's planes from the next frame), the DBufInfo's two messages
 * replied at once (16.13) */
u32 c_AllocDBufInfo(u8 *vp) { (void)vp; return zx_AllocMem(DBI_SIZE, MEMF_PUBLIC | MEMF_CLEAR); }
void c_FreeDBufInfo(u32 dbi) { if (dbi) zx_FreeMem(dbi, DBI_SIZE); }
void c_ChangeVPBitMap(u8 *vp, u32 bm, u8 *dbi)
{
    u8 *ri = vp && c_TypeOfMem((u32)vp) ? *(u8 **)(vp + VP_RasInfo) : 0;
    if (!ri || !bm || !c_TypeOfMem((u32)ri))
        return;
    *(u32 *)(ri + 4) = bm;
    vras_take(vp);
    if (Z.shown && (vp == (u8 *)Z.shown + SC_ViewPort || (Z.shown == (u32)vscr && vp == vsrc))) {
        if (Z.shown == (u32)vscr)
            *(u32 *)(vscr + SC_SIZEOF + ZSCR_EXTRA + 4) = bm;
        zb_screen_frame();
    }
    for (u32 o = 8; dbi && c_TypeOfMem((u32)dbi) && o <= 40; o += 32) {
        u8 *rp = *(u8 **)(dbi + o + 14);
        if (rp && c_TypeOfMem((u32)rp))
            port_put(rp, (struct znode *)(dbi + o), 7);
    }
}

/* ViewAddress (-294): intuition's own View (IntuitionBase's ViewLord), as old programs ask for it (16.14) */
u32 c_ViewAddress(void) { return IB_VIEWLORD(Z.lib[3]); }

u32 c_ViewPortAddress(const u8 *win)
{
    u32 scr = win ? *(const u32 *)(win + 46) : 0;
    return scr ? scr + SC_ViewPort : 0;
}

/* ---- intuition: what take-over start-up code calls ---- */
u32 c_CloseWorkBench(void)
{
    if (wb_listed && !wb_locked && !zi_win_on((u32)pubscr)) {     /* (as intuition: not when locked or with a window on it) */
        wb_listed = 0;
        c_CloseScreen(pubscr);
        pubscr = 0;
    }
    return 1;                           /* yes on purpose (5.5): demos take no for "cannot close it" */
}
u32 c_OpenWorkBench(void) { return 0; }

/* ---- the tables ---- */
#define F(x) extern void zs_##x(void)
#define X(x) extern void zx_##x(void)
F(Alert); F(SetIntVector); F(AddIntServer); F(RemIntServer); F(AllocMem); F(AllocAbs); F(FreeMem); F(AvailMem);
F(Insert); F(AddHead); F(AddTail); F(Remove); F(RemHead); F(RemTail); F(Enqueue); F(FindName); F(FindTask);
F(SetTaskPri); F(SetExcept); F(SetSignal); F(Wait); F(Signal); F(AllocSignal); F(FreeSignal); F(OldOpenLibrary); F(OpenLibrary);
F(CloseLibrary); F(TaggedOpenLibrary); F(StackSwap); F(OpenResource); F(OpenDevice); F(CloseDevice); F(SetFunction); F(RawDoFmt); F(TypeOfMem); F(CopyMem);
F(CacheControl); F(AllocVec); F(FreeVec); F(CreatePool); F(DeletePool); F(AllocPooled); F(FreePooled);
F(InitRastPort); F(InitBitMap); F(GetPrefs); F(AllocRaster); F(FreeRaster); F(AllocBitMap); F(FreeBitMap);
F(Cause); F(AllocMisc); F(FreeMisc); F(AllocPotBits); F(FreePotBits); F(WritePotgo); F(AddICRVector); F(RemICRVector); F(AbleICR); F(SetICR); F(goon);
F(Open); F(Close); F(Seek); F(LoadSeg); F(UnLoadSeg);
F(DoIO); F(SendIO); F(CheckIO); F(WaitIO); F(AbortIO);
F(TimerBeginIO); F(TimerAbortIO); F(AddTime); F(SubTime); F(CmpTime); F(ReadEClock); F(GetSysTime);
F(GetMsg); F(PutMsg); F(ReplyMsg); F(WaitPort); F(CreateMsgPort); F(DeleteMsgPort);
F(ScreenToBack); F(ShowTitle); F(FreeCprList); F(UCopperListInit); F(CMove); F(CWait); F(CBump); F(FreeCopList); F(FreeVPortCopLists); F(FindDisplayInfo); F(GfxNew); F(GfxFree); F(GfxAssociate); F(GfxLookUp); F(OpenMonitor); F(CloseMonitor); F(QBlit); F(QBSBlit); F(SelectInput); F(SelectOutput); F(SetVBuf); F(WriteChars); F(CurrentTime); F(DoubleClick); F(NextDisplayInfo); F(GetDisplayInfoData); F(OpenWindowTagList); F(OpenWindow); F(CloseWindow); F(ModifyIDCMP); F(SetMenuStrip); F(ClearMenuStrip); F(SetPointer); F(ClearPointer); F(ViewPortAddress);
F(LoadRGB32); F(SetRGB32); F(OpenScreenTagList); F(OpenScreen); F(CloseScreen); F(ScreenToFront);
F(LoadView); F(WaitTOF); F(WaitBlit); F(OwnBlitter); F(DisownBlitter); F(VBeamPos); F(SetRGB4); F(LoadRGB4);
F(Output); F(Input); F(Write); F(Read); F(PutStr); F(VPrintf); F(VFPrintf); F(FPuts); F(FPutC); F(Flush); F(IoErr);
F(SetIoErr); F(CompareDates); F(LockDosList); F(UnLockDosList); F(NextDosEntry); F(FindDosEntry); F(GetDeviceProc); F(FreeDeviceProc); F(DeviceProc); F(Delay); F(Execute); F(RunCommand); F(SystemTagList); F(CloseWorkBench); F(OpenWorkBench); F(rts); F(one);
F(InitStruct); F(MakeLibrary); F(MakeFunctions); F(FindResident); F(InitResident); F(AddLibrary); F(RemLibrary);
F(SumLibrary); F(AddResource); F(InitSemaphore); F(ObtainSemaphore); F(ReleaseSemaphore); F(AttemptSemaphore);
F(DeleteFile); F(Rename); F(AudioBeginIO); F(AudioAbortIO); F(ConBeginIO); F(ConAbortIO); F(ViewAddress); F(InpBeginIO); F(ZiBeginIO); F(ZiAbortIO); F(TdBeginIO); F(TdAbortIO); F(RawKeyConvert); F(PeekQualifier); F(RetA0);
X(Supervisor); X(Disable); X(Enable); X(Forbid); X(Permit); X(SetSR); X(GetCC); X(CacheClearU); X(ColdReboot); X(Exit);
X(SuperState); X(UserState);
F(RawIOInit); F(RawMayGetChar); F(RawPutChar); F(CreateIORequest); F(DeleteIORequest); F(AddPort); F(RemPort);
F(FindPort); F(IsInteractive); F(WaitForChar); F(GetVar); F(StrToLong); F(Cli); F(SetVar); F(DeleteVar); F(FindVar); F(FRead); F(FWrite); F(GetProgramName); F(GetArgStr); F(ReadArgs); F(FreeArgs);
F(AllocDosObject); F(FreeDosObject); F(OpenFont); F(CloseFont); F(SetFont); F(AskFont); F(TextLength); F(Text);
F(Move); F(SetAPen); F(SetBPen); F(SetDrMd); F(RectFill); F(SetRast); F(SetChipRev); F(GetBitMapAttr);
F(BestModeIDA); F(LockPubScreen); F(UnlockPubScreen); F(GetScreenData); F(AllocScreenBuffer); F(FreeScreenBuffer);
F(ChangeScreenBuffer);
/* d29 16.13 */
F(Allocate); F(Deallocate); F(FindSemaphore); F(AddSemaphore); F(GetVPModeID); F(ModeNotAvailable); F(BltClear); F(GetSprite);
F(FreeSprite); F(Draw); F(PolyDraw); F(VideoControl); F(ScrollVPort); F(MakeVPort); F(MrgCop); F(QueryOverscan);
F(WBenchTo); F(ActivateWindow); F(DisplayAlert); F(AllocRemember); F(FreeRemember); F(DrawBorder);
F(EasyRequestArgs); F(AutoRequest); F(IntuiTextLength); F(RethinkDisplay); F(MakeScreen); F(MoveScreen); F(Lock); F(UnLock); F(DupLock); F(Examine);
F(ExNext); F(Info); F(CurrentDir); F(ParentDir); F(DateStamp); F(DupLockFromFH); F(OpenFromLock); F(ParentOfFH);
F(ExamineFH); F(NameFromLock); F(SameLock); F(AssignLock); F(AssignPath); F(AssignAdd); F(RemAssignList);
F(GetColorMap); F(FreeColorMap); F(GetRGB4); F(SetRGB4CM); F(SetRGB32CM); F(GetRGB32); F(InitVPort); F(InitView);
F(SumKickData); F(Fault); F(PrintFault); F(WaitBOVP); F(WritePixel); F(ReadPixel);
F(AllocDBufInfo); F(FreeDBufInfo); F(ChangeVPBitMap); F(FilePart); F(PathPart); F(AddPart);
F(CreateNewProc); F(CreateProc); F(AddTask); F(RemTask);
F(DoPkt); F(AllocEntry); F(FreeEntry); F(GetProgramDir); F(SetProgramDir); F(GetCurrentDirName); F(SetCurrentDirName); F(CreateDir); F(SetAttr); F(FGetC); F(UnGetC); F(FGets); F(ChangeSprite); F(MoveSprite); F(GetExtSpriteA); F(AllocSpriteDataA); F(ChangeExtSpriteA); F(FreeSpriteData);

/* the offsets: the RKRM's Function Offset Reference (V37), the pools and ColdReboot from the NDK 3.2's exec_lib.fd */
static const u16 exec_lvo[] = { 30, 108, 114, 120, 126, 132, 138, 144, 162, 168, 174, 198, 204, 210, 216, 234, 240,
    246, 252, 258, 264, 270, 276, 294, 300, 306, 318, 324, 330, 336, 408, 414, 420, 444, 450, 498, 522, 528, 534, 552,
    624, 630, 636, 642, 648, 684, 690, 696, 702, 708, 714, 726, 732, 810, 366, 372, 378, 384, 666, 672, 456, 462, 468,
    474, 480, 180,
    78, 84, 90, 96, 102, 396, 402, 426, 486, 558, 564, 570, 576, 678, 720,
    150, 156, 504, 510, 516, 654, 660, 354, 360, 390,
    186, 192, 594, 600, 606, 612, 282, 288, 312, 222, 228 };
static void (*const exec_fn[])(void) = { zx_Supervisor, zs_Alert, zs_rts, zx_Disable, zx_Enable, zx_Forbid,
    zx_Permit, zx_SetSR, zs_SetIntVector, zs_AddIntServer, zs_RemIntServer, zs_AllocMem, zs_AllocAbs, zs_FreeMem,
    zs_AvailMem, zs_Insert, zs_AddHead, zs_AddTail, zs_Remove, zs_RemHead, zs_RemTail, zs_Enqueue, zs_FindName,
    zs_FindTask, zs_SetTaskPri, zs_SetSignal, zs_Wait, zs_Signal, zs_AllocSignal, zs_FreeSignal, zs_OldOpenLibrary,
    zs_CloseLibrary, zs_SetFunction, zs_OpenDevice, zs_CloseDevice, zs_OpenResource, zs_RawDoFmt, zx_GetCC,
    zs_TypeOfMem, zs_OpenLibrary, zs_CopyMem, zs_CopyMem, zx_CacheClearU, zx_CacheClearU, zs_CacheControl,
    zs_AllocVec, zs_FreeVec, zs_CreatePool, zs_DeletePool, zs_AllocPooled, zs_FreePooled, zx_ColdReboot,
    zs_StackSwap, zs_TaggedOpenLibrary, zs_PutMsg, zs_GetMsg, zs_ReplyMsg, zs_WaitPort, zs_CreateMsgPort,
    zs_DeleteMsgPort, zs_DoIO, zs_SendIO, zs_CheckIO, zs_WaitIO, zs_AbortIO,
    zs_Cause,
    zs_InitStruct, zs_MakeLibrary, zs_MakeFunctions, zs_FindResident, zs_InitResident, zs_AddLibrary, zs_RemLibrary,
    zs_SumLibrary, zs_AddResource, zs_InitSemaphore, zs_ObtainSemaphore, zs_ReleaseSemaphore, zs_AttemptSemaphore,
    zs_ObtainSemaphore, zs_AttemptSemaphore,
    zx_SuperState, zx_UserState, zs_RawIOInit, zs_RawMayGetChar, zs_RawPutChar, zs_CreateIORequest,
    zs_DeleteIORequest, zs_AddPort, zs_RemPort, zs_FindPort,
    zs_Allocate, zs_Deallocate, zs_FindSemaphore, zs_AddSemaphore, zs_Remove, zs_SumKickData, zs_AddTask, zs_RemTask, zs_SetExcept,
    zs_AllocEntry, zs_FreeEntry };
static const u16 gfx_lvo[] = { 192, 222, 228, 270, 288, 384, 456, 462, 390, 492, 498, 918, 924, 882, 852, 198,
    72, 78, 66, 474, 54, 60, 240, 342, 348, 354, 306, 234, 888, 960, 1050,
    792, 798, 300, 408, 414, 246, 336, 708, 588, 216, 210, 966, 972, 942,
    570, 576, 582, 630, 996, 900, 204, 360, 402, 324, 318, 564, 726, 732, 756, 594, 372, 378, 366, 546, 540,
    420, 426, 930, 1020, 1026, 1032, 660, 666, 672, 702, 714, 720, 276, 294, 816, 822 };
static void (*const gfx_fn[])(void) = { zs_LoadRGB4, zs_LoadView, zs_WaitBlit, zs_WaitTOF, zs_SetRGB4, zs_VBeamPos,
    zs_OwnBlitter, zs_DisownBlitter, zs_InitBitMap, zs_AllocRaster, zs_FreeRaster, zs_AllocBitMap, zs_FreeBitMap,
    zs_LoadRGB32, zs_SetRGB32, zs_InitRastPort,
    zs_OpenFont, zs_CloseFont, zs_SetFont, zs_AskFont, zs_TextLength, zs_Text, zs_Move, zs_SetAPen, zs_SetBPen,
    zs_SetDrMd, zs_RectFill, zs_SetRast, zs_SetChipRev, zs_GetBitMapAttr, zs_BestModeIDA,
    zs_GetVPModeID, zs_ModeNotAvailable, zs_BltClear, zs_GetSprite, zs_FreeSprite, zs_Draw, zs_PolyDraw,
    zs_VideoControl, zs_ScrollVPort, zs_MakeVPort, zs_MrgCop, zs_AllocDBufInfo, zs_FreeDBufInfo, zs_ChangeVPBitMap,
    zs_GetColorMap, zs_FreeColorMap, zs_GetRGB4, zs_SetRGB4CM, zs_SetRGB32CM, zs_GetRGB32, zs_InitVPort, zs_InitView,
    zs_WaitBOVP, zs_WritePixel, zs_ReadPixel, zs_FreeCprList, zs_FindDisplayInfo, zs_NextDisplayInfo,
    zs_GetDisplayInfoData, zs_UCopperListInit, zs_CMove, zs_CWait, zs_CBump, zs_FreeCopList, zs_FreeVPortCopLists,
    zs_ChangeSprite, zs_MoveSprite, zs_GetExtSpriteA, zs_AllocSpriteDataA, zs_ChangeExtSpriteA, zs_FreeSpriteData,
    zs_GfxNew, zs_GfxFree, zs_GfxAssociate, zs_GfxLookUp, zs_OpenMonitor, zs_CloseMonitor,
    zs_QBlit, zs_QBSBlit, zs_one, zs_rts /* (ExtendFont, StripFont: our fonts have no extension of their own) */ };
static const u16 dos_lvo[] = { 78, 42, 48, 54, 60, 132, 144, 198, 312, 342, 354, 360, 462, 948, 954, 30, 36, 66, 150,
    156, 222, 72, 216, 324, 330, 576, 534, 798, 858, 228, 234,
    84, 90, 96, 102, 108, 114, 126, 210, 192, 372, 378, 384, 390, 402, 420, 870, 876, 882, 468, 474, 498, 138,
    738, 654, 660, 666, 690, 684, 642, 648, 174, 240, 186, 180, 396, 306, 318, 336,
    612, 618, 624, 630, 636, 606, 600, 594, 120, 204, 564, 558, 294, 300, 366, 942, 906, 504, 768, 816, 492, 900, 912, 918 };
static void (*const dos_fn[])(void) = { zs_Rename, zs_Read, zs_Write, zs_Input, zs_Output, zs_IoErr, zx_Exit, zs_Delay,
    zs_FPutC, zs_FPuts, zs_VFPrintf, zs_Flush, zs_SetIoErr, zs_PutStr, zs_VPrintf, zs_Open, zs_Close, zs_Seek,
    zs_LoadSeg, zs_UnLoadSeg, zs_Execute, zs_DeleteFile, zs_IsInteractive, zs_FRead, zs_FWrite, zs_GetProgramName,
    zs_GetArgStr, zs_ReadArgs, zs_FreeArgs, zs_AllocDosObject, zs_FreeDosObject,
    zs_Lock, zs_UnLock, zs_DupLock, zs_Examine, zs_ExNext, zs_Info, zs_CurrentDir, zs_ParentDir, zs_DateStamp,
    zs_DupLockFromFH, zs_OpenFromLock, zs_ParentOfFH, zs_ExamineFH, zs_NameFromLock, zs_SameLock, zs_FilePart,
    zs_PathPart, zs_AddPart, zs_Fault, zs_PrintFault, zs_CreateNewProc, zs_CreateProc, zs_CompareDates, zs_LockDosList,
    zs_UnLockDosList, zs_LockDosList, zs_NextDosEntry, zs_FindDosEntry, zs_GetDeviceProc, zs_FreeDeviceProc,
    zs_DeviceProc, zs_DoPkt, zs_SetAttr, zs_SetAttr, zs_SetAttr, zs_FGetC, zs_UnGetC, zs_FGets,
    zs_AssignLock, zs_AssignPath, zs_AssignPath, zs_AssignAdd, zs_RemAssignList, zs_SystemTagList,
    zs_GetProgramDir, zs_SetProgramDir, zs_CreateDir, zs_WaitForChar, zs_GetCurrentDirName, zs_SetCurrentDirName,
    zs_SelectInput, zs_SelectOutput, zs_SetVBuf, zs_WriteChars, zs_GetVar, zs_RunCommand,
    zs_LoadSeg /* (NewLoadSeg: AmigaOS has no tags for it) */, zs_StrToLong, zs_Cli, zs_SetVar, zs_DeleteVar, zs_FindVar };
static const u16 int_lvo[] = { 30, 792, 78, 210, 612, 198, 66, 252, 246, 606, 204, 72, 150, 270, 60, 300,
    510, 516, 426, 768, 774, 780,
    474, 342, 336, 450, 90, 396, 408, 108, 588, 390, 384, 378, 162, 294, 282, 348, 330, 264, 702, 54, 126, 132,
    414, 420, 84, 96, 102 };
static void (*const int_fn[])(void) = { zs_rts,    /* (OpenIntuition: it is open) */
    zs_MoveScreen, /* (ScreenPosition: as MoveScreen, no answer) */ zs_CloseWorkBench, zs_OpenWorkBench, zs_OpenScreenTagList, zs_OpenScreen,
    zs_CloseScreen, zs_ScreenToFront, zs_ScreenToBack, zs_OpenWindowTagList, zs_OpenWindow, zs_CloseWindow,
    zs_ModifyIDCMP, zs_SetPointer, zs_ClearPointer, zs_ViewPortAddress,
    zs_LockPubScreen, zs_UnlockPubScreen, zs_GetScreenData, zs_AllocScreenBuffer, zs_FreeScreenBuffer,
    zs_ChangeScreenBuffer,
    zs_QueryOverscan, zs_WBenchTo, zs_WBenchTo, zs_ActivateWindow, zs_DisplayAlert, zs_AllocRemember,
    zs_FreeRemember, zs_DrawBorder, zs_EasyRequestArgs, zs_RethinkDisplay, zs_RethinkDisplay, zs_MakeScreen,
    zs_MoveScreen, zs_ViewAddress, zs_ShowTitle, zs_AutoRequest, zs_IntuiTextLength,
    zs_SetMenuStrip, zs_SetMenuStrip, zs_ClearMenuStrip, zs_GetPrefs, zs_GetPrefs,
    zs_rts, zs_rts,       /* (LockIBase, UnlockIBase: one program, nothing to lock) */
    zs_CurrentTime, zs_rts /* (DisplayBeep) */, zs_DoubleClick };
_Static_assert(sizeof exec_lvo / 2 == sizeof exec_fn / sizeof exec_fn[0], "exec table");
_Static_assert(sizeof gfx_lvo / 2 == sizeof gfx_fn / sizeof gfx_fn[0], "graphics table");
_Static_assert(sizeof dos_lvo / 2 == sizeof dos_fn / sizeof dos_fn[0], "dos table");
_Static_assert(sizeof int_lvo / 2 == sizeof int_fn / sizeof int_fn[0], "intuition table");

static const u16 slots[4] = { ZEXEC_SLOTS, 176, 193, 202 };   /* the NDK 3.2's .fd files: graphics, dos, intuition */
static const u16 possize[4] = { 632, 1024, 256, 256 };

static u32 area;                        /* the next free byte of the area (the ZINE block) */
static u32 take(u32 n)
{
    u32 a = (area + 3) & ~3u;
    area = a + n;
    zmemset((void *)a, 0, n);
    return a;
}

static const char idstr[] = "ZINE 40.1 (Zenix's small AmigaOS)\r\n";

static void lib_init(int i, u32 base)
{
    struct zlib *l = (struct zlib *)base;
    l->node.type = NT_LIBRARY;
    l->node.name = (char *)libname[i];
    l->negsize = (u16)(slots[i] * 6);
    l->possize = possize[i];
    l->version = 40;
    l->revision = 1;
    l->idstring = (char *)idstr;
    l->opencnt = 1;
    Z.lib[i] = base;
}

/* ---- timer.device (the RKRM's Devices manual; IORequest: mn_ReplyPort 14, io_Device 20, io_Command 28, io_Flags 30,
 * io_Error 31; timerequest's timeval at 32): the time is CIA-A's time-of-day counter, which counts the display's
 * frames (20 ms on PAL), so it is as fine as a frame. TR_ADDREQUEST is kept until it is due; WaitIO, DoIO and Wait
 * wait for it (one process: nothing else could run meanwhile), CheckIO says whether it is. ---- */
#define TR_ADDREQUEST 9
#define TR_GETSYSTIME 10
#define TR_SETSYSTIME 11
#define IOF_QUICK 1
#define NTREQ 16
static u8 *treq[NTREQ];
static u32 tdue[NTREQ];
static u32 tlast, thigh;                /* the counter's last value and the times it wrapped (24 bits) */

static u32 ticks(void)                  /* frames since the program started, monotonic (interrupts read it too) */
{
    u16 s = zt_dis();
    u32 hi = CIAA(CIA_TODHI), mid = CIAA(CIA_TODMID), lo = CIAA(CIA_TODLO);
    u32 t = hi << 16 | mid << 8 | lo;
    if (t < tlast)
        thigh++;
    tlast = t;
    t = ((thigh << 24) | t) - Z.tod0;
    zt_en(s);
    return t;
}
u32 zb_frames(void) { return ticks(); }

static u32 hz(void) { return Z.pal ? 50 : 60; }
u32 zb_ticks50(void) { u32 t = ticks(); return Z.pal ? t : t / 6 * 5 + t % 6 * 5 / 6; }    /* in 1/50 s */
void zb_say(const char *s) { zb_out(s, slen(s)); }

/* the time as GetSysTime, CurrentTime and a timer request's answer have it: seconds since 1978-01-01, as DateStamp (Zenix's
 * clock at the hand-over and the frames since) */
static u32 tv_base(void)
{
    u32 now = ((const struct zv_hdr *)Z.a.vol)->now;
    return now > 252460800u ? now - 252460800u : 0;
}
static void tv_now(u32 *tv)
{
    u32 t = ticks();
    tv[0] = tv_base() + t / hz();
    tv[1] = (t % hz()) * (1000000u / hz());
}

/* a request done: replied to its port (unless quick) with the io_Error its command set */
void zb_io_done(u8 *io)
{
    io[8] = 7;                          /* ln_Type NT_REPLYMSG */
    if (io[30] & IOF_QUICK)
        return;
    u8 *rp = *(u8 **)(io + 14);
    if (rp)
        port_put(rp, (struct znode *)io, 7);
}

static int pending(u8 *io)
{
    for (int i = 0; i < NTREQ; i++)
        if (treq[i] == io)
            return i;
    return -1;
}

/* the requests that are due completed (from a task, the vertical blank or the idle loop): how many */
int zb_timer_poll(void)
{
    int n = 0;
    u32 now = ticks();
    for (int i = 0; i < NTREQ; i++) {
        u16 s = zt_dis();
        u8 *io = treq[i] && (s32)(now - tdue[i]) >= 0 ? treq[i] : 0;
        if (io)
            treq[i] = 0;
        zt_en(s);
        if (io) {
            zb_io_done(io);
            n++;
        }
    }
    return n;
}
int zb_timer_busy(void)
{
    for (int i = 0; i < NTREQ; i++)
        if (treq[i])
            return 1;
    return 0;
}

/* the earliest due request, waited for and completed: 1, or 0 when none is waiting */
static int timer_step(void)
{
    int best = -1;
    for (int i = 0; i < NTREQ; i++)
        if (treq[i] && (best < 0 || (s32)(tdue[i] - tdue[best]) < 0))
            best = i;
    if (best < 0)
        return 0;
    while ((s32)(ticks() - tdue[best]) < 0)
        ;
    u8 *io = treq[best];
    treq[best] = 0;
    zb_io_done(io);
    return 1;
}

void c_TimerBeginIO(u8 *io)
{
    u16 cmd = *(u16 *)(io + 28);
    u32 *tv = (u32 *)(io + 32);
    io[8] = 5;                          /* NT_MESSAGE: in progress */
    io[31] = 0;
    if (cmd == TR_ADDREQUEST) {
        /* the units (devices/timer.h; 16.13): MICROHZ 0 and VBLANK 1 a time from now, WAITUNTIL 2 a system time
         * (GetSysTime's), ECLOCK 3 E-clock ticks from now, WAITECLOCK 4 an E-clock value (ReadEClock's); in frames */
        u32 unit = *(u32 *)(io + 24), now = ticks(), n;
        if (unit == 3 || unit == 4) {
            u32 e = Z.a.eclock_hz / hz();       /* E-clock ticks a frame (ReadEClock's scale) */
            u32 q = ~0u;                /* (hi:lo) / e, in two 16-bit steps (hi < e < 65536: no 64-bit division) */
            if (e && tv[0] < e) {
                u32 a = tv[0] << 16 | tv[1] >> 16, b = (a % e) << 16 | (tv[1] & 0xFFFF);
                q = (a / e) << 16 | b / e;
            }
            n = unit == 3 ? q : q > now ? q - now : 0;
        } else {
            u32 sec = unit != 2 ? tv[0] : tv[0] > tv_base() ? tv[0] - tv_base() : 0;
            n = sec > 0x7FFFFFFFu / hz() ? 0x7FFFFFFFu : sec * hz() + (tv[1] % 1000000u * hz() + 999999u) / 1000000u;
            if (unit == 2)
                n = n > now ? n - now : 0;
        }
        u32 due = ticks() + n;
        io[30] &= (u8)~IOF_QUICK;
        u16 s = zt_dis();
        for (int i = 0; i < NTREQ; i++)
            if (!treq[i]) {
                tdue[i] = due;
                treq[i] = io;
                zt_en(s);
                return;
            }
        zt_en(s);
        io[31] = (u8)-1;                /* no room: IOERR_OPENFAIL as the nearest refusal */
        zb_io_done(io);
        return;
    }
    if (cmd == TR_GETSYSTIME)
        tv_now(tv);
    else if (cmd != TR_SETSYSTIME) {
        io[31] = (u8)-3;                /* IOERR_NOCMD */
        if (!(io[30] & IOF_QUICK))
            zb_io_done(io);
        return;
    }
    zb_io_done(io);
}

void c_TimerAbortIO(u8 *io)
{
    u16 s = zt_dis();
    int i = pending(io);
    if (i >= 0)
        treq[i] = 0;
    zt_en(s);
    if (i >= 0) {
        zb_io_done(io);
        io[31] = (u8)-2;                /* IOERR_ABORTED */
    }
}

/* exec's I/O calls for every device ZINE has (timer.device only) */
u32 c_CheckIO(u8 *io)
{
    zb_timer_poll();
    return io && pending(io) < 0 && !zb_audio_pending(io) && !zb_con_pending(io) && !zi_pending(io) && !zb_td_pending(io) ? (u32)io : 0;
}
s32 c_WaitIO(u8 *io)
{
    if (!io)
        return 0;
    u8 *wp = *(u8 **)(io + 14);
    while (zt_on && wp && (pending(io) >= 0 || zb_audio_pending(io) || zb_con_pending(io) || zi_pending(io) || zb_td_pending(io)))
        c_Wait(wp[15] < 32 ? 1u << wp[15] : 0);  /* more than one task: the reply port's signal (16.16) */
    while (pending(io) >= 0)
        timer_step();
    while (zb_audio_pending(io))        /* an audio write: its interrupt ends it */
        if (EB(ZO_ExecBase_IDNestCnt, s8) >= 0 || !(INTENAR & 0x4000))
            zb_stop(ZH_STOP, ZS_WAIT);
    while (zb_con_pending(io) || zi_pending(io) || zb_td_pending(io)) {  /* a read of keys or a port: the vertical blank ends it */
        if (!timer_step() && (EB(ZO_ExecBase_IDNestCnt, s8) >= 0 || !(INTENAR & 0x4000) || !(INTENAR & 0x0020)))
            zb_stop(ZH_STOP, ZS_WAIT);
    }
    u8 *rp = *(u8 **)(io + 14);
    if (rp && !(io[30] & IOF_QUICK) && *(u32 *)io && *(u32 *)(io + 4)) {    /* (a request in no list: nothing to unlink) */
        u16 s = zt_dis();
        c_Remove((struct znode *)io);   /* off the reply port */
        zt_en(s);
    }
    return (s8)io[31];
}
void c_SendIO(u8 *io)
{
    io[30] = 0;
    if (*(u32 *)(io + 20) == timer_base)
        c_TimerBeginIO(io);
    else if (*(u32 *)(io + 20) == zb_audio_base && zb_audio_base)
        zb_audio_beginio(io);
    else if (*(u32 *)(io + 20) == zb_con_base && zb_con_base)
        zb_con_beginio(io);
    else if (*(u32 *)(io + 20) == zb_inp_base && zb_inp_base)
        zb_inp_beginio(io);
    else if (is_zi(io))
        zi_beginio(io);
    else if (*(u32 *)(io + 20) == zb_td_base && zb_td_base)
        zb_td_beginio(io);
    else {
        io[31] = (u8)-1;
        zb_io_done(io);
    }
}
s32 c_DoIO(u8 *io)
{
    io[30] = IOF_QUICK;
    if (*(u32 *)(io + 20) == timer_base)
        c_TimerBeginIO(io);
    else if (*(u32 *)(io + 20) == zb_audio_base && zb_audio_base)
        zb_audio_beginio(io);
    else if (*(u32 *)(io + 20) == zb_con_base && zb_con_base)
        zb_con_beginio(io);
    else if (*(u32 *)(io + 20) == zb_inp_base && zb_inp_base)
        zb_inp_beginio(io);
    else if (is_zi(io))
        zi_beginio(io);
    else if (*(u32 *)(io + 20) == zb_td_base && zb_td_base)
        zb_td_beginio(io);
    else
        io[31] = (u8)-1;
    return c_WaitIO(io);
}
void c_AbortIO(u8 *io)
{
    if (io && *(u32 *)(io + 20) == timer_base)
        c_TimerAbortIO(io);
    else if (io && *(u32 *)(io + 20) == zb_audio_base && zb_audio_base)
        zb_audio_abort(io);
    else if (io && *(u32 *)(io + 20) == zb_con_base && zb_con_base)
        zb_con_abort(io);
    else if (io && is_zi(io))
        zi_abort(io);
    else if (io && *(u32 *)(io + 20) == zb_td_base && zb_td_base)
        zb_td_abort(io);
}

void c_AddTime(u32 *d, const u32 *s2)
{
    d[0] += s2[0];
    d[1] += s2[1];
    if (d[1] >= 1000000u)
        d[1] -= 1000000u, d[0]++;
}
void c_SubTime(u32 *d, const u32 *s2)
{
    if (d[1] < s2[1])
        d[1] += 1000000u, d[0]--;
    d[1] -= s2[1];
    d[0] -= s2[0];
}
s32 c_CmpTime(const u32 *a, const u32 *b)
{
    if (a[0] != b[0])
        return a[0] > b[0] ? -1 : 1;
    if (a[1] != b[1])
        return a[1] > b[1] ? -1 : 1;
    return 0;
}
u32 c_ReadEClock(u32 *ev)
{
    u32 t = ticks(), e = Z.a.eclock_hz / hz();
    /* t * e as 64 bits: t below 2^24 frames for days, e about 14200 */
    u32 lo = (t & 0xFFFF) * e, hi = (t >> 16) * e;
    ev[1] = lo + (hi << 16);
    ev[0] = (hi >> 16) + (ev[1] < lo);
    return Z.a.eclock_hz;
}
void c_GetSysTime(u32 *tv) { tv_now(tv); }

/* ---- ciaa.resource and ciab.resource (the RKRM's Resources chapter; cia_lib.fd: AddICRVector -6, RemICRVector -12,
 * AbleICR -18, SetICR -24): a handler for each of a CIA's five interrupt bits, called from the level 2 (CIA-A) and
 * level 6 (CIA-B) interrupts with a1 its is_Data, as exec's own does. ICR reads clear the chip's bits, so what was
 * read is kept in `pend` for SetICR. ---- */
static u8 icr_en[2], icr_pend[2];
static volatile u8 *cia_icr(int c) { return c ? &CIAB(CIA_ICR) : &CIAA(CIA_ICR); }
static int which(u32 base) { return base == cia_base[1]; }
/* round 10: what a program finds without calling the resource. Loonies' replayer (Impossible, The Morning Trip)
 * takes the first node of ExecBase's EXTER chain (IntVects[13].iv_Data's lh_Head) as ciab.resource's own Interrupt,
 * 42 bytes into the resource, and the byte 40 bytes in as the resource's mask of the interrupt bits that have a
 * handler: timers A and B are free when bits 0 and 1 are clear. Then, in its timer B interrupt, it writes a new
 * handler into the resource's vector for bit 1 (80 bytes in): the five vectors follow the Interrupt, 64 bytes in,
 * each an IntVector as ExecBase's (data, code, node). So the handlers live there and are called from there. */
#define CIA_INUSE 40
#define CIA_INT   42
#define CIA_IVS   64
#define CIA_POS   (CIA_IVS + 5 * 12)
static struct ziv *cia_iv(int c, u32 bit) { return (struct ziv *)(cia_base[c] + CIA_IVS) + bit; }
static void cia_mark(int c)
{
    u8 m = 0;
    for (u32 i = 0; i < 5; i++)
        if (cia_iv(c, i)->node)
            m |= (u8)(1u << i);
    *(u8 *)(cia_base[c] + CIA_INUSE) = m;
}

u32 c_AddICRVector(u32 base, u32 bit, struct zint *iv)
{
    int c = which(base);
    if (bit > 4)
        return (u32)iv;
    struct ziv *v = cia_iv(c, bit);
    if (v->node)
        return (u32)v->node;
    v->data = iv->data, v->code = iv->code, v->node = &iv->node;
    icr_en[c] |= (u8)(1u << bit);
    cia_mark(c);
    *cia_icr(c) = (u8)(0x80 | 1u << bit);
    return 0;
}

void c_RemICRVector(u32 base, u32 bit, struct zint *iv)
{
    int c = which(base);
    (void)iv;
    if (bit > 4)
        return;
    struct ziv *v = cia_iv(c, bit);
    v->data = v->code = 0, v->node = 0;
    icr_en[c] &= (u8)~(1u << bit);
    cia_mark(c);
    *cia_icr(c) = (u8)(1u << bit);
}

u32 c_AbleICR(u32 base, u32 mask)
{
    int c = which(base);
    u32 old = icr_en[c];
    if (mask & 0x80)
        icr_en[c] |= (u8)(mask & 0x1F);
    else
        icr_en[c] &= (u8)~(mask & 0x1F);
    if (mask & 0x1F)
        *cia_icr(c) = (u8)mask;
    return old;
}

u32 c_SetICR(u32 base, u32 mask)
{
    int c = which(base);
    icr_pend[c] |= *cia_icr(c) & 0x1F;
    u32 old = icr_pend[c];
    if (mask & 0x80)
        icr_pend[c] |= (u8)(mask & 0x1F);
    else
        icr_pend[c] &= (u8)~(mask & 0x1F);
    return old;
}

/* exec's Cause (-180): a software interrupt. One process and no lower priority to wait for: the handler runs at
 * once, with a1 its is_Data (a program calls Cause from its own interrupt code, which then finishes after it) */
void c_Cause(struct zint *iv)
{
    if (iv && iv->code)
        zb_call(iv->code, iv->data, 0);
}

/* from zb_irq: the CIA's ICR (read once there), the handlers of its bits called; the bits handled are returned */
u32 zb_cia_irq(int c, u32 icr)
{
    icr_pend[c] |= (u8)(icr & 0x1F);
    u32 done = 0;
    for (u32 b = 0; b < 5; b++) {
        struct ziv *v = cia_iv(c, b);
        if ((icr_pend[c] & icr_en[c] & (1u << b)) && v->node && v->code) {
            icr_pend[c] &= (u8)~(1u << b);
            zb_call(v->code, v->data, 0);
            done |= 1u << b;
        }
    }
    return done;
}

static struct zint chainint[16];
static const char chainname[] = "ZINE chain";

/* a BSTR, longword aligned (dos) */
static u32 bstr(const char *s)
{
    u32 n = slen(s);
    if (n > 255)
        n = 255;
    u8 *b = (u8 *)take(n + 2);
    b[0] = (u8)n;
    zmemcpy(b + 1, s, n);
    return (u32)b >> 2;
}

void zb_libs_init(void)
{
    struct zine_blk *b = Z.blk;
    u32 dev[6];                         /* the devices, for exec's list */
    area = Z.lib[0];                    /* zb_prepare left the area's start there */
    za_init(&assigns);                  /* LIBS: as ZINE starts it (16.8) */
    /* the libraries other than exec: in the ZINE block (fast RAM) */
    static void (*const *const fns[4])(void) = { exec_fn, gfx_fn, dos_fn, int_fn };
    static const u16 *const lvos[4] = { exec_lvo, gfx_lvo, dos_lvo, int_lvo };
    static const u16 nfn[4] = { sizeof exec_lvo / 2, sizeof gfx_lvo / 2, sizeof dos_lvo / 2, sizeof int_lvo / 2 };
    for (int i = 0; i < 4; i++) {
        u32 base = i ? take(slots[i] * 6u + possize[i]) + slots[i] * 6u : ZEXEC;
        if (!i)
            zmemset((void *)(ZEXEC - ZEXEC_SLOTS * 6), 0, ZEXEC_SLOTS * 6 + possize[0]);
        zb_jumptable(base, slots[i], lvos[i], fns[i], nfn[i]);
        lib_init(i, base);
    }
    /* timer.device: its own base (the Library 34 bytes after 11 vectors: Open, Close, Expunge, the reserved one,
     * BeginIO, AbortIO and the five of timer_lib.fd) */
    {
        static const u16 tlvo[] = { 6, 12, 18, 24, 30, 36, 42, 48, 54, 60, 66 };
        static void (*const tfn[])(void) = { zs_rts, zs_rts, zs_rts, zs_rts, zs_TimerBeginIO, zs_TimerAbortIO,
                                             zs_AddTime, zs_SubTime, zs_CmpTime, zs_ReadEClock, zs_GetSysTime };
        static const char tname[] = "timer.device";
        u32 base = take(11 * 6 + 34) + 11 * 6;
        zb_jumptable(base, 11, tlvo, tfn, 11);
        struct zlib *l = (struct zlib *)base;
        l->node.type = 3;               /* NT_DEVICE */
        l->node.name = (char *)tname;
        l->negsize = 66;
        l->possize = 34;
        l->version = 40;
        l->idstring = (char *)idstr;
        timer_base = dev[0] = base;
    }
    {   /* audio.device (blibload.c, 16.8): Open, Close, Expunge, the reserved one, BeginIO, AbortIO */
        static const u16 alvo[] = { 6, 12, 18, 24, 30, 36 };
        static void (*const afn[])(void) = { zs_rts, zs_rts, zs_rts, zs_rts, zs_AudioBeginIO, zs_AudioAbortIO };
        static const char aname[] = "audio.device";
        u32 base = take(6 * 6 + 34) + 6 * 6;
        zb_jumptable(base, 6, alvo, afn, 6);
        struct zlib *l = (struct zlib *)base;
        l->node.type = 3;               /* NT_DEVICE */
        l->node.name = (char *)aname;
        l->negsize = 36;
        l->possize = 34;
        l->version = 40;
        l->idstring = (char *)idstr;
        zb_audio_init(dev[1] = base);
    }
    {   /* console.device (blibload.c, 16.14): Open, Close, Expunge, the reserved one, BeginIO, AbortIO, then
         * console_lib.fd's CDInputHandler (-42) and RawKeyConvert (-48) */
        static const u16 clvo[] = { 6, 12, 18, 24, 30, 36, 42, 48 };
        static void (*const cfn[])(void) = { zs_rts, zs_rts, zs_rts, zs_rts, zs_ConBeginIO, zs_ConAbortIO, zs_RetA0,
                                             zs_RawKeyConvert };
        static const char cname[] = "console.device";
        u32 base = take(8 * 6 + 34) + 8 * 6;
        zb_jumptable(base, 8, clvo, cfn, 8);
        struct zlib *l = (struct zlib *)base;
        l->node.type = 3;               /* NT_DEVICE */
        l->node.name = (char *)cname;
        l->negsize = 48;
        l->possize = 34;
        l->version = 40;
        l->idstring = (char *)idstr;
        zb_con_init(dev[2] = base);
    }
    {   /* input.device (blibload.c, 16.14): Open, Close, Expunge, the reserved one, BeginIO, AbortIO (nothing is ever
         * in progress), then input_lib.fd's PeekQualifier (-42: no qualifier keys held) */
        static const u16 ilvo[] = { 6, 12, 18, 24, 30, 36, 42 };
        static void (*const ifn[])(void) = { zs_rts, zs_rts, zs_rts, zs_rts, zs_InpBeginIO, zs_rts, zs_PeekQualifier };
        static const char iname[] = "input.device";
        u32 base = take(7 * 6 + 34) + 7 * 6;
        zb_jumptable(base, 7, ilvo, ifn, 7);
        struct zlib *l = (struct zlib *)base;
        l->node.type = 3;               /* NT_DEVICE */
        l->node.name = (char *)iname;
        l->negsize = 42;
        l->possize = 34;
        l->version = 40;
        l->idstring = (char *)idstr;
        zb_inp_init(dev[3] = base);
    }
    for (int i = 0; i < 2; i++) {       /* keyboard.device and gameport.device (binput.c, 16.17): Open, Close, Expunge,
                                         * the reserved one, BeginIO, AbortIO */
        static const u16 klvo[] = { 6, 12, 18, 24, 30, 36 };
        static void (*const kfn[])(void) = { zs_rts, zs_rts, zs_rts, zs_rts, zs_ZiBeginIO, zs_ZiAbortIO };
        static const char *const kname[2] = { "keyboard.device", "gameport.device" };
        u32 sz = i ? 128 : 328;         /* (Blitz Basic writes at 61 and 112 and reads to 325: binput.c's KRING) */
        u32 base = take(6 * 6 + sz) + 6 * 6;
        zb_jumptable(base, 6, klvo, kfn, 6);
        struct zlib *l = (struct zlib *)base;
        l->node.type = 3;               /* NT_DEVICE */
        l->node.name = (char *)kname[i];
        l->negsize = 36;
        l->possize = (u16)sz;
        l->version = 40;
        l->idstring = (char *)idstr;
        *(i ? &zb_gp_base : &zb_kbd_base) = dev[4 + i] = base;
    }
    if (((const struct zv_hdr *)Z.a.vol)->boot) {       /* trackdisk.device (btrack.c, d138 9.4) */
        static const u16 tlvo[] = { 6, 12, 18, 24, 30, 36 };
        static void (*const tfn[])(void) = { zs_rts, zs_rts, zs_rts, zs_rts, zs_TdBeginIO, zs_TdAbortIO };
        static const char tname[] = "trackdisk.device";
        u32 base = take(6 * 6 + 34) + 6 * 6;
        zb_jumptable(base, 6, tlvo, tfn, 6);
        struct zlib *l = (struct zlib *)base;
        l->node.type = 3;               /* NT_DEVICE */
        l->node.name = (char *)tname;
        l->negsize = 36;
        l->possize = 34;
        l->version = 40;
        l->idstring = (char *)idstr;
        zb_td_init(base);
    }
    zi_init();
    extern u32 zb_tracing;
    if (zb_tracing) {                   /* the trace build: the bases, so the trace's slots can be named */
        static const char hx[] = "0123456789abcdef";
        u32 v[5] = { Z.lib[0], Z.lib[1], Z.lib[2], Z.lib[3], timer_base };
        for (int i = 0; i < 5; i++) {
            char t[11] = { 'B', (char)('0' + i) };
            for (int k = 0; k < 8; k++)
                t[2 + k] = hx[v[i] >> (28 - 4 * k) & 15];
            t[10] = '\n';
            for (int k = 0; k < 11; k++) {
                while (!(CUSTOM(0x018) & 0x2000))
                    ;
                CUSTOM(0x030) = (u16)(0x100 | (u8)t[k]);
            }
        }
        extern void zb_serial_hex(char tag, const u32 *v, int n);
        u32 code = (u32)zb_libs_init;   /* where the blob's code is (a 'P' sample near it: inside a ZINE call) */
        zb_serial_hex('C', &code, 1);
    }
    for (int c = 0; c < 2; c++) {       /* the CIAs' resources: 4 vectors and a Library each */
        static const u16 clvo[] = { 6, 12, 18, 24 };
        static void (*const cfn[])(void) = { zs_AddICRVector, zs_RemICRVector, zs_AbleICR, zs_SetICR };
        static const char *const cname[2] = { "ciaa.resource", "ciab.resource" };
        u32 base = take(4 * 6 + CIA_POS) + 4 * 6;     /* (take clears) */
        zb_jumptable(base, 4, clvo, cfn, 4);
        struct zlib *l = (struct zlib *)base;
        l->node.type = 8;               /* NT_RESOURCE */
        l->node.name = (char *)cname[c];
        l->negsize = 24;
        l->possize = CIA_POS;
        struct zint *in = (struct zint *)(base + CIA_INT);  /* its own server, first in its chain (below) */
        in->node.type = NT_INTERRUPT;
        in->node.pri = 127;
        in->node.name = (char *)cname[c];
        in->data = base;
        in->code = (u32)zs_goon;
        l->version = 40;
        cia_base[c] = base;
    }
    for (int c = 0; c < 2; c++) {       /* misc.resource and potgo.resource */
        static const u16 mlvo[] = { 6, 12, 18 };
        static void (*const mfn[2][3])(void) = { { zs_AllocMisc, zs_FreeMisc, zs_FreeMisc },
                                                 { zs_AllocPotBits, zs_FreePotBits, zs_WritePotgo } };
        u32 base = take(3 * 6 + sizeof(struct zlib)) + 3 * 6;
        zb_jumptable(base, 2 + c, mlvo, mfn[c], 2 + c);
        struct zlib *l = (struct zlib *)base;
        l->node.type = 8;               /* NT_RESOURCE */
        l->node.name = c ? "potgo.resource" : "misc.resource";
        l->negsize = (u16)(12 + 6 * c);
        l->possize = sizeof(struct zlib);
        l->version = 40;
        *(c ? &potgo_base : &misc_base) = base;
    }
    /* ExecBase (5.1) */
    EB(ZO_ExecBase_SoftVer, u16) = 1;
    EB(ZO_ExecBase_ChkBase, u32) = 0;   /* not ~ExecBase: a reset never trusts it (no path B, owner 2026-10-30) */
    EB(ZO_ExecBase_SysStkUpper, u32) = Z.stack_top;
    EB(ZO_ExecBase_SysStkLower, u32) = Z.stack_top - (16u << 10);
    EB(ZO_ExecBase_IDNestCnt, s8) = -1;
    EB(ZO_ExecBase_TDNestCnt, s8) = -1;
    EB(ZO_ExecBase_AttnFlags, u16) = Z.attn;
    EB(ZO_ExecBase_TaskSigAlloc, u32) = 0xFFFF;
    EB(ZO_ExecBase_Quantum, u16) = 4;              /* exec's default: 4 frames (16.16) */
    EB(ZO_ExecBase_ResModules, u32) = ZNULLSPR + 16;    /* an empty, zero-ended array */
    static const u16 lists[] = { ZO_ExecBase_MemList, ZO_ExecBase_ResourceList, ZO_ExecBase_DeviceList,
                                 ZO_ExecBase_IntrList, ZO_ExecBase_LibList, ZO_ExecBase_PortList,
                                 ZO_ExecBase_TaskReady, ZO_ExecBase_TaskWait, ZO_ExecBase_SemaphoreList };
    static const u8 ltype[] = { NT_MEMORY, NT_RESOURCE, 3, NT_INTERRUPT, NT_LIBRARY, NT_MSGPORT, NT_TASK, NT_TASK, 15 };
    for (u32 i = 0; i < sizeof lists / 2; i++)
        zl_new((struct zlist *)(ZEXEC + lists[i]), ltype[i]);
    for (int i = 0; i < 4; i++)
        EB(ZO_ExecBase_LastAlert + 4 * i, u32) = 0xFFFFFFFFu;
    EB(ZO_ExecBase_VBlankFrequency, u8) = Z.pal ? 50 : 60;
    EB(ZO_ExecBase_PowerSupplyFrequency, u8) = Z.pal ? 50 : 60;
    EB(ZO_ExecBase_ex_EClockFrequency, u32) = Z.a.eclock_hz;
    for (int i = 0; i < 4; i++)
        c_AddTail((struct zlist *)(ZEXEC + ZO_ExecBase_LibList), (struct znode *)Z.lib[i]);
    /* the devices and the CIAs' resources in theirs: Blitz Basic 2's keyboard commands walk the DeviceList for
     * keyboard.device with no end check (Blob, Laberinto) */
    for (int i = 0; i < 6; i++)
        c_AddTail((struct zlist *)(ZEXEC + ZO_ExecBase_DeviceList), (struct znode *)dev[i]);
    for (int c = 0; c < 4; c++)
        c_AddTail((struct zlist *)(ZEXEC + ZO_ExecBase_ResourceList),
                  (struct znode *)(c < 2 ? cia_base[c] : c == 2 ? misc_base : potgo_base));
    /* the server chains: PORTS, COPER, VERTB, EXTER, NMI */
    static const u8 ch[] = { 3, 4, 5, 13, 15 };
    for (u32 i = 0; i < sizeof ch; i++) {
        u32 n = ch[i];
        zl_new(&chains[n], NT_INTERRUPT);
        chainint[n].node.type = NT_INTERRUPT;
        chainint[n].node.name = (char *)chainname;
        chainint[n].data = (u32)&chains[n];
        chainint[n].code = (u32)zx_chain;
        IV(n)->data = (u32)&chains[n];
        IV(n)->code = (u32)zx_chain;
        IV(n)->node = &chainint[n].node;
    }
    for (int c = 0; c < 2; c++)         /* the CIA resources' own servers head PORTS and EXTER (round 10) */
        c_AddHead(&chains[c ? 13 : 3], (struct znode *)(cia_base[c] + CIA_INT));
    /* the blitter's vector holds GfxBase as its data, as graphics' own handler has it there: take-over code reads
     * GfxBase from ExecBase->IntVects[INTB_BLIT].iv_Data instead of opening the library (no handler: its interrupt
     * stays off until a program sets one) */
    IV(6)->data = Z.lib[1];
    /* the memory lists (4.1, 4.2): one MemHeader a region, its chunks exactly what the plan gives; 16.23: with zine
     * -c no fast RAM (as NoFastMem leaves AmigaOS), with -l none above 16 MB (a chunk across it cut there). What is
     * left out is nobody's during the session: Zenix's free memory, its headers saved as always */
    u32 mem = ((const struct zv_hdr *)Z.a.vol)->mem, vfree = 0, vbig = 0;
    extern u32 zb_tracing;
    void zb_serial_hex(char tag, const u32 *v, int n);
    u32 wipe = ZV_WIPE;
    for (u32 r = 0; r < 8; r++) {
        struct zmh *h = 0;
        struct zchunk **tail = 0;
        /* 16.64: in fast RAM the pieces below the largest one (Zenix's leftovers, some of a page) get a header of their
         * own that is asked last, so that blocks asked for one after the other lie one after the other, as after a
         * start of AmigaOS: Kilkenny (IRIS) jumps to the end of one of its hunks, into the next */
        u32 split = 0;
        for (u32 i = 0, most = 0; i < Z.nchunk; i++) {
            const struct zp_chunk *c = &Z.chunk[i];
            if (c->reg == r && !(Z.reg[r].attrs & MEMF_CHIP) && c->len > most
                && (mem != ZV_MEM_LOW || c->addr + c->len <= ZV_LOW16))
                most = c->len, split = c->addr;
        }
        for (u32 i = 0; i < Z.nchunk; i++) {
            const struct zp_chunk *c = &Z.chunk[i];
            u32 len = c->len, fast = !(Z.reg[r].attrs & MEMF_CHIP);
            if (fast && mem == ZV_MEM_CHIP)
                continue;
            if (fast && mem == ZV_MEM_LOW)
                len = c->addr >= ZV_LOW16 ? 0 : c->addr + len > ZV_LOW16 ? ZV_LOW16 - c->addr : len;
            if (c->reg != r || len < 8)
                continue;
            if (h && c->addr == split) {
                h->upper = split;
                h->node.pri = -1;
                c_Enqueue((struct zlist *)(ZEXEC + ZO_ExecBase_MemList), &h->node);
                h = 0;
            }
            if (!h) {
                h = (struct zmh *)take(sizeof *h);
                h->node.type = NT_MEMORY;
                h->attrs = (u16)Z.reg[r].attrs;
                h->node.pri = (s8)(Z.reg[r].attrs & MEMF_CHIP ? -10 : 0);
                h->node.name = Z.reg[r].attrs & MEMF_CHIP ? "chip memory" : "expansion memory";
                h->lower = tail ? split : Z.reg[r].lower < 0x1000 ? 0x1000 : Z.reg[r].lower;
                h->upper = Z.reg[r].upper;
                if (fast && mem == ZV_MEM_LOW && h->upper > ZV_LOW16)
                    h->upper = ZV_LOW16;
                tail = &h->first;
                if (Z.reg[r].attrs & MEMF_CHIP)
                    EB(ZO_ExecBase_MaxLocMem, u32) = h->upper;
            }
            struct zchunk *m = (struct zchunk *)c->addr;
            m->next = 0;
            m->bytes = len & ~7u;
            if (fast) {                     /* 16.69: empty as after a start of AmigaOS, not with what Zenix left there */
                u32 n = m->bytes - 8 < wipe ? m->bytes - 8 : wipe;
                zmemset((u8 *)m + 8, 0, n);
                wipe -= n;
            }
            *tail = m;
            tail = &m->next;
            h->free += m->bytes;
            if (zb_tracing) {               /* the trace build: each chunk of the program's memory ('K') */
                u32 v[2] = { (u32)m, m->bytes };
                zb_serial_hex('K', v, 2);
            }
            if (fast) {
                vfree += m->bytes;
                vbig = m->bytes > vbig ? m->bytes : vbig;
            }
        }
        if (h)
            c_Enqueue((struct zlist *)(ZEXEC + ZO_ExecBase_MemList), &h->node);
    }
    if (mem != ZV_MEM_ALL)              /* what zine says the program had: what it could see */
        b->fast_free = vfree, b->fast_largest = vbig;
    /* the process and its CLI (6) */
    u8 *pr = (u8 *)take(ZO_Process_SIZEOF + PROC_SEGS);
    Z.proc = (u32)pr;
    struct znode *pn = (struct znode *)pr;
    pn->type = NT_PROCESS;
    pn->name = b->name;
    *(u32 *)(pr + ZO_Task_tc_SigAlloc) = 0xFFFF;
    zl_new((struct zlist *)(pr + ZO_Process_pr_MsgPort + ZO_MsgPort_mp_MsgList), NT_MESSAGE);
    pr[ZO_Process_pr_MsgPort + ZO_Node_ln_Type] = NT_MSGPORT;
    *(u32 *)(pr + ZO_Process_pr_MsgPort + ZO_MsgPort_mp_SigTask) = (u32)pr;
    pr[ZO_Process_pr_MsgPort + ZO_MsgPort_mp_SigBit] = 8;   /* SIGB_DOS */
    *(u32 *)(pr + ZO_Process_pr_WindowPtr) = 0xFFFFFFFFu;
    u32 out = take(ZO_FileHandle_SIZEOF), in = take(ZO_FileHandle_SIZEOF);
    Z.out_fh = out >> 2, Z.in_fh = in >> 2;
    u8 *hp = (u8 *)take(MP_SIZEOF);     /* the handler port (16.7): no task to signal, PA_IGNORE */
    zl_new((struct zlist *)(hp + MP_MsgList), NT_MESSAGE);
    hp[8] = NT_MSGPORT;
    hp[14] = 2;
    Z.hport = (u32)hp;
    *(u32 *)(out + ZO_FileHandle_fh_Type) = Z.hport, *(u32 *)(out + ZO_FileHandle_fh_Args) = FH_OUT;
    *(u32 *)(in + ZO_FileHandle_fh_Type) = Z.hport, *(u32 *)(in + ZO_FileHandle_fh_Args) = FH_IN;
    *(u32 *)(pr + ZO_Process_pr_COS) = Z.out_fh;
    *(u32 *)(pr + ZO_Process_pr_CIS) = Z.in_fh;
    u32 cli = take(64);
    *(u32 *)(pr + ZO_Process_pr_CLI) = cli >> 2;
    *(u32 *)(cli + ZO_CommandLineInterface_cli_CommandName) = bstr(b->name);
    *(u32 *)(cli + ZO_CommandLineInterface_cli_FailLevel) = 10;
    *(u32 *)(cli + ZO_CommandLineInterface_cli_StandardInput) = Z.in_fh;
    *(u32 *)(cli + ZO_CommandLineInterface_cli_CurrentInput) = Z.in_fh;
    *(u32 *)(cli + ZO_CommandLineInterface_cli_StandardOutput) = Z.out_fh;
    *(u32 *)(cli + ZO_CommandLineInterface_cli_CurrentOutput) = Z.out_fh;
    EB(ZO_ExecBase_ThisTask, u32) = Z.proc;
    /* graphics' and intuition's fields (5.3, 5.5) */
    u32 gb = Z.lib[1], ib = Z.lib[3];
    u32 cpr = take(ZO_cprlist_SIZEOF);
    *(u32 *)(cpr + ZO_cprlist_start) = ZBLANK;
    *(u32 *)(IB_VIEWLORD(ib) + ZO_View_LOFCprList) = cpr;
    *(u32 *)(gb + ZO_GfxBase_ActiView) = IB_VIEWLORD(ib);
    *(u32 *)(gb + ZO_GfxBase_copinit) = ZCOP1;
    *(u32 *)(gb + ZO_GfxBase_LOFlist) = ZBLANK;
    *(u32 *)(gb + ZO_GfxBase_SHFlist) = ZBLANK;
    /* the display's facts as AmigaOS 3.2.1 has them (guest.c gfx_facts, measured): PAL and REALLY_PAL, or NTSC; the
     * last row and column a display can have, the usual ones, dots a metre, a line's time. A compiled AMOS program shows
     * no screen that starts below MaxDisplayRow (CLOCKV15) */
    static const u16 pal[8] = { 311, 455, 256, 640, 1226, 1299, 16285, 93 };
    *(u16 *)(gb + ZO_GfxBase_DisplayFlags) = Z.pal ? 0x14 : 1;
    for (int i = 0; i < 6; i++)
        ((u16 *)(gb + ZO_GfxBase_MaxDisplayRow))[i] = pal[i];
    ((u16 *)(gb + ZO_GfxBase_MicrosPerLine))[0] = pal[6];
    ((u16 *)(gb + ZO_GfxBase_MicrosPerLine))[1] = pal[7];
    if (!Z.pal) {
        *(u16 *)(gb + ZO_GfxBase_MaxDisplayRow) = 261;
        *(u16 *)(gb + ZO_GfxBase_NormalDisplayRows) = 200;
        *(u16 *)(gb + ZO_GfxBase_NormalDPMY) = 1015;
    }
    *(u8 *)(gb + ZO_GfxBase_VBlank) = Z.pal ? 50 : 60;
    u8 crb = Z.ecs ? 1 : 0;             /* GFXF_HR_AGNUS; GFXF_HR_DENISE: an ECS Denise answers $FC, Lisa $F8 */
    if ((DENISEID & 0xFF) == 0xFC || Z.aga)
        crb |= 2;
    if (Z.aga)                          /* GFXF_AA_ALICE, GFXF_AA_LISA and GFXF_AA_MLISA (the NDK's graphics/gfxbase.h):
                                         * $1F, as a real A1200 shows after SetPatch's SetChipRev (round 10: Nerve
                                         * Axis' Relic takes $0F as "AGA chipset ... Failed"; it wants more than 15) */
        crb |= 4 | 8 | 16;
    *(u8 *)(gb + ZO_GfxBase_ChipRevBits0) = crb;
    zb_more_init(take);                 /* utility, the math libraries, topaz 8 (bmore.c, 16.12) */
    *(volatile u32 *)4 = ZEXEC;         /* only now does address 4 point at an ExecBase (7.3 step 3) */
}
