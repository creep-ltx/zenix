/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D54 (docs/d54-debugger.md), D68 (docs/d68-debugger-on-demand.md): the live debugger's resident part. The rest
 * (SYS_debug's 14 operations, the holds, the hooks' bodies) is the file /lib/zdb/dbg.kmod (kernel/dbgmod.c), loaded
 * here by DBG_LOAD the first time a debugger is used and only when its BLAKE2s-256 is the one this kernel was built
 * with (kmod_pin, written by tools/mkkmod.py); D105's two FPSP parts come through the same loader (kmod_load). What stays: the stub of SYS_debug and the loader, the nodebug rule
 * every spawn needs (dbg_readable), the crash lines zdb -c reads (dbg_crash), the stray trace rule (dbg_exc_r), ndbg.
 * Cold code: size first. */
#pragma GCC optimize("Os")
#include "kernel.h"
#include "dbgproto.h"
#include "random.h"

u8 ndbg;                                /* the part's debug blocks in use (it counts them): 0 = nothing at an exit */
const struct dbgops *dbgm;              /* the loaded part's operations; 0 until DBG_LOAD */
/* the parts' BLAKE2s-256 and lengths (KMOD_*), written into kernel.elf by tools/mkkmod.py (zeros in a kernel built
 * without them: -ENOSYS then). Read-only data, below __kro_end; read through a volatile pointer, so no compiler
 * folds the zeros it was linked with into the code. */
struct kmodpin { u8 sum[32]; u32 len; };
__attribute__((section(".rodata.kmod_pin"), used)) const struct kmodpin kmod_pin[NKMOD] = { { { 0 }, 0 } };
extern char _start[];
static struct part { u32 lo, hi, sum; } parts[NKMOD];    /* a loaded part's code and constants, their sum at the load (ZINE's check) */

static u32 part_sum(const struct part *p)               /* add and rotate over every long word, as ZINE's kernel check (mmu.c ksum) */
{
    u32 s = 0;
    for (const u32 *a = (const u32 *)p->lo; a < (const u32 *)p->hi; a++)
        s = (s << 1 | s >> 31) ^ *a;
    return s;
}

int kmod_bad(void)
{
    for (const struct part *p = parts; p < parts + NKMOD; p++)
        if (part_sum(p) != p->sum)      /* (0 while not loaded) */
            return 1;
    return 0;
}

/* part k's file (len bytes at the caller's buf) into a kernel block, its hash against kmod_pin, then the image relocated into a block of its
 * own and its entry called (*entry: its answer). Nothing of the file is read before the hash matched. */
long kmod_load(int k, u32 len, u32 buf, const void **entry)
{
    const volatile struct kmodpin *pin = &kmod_pin[k];
    struct part *p = &parts[k];
    if (!pin->len)
        return -ENOSYS;                 /* a kernel built without a part */
    if (len != pin->len)
        return -ENOEXEC;                /* (refused before any copy or hash: a loop of bad loads costs nothing) */
    if (!user_ok_rd(current, buf, len))
        return -EFAULT;
    u8 *f = kmalloc(len);
    if (!f)
        return -ENOMEM;
    memcpy(f, (const void *)buf, len);
    u8 h[32];
    b2s(h, 32, 0, 0, f, len);
    long r = -ENOEXEC;
    u8 diff = 0;
    for (int i = 0; i < 32; i++)
        diff |= h[i] ^ pin->sum[i];
    if (!diff) {
        const struct zexe *z = (const struct zexe *)f;
        u8 *img = kmalloc(z->mem_size);
        r = -ENOMEM;
        if (img) {
            memcpy(img, f, z->image_size);
            memset(img + z->image_size, 0, z->mem_size - z->image_size);
            const u32 *rel = (const u32 *)(f + z->reloc_off);
#ifdef KERNEL_ZFSD
            const u32 *alt = rel + z->nreloc;   /* this kernel's own values for the words that name its symbols */
            for (u32 i = 0; i < z->nreloc; i++) {
                u32 *w = (u32 *)(img + (rel[i] & ~1u));
                *w = (rel[i] & 1) ? *alt++ + (u32)_start : *w + (u32)img;
            }
#else
            for (u32 i = 0; i < z->nreloc; i++)
                *(u32 *)(img + (rel[i] & ~1u)) += (rel[i] & 1) ? (u32)_start : (u32)img;
#endif
            cache_flush_code();
            const void *o = ((const void *(*)(void))img)();
            if (!o) {
                kfree(img);
                r = -ENOEXEC;
            } else {
                p->lo = (u32)img;
                p->hi = (u32)img + (z->image_size & ~3u);       /* (mkkmod: no writable data in the image) */
                p->sum = part_sum(p);
                *entry = o;
                kprintf("%s loaded (%u bytes)\n", k ? "fpu: Motorola's FPU package" : "dbg: the debugger's kernel part",
                        z->mem_size);
                r = 0;
            }
        }
    }
    kfree(f);
    return r;
}

