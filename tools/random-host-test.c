/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test of the entropy pool (kernel/random.c, DESIGN D19 9.3): BLAKE2s against RFC 7693 (the "abc" vector of
 * appendix B and the self-test of appendix E, keyed and unkeyed, every length), ChaCha20's block function against
 * RFC 8439 (2.3.2 and appendix A.1 #1, #2), the crediting rules (eighths of a bit, the 256-bit seeding, nothing
 * credited after it changes the state), the mouse's windows (D126: rnd_mouse; movement that must earn nothing, and
 * movement like a hand's, simulated) and the seed file's rule (user/randseed.h). Run by tools/random-host-test.sh. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RANDOM_HOST 1
#include "../kernel/random.c"
#define RANDSEED_HOST 1
#include "../user/randseed.h"

static int fails;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

static int hexeq(const u8 *got, const char *hex, int n)
{
    for (int i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(hex + 2 * i, "%2x", &v) != 1 || got[i] != v)
            return 0;
    }
    return 1;
}

/* RFC 7693 appendix E */
static void selftest_seq(u8 *out, u32 len, u32 seed)
{
    u32 a = 0xDEAD4BADu * seed, b = 1;
    for (u32 i = 0; i < len; i++) {
        u32 t = a + b;
        a = b;
        b = t;
        out[i] = (u8)(t >> 24);
    }
}

static int blake2s_selftest(void)
{
    static const u8 res[32] = { 0x6A, 0x41, 0x1F, 0x08, 0xCE, 0x25, 0xAD, 0xCD, 0xFB, 0x02, 0xAB, 0xA6, 0x41, 0x45, 0x1C,
                                0xEC, 0x53, 0xC5, 0x98, 0xB2, 0x4F, 0x4F, 0xC7, 0x87, 0xFB, 0xDC, 0x88, 0x79, 0x7F, 0x4C,
                                0x1D, 0xFE };
    static const u32 md_len[4] = { 16, 20, 28, 32 }, in_len[6] = { 0, 3, 64, 65, 255, 1024 };
    u8 in[1024], md[32], key[32];
    struct b2s ctx;
    b2s_init(&ctx, 32, 0, 0);
    for (int i = 0; i < 4; i++) {
        u32 outlen = md_len[i];
        for (int j = 0; j < 6; j++) {
            u32 inlen = in_len[j];
            selftest_seq(in, inlen, inlen);
            b2s(md, outlen, 0, 0, in, inlen);
            b2s_update(&ctx, md, outlen);
            selftest_seq(key, outlen, outlen);
            b2s(md, outlen, key, outlen, in, inlen);
            b2s_update(&ctx, md, outlen);
        }
    }
    b2s_final(&ctx, md);
    return !memcmp(md, res, 32);
}

/* ---- the mouse (D126): counters moved tick by tick, as the 100 Hz tick hands them to rnd_mouse ---- */
static u32 mt;                                  /* the tick */
static double mx, my;                           /* where the mouse is; the counters are its whole part, 8 bits */
static u16 mw;                                  /* the counters at the last sample */
static u32 mouse_credit, mouse_moved;
static void m_tick(double dx, double dy)
{
    mt++;
    mx += dx;
    my += dy;
    u16 v = (u16)(((int)floor(my) & 0xFF) << 8 | ((int)floor(mx) & 0xFF));
    if (v == mw)
        return;                                 /* input_tick: only counters that changed are a sample */
    mw = v;
    mouse_moved++;
    mouse_credit += rnd_mouse(v, RND_MOUSE(mt), mt);
}
static void m_start(void)
{
    memset(&ms, 0, sizeof ms);
    mt += 1000;
    mw = 0;
    mx = my = 0.001;
    mouse_credit = mouse_moved = 0;
    m_tick(1, 1);                               /* the first word is only a place */
}
static u32 seed = 1;
static double frand(void) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0; }   /* 0..1 */
static double gauss(void) { double s = 0; for (int i = 0; i < 12; i++) s += frand(); return s - 6; }
/* a hand, simulated: reaches of random length and time with a bell-shaped speed (minimum jerk), tremor on top, pauses
 * between. A model, not a recording: it shows that the test lets ordinary movement through, not how much it is worth */
