/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
int card_board(void);                   /* D65 (card.c): a board a card driver may serve: the card span kept */
#include "zine.h"
#include "mmu.h"

/* Memory manager. No MMU, so every byte is physical and nothing can be
 * moved once handed out: fragmentation is the enemy. Rules:
 *   - chip and fast RAM are separate pools; fast is preferred
 *   - big blocks are cut from the HIGH end of a free block (with memory
 *     protection on, in fast RAM: of the highest one they fit in), small
 *     ones from the low end, so the two kinds do not interleave (a block that
 *     must end below a limit, MEM_LOW1G or MEM_LOW16M: always the low end)
 *   - every block records its owner (a process id), so a dying or killed
 *     process gets everything back with mem_free_owner()
 * Each range is a run of contiguous blocks; a 16-byte header gives the
 * size (used flag in bit 0), the size of the block before it, the owner
 * and a magic value that catches overruns and double frees.
 * With memory protection on (DESIGN D41, kernel/mmu.c), a MEM_USER block (a process's own memory) is whole pages:
 * its data starts on a page, its header is the last 16 bytes of the page below, so no two owners share a page. */

#define MAGIC   0x5a4d454du         /* "ZMEM" */
#define FREEMARK 0x5a465245u        /* "ZFRE": the first word of a free block's data (heal, below: a free block told
                                     * from one the kernel uses when a header's first words were overwritten) */
#define HDR     16u
#define BIG     (16u * 1024)

struct mblk {
    u32 size;                       /* whole block incl. header; bit 0 = used */
    u32 prev;                       /* size of previous block, 0 for the first */
    u32 owner;
    u32 magic;
};

struct range { u32 lo, hi; int chip; };
static struct range ranges[16];
static int nranges;
u32 boot_ram_pa, boot_ram_size;
static u32 freeb[2];                    /* free block bytes: [0] fast, [1] chip */
static u8 fast_pool;                    /* there is fast RAM */

#define SZ(b)   ((b)->size & ~1u)
#define USED(b) ((b)->size & 1u)

static struct mblk *next_of(struct range *r, struct mblk *b)
{
    u32 n = (u32)b + SZ(b);
    return n < r->hi ? (struct mblk *)n : 0;
}

KINIT static void add_range(u32 lo, u32 hi, int chip)
{
    lo = (lo + 15) & ~15u;
    hi &= ~15u;
    if (hi <= lo + 2 * HDR || nranges == 16)
        return;
    struct mblk *b = (struct mblk *)lo;
    b->size = hi - lo;
    b->prev = 0;
    b->owner = 0;
    b->magic = MAGIC;                   /* (no free mark in a range's first block: the update bundle zenixboot left may
                                         * start right there, upd_reserve; heal then just does not know it as free) */
    ranges[nranges++] = (struct range){ lo, hi, chip };
    fast_pool |= !chip;
    freeb[chip] += hi - lo;
}

/* Add [lo,hi) minus the excluded spans */
KINIT static void add_minus(u32 lo, u32 hi, int chip, const u32 ex[][2], int nex)
{
    for (int i = 0; i < nex; i++) {
        u32 a = ex[i][0], b = ex[i][1];
        if (b <= lo || a >= hi)
            continue;
        if (a > lo)
            add_minus(lo, a, chip, ex + i + 1, nex - i - 1);
        if (b < hi)
            add_minus(b, hi, chip, ex + i + 1, nex - i - 1);
        return;
    }
    add_range(lo, hi, chip);
}

/* DESIGN D15: the bundle's place, checked (it comes from zenixboot, but a damaged table must not make the kernel give
 * away memory it uses): one region holds it and the 16 bytes before it (its block header), 16-byte aligned, clear of
 * low memory, the kernel, the klog area and the RAM disk. Then it is a block in use inside the pool, given back by
 * upd_release with the normal mem_free (it merges with its neighbours; no range slot is used). */
u32 upd_pa, upd_size, upd_flags;
static void *upd_blk;

static int inside(u32 a, u32 b, u32 lo, u32 hi) { return a < hi && lo < b; }

