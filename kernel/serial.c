/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
#ifdef SERIAL_HOST_TEST
#include "../tools/serial-fake.h"               /* Paula's serial registers as a model (tools/serial-test.sh) */
#else
#include "hw.h"
#endif
#include "random.h"
#include "diag.h"

/* TX: ring buffer with opportunistic draining - console output never
 * waits for the wire. Every drain pops only what Paula's transmit
 * buffer can take RIGHT NOW (no busy-wait). The ring is emptied by
 * Paula's transmit interrupt (TBE, level 1: serial_tx_isr, one byte
 * time after each byte sent), and by each putc and a hot idle loop
 * (kmain spins on the backlog instead of STOPping) as before.
 * Until the audit of 2026-12-24 (DRV-03) the interrupt was not used -
 * FS-UAE's direct serial mode never delivers it (verified empirically:
 * the request pends, level 1 never fires) - and nothing else drained
 * the ring while a program kept the CPU: the comment here said the
 * tick did, it never did. A CPU-bound program then all but stopped
 * SLIP's sending and the serial console. In FS-UAE the idle loop and
 * the putc drain still do all the work; on a real Amiga the interrupt
 * does.
 *
 * Interrupts are masked only for O(1) work per call, never across a
 * character time, so Paula's 1-byte RX buffer cannot overrun because
 * of TX. (The old busy-wait mirror did mask across whole characters;
 * RX overrun garbage ate keystrokes and once decoded to a stray ^C
 * that SIGINT'd the shell.) */

static u8 txring[4096];
static volatile u16 txhead, txtail;

KINIT void serial_init(void)
{
    SERPER = 30;                /* 115200 baud, PAL, 8N1 */
}

/* At most two bytes a call: Paula holds no more (SERDAT and the shift register), so on a real Amiga TBE is clear after
 * the second. FS-UAE sets TBE again at once at 115,200 baud, and an unbounded loop sent a whole ring with the
 * interrupts masked, 0.4-1.4 ms where a received byte lasts 87 microseconds: SLIP lost bytes (fix-idle-slip) */
static void tx_drain_locked(void)       /* call with ints masked */
{
    for (int k = 0; k < 2 && txtail != txhead && (SERDATR & 0x2000); k++) {    /* TBE */
        SERDAT = 0x100 | txring[txtail];        /* stop bit + data */
        txtail = (u16)((txtail + 1) & 4095);
    }
}

int serial_tx_pending(void)
{
    return txtail != txhead;
}

static void tx_roomy(void);

/* Paula's transmit buffer is empty (level 1, main.c irq1_c): the next bytes, and POLLOUT's wake when there is room
 * again. With the ring empty the request stays cleared: no interrupt until a byte has been sent again. */
void serial_tx_isr(void)
{
    INTREQ = INTF_TBE;
    u16 s = irq_save();
    tx_drain_locked();
    tx_roomy();
    irq_restore(s);
}

/* /dev/ttyS0's POLLOUT (DESIGN D19 5.3): writable when this much of the send ring is free. A poll that found less
 * leaves serdev_full; the drain that makes the room asks serial_work (kwork) to wake the waiters */
#define SERDEV_ROOM 1024u
static volatile u8 serdev_full, serdev_roomy;
static u32 tx_room(void) { return (u32)((txtail - txhead - 1) & 4095); }

static void tx_roomy(void)              /* (interrupts masked) */
{
    if (serdev_full && tx_room() >= SERDEV_ROOM) {
        serdev_full = 0;
        serdev_roomy = 1;
        kwork_pending = 1;
    }
}

void serial_tx_drain(void)
{
    u16 s = irq_save();
    tx_drain_locked();
    tx_roomy();
    irq_restore(s);
}

/* The kernel's own output (kprintf): always complete - when the ring is full it waits for the port. */
static void serial_putc_wait(char c)
{
    if (c == '\n')
        serial_putc_wait('\r');
    for (;;) {
        u16 s = irq_save();
        u16 nh = (u16)((txhead + 1) & 4095);
        if (nh != txtail) {
            txring[txhead] = (u8)c;
            txhead = nh;
            tx_drain_locked();
            irq_restore(s);
            return;
        }
        tx_drain_locked();      /* ring full: wait with ints ON between */
        irq_restore(s);
    }
}

