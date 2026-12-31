// SPDX-License-Identifier: GPL-2.0-only
/* blittest: the blitter for ordinary programs (DESIGN D139, docs/d139-chips-for-programs.md; tools/blit-test.sh).
 *   blittest check [N]     N random records (300) by the blitter and by the CPU's own code: the same memory after each; the
 *                          records that must be refused, with nothing changed; a big one in pieces; many small ones; a
 *                          system call after a blit finds it ended; memory given back straight after a blit
 *   blittest cpu           what is expected when a program may not have the blitter: the same pictures all the same
 *   blittest loop T [big]  random records (big: the largest, unbroken) in its own memory for T ticks, each result
 *                          compared: "PASS" if none was wrong, and how many
 *   blittest spin          the largest records for ever (to be killed)
 *   blittest lag N         while another blits: N sleeps of 2 ticks, the longest told: PASS at 6 or less
 *   blittest guest T       a guest as ZINE's (GUEST_ON) for T ticks: without protection nobody else gets the blitter
 *   blittest mem           the free chip RAM, in KB */
#include "libz.h"
#include "../../../display/dblit.h"

#define WORDS 24576                     /* a picture: 48 KB */
static unsigned short *chip, *want, *save;
static u32 seed = 12345;
static u32 rnd(u32 n) { seed = seed * 1103515245u + 12345; return (seed >> 8) % n; }
static int fails;
static void result(const char *name, int ok, const char *text)
{
    dprintf(1, "blittest %s: %s (%s)\n", name, ok ? "PASS" : "FAIL", text);
    fails += !ok;
}
static void noise(void)
{
    for (int i = 0; i < WORDS; i++)
        chip[i] = (unsigned short)rnd(65536);
}
/* the record moved from the blitter's memory to the CPU's copy of it */
static struct ublit moved(struct ublit b)
{
    u32 d = (u32)want - (u32)chip;
    b.apt += d; b.bpt += d; b.cpt += d; b.dpt += d;
    return b;
}
/* a record inside the picture: a third of it each for A, B and C with D, so that no source is written over while read */
static struct ublit one(int maxw, int maxh)
{
    struct ublit b;
    memset(&b, 0, sizeof b);
    int w = 1 + (int)rnd((u32)maxw), h = 1 + (int)rnd((u32)maxh), third = WORDS / 3;
    while (w * h > third / 2)
        h = h / 2 + 1, w = w > 32 ? w / 2 : w;
    int desc = (int)rnd(2), ch = (int)rnd(16);
    b.con0 = (unsigned short)(rnd(16) << 12 | (u32)(ch & 7) << 9 | 0x100 | rnd(256));
    b.con1 = (unsigned short)((b.con0 & 0x400 ? rnd(16) << 12 : 0) | (desc ? 2 : 0));
    if (desc && (ch & 7) && !rnd(3))    /* (a fill has a source: display/dblit.h) */
        b.con1 |= (unsigned short)((rnd(2) ? 0x08 : 0x10) | (rnd(2) ? 4 : 0));
    b.afwm = (unsigned short)rnd(65536);
    b.alwm = (unsigned short)rnd(65536);
    b.adat = (unsigned short)rnd(65536);
    b.bdat = (unsigned short)rnd(65536);
    b.cdat = (unsigned short)rnd(65536);
    b.size = (unsigned short)((h & 1023) << 6 | (w & 63));
    for (int c = 0; c < 4; c++) {
        int k = c == 3 ? 2 : c, room = third - w * h, m = h > 1 ? (int)rnd((u32)(room / (h - 1) < 40 ? room / (h - 1) + 1 : 40)) : 0;
        int at = k * third + (int)rnd((u32)(third - (w + m) * (h - 1) - w + 1));
        if (c == 3 && (b.con0 & 0x200)) {               /* D on C, as most drawing has it */
            b.dpt = b.cpt;
            b.dmod = b.cmod;
            break;
        }
        if (desc)
            at += (w + m) * (h - 1) + w - 1;
        (&b.apt)[c] = (u32)(chip + at);
        (&b.amod)[c] = (short)(2 * m);
    }
    return b;
}
static int same(void) { return !memcmp(chip, want, WORDS * 2); }
static int wrong(const struct ublit *b)
{
    for (int i = 0; i < WORDS; i++)
        if (chip[i] != want[i]) {
            dprintf(1, "blittest: word %d: %x, not %x: con %x %x masks %x %x size %x mod %d %d %d %d\n", i, chip[i], want[i],
                    b->con0, b->con1, b->afwm, b->alwm, b->size, b->amod, b->bmod, b->cmod, b->dmod);
            return 1;
        }
    return 0;
}