KINIT static void upd_reserve(const struct bootinfo *bi, const u32 ex[][2], int nex)
{
    u32 a = bi->upd_pa, n = bi->upd_size, lo = a - HDR, hi = (a + n + 15) & ~15u;
    const char *why = 0;
    int in = 0;
    upd_flags = bi->upd_flags;
    if (!a && !n)
        return;
    for (int i = 0; i < bi->nregions && i < 8; i++)
        if ((bi->r[i].attrs & (MEMF_CHIP | MEMF_FAST)) && bi->r[i].lower <= lo && hi <= bi->r[i].upper && lo < hi)
            in = 1;
    if ((a & 15) || !n || n > MEM_ALLOC_MAX || a < 0x2000 + HDR || hi < a)
        why = "a bad address or size";
    else if (!in)
        why = "not inside one memory region";
    for (int i = 0; !why && i < nex; i++)
        if (inside(lo, hi, ex[i][0], ex[i][1]))
            why = "it overlaps the kernel, the klog area, low memory or the RAM disk";
    struct range *r = 0;
    struct mblk *b = 0;
    for (int i = 0; !why && i < nranges; i++)
        if (lo >= ranges[i].lo && hi <= ranges[i].hi)
            r = &ranges[i];
    if (!why && r)                              /* the free block that holds it (at mem_init: the range's only one) */
        for (b = (struct mblk *)r->lo; b && !((u32)b <= lo && hi <= (u32)b + SZ(b)); b = next_of(r, b))
            ;
    if (!why && (!b || USED(b)))
        why = "not in free memory";
    if (why) {
        kprintf("update: the bundle at %p (%u bytes) is ignored: %s\n", a, n, why);
        return;
    }
    u32 end = (u32)b + SZ(b);
    if (lo - (u32)b < 2 * HDR)                  /* no room for a free block before it: the block starts at b */
        lo = (u32)b;
    if (end - hi < 2 * HDR)
        hi = end;
    struct mblk *u = (struct mblk *)lo, *nx;
    if (lo > (u32)b) {
        b->size = lo - (u32)b;
        u->prev = b->size;
    }
    u->size = (hi - lo) | 1;
    u->owner = 0;
    u->magic = MAGIC;
    if (hi < end) {
        struct mblk *t = (struct mblk *)hi;
        t->size = end - hi;
        t->prev = hi - lo;
        t->owner = 0;
        t->magic = MAGIC;
        if ((nx = next_of(r, t)))
            nx->prev = SZ(t);
    } else if ((nx = next_of(r, u)))
        nx->prev = hi - lo;
    freeb[r->chip] -= hi - lo;
    upd_blk = u + 1;
    upd_pa = a;
    upd_size = n;
    kprintf("update: a bundle of %u bytes at %p, kept for zup%s\n", n, a, upd_flags & UPD_F_ROLLBACK ? "; previous version asked for" : "");
}

__attribute__((cold, optimize("Os"))) void upd_release(void)
{
    if (upd_blk) {
        mmu_upd_gone();                 /* D41: its pages leave root's views (they were read only for zup) */
        mem_free(upd_blk);
        kprintf("update: the bundle's %u bytes are free again\n", upd_size);
    }
    upd_blk = 0;
    upd_pa = upd_size = 0;
    upd_flags &= UPD_F_TRIAL;           /* D22 4.3: zpkg asks after boot gave the bundle back */
}

/* DESIGN D45 (docs/d45-boot-memory.md): the spans link/kernel.ld puts at the end of the kernel's image - the boot's
 * code and data, the CD drive's code and memory protection's (section 13) - reserved here, before mmu_setup builds its tables over the ranges, each as
 * a range of its own holding one block in use by the kernel (its header in the span's first 32 bytes, as upd_reserve
 * makes the bundle a block), appended after the real memory's ranges; mem_boot_release gives them back. Chip or fast as
 * the region that holds the kernel. A span not reserved (no range slot) stays resident: its pointer stays 0. */
extern char __zinit_start[], __zinit_end[], __zhwcd_start[], __zhwcd_end[], __zhwmmu_start[], __zhwmmu_end[];
extern char __zhwcard_start[], __zhwcard_end[];
/* [0] the boot's, [1] the CD drive's, [2] memory protection's (D45 section 13), [3] a graphics card's requests (D65);
 * 0: not reserved (or given back) */
static struct mblk *span_blk[4];