/* The console's copy (tty.c): every byte drawn on the screen is also sent here. Paula sends about 11.5 KB/s at
 * 115200 baud, far slower than the screen, so a copy that always waited capped the screen at that speed even with no
 * cable. So: while nothing has been RECEIVED (since boot, or for RX_QUIET: 10 s), a byte that does not fit the 4 KB
 * ring is dropped and counted (the kernel log says so, see serial_work); while something has been received lately,
 * someone is listening and the copy waits, so a terminal and the tests see all of it. A cable that stopped talking
 * (a terminal closed, the cable left in) holds the screen to the serial speed for at most those 10 s. */
#define RX_QUIET 1000                   /* ticks (100 a second) without a received byte: nobody listens any more */
static int rx_heard;                    /* a byte has been received, the last one at rx_last */
static volatile u32 rx_last;
static volatile u8 rx_quiet_say;        /* rx_heard went back to 0: serial_work says so */
static volatile u32 tx_dropped;         /* console bytes dropped while nobody listened */
static u32 tx_dropped_told;

static void put_or_drop(u8 c)
{
    u16 s = irq_save();
    u16 nh = (u16)((txhead + 1) & 4095);
    if (nh != txtail) {
        txring[txhead] = c;
        txhead = nh;
    } else if (++tx_dropped >= 2 * tx_dropped_told) {
        kwork_pending = 1;              /* serial_work logs the first drop and each doubling */
    }
    tx_drain_locked();
    irq_restore(s);
}

static int serdev;                      /* /dev/ttyS0 is open: the port belongs to that program (D12) */
static u8 con_midline;                  /* the console copy stopped mid-line: the quiet notice waits */

void serial_putc(char c)
{
    if (serdev)
        return;                         /* the console copy is off while a program owns the port */
    con_midline = c != '\n';
    if (!con_midline && rx_quiet_say)
        kwork_pending = 1;              /* the line is done: serial_work can say it now */
    if (rx_heard) {
        if ((u32)(ticks - rx_last) < RX_QUIET) {
            serial_putc_wait(c);
            return;
        }
        rx_heard = 0;                   /* quiet for 10 s: dropping again (serial_work says so) */
        rx_quiet_say = 1;
        kwork_pending = 1;
    }
    if (c == '\n')
        put_or_drop('\r');
    put_or_drop((u8)c);
}

KCOLD void serial_flush(void)
{
    while (serial_tx_pending())
        serial_tx_drain();
}

/* Receive: the RBF interrupt (level 5) drains Paula's 1-byte buffer (HRM: read SERDATR, then reset INTF_RBF to
 * avoid overrun) into a ring, and that is all it does (audit B4). serial_work, in process context, hands the bytes
 * to the tty and runs the test hook. One producer, one consumer: the interrupt writes the slot and then moves head,
 * serial_work reads the slot and then moves tail, so no lock is needed. The console's ring is 1 KB, about 90 ms of
 * input at 115200 baud; serial_work runs at least every tick while a program computes, and at once when the machine is
 * idle or a system call ends. While a program owns the port (/dev/ttyS0: SLIP, cu) the ring is bigger, allocated at
 * the open and freed at the close (nothing for a machine that never opens the port), so that it holds everything TCP
 * can have on its way to the machine while netd does not run - the receive window, twice for SLIP's escapes, plus
 * the headers - and drawing a long screen never loses a byte of a call (DESIGN D20 section 6, step 3): 4 KB for
 * netd's small profile (the stock A1200: a window of 2 x 966 bytes), 32 KB where netd takes its large one (2 MB of
 * free fast RAM, net/netd/main.c LARGE_FAST: a 16 KB window), memory to spare there.
 * A full ring drops the byte and counts it (serial_work reports it on the kernel log). */
#define RXQ 1024
#define RXQ_DEV 4096
#define RXQ_DEV_LARGE 32768u
#define RXQ_LARGE_FAST (2u << 20)               /* netd's LARGE_FAST (D19 7.3): the same free fast RAM */
static volatile u8 rxq_con[RXQ];
static volatile u8 *volatile rxq = rxq_con;    /* the ring in use, and its size - 1 (a power of two) */
static volatile u16 rxq_mask = RXQ - 1;
static u8 *rxq_dev;                             /* /dev/ttyS0's ring, while open (0: none, or no memory) */
static volatile u16 rxq_head, rxq_tail;
static volatile u32 rxq_lost;
static u32 rxq_lost_told;
static volatile u32 rx_overrun;                 /* bytes Paula lost: SERDATR's OVRUN (the interrupt came too late) */
static u32 rx_overrun_told;