static struct ublit clear(u32 at, int w, int h)
{
    struct ublit b;
    memset(&b, 0, sizeof b);
    b.con0 = 0x01FF;
    b.afwm = b.alwm = 0xFFFF;
    b.dpt = at;
    b.size = (unsigned short)((h & 1023) << 6 | (w & 63));
    return b;
}
static void refuse(const char *name, struct ublit b, int err)
{
    char t[60];
    memcpy(save, chip, WORDS * 2);
    int r = sys_blit(&b, 1 | CONB_WAIT);
    snprintf(t, sizeof t, "%d, %d expected", r, err);
    result(name, r == err && !memcmp(save, chip, WORDS * 2), t);
}
static void check(int n)
{
    char t[80];
    int bad = 0, r = 0;
    struct ublit b;
    for (int i = 0; i < n && !bad && !r; i++) {
        if (!(i % 50)) {
            noise();
            memcpy(want, chip, WORDS * 2);
        }
        b = one(i & 1 ? 64 : 6, i & 1 ? 300 : 40);
        r = dpy_blit(&b, 1, 1);
        struct ublit m = moved(b);
        dpy_blit_cpu(&m);
        bad = !same() && wrong(&b);
    }
    snprintf(t, sizeof t, "%d records, answer %d", n, r);
    result("random", !bad && !r, t);

    u32 c = (u32)chip, end = c + WORDS * 2;
    void *fast = sys_memalloc(4096);
    refuse("past the end", clear(end - 6, 4, 1), -EFAULT);
    refuse("before the start", clear(c - 2, 1, 1), -EFAULT);
    b = clear(c + 2, 4, 1);
    b.con1 = 2;
    refuse("descending below", b, -EFAULT);
    b = clear(c, 4, 1000);
    b.dmod = 200;
    refuse("a long modulo", b, -EFAULT);
    refuse("the kernel's chip RAM", clear(0x2000, 4, 1), -EFAULT);
    refuse("the vectors", clear(0, 4, 1), -EFAULT);
    if (fast && (u32)fast >= 0x200000)
        refuse("fast RAM", clear((u32)fast, 4, 1), -EFAULT);
    refuse("an odd pointer", clear(c + 1, 4, 1), -EINVAL);
    b = clear(c, 4, 2);
    b.dmod = 1;
    refuse("an odd modulo", b, -EINVAL);
    b = clear(c, 4, 1);
    b.con1 = 1;
    refuse("line mode", b, -EINVAL);
    refuse("too big", clear(c, 64, 65), -EINVAL);
    b = clear(c, 4, 1);
    b.con0 = 0x09F0;
    b.apt = 0x2000;
    refuse("reading the kernel's", b, -EFAULT);
    int e1 = sys_blit(&b, 33), e2 = sys_blit((void *)4, 1), e3 = sys_blit(&b, 1 | 0x200), e4 = sys_blit(0, 0);
    snprintf(t, sizeof t, "%d %d %d %d", e1, e2, e3, e4);
    result("bad calls", e1 == -EINVAL && e2 == -EFAULT && e3 == -EINVAL && e4 == 0, t);

    /* three, the third refused: the two before it have run, and the call says 2 */
    struct ublit q[UBLIT_MAX];
    chip[0] = chip[10] = chip[20] = 0;
    q[0] = clear(c, 1, 1); q[1] = clear(c + 20, 1, 1); q[2] = clear(c + 41, 1, 1);
    r = sys_blit(q, 3 | CONB_WAIT);
    sys_getpid();
    snprintf(t, sizeof t, "%d", r);
    result("a third refused", r == 2 && chip[0] == 0xFFFF && chip[10] == 0xFFFF && !chip[20], t);

    /* the whole picture in one record of 64 x 384 words: in pieces */
    noise();
    memcpy(want, chip, WORDS * 2);
    b = clear(c, 64, WORDS / 64);
    b.con0 = 0x0355;                    /* D = not C */
    b.cpt = c;
    r = dpy_blit(&b, 1, 1);
    struct ublit m = moved(b);
    dpy_blit_cpu(&m);
    result("in pieces", !r && same(), "a picture turned over in one record");

    /* a system call finds the blit ended: the CPU's look after it needs no other wait */
    memset(chip, 0, WORDS * 2);
    b = clear(c, 64, 64);
    r = dpy_blit(&b, 1, 0);
    sys_getpid();
    int whole = chip[4095] == 0xFFFF;
    result("ended at the next call", !r && whole, "no wait asked for");

    /* many small ones, 70 a round */
    noise();
    memcpy(want, chip, WORDS * 2);
    static struct ublit s[70];
    for (int i = 0; i < 70; i++)
        s[i] = one(6, 40);
    u32 t0 = sys_hrtime();
    r = dpy_blit(s, 70, 1);
    u32 t1 = sys_hrtime();
    for (int i = 0; i < 70; i++) {
        m = moved(s[i]);
        dpy_blit_cpu(&m);
    }
    snprintf(t, sizeof t, "70 in %u E-clocks, by the CPU %u", t1 - t0, sys_hrtime() - t1);
    result("many small", !r && same(), t);

    /* memory given back while the blitter may still write it */
    int ok = 1;
    for (int i = 0; i < 20 && ok; i++) {
        unsigned short *p = sys_memalloc_chip(8192);
        if (!p)
            break;
        b = clear((u32)p, 64, 64);
        ok = !dpy_blit(&b, 1, 0) && !sys_memfree(p);
        unsigned short *z = sys_memalloc_chip(8192);
        memset(z, 0, 8192);
        for (volatile int k = 0; k < 3000; k++)
            ;
        for (int k = 0; k < 4096 && ok; k++)
            ok = !z[k];
        sys_memfree(z);
    }
    result("given back", ok, "20 blocks freed after a blit nobody waited for");
}