KINIT void mem_init(const struct bootinfo *bi, u32 kernel_pa, u32 kernel_mem)
{
    /* low chip RAM (vectors, bootinfo, bootblock scratch) and the kernel */
    /* ... and the kernel log's area at the top of chip RAM (audit A12; 0 when the log could not be kept there) */
    u32 kla = klog_area_base();
    u32 ex[4][2] = { { 0, 0x2000 }, { kernel_pa, kernel_pa + kernel_mem },
                     { kla, kla ? kla + KLOG_AREA_SIZE : 0 }, { bi->ram_pa, bi->ram_pa + bi->ram_size } };
    int nex = bi->ram_size ? 4 : 3;
    boot_ram_pa = bi->ram_pa;
    boot_ram_size = bi->ram_size;
    for (int i = 0; i < bi->nregions && i < 8; i++) {
        const struct bootregion *r = &bi->r[i];
        if (r->attrs & (MEMF_CHIP | MEMF_FAST))
            add_minus(r->lower, r->upper, (r->attrs & MEMF_CHIP) != 0, ex, nex);
    }
    upd_reserve(bi, ex, nex);
    for (int k = 0; k < 4; k++) {       /* the bounds in code: a table of them would be resident data (D45 section 5) */
        u32 lo = ((u32)(k == 0 ? __zinit_start : k == 1 ? __zhwcd_start : k == 2 ? __zhwmmu_start : __zhwcard_start) + 15) & ~15u;
        u32 hi = (u32)(k == 0 ? __zinit_end : k == 1 ? __zhwcd_end : k == 2 ? __zhwmmu_end : __zhwcard_end) & ~15u;
        int chip = -1, n = nranges;
        for (int i = 0; i < bi->nregions && i < 8; i++)
            if ((bi->r[i].attrs & (MEMF_CHIP | MEMF_FAST)) && bi->r[i].lower <= lo && hi <= bi->r[i].upper)
                chip = (bi->r[i].attrs & MEMF_CHIP) != 0;
        if (chip >= 0)
            add_range(lo, hi, chip);    /* (adds nothing if it is too small or the table is full) */
        if (nranges == n) {
            kprintf("mem: span %d at %p stays the kernel's\n", k, lo);
            continue;
        }
        span_blk[k] = (struct mblk *)lo;
        span_blk[k]->size |= 1;
        freeb[chip] -= hi - lo;
    }
}

/* Audit 2026-12-24 K-02: a damaged header at b. On a machine without memory protection the usual cause is a program
 * that wrote a few bytes past the end of its block (the header of the next block lies right there) or below its start,
 * and stopping the whole system for it helps nobody when the header can be rebuilt with certainty and the program
 * named. Rebuilt are: the size (up to the first header whose back link names b), the back link (the blocks before b
 * must be sound), and who has the block: a process whose own block starts there (its record says so), else, only
 * when the header's last two words are intact and name no owner, free or the kernel's by the mark a free block
 * carries. Ended are: the owner of the block before b when b's first words were hit (it wrote past its end), the
 * block's own owner when its last words were hit (it wrote below its start), both when all 16 bytes were. Anything
 * else - the kernel's own block before it, pid 1, a block nobody can be named for - is not repaired: 0, and the
 * caller stops the system, with the names known said first. */