static u8 serdev_slip;                   /* /dev/ttyS0 is netd's (SLIP): its frame ends earn credit */
static u8 rx_prev;
static u32 rx_cr_tick;

void serial_rx_isr(void)
{
    while (INTREQR & INTF_RBF) {
        u16 d = SERDATR;
        u8 c = (u8)d;
        INTREQ = INTF_RBF;
        if (d & 0x8000)
            rx_overrun++;               /* OVRUN: a byte came before the one before it was taken (HRM, SERDATR) */
        u16 h = rxq_head, nh = (u16)((h + 1) & rxq_mask);
        if (nh == rxq_tail) {
            rxq_lost++;
            continue;
        }
        rxq[h] = c;
        rxq_head = nh;
        /* SLIP (netd's port): its reader is woken for whole frames - at a frame's END, or when the ring is half full -
         * not for every byte: netd's turn costs far more than a byte time, and woken per byte it took a 68020's time
         * in pieces of a few bytes (fix-idle-slip). Every other reader (cu, rz, the console) gets each byte at once */
        if (!serdev_slip || c == 0xC0 || ((nh - rxq_tail) & rxq_mask) > (u16)(rxq_mask >> 1))
            kwork_pending = 1;
        /* a SLIP frame's end: the far machine's clock (D19 9.3). Credited only while netd owns the port (a board
         * or a Zmodem file may send runs of 0xC0 to cu or telnet's rz), only after a byte of data (not the second END
         * of END END), at most once a tick: back-to-back bytes arrive at the sender's fixed byte rate, so their beam
         * positions follow from each other (audit 2026-10-28 S8: 512 0xC0 bytes seeded the pool in 44 ms). Every
         * other 0xC0 is mixed for nothing. */
        if (c == 0xC0) {
            int cr = serdev_slip && rx_prev != 0xC0 && ticks != rx_cr_tick;
            if (cr)
                rx_cr_tick = ticks;
            rnd_event(cr ? RND_CR_SLIP : 0);
        }
        rx_prev = c;
    }
}

/* the bytes lost since the last report, on the kernel log: the ring full, or Paula's one-byte buffer overrun */
static void serial_losses(void)
{
    u32 lost = rxq_lost, ov = rx_overrun;
    if (lost != rxq_lost_told || ov != rx_overrun_told)
        kprintf("serial: %u bytes lost (input ring full), %u (overrun)\n",
                lost - rxq_lost_told, ov - rx_overrun_told);
    rxq_lost_told = lost;
    rx_overrun_told = ov;
}

static u8 rx_deaf;                      /* D131: what arrives is not typed on the console (nor the test hook's) */

/* SYS_ttymirror 2 and 3. Off also drops what the consoles' queues hold: with init's setting, what was sent to the port
 * while the machine started never reaches the first login (or the shell /etc/autologin starts) */
KCOLD void serial_input(int on)
{
    rx_deaf = !on;
    if (!on)
        tty_forget();
}

/* Process context (kwork): the queued bytes, to the tty of the console on the screen; 0x1d starts a test/remote-control
 * command: 1-9 show console 1-9 and 0 console 10 (as Amiga+F1..F10), u/d and U/D scroll back a line or a page, p prints
 * the process table (proc_dump, D111). */
