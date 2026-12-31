/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test of what the mouse hands the entropy pool (kernel/input.c, DESIGN D126, docs/d126-entropy.md 3): one sample
 * for each tick in which port 1's counters changed, marked as the mouse's (random.c judges it; its value alone earns
 * nothing), none from gcon's vertical blank, none for a pointer a program moves (CON_INPUT), none for a joystick held.
 * And the scroll wheel (D135): a model of a wheel mouse (its code on the movement lines and the right button's line low
 * while the middle button's pin is pulled) and of an ordinary one. Run by tools/random-host-test.sh. */
#include <stdio.h>
#define INPUT_HOST_TEST 1
#include "../kernel/input.c"

volatile u32 ticks;
volatile int kwork_pending;
u16 irq_save(void) { return 0; }
void irq_restore(u16 sr) { (void)sr; }

static u16 joy0, joy1, pra = 0xFF, pot = 0xFFFF, potgo, tblo, tbhi, icr, crb, vhpos;
volatile u16 *fake_reg(u32 a)
{
    if (a == 0xBFE601) return &tblo;
    if (a == 0xBFE701) return &tbhi;
    if (a == 0xBFED01) return &icr;
    if (a == 0xBFEF01) return &crb;
    if (a == 0xDFF006) return &vhpos;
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
/* a frame: gcon's vertical blank (poll, take, ask), the answer 2 ms later (code: the lines Y1 Y0 X1 X0, -1 an ordinary
 * mouse, which says nothing), a tick in the same interrupt as the timer's and one later; moved: counts meanwhile */
static s32 fx, fy;
static u32 fb;
static int asked;
static void frame(int code, int moved)
{
    s32 x, y;
    u16 was = joy0, p = pot;
    input_poll();
    input_take(&x, &y, &fb);
    fx += x; fy += y;
    input_wheel_ask(0);
    asked = potgo == 0xFE00;
    if (asked && code >= 0) {
        joy0 = (u16)((joy0 & ~0x0303) | (code >> 2) << 8 | (code & 3));
        pot &= (u16)~0x0400;
        tick();                         /* a tick that comes meanwhile */
    }
    if (asked) input_wheel_isr();
    pot = p;
    tick();                             /* (the lines may still be the code's) */
    joy0 = (u16)((was & 0xFF00) | ((was + moved) & 0xFF));
    vhpos += 8 << 8;                    /* half a millisecond on: the movement's again */
    tick();
    vhpos += 150 << 8;
}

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
    input_poll(); input_read(o);
    frame(-1, 5);
    frame(-1, 5);
    check(asked && potgo == 0xFF00 && !input_wheel() && fx == 5, "input: an ordinary mouse is asked, says nothing and loses no movement");
    check(tblo == (1500 & 0xFF) && tbhi == 1500 >> 8, "input: the answer's time in the timer");
    input_read(o); fx = fy = 0; kwork_pending = 0;
    samples = 0;
    for (int i = 0; i < 100; i++) {     /* a hand's movement at 100 Hz, asked at 50: every tick away from an answer sees it */
        input_poll(); input_wheel_ask(0); input_wheel_isr();
        for (int k = 0; k < 2; k++) vhpos += 100 << 8, joy0 = (u16)((joy0 & 0xFF00) | ((joy0 + 1 + k) & 0xFF)), tick();
    }
    check(samples == 200, "input: asking for the wheel costs the pool no sample of a tick away from the answer");
    input_read(o); fx = fy = 0;
    frame(0xF, 3);                      /* 1111: X1 and Y1 folded into X0 and Y0 give 1010, a step up */
    check(input_wheel() == 1 && kwork_pending, "input: the wheel's step up");
    frame(0xD, 3);                      /* 1101 -> 1001 */
    check(input_wheel() == -1, "input: the wheel's step down");
    for (int i = 0; i < 16; i++) {
        int c = i ^ (i & 0xA) >> 1;
        frame(i, 0);
        if (input_wheel() != (c == 0xA) - (c == 0x9)) { check(0, "input: every other code is no step"); break; }
    }
    frame(-1, 0);
    check(fx == 6 && fy == 0 && fb == 0, "input: the codes are no movement and no right click; the movement between is all there");
    pot &= (u16)~0x0400;
    frame(-1, 0);
    check(!asked && !input_wheel(), "input: not asked while the right button is held (an ordinary mouse's would pass for an answer)");
    pot = 0xFFFF;
    pot &= (u16)~0x4000; pra = 0x7F; joy1 = 0;
    vhpos += 100 << 8;
    input_poll();
    check(input_joy() == 48, "input: the joystick's two buttons (D139)");
    pot = 0xFFFF; pra = 0xFF;
    input_joyset(5);
    input_poll();
    check(input_joy() == 5, "input: a pretend joystick's bits (CONI_JOY)");
    input_joyset(0);
    pot = 0xFFFF; pra = 0xBF;
    frame(-1, 0);
    check(!asked, "input: nor while the left one is");
    pra = 0xFF;
    input_wheel_ask(1);
    check(potgo == 0xFF00, "input: nor while the timer is a guest's");
    input_wheel_ask(0);
    input_wheel_ask(0);                 /* (no interrupt came) */
    check(potgo == 0xFF00 && crb == 0, "input: a question without its interrupt ends at the next frame");
    input_poll();
    input_wheel_ask(0);
    input_wheel_ask(1);
    check(potgo == 0xFF00 && crb == 0 && input_wheel_isr() == 0, "input: a question ends when a guest gets the CPU");
    frame(-1, 0);
    input_wheel_ask(0);
    check(potgo == 0xFE00 && input_wheel_isr() == 1 && input_wheel_isr() == 0, "input: ... and it asks again after that");
    check(plain == 0, "input: no sample of the mouse carries credit of its own");
    printf(fails ? "input-host-test: %d FAILED\n" : "input-host-test: all ok\n", fails);
    return fails != 0;
}