int main(int argc, char **argv)
{
    const char *w = argc > 1 ? argv[1] : "check";
    if (!strcmp(w, "mem")) {
        u32 mi[4];
        sys_meminfo(mi);
        dprintf(1, "blittest mem: chip %u KB\n", mi[1] / 1024);
        return 0;
    }
    if (!strcmp(w, "guest")) {
        static u32 eb[160];
        dprintf(1, "blittest guest: %d\n", sys3(103, 1, (u32)eb, 0));
        sys_sleep(argc > 2 ? (u32)atoi(argv[2]) : 500);
        return 0;
    }
    if (!strcmp(w, "lag")) {
        int n = argc > 2 ? atoi(argv[2]) : 100;
        u32 most = 0;
        for (int i = 0; i < n; i++) {
            u32 t = sys_ticks();
            sys_sleep(2);
            t = sys_ticks() - t;
            most = t > most ? t : most;
        }
        char t[40];
        snprintf(t, sizeof t, "2 ticks' sleep took %u at most", most);
        result("lag", most <= 6, t);
        return fails;
    }
    chip = sys_memalloc_chip(WORDS * 2);
    want = sys_memalloc(WORDS * 2);
    save = sys_memalloc(WORDS * 2);
    if (!chip || !want || !save) {
        dprintf(1, "blittest: FAIL no memory\n");
        return 1;
    }
    seed += (u32)sys_getpid() * 7919;
    if (!strcmp(w, "check"))
        check(argc > 2 ? atoi(argv[2]) : 300);
    else if (!strcmp(w, "cpu")) {
        struct ublit b = clear((u32)chip, 4, 4);
        int r = sys_blit(&b, 1);
        noise();
        memcpy(want, chip, WORDS * 2);
        int bad = 0;
        for (int i = 0; i < 40 && !bad; i++) {
            b = one(20, 40);
            struct ublit m = moved(b);
            bad = dpy_blit(&b, 1, 1) != 0;
            dpy_blit_cpu(&m);
            bad |= !same();
        }
        char t[40];
        snprintf(t, sizeof t, "the kernel says %d", r);
        result("cpu", !bad && r < 0, t);
    } else if (!strcmp(w, "spin")) {
        struct ublit q[UBLIT_MAX];
        for (int i = 0; i < UBLIT_MAX; i++) {
            q[i] = clear((u32)chip, 64, 64);
            q[i].con0 = 0x0FCA;
            q[i].apt = q[i].dpt + 8192;
            q[i].bpt = q[i].dpt + 16384;
            q[i].cpt = q[i].dpt;
        }
        dprintf(1, "blittest: spinning\n");
        for (;;)
            sys_blit(q, UBLIT_MAX);
    } else if (!strcmp(w, "loop")) {
        u32 t0 = sys_ticks(), len = argc > 2 ? (u32)atoi(argv[2]) : 500, n = 0;
        int bad = 0, r = 0, big = argc > 3;
        noise();
        memcpy(want, chip, WORDS * 2);
        while (sys_ticks() - t0 < len && !bad && !r) {
            struct ublit b = big ? one(64, 1000) : one(8, 60), m = moved(b);
            r = dpy_blit(&b, 1, 1);
            dpy_blit_cpu(&m);
            bad = !same() && wrong(&b);
            n++;
        }
        char t[60];
        snprintf(t, sizeof t, "%u records, answer %d", n, r);
        result("loop", !bad && !r && n > 3, t);
    }
    return fails;
}