void serial_work(void)
{
    static u8 hot;
    int rxq_took = 0;
    if (serdev) {                       /* the bytes wait in the ring for serdev_read; wake its reader (and a writer
                                         * waiting for room, D19 5.3) */
        if (rxq_tail != rxq_head || serdev_roomy) {
            serdev_roomy = 0;
            ev_wake(&serdev_wait);
        }
        serial_losses();
        hot = 0;
        return;
    }
    while (rxq_tail != rxq_head) {
        rxq_took = 1;
        u16 t = rxq_tail;
        u8 c = rxq[t];
        rxq_tail = (u16)((t + 1) & rxq_mask);
        if (rx_deaf)
            continue;
        if (hot) {
            hot = 0;
            if (c >= '0' && c <= '9')
                con_switch(c == '0' ? 10 : c - '0');
            else if (c == 'u' || c == 'd')          /* scrollback one line */
                term_scroll_view(c == 'u' ? 1 : -1);
            else if (c == 'U' || c == 'D')          /* a page */
                term_scroll_view(c == 'U' ? term_page() : -term_page());
            else if (c == 'p')                      /* D111: the process table (a machine that stands still) */
                proc_dump(0);
            continue;
        }
        if (c == 0x1d) {
            hot = 1;
            continue;
        }
        tty_input(c);
    }
    if (rxq_took) {
        rx_last = ticks;
        if (!rx_heard) {
            rx_heard = 1;
            if (tx_dropped)
                kprintf("serial: input seen: the console copy now waits for the port (%u dropped)\n",
                        tx_dropped);
            tx_dropped_told = tx_dropped;
        }
    }
    if (rx_quiet_say && !con_midline) { /* not in the middle of a program's line */
        rx_quiet_say = 0;
        kprintf("serial: nothing received for 10 s: the console copy no longer waits\n");
    }
    u32 dr = tx_dropped;
    if (!rx_heard && dr && (tx_dropped_told == 0 || dr >= 2 * tx_dropped_told)) {   /* the first, then each doubling */
        if (!tx_dropped_told)
            kprintf("serial: nothing received on the serial port lately: overflow is dropped\n");
        kprintf("serial: %u console bytes not sent so far\n", dr);
        tx_dropped_told = dr;
    }
    serial_losses();
}

/* /dev/ttyS0 (DESIGN D12) */
KCOLD long serdev_open(void)
{
    if (serdev)
        return -EBUSY;
    u32 chip, fast, size = RXQ_DEV;
    mem_stats(&chip, &fast);
    if (fast >= RXQ_LARGE_FAST)
        size = RXQ_DEV_LARGE;
    u8 *ring = kmalloc(size);           /* said while the log still reaches the wire */
    if (!ring)
        kprintf("serial: no memory for /dev/ttyS0's %u-byte receive ring: the console's %u bytes are used\n", size, RXQ);
    serdev = 1;
    serdev_slip = svc_pid("net") == current->pid;
    u16 s = irq_save();
    if (ring) {
        rxq = ring;
        rxq_mask = (u16)(size - 1);
    }
    rxq_tail = rxq_head = 0;            /* what arrived before is the console's, not the program's */
    irq_restore(s);
    rxq_dev = ring;
    return 0;
}

/* a panic (main.c panic_begin): the port is the kernel's again at once; no memory is touched */
void serdev_drop(void)
{
    serdev = 0;
}

void serdev_close(void)
{
    u16 s = irq_save();
    rxq = rxq_con;                      /* the console's ring again; what was left is the program's: dropped */
    rxq_mask = RXQ - 1;
    rxq_tail = rxq_head = 0;
    irq_restore(s);
    if (rxq_dev)
        kfree(rxq_dev);
    rxq_dev = 0;
    serdev = 0;
    serdev_slip = 0;
}

slotmask serdev_wait;                      /* D16: the slots waiting for received bytes (event.c) */

/* poll (D16): POLLIN when bytes wait; POLLOUT when the send ring has SERDEV_ROOM free (DESIGN D19 5.3: a truthful
 * POLLOUT for this device, so netd's writes never wait; before D19 it was always writable) */
u16 serdev_poll(void)
{
    ev_arm(&serdev_wait);
    u16 b = rxq_tail != rxq_head ? POLLIN : 0;
    u16 s = irq_save();
    if (tx_room() >= SERDEV_ROOM)
        b |= POLLOUT;
    else
        serdev_full = 1;
    irq_restore(s);
    return b;
}

u32 serdev_take(u8 *buf, u32 n)
{
    u32 got = 0;
    while (got < n && rxq_tail != rxq_head) {
        u16 t = rxq_tail;
        buf[got++] = rxq[t];
        rxq_tail = (u16)((t + 1) & rxq_mask);
    }
    return got;
}

/* a program's write (D12): every byte, as it is. With the ring full it waits a tick at a time (the tick drains the
 * ring), never spinning with the machine stopped (audit A5); a kill ends the wait, and so do 2 s in which the port
 * took nothing (Paula wedged: logged): what was written so far, or -EINTR / -EIO if nothing */
