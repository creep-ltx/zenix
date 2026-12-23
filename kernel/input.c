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

#define JOY0DAT REG16(0xDFF00A)
#define JOY1DAT REG16(0xDFF00C)
#define POTGOR  REG16(0xDFF016)
#define POTGO   REG16(0xDFF034)
#define CIAA_PRA REG8(0xBFE001)

static u16 last0, last1;
static s32 dx, dy;                       /* mouse in port 1 (JOY0DAT) accumulated since the last read */
static u32 buttons, joy;
static u32 ibtn;                         /* CON_INPUT's buttons (D38's tests): held until the next record */
static int inited;

void input_init(void)
{
    POTGO = 0xFF00;                      /* pot pins as inputs, data high: the pot buttons read as inputs */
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
    joy = j;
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
 * 2 left, 3 right, 4 fire) */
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