KCOLD static int heal(const struct range *r, struct mblk *b)
{
    struct mblk *pv = 0;
    u32 a = r->lo, n = 0;
    while (a < (u32)b) {
        pv = (struct mblk *)a;
        if (pv->magic != MAGIC || SZ(pv) < HDR || (SZ(pv) & 15) || SZ(pv) > (u32)b - a)
            return 0;
        a += SZ(pv);
    }
    /* (no stale header lies in free memory: a merge wipes the one it swallows. So the first header after b is the
     * next block's and must name b; none at all: b is the range's last block) */
    for (a = (u32)b + HDR; a + HDR <= r->hi && !n; a += 16) {
        const struct mblk *x = (const struct mblk *)a;
        if (x->magic == MAGIC) {
            if (x->prev != a - (u32)b || SZ(x) < HDR || (SZ(x) & 15) || SZ(x) > r->hi - a)
                break;
            n = a - (u32)b;
        }
    }
    if (!n && a + HDR > r->hi)
        n = r->hi - (u32)b;
    /* ... and from that header on every block to the range's end must be sound, back links too: memory that is not
     * cleared (a warm restart's, a region's) may hold a header of an earlier time that happens to name b; its chain
     * does not lead through today's blocks */
    for (u32 c = (u32)b + n, pvn = n; n && c < r->hi; ) {
        const struct mblk *x = (const struct mblk *)c;
        if (x->magic != MAGIC || x->prev != pvn || SZ(x) < HDR || (SZ(x) & 15) || SZ(x) > r->hi - c)
            n = 0;
        else {
            pvn = SZ(x);
            c += pvn;
        }
    }
    u32 pvs = pv ? SZ(pv) : 0;
    struct proc *q = pv && USED(pv) && pv->owner && pv->owner < 0x80000000u ? proc_by_pid((int)pv->owner) : 0;
    struct proc *p = n ? proc_owning((u32)(b + 1)) : 0;
    /* (a block that is no process's own: the kernel's, owner 0, or a kernel block made for a live process, as its
     * kernel stack: its header's last words must be intact, they cannot be worked out) */
    int front = SZ(b) != n || b->prev != pvs;
    int back = b->magic != MAGIC || (p ? b->owner != (u32)p->pid :
                                         b->owner != 0 && (b->owner >= 0x80000000u || !proc_by_pid((int)b->owner)));
    if (q)
        kprintf("mem: before it: pid %d (%s)\n", q->pid, q->name);
    if (p)
        kprintf("mem: its owner: pid %d (%s)\n", p->pid, p->name);
    if (!n || (!p && back))
        return 0;
    int kq = pv && USED(pv) && !q;              /* the block before is the kernel's (or a segment's): never blamed */
    if (front && (kq || (!q && !back)))
        return 0;                               /* (first words hit, and nobody before it to have done it) */
    if ((front && q && !proc_blame(q, "wrote past the end of its memory")) ||
        (back && !proc_blame(p, "wrote below the start of its memory")))
        return 0;
    b->size = n | (p || b->owner || *(const u32 *)(b + 1) != FREEMARK);
    b->prev = pvs;
    if (p)
        b->owner = (u32)p->pid;
    b->magic = MAGIC;
    kprintf("mem: header %p is rebuilt (%u bytes, %s)\n", (u32)b, n, USED(b) ? "in use" : "free");
    return 1;
}

/* A header that is not ours, or a size that does not lead to the next block inside the range, means something
 * wrote over the heap: rebuilt where that is certain (heal), else stop with the address on the serial port instead
 * of walking garbage (a size of 0 would loop forever in the kernel, which nothing can interrupt). */
__attribute__((noinline)) static void check_blk(const struct range *r, const struct mblk *b)
{
    if (b->magic != MAGIC || SZ(b) < HDR || (SZ(b) & 15) || SZ(b) > r->hi - (u32)b) {
        kprintf("mem: corrupt block header at %p (size %x, magic %x)\n", (u32)b, b->size, b->magic);
        if (!heal(r, (struct mblk *)(u32)b))
            panic("mem: heap corrupt");
    }
}

/* cut the used block [h, u) out of the free block b: h is b or leaves a free block of at least 2 headers before it, u
 * is b's end or leaves one of at least 2 headers after it */
__attribute__((noinline)) static void *carve(struct range *r, struct mblk *b, u32 h, u32 u, u32 owner)
{
    u32 e = (u32)b + SZ(b);
    struct mblk *use = (struct mblk *)h, *nx;
    if (h > (u32)b) {
        b->size = h - (u32)b;
        use->prev = b->size;
    }
    use->size = (u - h) | 1;
    use->owner = owner;
    use->magic = MAGIC;
    *(u32 *)(use + 1) = 0;                      /* (no free block's mark in a block in use: heal) */
    if (u < e) {
        struct mblk *t = (struct mblk *)u;
        t->size = e - u;
        t->prev = u - h;
        t->owner = 0;
        t->magic = MAGIC;
        *(u32 *)(t + 1) = FREEMARK;
        if ((nx = next_of(r, t)))
            nx->prev = e - u;
    } else if ((nx = next_of(r, use)))
        nx->prev = u - h;
    freeb[r->chip] -= u - h;
    return use + 1;
}

/* NEED: the block's bytes with its header. LIMIT (0: none): the block must end at or below it, cut from the low end of
 * a free block (MEM_LOW1G, MEM_LOW16M). PG (DESIGN D41, a MEM_USER block with protection on): NEED is the data's
 * bytes, whole pages, the data starts on a page; its header is the last 16 bytes of the page below, which holds no
 * other such block's data (that one ends on a page at or below it). Big blocks from the high end, small ones from the
 * low end. */