#define SERDEV_STALL 200u
__attribute__((optimize("Os"))) long serdev_write(const u8 *buf, u32 n, int nonblock)
{
    u32 i = 0, since = ticks;
    while (i < n) {
        u32 i0 = i;
        /* the copy runs with the interrupts open: while a program owns the port it is the ring's one producer (the
         * console's and the log's copies stay off, the kernel is never preempted) and the consumer only moves the
         * tail, so the bytes go in first and the head after. Masked, a 1 KB frame's copy kept a received byte
         * waiting far longer than its 87 microseconds (fix-idle-slip); only the send to Paula is masked */
        u16 h = txhead, room = (u16)((txtail - h - 1) & 4095);
        while (i < n && room) {
            txring[h] = buf[i++];
            h = (u16)((h + 1) & 4095);
            room--;
        }
        __asm__ volatile("" ::: "memory");     /* the bytes before the head */
        txhead = h;
        u16 s = irq_save();
        tx_drain_locked();
        irq_restore(s);
        if (i == n)
            break;
        if (nonblock)                           /* O_NONBLOCK (netd, D19 5.3): what fitted, never a wait */
            return i ? (long)i : -EAGAIN;
        if (i != i0)
            since = ticks;                      /* progress: the 2 s count again */
        if (current->killed || SIG_DUE(current)) {     /* a kill, or a handler (D16): what was written so far */
            if (!i && !current->killed)
                current->sig_intr = 1;
            return i ? (long)i : -EINTR;
        }
        if ((s32)(ticks - since) >= (s32)SERDEV_STALL) {
            kprintf("serial: /dev/ttyS0: the port took nothing for 2 s: write failed\n");
            return i ? (long)i : -EIO;
        }
        sleep_until(ticks + 1);
        schedule();
    }
    return (long)i;
}

/* The kernel log: everything kprintf prints is also kept in a ring, for the `dmesg` command and so that the boot
 * messages can be shown on the screen later (the display comes up after the first messages). While "mirror" is
 * on, kprintf output also goes to the visible workspace; kmain switches it off when the boot is finished.
 *
 * Previous-boot log (audit A12): the ring lives at the top of chip RAM (KLOG_AREA_SIZE below the highest chip
 * address in bootinfo), which a warm reset (Ctrl-Amiga-Amiga) is expected to leave alone: exec keeps its own data low
 * in chip RAM and its free-memory header at the *start* of a free block, and the bootblock AllocAbs()es this area
 * before it asks for any buffer. The kernel keeps it out of its pools (mem_init). The area holds two slots, each a
 * 256-byte header and an 8 KB ring; a boot writes the slot the previous boot did not use, so the previous log stays
 * where it is (no copy in the kernel's memory) for klog_show_prev() and `dmesg -p` (SYS_klog with KLOG_PREV set in
 * the offset). The header - magic, ring size, boot number, characters logged, a sum over the ring, the reason the
 * boot ended, a sum over the header - tells a real log from a half-cleared area. Both sums are updated per
 * character (O(1), interrupts masked), so a slot is consistent between any two characters. If the area overlaps the
 * kernel or the RAM disk (a machine with little chip RAM), a 1 KB ring in the BSS is used and the log does not
 * outlive a reset.
 * From here to the end (the log, the boot notes, kprintf) the file is -Os: the kernel's own messages, not the serial
 * device's paths above, which stay -O2 (audit block 2, the kernel's shrink). */
#pragma GCC optimize("Os")
#define KLOG_SIZE       8192
#define KLOG_HDR        256
#define KLOG_SMALL      1024
#define KLOG_MAGIC      0x5A4B4C47u     /* "ZKLG" */
#define KLOG_PREV_LINES 20

struct klog_hdr {                       /* KLOG_HDR bytes; the ring follows it */
    u32 magic;
    u32 size;                           /* ring size: KLOG_SIZE in chip RAM */
    u32 bootno;                         /* 1 on a cold start, +1 per boot that found the previous log */
    u32 total;                          /* characters ever logged in that boot: the ring holds the last `size` */
    u32 textsum;                        /* sum of the ring's bytes */
    u32 reason;                         /* KLOG_END_* */
    u32 hdrsum;                         /* ~(sum of the six words above) */
    u32 pad[(KLOG_HDR - 28) / 4];
};