static void hand(int secs, double reach, double tremor)
{
    for (u32 end = mt + (u32)secs * 100; mt < end;) {
        double lx = gauss() * reach, ly = gauss() * reach, T = 25 + frand() * 60, o = 0;
        for (int i = 1; i <= T; i++) {
            double u = i / T, s = u * u * u * (10 - 15 * u + 6 * u * u);
            m_tick(lx * (s - o) + gauss() * tremor, ly * (s - o) + gauss() * tremor);
            o = s;
        }
        for (int i = (int)(frand() * 40); i > 0; i--)
            m_tick(0, 0);
    }
}

static void mouse_tests(void)
{
    char t[200];
    /* no credit: 100 s each */
    m_start();
    for (int i = 0; i < 10000; i++) m_tick(0, 0);
    check(mouse_credit == 0 && mouse_moved == 1, "mouse: counters that stand (none there, or stuck) earn nothing");
    m_start();
    for (int i = 0; i < 10000; i++) m_tick(i & 1 ? 1 : -1, 0);
    check(mouse_credit == 0 && mouse_moved > 9000, "mouse: a counter that flips between two places earns nothing");
    m_start();
    for (int i = 0; i < 10000; i++) m_tick(i & 1 ? 100 : -100, i & 1 ? -50 : 50);
    check(mouse_credit == 0, "mouse: ... nor between two places far apart");
    m_start();
    for (int i = 0; i < 10000; i++) m_tick(frand() < 0.5 ? (floor(mx) > 0 ? -1 : 1) : 0, 0);
    check(mouse_credit == 0 && mouse_moved > 4000, "mouse: noise on one edge (a count to and fro at random) earns nothing");
    {   /* a joystick's switches: right, left, up, down and released, at random moments, as the port's counters see them */
        m_start();
        int x = 0, y = 0;
        for (int i = 0; i < 10000; i++) {
            int nx = x, ny = y;
            if (frand() < 0.2) { nx = (int)(frand() * 3) - 1; ny = (int)(frand() * 3) - 1; }
            m_tick(nx - x, ny - y);
            x = nx; y = ny;
        }
        check(mouse_credit == 0 && mouse_moved > 1000, "mouse: a joystick waggled at random in port 1 earns nothing");
        m_start();
        m_tick(1, 0);
        for (int i = 0; i < 10000; i++) m_tick(0, 0);
        check(mouse_credit == 0, "mouse: a joystick held earns nothing");
    }
    /* a steady speed, any: 0.01 to 127 counts a tick on each axis, not whole */
    u32 worst = 0;
    double at = 0;
    for (int k = 0; k < 4000; k++) {
        double vx = k < 2000 ? 0.01 + k * 0.0137 : frand() * 127, vy = k & 1 ? 0 : frand() * (k & 2 ? 3 : 127);
        m_start();
        for (int i = 0; i < 1500; i++) m_tick(vx, vy);
        if (mouse_credit > worst) { worst = mouse_credit; at = vx; }
    }
    snprintf(t, sizeof t, "mouse: 4000 steady speeds, whole or not, on one axis or both, earn nothing (worst %u at %.4f)", worst, at);
    check(worst == 0, t);
    /* ... sampled by ticks that come late by up to 5% of one (interrupts held off) */
    worst = 0;
    for (int k = 0; k < 1000; k++) {
        double v = 1 + frand() * 120, late = 0;
        m_start();
        for (int i = 0; i < 1500; i++) { double l = frand() * 0.05; m_tick(v * (1 + l - late), 0); late = l; }
        if (mouse_credit > worst) { worst = mouse_credit; at = v; }
    }
    snprintf(t, sizeof t, "mouse: 1000 steady speeds seen by late ticks (to 0.5 ms) earn nothing (worst %u at %.4f)", worst, at);
    check(worst == 0, t);
    worst = 0;
    for (int per = 1; per <= 16; per++)
        for (int k = 0; k < 50; k++) {
            int d[16], e[16];
            for (int i = 0; i < per; i++) { d[i] = (int)(frand() * 41) - 20; e[i] = (int)(frand() * 41) - 20; }
            m_start();
            for (int i = 0; i < 1500; i++) m_tick(d[i % per], e[i % per]);
            if (mouse_credit > worst) worst = mouse_credit;
        }
    check(worst == 0, "mouse: 800 patterns that repeat every 1 to 16 ticks earn nothing");
    m_start();
    for (int i = 0; i < 10000; i++) m_tick(i / 50 % 2 ? i % 50 : -(i % 50), 0);
    check(mouse_credit == 0, "mouse: a steady acceleration, back and forth, earns nothing");
    /* the most it can earn: movement no test can foretell */
    m_start();
    u32 t0 = mt;
    for (int i = 0; i < 12800; i++) m_tick(gauss() * 20, gauss() * 20);
    snprintf(t, sizeof t, "mouse: the wildest movement earns at most 2 bits a second (%u bits in %u s)", mouse_credit / 8, (mt - t0) / 100);
    check(mouse_credit > 240 * 8 && mouse_credit <= (mt - t0) / 100 * 16, t);
    m_start();
    for (int i = 0; i < 31; i++) m_tick(gauss() * 20, gauss() * 20);
    for (int i = 0; i < 5000; i++) m_tick(0, 0);
    check(mouse_credit == 0, "mouse: fewer than 32 ticks of movement earn nothing, however long they take");
    static const struct { double reach, tremor; const char *what; } hs[] = {
        { 30, 0.3, "small" }, { 120, 0.5, "ordinary" }, { 400, 1, "large" } };
    for (int i = 0; i < 3; i++) {
        m_start();
        hand(1000, hs[i].reach, hs[i].tremor);
        snprintf(t, sizeof t, "mouse: a simulated hand's %s movements earn credit (%u bits in 1000 s)", hs[i].what, mouse_credit / 8);
        check(mouse_credit > 200 * 8 && mouse_credit <= 2000 * 8, t);
    }
    /* why a clock against the beam earns nothing whatever a test says (docs/d126-entropy.md 5): an accelerator near
     * 50 MHz with a crystal of its own, computed without any noise. At every tick (a fixed number of chip-bus slots) it
     * runs one fixed loop of chip-bus reads and work between them, each read waiting for a slot; the slots the loop
     * took are the sample. Everything follows from the two rates and the first phase, yet it looks irregular */
    int fooled = 0;
    for (int k = 0; k < 500; k++) {
        double cpu = 3.546895 / 50 * (1 + (frand() - 0.5) * 2e-4);      /* a CPU cycle in slots: 50 MHz +- 100 ppm */
        m_start();
        for (int i = 0; i < 600; i++) {
            double start = i * 70938.0, at = ceil(start / cpu) * cpu;   /* the CPU's next edge after the tick */
            for (int j = 0; j < 64; j++) {
                double slot = ceil(at);                                 /* the read waits for the next slot */
                at = ceil((slot + 1) / cpu + 9 + j * 7 % 23) * cpu;     /* ... and the CPU works so many cycles */
            }
            m_tick(floor(at - start) - 188, 0);          /* (187 to 190, seen in the first ones) */
        }
        fooled += mouse_credit != 0;
    }
    snprintf(t, sizeof t, "jitter: %d of 500 noiseless accelerators pass such a test: a CPU's clock is never credited", fooled);
    check(fooled > 50, t);
}