__attribute__((noinline)) static void *alloc_in(struct range *r, u32 need, u32 owner, u32 limit, int pg)
{
    int top = need >= BIG && !limit;           /* from the high end (a limit: always the low end) */
    /* with memory protection on, a big block from the highest free block of fast RAM it fits in (2026-11-23, D60
     * stage 4): a hole left at the top by a program that ended (netd and its drivers at boot on a 4 MB 68030: 290 KB)
     * is used before the biggest free block is cut, which is kept whole for the program that needs it (tcc-test's
     * 101_cleanup: 2.9 MB in one piece; protection's own trees and rounding cost that machine 24 KB) */
    struct mblk *best = 0;
    u32 bh = 0, bu = 0;
    int lastfit = mmu_on && !r->chip;           /* (only there: a machine without protection, and chip RAM, as before:
                                                 * ZINE's ztake measured 1 s instead of 3 with it on the 68020, not
                                                 * understood yet) */
    for (struct mblk *b = (struct mblk *)r->lo; b; b = next_of(r, b)) {
        check_blk(r, b);
        u32 lo = (u32)b, e = lo + SZ(b), h = lo, u;
        if (USED(b) || SZ(b) < need + (pg ? HDR : 0))
            continue;
        if (pg) {
            u32 a = top ? (e - need) & ~(MMU_PG - 1) : (lo + HDR + MMU_PG - 1) & ~(MMU_PG - 1);
            if (a - HDR > lo && a - HDR - lo < 2 * HDR)
                a = top ? a - MMU_PG : a + MMU_PG;  /* no room for a free block in front: a page further */
            if (a < lo + HDR || a + need > e || a + need < a)
                continue;
            h = a - HDR;
            u = a + need;
        } else if (top) {
            h = e - need;
            u = e;
        } else
            u = lo + need;
        if (e - u < 2 * HDR)
            u = e;                              /* too small to stay free: taken into the block */
        if (limit && u > limit)
            break;                              /* past the limit; the blocks only get higher from here */
        if (!pg && h - lo < 2 * HDR)
            h = lo;
        if (!top || !lastfit)
            return carve(r, b, h, u, owner);
        best = b;
        bh = h;
        bu = u;
    }
    return best ? carve(r, best, bh, bu, owner) : 0;
}

/* a free block of N bytes or more is left somewhere (CHIP 0: in fast RAM) */
KCOLD static int mem_piece(u32 n, int chip)
{
    for (int i = 0; i < nranges; i++)
        for (struct mblk *b = ranges[i].chip > chip ? 0 : (struct mblk *)ranges[i].lo; b; b = next_of(&ranges[i], b))
            if (!USED(b) && SZ(b) >= n)
                return 1;
    return 0;
}