static struct { struct klog_hdr h; char text[KLOG_SMALL]; } klog_small;     /* the fallback */
static struct klog_hdr *kl, *kprev;     /* kl is 0 until klog_init: nothing is logged before it */
static int klog_mirror;
static int prev_state;                  /* 0 none, 1 valid (kprev), 2 found but damaged, 3 area not usable */
static int prev_damaged;                /* a slot had the magic but failed its header checks */
static int prev_text;                   /* kprev's ring passes its sum: only then is its text shown */
static u32 klog_area_pa;
/* D60 6.3: the rings' sizes and counts as the kernel keeps them, in its own memory: the headers lie in chip RAM, which
 * a DMA engine in a process's hands (the display server's blitter) can write, so they are written for the next boot
 * and never read back to index a ring (a size written there would have made kputc write anywhere) */
static u32 kl_size, kl_total, kp_total;

#define KTEXT(h) ((char *)(h) + KLOG_HDR)

static u32 hdr_sum(const struct klog_hdr *a)
{
    return ~(a->magic + a->size + a->bootno + a->total + a->textsum + a->reason);
}

/* A slot counts by its header alone (magic, size, header sum): the slot choice, the boot number and the reason come
 * from it. The text sum decides only whether the text is shown: an old boot menu wrote 8 bytes into slot 0's text (an
 * AllocAbs() remainder's header), and a slot rejected for that made the kernel show an older boot as the previous one */
KINIT static int slot_valid(const struct klog_hdr *a)
{
    if (a->magic != KLOG_MAGIC)
        return 0;
    if (a->size == KLOG_SIZE && a->hdrsum == hdr_sum(a))
        return 1;
    prev_damaged = 1;
    return 0;
}

KINIT static int text_valid(const struct klog_hdr *a)
{
    u32 sum = 0;
    const char *t = KTEXT(a);
    for (u32 i = 0; i < KLOG_SIZE; i++)
        sum += (u8)t[i];
    return sum == a->textsum;
}

u32 klog_area_base(void) { return klog_area_pa; }

/* very first thing in kmain, before anything prints: find the previous boot's log, start this one in the other slot */
KINIT void klog_init(const struct bootinfo *bi)
{
    u32 top = 0;
    for (int i = 0; i < bi->nregions && i < 8; i++)
        if ((bi->r[i].attrs & MEMF_CHIP) && bi->r[i].upper > top)
            top = bi->r[i].upper;
    top &= ~0xFFFu;
    u32 lo = top - KLOG_AREA_SIZE, hi = top;
    u32 kpa = bi->kernel_pa, kmem = *(u32 *)(bi->kernel_pa + 12);
    int ok = top >= 0x80000 &&
             (kpa + kmem <= lo || kpa >= hi) &&
             (!bi->ram_size || bi->ram_pa + bi->ram_size <= lo || bi->ram_pa >= hi);
    if (!ok) {
        prev_state = 3;
        kl = &klog_small.h;
        memset(kl, 0, sizeof klog_small);
        kl->size = kl_size = KLOG_SMALL;
    } else {
        struct klog_hdr *s0 = (struct klog_hdr *)lo, *s1 = (struct klog_hdr *)(lo + KLOG_HDR + KLOG_SIZE);
        int v0 = slot_valid(s0), v1 = slot_valid(s1);
        klog_area_pa = lo;
        if (v0 && (!v1 || s0->bootno > s1->bootno))
            kprev = s0;
        else if (v1)
            kprev = s1;
        prev_state = kprev ? 1 : prev_damaged ? 2 : 0;
        prev_text = kprev && text_valid(kprev);
        kp_total = kprev ? kprev->total : 0;    /* (slot_valid: its size is KLOG_SIZE) */
        kl = kprev == s0 ? s1 : s0;
        memset(kl, 0, KLOG_HDR + KLOG_SIZE);
        memset((u8 *)lo + UPDNOTE_OFF, 0, 16);  /* the update note says what this boot did (zenixboot read it) */
        kl->size = kl_size = KLOG_SIZE;
    }
    kl->magic = KLOG_MAGIC;
    kl->bootno = kprev ? kprev->bootno + 1 : 1;
    kl->reason = KLOG_END_RUNNING;
    kl->hdrsum = hdr_sum(kl);
}

