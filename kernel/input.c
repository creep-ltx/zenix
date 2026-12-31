/* SPDX-License-Identifier: GPL-2.0-only */
/* Mouse and joystick ports: polled from the 100 Hz tick.
 *
 * A mouse or joystick in port 1 (the left one, "port 0") or port 2 ("port 1") is read through JOY0DAT /
 * JOY1DAT: two 8-bit counters (vertical in the high byte, horizontal in the low byte) that a mouse's quadrature
 * pulses count up and down; a joystick's direction switches show in the low bits of the same words. The
 * buttons: the left mouse button / the joystick fire button is a CIA-A port A input (bit 6 port 1, bit 7 port 2,
 * low = pressed); the other mouse buttons are POTGOR inputs. Mouse movement is accumulated (the counters are
 * 8 bits, so at 100 Hz a mouse can move up to 127 counts per tick without losing any) and handed over
 * with input_read(), which clears it.
 *
 * The scroll wheel (DESIGN D135): a wheel mouse of the Cocolino kind (the laser tank mouse, the EZ-Mouse, the PS/2
 * adapters after it) tells its wheel when it is asked: the middle button's pin pulled low, and about 2 ms later its
 * four movement lines carry a code while the right button's line is low. Asked once a frame while a console is in
 * graphics mode (gcon_vblank), its answer read by CIA-A's timer B's interrupt: nothing waits. An ordinary mouse does
 * not notice; its right button is up when asked, so its line stays high and there is no answer.
 */
#include "kernel.h"
#include "hw.h"
#include "random.h"

#ifdef INPUT_HOST_TEST                   /* tools/input-host-test.c: its own registers in the chips' place */
#undef REG16
#undef REG8
#define REG16(a) (*fake_reg(a))
#define REG8(a) (*fake_reg(a))
volatile u16 *fake_reg(u32 a);
#endif

#define BEAM_LINE ((u8)(REG16(0xDFF006) >> 8))  /* VHPOSR: the low 8 bits of the beam's line */
#define JOY0DAT REG16(0xDFF00A)
#define JOY1DAT REG16(0xDFF00C)
#define POTGOR  REG16(0xDFF016)
#define POTGO   REG16(0xDFF034)
#define CIAA_PRA REG8(0xBFE001)
#define CIAA_TBLO REG8(0xBFE601)
#define CIAA_TBHI REG8(0xBFE701)
#define CIAA_ICR REG8(0xBFED01)
#define CIAA_CRB REG8(0xBFEF01)

#define POT_IDLE 0xFF00                 /* pot pins as inputs, data high: the pot buttons read as inputs */
#define POT_ASK  0xFE00                 /* the same with port 1's middle button's pin low */
#define ASK_ECLK 1500                   /* the answer's time in E-clocks: 2.1 ms, PAL and NTSC (the AmigaOS drivers
                                         * wait 25 to 36 lines of the screen, 1.6 to 2.3 ms) */

static u16 last0, last1;
static s32 dx, dy;                       /* mouse in port 1 (JOY0DAT) accumulated since the last read */
static u32 buttons, joy;
static u8 ijoy;                          /* ... and its joystick (D139's tests), the same way */
static u32 ibtn;                         /* CON_INPUT's buttons (D38's tests): held until the next record */
static int inited;
enum { WH_IDLE, WH_ASKED, WH_AFTER };    /* the wheel: asked, the lines not the movement's; just let go of */
static volatile u8 wst;
static u8 wline;                        /* the beam's line (its low 8 bits) when the pin was let go of */
#define WH_LINES 8                      /* the lines are the movement's again half a millisecond later */
static signed char wheel;               /* steps since the last look, up positive */

void input_init(void)
{
    POTGO = POT_IDLE;
    last0 = JOY0DAT;
    last1 = JOY1DAT;
    inited = 1;
}

/* called from the 100 Hz tick (input_tick), and from gcon's vertical blank while a console is in graphics mode */
void input_poll(void)
{
    if (!inited)
        return;
    u16 sv = irq_save();                 /* the tick and gcon's vertical blank both read: one at a time */
    /* the wheel's code on the lines, or gone from them this moment: next time. Only then: with every look after a question left
     * out a hand was seen each other tick, half of its steps were none, and the entropy pool (D126) hardly believed it */
    if (wst == WH_ASKED || (wst == WH_AFTER && (u8)(BEAM_LINE - wline) < WH_LINES)) {
        irq_restore(sv);
        return;
    }
    wst = WH_IDLE;
    u16 j0 = JOY0DAT, j1 = JOY1DAT;
    dx += (signed char)((j0 & 0xFF) - (last0 & 0xFF));
    dy += (signed char)((j0 >> 8) - (last0 >> 8));
    last0 = j0;
    irq_restore(sv);
    last1 = j1;
    u8 pra = CIAA_PRA;
    u16 pot = POTGOR;
    u32 b = 0;
    if (!(pra & 0x40)) b |= 1;           /* left button, port 1 */
    if (!(pot & 0x0400)) b |= 2;         /* right button, port 1 */
    if (!(pot & 0x0100)) b |= 4;         /* middle button, port 1 */
    buttons = b | ibtn;
    u32 j = 0;                           /* joystick in port 2 */
    if ((j1 >> 9 ^ j1 >> 8) & 1) j |= 1;         /* up */
    if ((j1 >> 1 ^ j1) & 1) j |= 2;              /* down */
    if (j1 & 0x0200) j |= 4;                     /* left */
    if (j1 & 0x0002) j |= 8;                     /* right */
    if (!(pra & 0x80)) j |= 16;                  /* fire */
    if (!(pot & 0x4000)) j |= 32;                /* the second button (pin 9) */
    joy = j | ijoy;
}