void *mem_alloc(u32 n, u32 flags, u32 owner)
{
    if (n == 0 || n > MEM_ALLOC_MAX)            /* the size arithmetic below cannot wrap */
        return 0;
    u32 need = ((n + 15) & ~15u) + HDR;
    u32 limit = (flags & MEM_LOW16M) ? 0x01000000u : (flags & MEM_LOW1G) ? 0x40000000u : 0;
    int pg = (flags & MEM_USER) && mmu_on;
    /* K-04, K-05: a user's request never takes the last mem_keep bytes: root can still start a program then. With
     * protection on the kernel's own blocks must be fast RAM (below), so a quarter of it is kept there as well */
    if ((flags & MEM_KEEP) && freeb[0] + freeb[1] < need + mem_keep)
        return 0;
    for (int pass = (flags & MEM_KEEP) && mmu_on && !(flags & MEM_CHIP) && freeb[0] < need + mem_keep / 4; pass < 2; pass++) {
        /* pass 0: the wanted pool; pass 1: the other, unless chip-only */
        int want_chip = (flags & MEM_CHIP) ? 1 : 0;
        if (pass == 1) {
            if (flags & (MEM_CHIP | MEM_FASTONLY | MEM_LOW1G))
                break;
            /* D60 6.3: with memory protection on, the kernel's own memory (its heap, stacks, translation tables, bounce
             * pages: every block that is not a process's own) is never chip RAM where there is fast RAM: a DMA engine
             * in a process's hands (the display server's blitter) can write any chip RAM */
            if (mmu_on && fast_pool && (!(flags & MEM_USER) || !owner))
                break;
            want_chip = 1;
        }
        for (int i = 0; i < nranges; i++) {
            if (ranges[i].chip != want_chip)
                continue;
            if (limit && ranges[i].lo >= limit)
                continue;                       /* wholly above the limit; one crossing it gives from its low part (A15) */
            void *p = alloc_in(&ranges[i], pg ? (n + MMU_PG - 1) & ~(MMU_PG - 1) : need, owner, limit, pg);
            if (p) {
                /* pg holds mmu_on: the table directly, not the gate (D45 13.5); valid at once in its owner's tree, or no
                 * block when no table could be made for it (D60) */
                if (__builtin_expect(pg, 0)) {
                    u32 pn = (n + MMU_PG - 1) & ~(MMU_PG - 1);
                    if (flags & MEM_ZERO)               /* K2-01: nothing of the last owner's reaches a process */
                        memset(p, 0, pn);
                    else if (flags & MEM_ZTAIL)
                        memset((u8 *)p + n, 0, pn - n);
                    if (mmu_ops->block((u32)p, n, owner)) {
                        mem_free(p);
                        return 0;
                    }
                }
                /* ... and three quarters of the reserve, at most 64 KB (a shell, ps, kill), stay in one piece: root's
                 * program did not start out of 92 KB in scraps (kern-test oom). Looked for only when the memory is
                 * nearly full. (Not more: 120 KB kept the browser off an 8 MB machine: browser-test's low part.) With protection on the
                 * quarter kept in fast RAM (above) must be one piece as well: the kernel's own blocks are pages there,
                 * and root's writes to a file failed with it in scraps (kern-test oom040) */
                if ((flags & MEM_KEEP) && (freeb[0] + freeb[1]) / 4 < mem_keep &&
                    (!mem_piece(mem_keep > 0x15555 ? 0x10000 : mem_keep / 4 * 3, 1) ||
                     (mmu_on && fast_pool && !mem_piece(mem_keep / 4, 0)))) {
                    mem_free(p);
                    return 0;
                }
                return p;
            }
        }
    }
    return 0;
}

static struct range *range_of(u32 a)
{
    for (int i = 0; i < nranges; i++)
        if (a >= ranges[i].lo && a < ranges[i].hi)
            return &ranges[i];
    return 0;
}

/* free a block, merge with free neighbours; returns the merged block */
static struct mblk *free_blk(struct range *r, struct mblk *b)
{
    struct mblk *nx = next_of(r, b);
    if (nx)
        check_blk(r, nx);                       /* (D60 6.3: its size, before it is added; K-02: while b still says who
                                                 * has it, the one who may have written past its end) */
    if (__builtin_expect(aud_valid, 0))
        drv_freed((u32)(b + 1), (u32)b + SZ(b));        /* D60 6.2: a channel playing from it stops first */
    if (__builtin_expect(cbl_on, 0))
        cblit_freed((u32)(b + 1), (u32)b + SZ(b));      /* D69 4: a blit started for the display server ends first */
    mmu_freed((u32)(b + 1), SZ(b) - HDR, b->owner);     /* D41: its whole pages invalid for every program */
    freeb[r->chip] += SZ(b);
    b->size &= ~1u;
    b->owner = 0;
    *(u32 *)(b + 1) = FREEMARK;                 /* (heal: a free block is told by it) */
    if (nx && !USED(nx)) {                      /* merge forward */
        nx->magic = 0;                          /* (heal: no header that is none any more left in free memory) */
        b->size += SZ(nx);
        nx = next_of(r, b);
        if (nx)
            nx->prev = SZ(b);
    }
    if (b->prev) {                              /* merge backward */
        struct mblk *pv = (struct mblk *)((u32)b - b->prev);
        /* D60 6.3: only a block of this range that ends here (a chip range's headers can be written by a DMA engine in
         * a process's hands: a size written there must not make this write outside the range) */
        if ((u32)pv < r->lo || (u32)pv >= (u32)b || pv->magic != MAGIC || (u32)pv + SZ(pv) != (u32)b)
            panic("mem: heap corrupt (a block's back link)");
        if (!USED(pv)) {
            b->magic = 0;
            pv->size += SZ(b);
            nx = next_of(r, pv);
            if (nx)
                nx->prev = SZ(pv);
            b = pv;
        }
    }
    return b;
}