/* SYS_debug: DBG_LOAD here, every other operation the part's (-ENOSYS until it is loaded) */
long dbg_sys(u32 op, u32 pid, u32 arg)
{
    if (!op || op > DBG_LOAD)
        return -EINVAL;                 /* (an unknown op: the same answer with the part or without) */
    if (op == DBG_LOAD)
        return dbgm ? 0 : kmod_load(KMOD_DBG, pid, arg, (const void **)&dbgm);
    return dbgm ? dbgm->sys(op, pid, arg) : -ENOSYS;
}

/* exc_c, a user-mode exception: a traced process's (the part's), else a trace bit a debugger left (D54 section 8):
 * harmless. 1 = handled (return through exc_common's rte). */
int dbg_exc_r(u32 *rb, u32 vec, u32 pc, u32 faddr)
{
    if (current->dbgf & DBGF_TRACED)
        return dbgm->exc(rb, vec, pc, faddr);
    if (vec != 9)
        return 0;
    *(u16 *)((u8 *)rb + 60) &= 0x3FFF;
    return 1;
}

/* a program file the caller may read (section 4): the real id against the owner, the groups, the rest */
int dbg_readable(u32 mode, u32 uid, u32 gid, const struct proc *c)
{
    if (!c || !c->uid)
        return 1;
    if (uid == c->ruid)
        return (mode & 0400) != 0;
    int g = gid == c->gid;
    for (int i = 0; i < c->ngroups; i++)
        g |= c->groups[i] == gid;
    return (mode & (g ? 040 : 04)) != 0;
}

void dbg_crash(const struct proc *p, const u32 *rb)
{
    if ((p->dbgf & DBGF_NODEBUG) || !p->uid)
        return;                         /* the log is everyone's: not a root or nodebug process's registers */
    const u8 *f = (const u8 *)rb + 60;
    if (p->xsize)                       /* D129: where its code block is (zdb -c places the program's symbols by it) */
        kprintf("[kernel] pid %d split: code %p %x\n", p->pid, p->xcode, p->xsize);
    kprintf("[kernel] pid %d regs: base %p code %p sr %x pc %p d0..d7", p->pid, p->base, p->code, *(const u16 *)f,
            *(const u32 *)(f + 2));
    for (int i = 0; i < 16; i++)
        kprintf(i == 8 ? " a0..a7 %x" : " %x", i == 15 ? get_usp() : rb[i]);
    u32 fp = rb[14], lo = p->sblk ? p->ustk : p->base, hi = p->stop, r[8];
    int n = 0;
    while (n < 8 && !(fp & 1) && fp >= lo && fp <= hi - 8) {    /* a6 .. a6 + 8 in its own block, rising */
        r[n++] = ((const u32 *)fp)[1];
        u32 nx = *(const u32 *)fp;
        if (nx <= fp)
            break;
        fp = nx;
    }
    kprintf("\n[kernel] pid %d frames: %d", p->pid, n);
    for (int i = 0; i < n; i++)
        kprintf(" %p", r[i]);
    kprintf("\n");
}