/* the question ends: the pin high again, the timer free */
KCOLD static void wheel_end(void)
{
    POTGO = POT_IDLE;
    CIAA_CRB = 0;
    CIAA_ICR = 0x02;
    wline = BEAM_LINE;
    wst = WH_AFTER;
}

/* gcon's vertical blank, after its poll: asks. Not with a button of port 1 down (an ordinary mouse's right button
 * would pass for an answer; a joystick's fire), nor while timer B is a guest's or a guest runs (busy): GFA-BASIC's
 * MOUSEK reads the pin itself, and took the question for the middle button. The switch to a guest calls this with busy
 * set: a question on its way ends unanswered */
KCOLD void input_wheel_ask(int busy)
{
    u16 sv = irq_save();
    if (wst == WH_ASKED)                /* a whole frame and no interrupt */
        wheel_end();
    else if (!busy && (CIAA_PRA & 0x40) && (POTGOR & 0x0500) == 0x0500) {
        wst = WH_ASKED;
        POTGO = POT_ASK;
        CIAA_TBLO = (u8)ASK_ECLK;
        CIAA_TBHI = ASK_ECLK >> 8;
        CIAA_CRB = 0x19;                /* the E-clock, once, load, start */
        CIAA_ICR = 0x82;
    }
    irq_restore(sv);
}

/* timer B's interrupt -> 1: it was the wheel's. (Also a guest's before it takes the timer: read or not, it ends) */
KCOLD int input_wheel_isr(void)
{
    u16 sv = irq_save();
    int mine = wst == WH_ASKED;
    if (mine) {
        u16 j = JOY0DAT;
        if (!(POTGOR & 0x0400)) {
            u32 c = (j >> 6 & 0xC) | (j & 3);   /* the lines behind the counters' low bits: Y1 Y0 X1 X0 */
            c ^= (c & 0xA) >> 1;
            if (c == 0xA && wheel < 8) wheel++;
            if (c == 0x9 && wheel > -8) wheel--;
            if (wheel) kwork_pending = 1;
        }
        wheel_end();
    }
    irq_restore(sv);
    return mine;
}

/* the steps since the last look (kwork), up positive */
KCOLD int input_wheel(void)
{
    u16 sv = irq_save();
    int n = wheel;
    wheel = 0;
    irq_restore(sv);
    return n;
}

/* the 100 Hz tick: the poll, and port 1's counters as they stand to the entropy pool when they moved since the last
 * tick (D126: random.c judges the movement a second at a time). Only here, not in gcon's vertical blank: one sample a
 * tick at most. Movement a program puts in (input_inject) never touches the counters, so it is no sample at all */
void input_tick(void)
{
    static u16 seen;
    input_poll();
    u16 j0 = last0;
    if (j0 != seen) {
        seen = j0;
        rnd_isr(j0, RND_MOUSE(ticks));
    }
}

/* state for the SYS_input call: out[0] = mouse dx, out[1] = mouse dy (both since the last call, cleared),
 * out[2] = mouse buttons (bit 0 left, 1 right, 2 middle), out[3] = joystick in port 2 (bit 0 up, 1 down,
 * 2 left, 3 right, 4 fire, 5 the second button) */
void input_read(s32 *out)
{
    u16 sv = irq_save();                 /* gcon's vertical blank (level 3) takes them too */
    out[0] = dx; out[1] = dy; out[2] = (s32)buttons; out[3] = (s32)joy;
    dx = dy = 0;
    irq_restore(sv);
}

/* DESIGN D38 step 2 (gcon.c): while a console is in graphics mode the tick takes the mouse for the pointer (the
 * movement since, cleared, as SYS_input's; SYS_input then sees none) */
void input_take(s32 *mx, s32 *my, u32 *b)
{
    *mx = dx; *my = dy; *b = buttons;
    dx = dy = 0;
}

/* SYS_console CON_INPUT's mouse (DESIGN D38: the desktop's tests, root only): records of dx, dy, buttons, added as the
 * counters would move; the buttons stand until the next record (a record with 0 lets them go) */
u32 input_joy(void) { return joy; }     /* DESIGN D139 5: the joystick alone: the mouse's movement stays */
void input_joyset(u8 bits) { ijoy = bits & 63; }        /* CONI_JOY */

int input_inject(const u8 *r, int n)
{
    if (n % 3)
        return -EINVAL;
    for (int i = 0; i < n; i += 3) {
        u16 sv = irq_save();                 /* gcon's vertical blank (level 3) takes them too */
        dx += (signed char)r[i];
        dy += (signed char)r[i + 1];
        ibtn = r[i + 2] & 7;
        irq_restore(sv);
    }
    return n;
}