void mem_free(void *p)
{
    if (!p)
        return;
    struct mblk *b = (struct mblk *)p - 1;
    struct range *r = range_of((u32)b);
    if (r && b->magic != MAGIC)
        check_blk(r, b);                        /* (K-02: its header overwritten by a program: rebuilt, or the stop) */
    if (!r || b->magic != MAGIC || !USED(b)) {
        kprintf("mem_free: bad or double free of %p\n", (u32)p);
        panic("mem_free: bad or double free");
    }
    check_blk(r, b);
    free_blk(r, b);
}

KCOLD void mem_set_owner(void *p, u32 owner)
{
    struct mblk *b = (struct mblk *)p - 1;
    struct range *r = range_of((u32)b);
    if (!r || b->magic != MAGIC || !USED(b))
        panic("mem_set_owner: not a block in use");
    if (__builtin_expect(aud_valid, 0))
        drv_freed((u32)p, (u32)b + SZ(b));      /* D60 6.2: handed to another: a channel playing from it stops */
    if (__builtin_expect(cbl_on, 0))
        cblit_freed((u32)p, (u32)b + SZ(b));    /* D69 4: handed to another: a blit that may touch it ends first */
    b->owner = owner;
}

u32 mem_free_owner(u32 owner) { return mem_free_owner_but(owner, 0); }

/* D115: every block of owner except the one whose data starts at keep (a process's end: its kernel stack, which it runs
 * on until it has switched away) -> the bytes freed */
u32 mem_free_owner_but(u32 owner, const void *keep)
{
    u32 got = 0;
    for (int i = 0; i < nranges; i++) {
        struct range *r = &ranges[i];
        struct mblk *b = (struct mblk *)r->lo;
        while (b) {
            check_blk(r, b);
            if (USED(b) && b->owner == owner && (const void *)(b + 1) != keep) {
                got += SZ(b) - HDR;
                b = free_blk(r, b);
            }
            b = next_of(r, b);
        }
    }
    return got;
}

/* D60 7.3 (after ZINE, before anything walks the blocks): every block of every range with its magic, a size that leads
 * to the next inside the range, ending exactly at its end, each one's back link its predecessor's size. 0, or the
 * first bad block's address (no panic: the caller resets) */
KMMU u32 mem_sane(void)
{
    for (int i = 0; i < nranges; i++) {
        const struct range *r = &ranges[i];
        u32 a = r->lo, prev = 0;
        while (a < r->hi) {
            const struct mblk *b = (const struct mblk *)a;
            if (b->magic != MAGIC || SZ(b) < HDR || (SZ(b) & 15) || SZ(b) > r->hi - a || b->prev != prev)
                return a;
            prev = SZ(b);
            a += prev;
        }
        if (a != r->hi)
            return a;
    }
    return 0;
}

/* Audit 2026-12-24 ZINE-01 (docs/d29-zine.md 4.4, 9.5): one sum over everything Zenix has in fast RAM that an Amiga
 * program in a take-over has no business with: every block in use, header and contents, but those of SKIP (the zine
 * process: the session's own memory, the kernel stack this runs on), and the kernel's image and variables. Free
 * blocks are the program's to use and chip RAM is saved and put back by ZINE's blob: neither is summed. Taken with
 * interrupts masked just before the hand-over and again just after: equal, or Zenix's memory was written. */
extern const u32 _start[], __kdat_end[];
extern u32 __bss_start[], __bss_end[];
KCOLD u32 mem_sum_used(u32 skip)
{
    /* (the kernel's code, constants and data; the spans after them that stayed are blocks in use) */
    u32 s = seg_sum((u32)_start, (u32)__kdat_end - (u32)_start) +
            seg_sum((u32)__bss_start, (u32)__bss_end - (u32)__bss_start);
    for (int i = 0; i < nranges; i++) {
        const struct range *r = &ranges[i];
        if (r->chip)
            continue;
        for (u32 a = r->lo; a < r->hi; ) {
            const struct mblk *b = (const struct mblk *)a;
            u32 n = SZ(b);
            if (b->magic != MAGIC || n < HDR || (n & 15) || n > r->hi - a)
                return s ^ a ^ 0x5A5A5A5Au;     /* (a broken chain: a sum the other reading will not match) */
            if (USED(b) && b->owner != skip)
                s = ((s << 1) | (s >> 31)) + seg_sum(a, n);
            a += n;
        }
    }
    return s;
}