/* why this boot ends (KLOG_END_PANIC from panic and kernel exceptions), kept for the next boot */
long bootnote_set(u32 kind)
{
    if (!klog_area_pa)
        return -ENODEV;
    volatile u32 *n = (volatile u32 *)(klog_area_pa + BOOTNOTE_OFF);
    n[0] = BOOTNOTE_MAGIC;
    n[1] = kind;
    n[2] = ~(BOOTNOTE_MAGIC + kind);
    n[3] = 0;
    return 0;
}

/* the update note (D15): what zup did and whether this boot came up (login on console 1), for zenixboot. A
 * confirmation never erases a failed root half of the same version (audit3 B1): it becomes ROOTFAILED, so zenixboot
 * keeps the bundle and offers it again instead of retiring it */
long updnote_set(u32 kind, u32 version)
{
    if (!klog_area_pa)
        return -ENODEV;
    volatile u32 *n = (volatile u32 *)(klog_area_pa + UPDNOTE_OFF);
    if (kind == UPDNOTE_CONFIRMED && n[0] == UPDNOTE_MAGIC && n[3] == ~(n[0] + n[1] + n[2]) && n[2] == version &&
        (n[1] == UPDNOTE_FAILED || n[1] == UPDNOTE_ROOTFAILED))
        kind = UPDNOTE_ROOTFAILED;
    n[0] = UPDNOTE_MAGIC;
    n[1] = kind;
    n[2] = version;
    n[3] = ~(UPDNOTE_MAGIC + kind + version);
    return 0;
}

void klog_set_reason(u32 r)
{
    if (!kl)
        return;
    u16 s = irq_save();
    kl->reason = r;
    kl->hdrsum = hdr_sum(kl);
    irq_restore(s);
}

static void kputc(char c)
{
    if (kl) {
        u16 s = irq_save();
        char *t = KTEXT(kl);
        u32 i = kl_total % kl_size;
        kl->textsum += (u32)(u8)c - (u32)(u8)t[i];
        t[i] = c;
        kl->total = ++kl_total;
        kl->hdrsum = hdr_sum(kl);
        irq_restore(s);
    }
    if (!serdev)                        /* a program owns the port: the log stays in the ring (dmesg) */
        serial_putc_wait(c);
    if (klog_mirror) {
        if (c == '\n')
            term_log("\r", 1);
        term_log(&c, 1);
    }
}

static void kputs(const char *s)
{
    while (*s)
        kputc(*s++);
}

/* copy up to n characters of log h starting at position "off" (0 = the first ever); positions that have scrolled
 * out of the ring start at the oldest one still held. Returns the count; 0 = no more yet. */
static u32 ring_read(const struct klog_hdr *h, u32 total, u32 size, u32 off, char *buf, u32 n)
{
    u32 got = 0;
    const char *t = KTEXT(h);
    u32 oldest = total > size ? total - size : 0;
    if (off < oldest)
        off = oldest;
    while (got < n && off + got < total) {
        buf[got] = t[(off + got) % size];
        got++;
    }
    return got;
}

/* SYS_klog: this boot's log; with KLOG_PREV set in off, the previous boot's (nothing if there is none); with
 * KLOG_OLDEST the offset of the oldest character still held (0 until the ring has wrapped). An offset below that reads
 * from it, so a reader must know where it is: user/klogread.h */
u32 klog_read(u32 off, char *buf, u32 n)
{
    if (off & KLOG_OLDEST) {                /* where the log held starts (audit F10: a reader below it is moved there) */
        u32 t = off & KLOG_PREV ? (prev_text ? kp_total : 0) : kl ? kl_total : 0, z = off & KLOG_PREV ? KLOG_SIZE : kl_size;
        return t > z ? t - z : 0;
    }
    if (off & KLOG_PREV)
        return prev_text ? ring_read(kprev, kp_total, KLOG_SIZE, off & ~KLOG_PREV, buf, n) : 0;
    return kl ? ring_read(kl, kl_total, kl_size, off, buf, n) : 0;
}

