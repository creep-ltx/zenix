/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test of what the mouse hands the entropy pool (kernel/input.c, DESIGN D126, docs/d126-entropy.md 3): one sample
 * for each tick in which port 1's counters changed, marked as the mouse's (random.c judges it; its value alone earns
 * nothing), none from gcon's vertical blank, none for a pointer a program moves (CON_INPUT), none for a joystick held.
 * Run by tools/random-host-test.sh. */
#include <stdio.h>
#define INPUT_HOST_TEST 1
#include "../kernel/input.c"

volatile u32 ticks;
u16 irq_save(void) { return 0; }
void irq_restore(u16 sr) { (void)sr; }

static u16 joy0, joy1, pra = 0xFF, pot = 0xFFFF, potgo;
volatile u16 *fake_reg(u32 a)
{
    return a == 0xDFF00A ? &joy0 : a == 0xDFF00C ? &joy1 : a == 0xBFE001 ? &pra : a == 0xDFF016 ? &pot : &potgo;
}

static u32 samples, plain;
static u16 last_v;
static u32 last_c;
void rnd_isr(u16 v, u32 credit8)
{
    samples++;
    if (credit8 < 0x80) plain += credit8;
    last_v = v;
    last_c = credit8;
}

static int fails;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}
static void tick(void) { ticks++; input_tick(); }

int main(void)
{
    s32 o[4];
    joy0 = 0x1234;
    input_init();
    tick();
    samples = 0;                                /* (the first tick's word, the place the counters start at) */
    for (int i = 0; i < 1000; i++) tick();
    check(samples == 0, "input: counters that stand give the pool no sample");
    joy0 = 0x1236;
    tick();
    check(samples == 1 && last_v == 0x1236 && last_c == RND_MOUSE(ticks) && last_c >= 0x80,
          "input: a tick that moved is one sample, marked as the mouse's with its tick");
    samples = 0;
    for (int i = 0; i < 50; i++) { joy0++; input_poll(); joy0++; input_poll(); }
    check(samples == 0, "input: the vertical blank's polls give none (one a tick at most)");
    tick();
    check(samples == 1, "input: ... the next tick gives one for all of it");
    input_read(o);
    check(o[0] == 102, "input: the movement itself is all there for the program");
    samples = 0;
    for (int i = 0; i < 20000; i++) {
        u8 r[3] = { (u8)(i * 37), (u8)(i * 91), 0 };
        input_inject(r, 3);
        tick();
    }
    input_read(o);
    check(samples == 0 && (o[0] || o[1]), "input: a pointer moved by a program (CON_INPUT) gives no sample at all");
    samples = 0;
    joy0 ^= 0x0003;                             /* a joystick pushed and held */
    for (int i = 0; i < 1000; i++) tick();
    check(samples == 1, "input: a joystick held in port 1 is one sample, the push");
    joy1 = 0x0303;
    for (int i = 0; i < 1000; i++) { joy1 ^= 0x0101; tick(); }
    check(samples == 1, "input: port 2 gives none");
    check(plain == 0, "input: no sample of the mouse carries credit of its own");
    printf(fails ? "input-host-test: %d FAILED\n" : "input-host-test: all ok\n", fails);
    return fails != 0;
}