/* D41: whose block holds a (a fault's line): its owner, *used 0 for a free block; MEM_NOT_POOL outside the pools */
KCOLD u32 mem_owner_of(u32 a, int *used)
{
    struct range *r = range_of(a);
    if (!r)
        return MEM_NOT_POOL;
    for (struct mblk *b = (struct mblk *)r->lo; b; b = next_of(r, b)) {
        check_blk(r, b);
        if (a < (u32)b + SZ(b)) {
            *used = USED(b) && a >= (u32)(b + 1);
            return a >= (u32)(b + 1) ? b->owner : 0;
        }
    }
    return MEM_NOT_POOL;
}

#ifdef MEM_MAP
/* DIAG=-DMEM_MAP: every block of every range in the kernel log at each SYS_meminfo (free): where the memory goes */
KCOLD static void mem_map(void)
{
    for (int i = 0; i < nranges; i++) {
        struct range *r = &ranges[i];
        u32 big = 0;
        kprintf("memmap: range %p-%p %s\n", r->lo, r->hi, r->chip ? "chip" : "fast");
        for (struct mblk *b = (struct mblk *)r->lo; b; b = next_of(r, b)) {
            if (!USED(b) && SZ(b) > big)
                big = SZ(b);
            kprintf("memmap: %p %u %s %x\n", (u32)b, SZ(b), USED(b) ? "used" : "free", b->owner);
        }
        kprintf("memmap: largest free %u\n", big);
    }
}
#endif

void mem_stats(u32 *chip_free, u32 *fast_free)
{
#ifdef MEM_MAP
    mem_map();
#endif
    *chip_free = freeb[1];
    *fast_free = freeb[0];
}

/* DESIGN D29 (ZINE): the pools as they are (the blob walks their blocks with interrupts masked), and their sizes */
_Static_assert(sizeof(struct range) == sizeof(struct zine_range), "ZINE reads the range table");
u32 mem_ranges(const struct zine_range **r)
{
    *r = (const struct zine_range *)ranges;
    return (u32)nranges;
}

void mem_totals(u32 *chip, u32 *fast)
{
    *chip = *fast = 0;
    for (int i = 0; i < nranges; i++)
        *(ranges[i].chip ? chip : fast) += ranges[i].hi - ranges[i].lo;
}

u32 mem_keep;
void *kmalloc(u32 n) { return mem_alloc(n, 0, 0); }
void *kmalloc_u(u32 n) { return mem_alloc(n, current->uid ? MEM_KEEP : 0, 0); }
void kfree(void *p) { mem_free(p); }

/* DESIGN D45: called once, by the idle loop when kmain has handed over to it (nothing has been scheduled yet; no
 * interrupt allocates). The block is filled with ILLEGAL first and the caches pushed and the instruction cache (and
 * Emu68's translations) dropped, so a path into it the build's check missed stops at once with the kernel's exception
 * line, never runs stale code; then it is an ordinary free (D41: its pages invalid for every program, as they were). */
KCOLD void mem_boot_release(void)
{
    for (int k = 0; k < 4; k++) {
        struct mblk *b = span_blk[k];
        if (!b || (k == 1 && ide_cd_present()) || (k == 2 && mmu_on) || (k == 3 && card_board()))
            continue;
        span_blk[k] = 0;
        if (k == 2)
            mmu_disarm();               /* D45 13: the table back to its stubs: nothing points into the span now */
        u32 n = SZ(b), chip = range_of((u32)b)->chip, f0 = freeb[chip];
        for (u32 *p = (u32 *)(b + 1), *e = (u32 *)((u32)b + n); p < e; p++)
            *p = 0x4AFC4AFCu;
        cache_flush_code();
        mem_free(b + 1);
        *(u32 *)(b + 1) = 0x4AFC4AFCu;          /* (not a free block's mark where code was: heal then leaves it alone) */
        kprintf("mem: %u bytes of %s code given back (%s RAM free %u -> %u)\n", n,
                k == 0 ? "boot" : k == 1 ? "CD drive" : k == 2 ? "memory protection" : "graphics card",
                chip ? "chip" : "fast", f0, freeb[chip]);
    }
}