int main(void)
{
    u8 h[32], blk[64], key[32], nonce[12];
    b2s(h, 32, 0, 0, "abc", 3);
    check(hexeq(h, "508c5e8c327c14e2e1a72ba34eeb452f37458b209ed63a294d999b4c86675982", 32),
          "BLAKE2s-256(\"abc\") (RFC 7693 appendix B)");
    check(blake2s_selftest(), "BLAKE2s self-test: keyed and unkeyed, lengths 0-1024, outputs 16-32 (RFC 7693 appendix E)");
    {   /* byte-by-byte updates give the same hash as one update (the pool mixes a sample at a time) */
        u8 in[200], a[32], b2[32];
        for (int i = 0; i < 200; i++) in[i] = (u8)(i * 7);
        b2s(a, 32, 0, 0, in, 200);
        struct b2s s;
        b2s_init(&s, 32, 0, 0);
        for (int i = 0; i < 200; i++) b2s_update(&s, in + i, 1);
        b2s_final(&s, b2);
        check(!memcmp(a, b2, 32), "BLAKE2s: one byte at a time is the same as all at once");
    }
    for (int i = 0; i < 32; i++) key[i] = (u8)i;
    memcpy(nonce, "\0\0\0\x09\0\0\0\x4a\0\0\0\0", 12);
    chacha20_block(key, 1, nonce, blk);
    check(hexeq(blk, "10f1e7e4d13b5915500fdd1fa32071c4c7d1f4c733c068030422aa9ac3d46c4e"
                     "d2826446079faa0914c2d705d98b02a2b5129cd1de164eb9cbd083e8a2503c4e", 64),
          "ChaCha20 block (RFC 8439 2.3.2)");
    memset(key, 0, 32);
    memset(nonce, 0, 12);
    chacha20_block(key, 0, nonce, blk);
    check(hexeq(blk, "76b8e0ada0f13d90405d6ae55386bd28bdd219b8a08ded1aa836efcc8b770dc7"
                     "da41597c5157488d7724e03fb8d84a376a43b8f41518a11cc387b669b2ee6586", 64),
          "ChaCha20 block, zero key and nonce (RFC 8439 A.1 #1)");
    chacha20_block(key, 1, nonce, blk);
    check(hexeq(blk, "9f07e7be5551387a98ba977c732d080dcb0f29a048e3656912c6533e32ee7aed"
                     "29b721769ce64e43d57133b074d839d531ed1f28510afb45ace10a1f4b794d6f", 64),
          "ChaCha20 block, counter 1 (RFC 8439 A.1 #2)");

    /* the pool: credits in eighths, the seeding at 256 bits */
    b2s_init(&pool, 32, 0, 0);
    check(!rnd_seeded && rnd_credit8 == 0, "a new pool is not seeded");
    int seeded_at = -1;
    for (int i = 0; i < 300; i++) {
        u16 v = (u16)(i * 31);
        if (rnd_mix(&v, 2, RND_CR_KEY) && seeded_at < 0)
            seeded_at = i + 1;
    }
    check(seeded_at == 256, "256 key events (1 bit each) seed the pool, not one fewer");
    check(rnd_credit8 == 256 * 8, "credit stops counting once seeded");
    rnd_seeded = 0;
    rnd_credit8 = 0;
    int n = 0;
    while (!rnd_mix("x", 1, RND_CR_SLIP))
        n++;
    check(n + 1 == 512, "SLIP frame ends: half a bit each (512 for 256 bits)");
    rnd_seeded = 0;
    rnd_credit8 = 0;
    for (int i = 0; i < 1000; i++)
        rnd_mix("m", 1, 0);
    check(!rnd_seeded && rnd_credit8 == 0, "uncredited samples (disk, mouse, frames) never seed it");
    check(rnd_mix("0123456789abcdef0123456789abcdef", 32, 32 * 64), "a 32-byte seed credited by root seeds it at once");

    mouse_tests();

    /* the output: fast key erasure, no two reads alike, every length */
    u8 a[100], b[100];
    rnd_bytes(a, 100, 0);
    rnd_bytes(b, 100, 0);
    check(memcmp(a, b, 100) != 0, "two reads differ");
    u8 k0[32];
    memcpy(k0, crng_key, 32);
    rnd_bytes(a, 1, 0);
    check(memcmp(k0, crng_key, 32) != 0, "every read replaces the key (fast key erasure)");
    u8 big[300];
    memset(big, 0, sizeof big);
    rnd_bytes(big, sizeof big, 0);
    int zeros = 0;
    for (int i = 250; i < 300; i++) zeros += !big[i];
    check(zeros < 10, "a long read fills every byte (300 bytes: the erasure block, then four more)");

    /* the seed file's rule */
    check(seed_credit(1, SEED_F_SEEDED, 1, 1), "seed: credited from a seeded boot, rewritten on a persistent root");
    check(!seed_credit(1, SEED_F_SEEDED, 0, 1), "seed: never credited on a RAM-disk, read-only or rescue root");
    check(!seed_credit(1, SEED_F_SEEDED, 1, 0), "seed: not credited when the rewrite failed");
    check(!seed_credit(1, 0, 1, 1), "seed: not credited when the boot that wrote it was not seeded");
    check(!seed_credit(0, SEED_F_SEEDED, 1, 1), "seed: no file, no credit");
    check(seed_flags(1, 0, 0, 1) == SEED_F_SEEDED && seed_flags(0, 1, SEED_F_SEEDED, 1) == SEED_F_SEEDED &&
          seed_flags(0, 1, 0, 1) == 0 && seed_flags(0, 1, SEED_F_SEEDED, 0) == 0,
          "seed: the new file's flag (seeded now, or a creditable old seed)");
    printf(fails ? "random-host-test: %d FAILED\n" : "random-host-test: all ok\n", fails);
    return fails != 0;
}