/* the display is up: show what was logged so far, and keep showing new messages */
KINIT void klog_to_screen(void)
{
    char c;
    u32 total = kl_total;
    u32 oldest = total > kl_size ? total - kl_size : 0;
    for (u32 i = oldest; i < total; i++) {
        c = KTEXT(kl)[i % kl_size];
        if (c == '\n')
            term_log("\r", 1);
        term_log(&c, 1);
    }
    klog_mirror = 1;
}

void klog_mirror_off(void) { klog_mirror = 0; }
void klog_write(const char *s, u32 n) { while (n--) kputc(*s++); }
void klog_mirror_on(void) { klog_mirror = 1; }

/* Says what klog_init found, and shows the previous boot's last lines (on the screen too while the boot log is
 * mirrored there), framed and marked so they cannot be taken for this boot's messages. */
KINIT void klog_show_prev(void)
{
    if (prev_state == 3) {
        kprintf("klog: chip RAM top is in use (kernel or RAM disk): this log will not survive a reset\n");
        return;
    }
    kprintf("klog: boot %u, log kept at %p (top of chip RAM) for the next boot\n", kl->bootno, (u32)kl);
    if (prev_damaged)
        kprintf("klog: a previous boot's log was found but is damaged (checksum): not shown\n");
    if (!kprev) {
        if (!prev_damaged)
            kprintf("klog: no log from a previous boot (power-on, or the memory was cleared)\n");
        return;
    }
    const char *why = kprev->reason == KLOG_END_PANIC ? " with a kernel panic" :
                      kprev->reason == KLOG_END_REBOOT ? " with reboot" :
                      kprev->reason == KLOG_END_ZINE ? " while an Amiga program ran under ZINE (the disks were synced first)" :
                      kprev->reason == KLOG_END_ZINE_DAMAGED ? " after ZINE: the Amiga program wrote over Zenix's memory (the disks were synced first)" :
                      " without a panic message (it hung, or was reset or switched off)";
    if (!prev_text) {
        kprintf("klog: previous boot (%u) ended%s; its log text is damaged (checksum): not shown\n", kprev->bootno, why);
        return;
    }
    const char *t = KTEXT(kprev);
    u32 size = KLOG_SIZE, end = kp_total, first = end > size ? end - size : 0, i = end, lines = 0;
    if (i > first && t[(i - 1) % size] == '\n')
        i--;
    while (i > first) {
        if (t[(i - 1) % size] == '\n' && ++lines == KLOG_PREV_LINES)
            break;
        i--;
    }
    kprintf("=== previous boot (%u) ended here%s; its last lines (all of it: dmesg -p): ===\n", kprev->bootno, why);
    int bol = 1;
    for (; i < end; i++) {                  /* each line marked "> ", so it cannot pass for one of this boot's */
        char c = t[i % size];
        if (bol)
            kputs("> ");
        kputc(c >= 32 || c == '\n' || c == '\t' ? c : '?');
        bol = c == '\n';
    }
    if (!bol)
        kputc('\n');
    kprintf("=== end of the previous boot's log ===\n");
}

static void putnum(u32 v, u32 base, int sign)
{
    char buf[12];
    int i = 0;
    if (sign && (s32)v < 0) {
        kputc('-');
        v = (u32)-(s32)v;
    }
    do {
        u32 d = v % base;
        buf[i++] = d < 10 ? '0' + d : 'a' + d - 10;
        v /= base;
    } while (v);
    while (i--)
        kputc(buf[i]);
}

static void kvprintf(const char *fmt, va_list ap)
{
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            kputc(*fmt);
            continue;
        }
        switch (*++fmt) {
        case 'c': kputc((char)va_arg(ap, int)); break;
        case 's': kputs(va_arg(ap, const char *)); break;
        case 'p': kputs("0x"); /* fall through */
        case 'x': putnum(va_arg(ap, u32), 16, 0); break;
        case 'u': putnum(va_arg(ap, u32), 10, 0); break;
        case 'd': putnum(va_arg(ap, u32), 10, 1); break;
        case '%': kputc('%'); break;
        default:  kputc('?'); break;
        }
    }
}

void kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    kvprintf(fmt, ap);
    va_end(ap);
}

/* DESIGN D65: a card driver's line, to the log and the serial port only: never through the console it may be drawing */
void klog_quiet(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int m = klog_mirror;
    klog_mirror = 0;
    kvprintf(fmt, ap);
    klog_mirror = m;
    va_end(ap);
}
