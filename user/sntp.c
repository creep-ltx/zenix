/* SPDX-License-Identifier: GPL-2.0-only */
/* sntp [-r]: set the clock from the network (DESIGN D21 8.3; docs/man/sntp.txt). Root only. The servers are
 * /etc/sntp's (at most four "server HOST" lines), asked in order over UDP port 123, each given its share of 10
 * seconds in all; the first accepted answer sets the clock (SYS_settime). The packets, their checks, the time and
 * the guard are net/sntp/'s core: an answer is believed only when it carries our random transmit stamp back, and it
 * raises the floor (/var/lib/clock, crypto/zc/zc_clock.h's format: the time certificates are never judged below)
 * only when it agrees with the battery clock, or without one lies at most 400 days past the floor. -r resets the
 * floor to the build date. ifup starts it when the network comes up, init every `every` hours (D121: --auto, nothing
 * when /etc/sntp says `sync off`); with `write-battery-clock yes` a trusted answer is written into the battery clock
 * (hwclock -w). */
#include "socket.h"
#include "../net/sntp/sntp.h"
#include "../crypto/zc/zc_clock.h"
#include "builddate.h"
#include "clockfile.h"
#include "../kernel/rtcdigits.h"
#include "../display/zenith/zclock.h"

/* Was the battery clock read at boot (so the guard compares with it; SYS_ticks 2)? If not, an answer raises the floor
 * only when it is at most 400 days past it (sntp_judge). */
static int have_rtc(void)
{
    int b = sys_clockbits();
    return b > 0 && (b & CLOCK_RTC);
}

/* D121: the battery clock now, in UTC (its digits through SYS_rtc, turned from local time with /etc/clock's zone when it
 * keeps local time): the witness an answer must agree with, read afresh, so an earlier answer that set the clock (even a
 * false one) never stands in for it. -1: no battery clock (or a kernel before SYS_rtc) */
static int battery_now(u32 *t)
{
    struct urtc u;
    unsigned long v;
    static struct zc_cfg c;
    static int read;
    if (sys_rtc_read(&u) < 0 || rtcd_decode(u.n, u.h24, u.pm, &v) < 0)
        return -1;
    if (!read) {
        zc_cfg_default(&c);
        zc_cfg_file(&c, ZC_CLOCKFILE, 0);
        read = 1;
    }
    *t = c.rtcutc ? (u32)v : (u32)zc_toutc(&c.tz, (zc_t)v);
    return 0;
}

static void civil(u32 t, char *out, u32 cap)
{
    struct zdt z;
    zldate(t, &z);
    snprintf(out, cap, "%d-%02d-%02d %02d:%02d:%02d %s", z.year, z.mon, z.day, z.hour, z.min, z.sec, zlzone(t));
}

static void warn(void *u, int line, const char *what)
{
    (void)u;
    dprintf(2, "sntp: /etc/sntp line %d: %s (ignored)\n", line, what);
}

static u32 now_ms(void)
{
    return sys_ticks() * 10;
}

/* one server, until it answers or `until` (ms): 0 and *t, or -1 (said why) */
static int ask(const char *host, u32 until, uint32_t *t)
{
    struct sntp_answer a;
    unsigned char q[SNTP_LEN], p[512], nonce[8];
    int s, e, fd;
    u32 sent;
    const char *why;
    if ((s = zconnect_begin(host, 123, ZC_UDP, &why)) < 0) {     /* a datagram socket: connected at once */
        dprintf(2, "sntp: %s: %s\n", host, why);
        return -1;
    }
    /* the nonce need not be a key: /dev/urandom never waits (sntp runs early at boot, before the pool may be ready) */
    fd = sys_open("/dev/urandom", O_RDONLY);
    if (fd < 0 || sys_read(fd, nonce, 8) != 8) {
        dprintf(2, "sntp: no random numbers\n");
        if (fd >= 0)
            sys_close(fd);
        sys_close(s);
        return -1;
    }
    sys_close(fd);
    sntp_request(q, nonce);
    for (;;) {                          /* the network may still be coming up: try again until the share is used */
        sent = now_ms();
        if (send(s, q, sizeof q, 0) == (int)sizeof q)
            break;
        e = zerrno;
        if ((e != ENETUNREACH && e != ENETDOWN && e != EHOSTUNREACH) || (int)(until - sent) < 1000) {
            dprintf(2, "sntp: %s: %s\n", host, zstrerror(e) ? zstrerror(e) : "cannot send");
            sys_close(s);
            return -1;
        }
        sys_sleep(100);
    }
    for (;;) {
        struct pollfd pf;
        int left = (int)(until - now_ms()), k;
        pf.fd = s;
        pf.events = POLLIN;
        pf.revents = 0;
        if (left <= 0 || poll(&pf, 1, left) != 1) {
            dprintf(2, "sntp: %s: no answer\n", host);
            break;
        }
        k = recv(s, p, sizeof p, 0);
        if (k < 0) {
            dprintf(2, "sntp: %s: %s\n", host, zwhy("no answer"));
            break;
        }
        e = sntp_parse(&a, p, (size_t)k, nonce);
        if (e == SNTP_EORIGIN || e == SNTP_ESHORT)
            continue;                   /* not the answer to our request: wait on for it */
        if (e == SNTP_EKOD)
            dprintf(2, "sntp: %s: refused us (kiss of death %s)\n", host, a.kod);
        else if (e == SNTP_ESTRATUM || e == SNTP_ELEAP)
            dprintf(2, "sntp: %s: its clock is not synchronised\n", host);
        else if (e)
            dprintf(2, "sntp: %s: not a valid answer (%d)\n", host, e);
        else {
            *t = sntp_time(&a, now_ms() - sent);
            sys_close(s);
            return 0;
        }
        break;
    }
    sys_close(s);
    return -1;
}

/* D121: the battery clock written after a trusted answer (/etc/sntp's write-battery-clock yes): hwclock -w, which
 * knows what the battery clock keeps (local time or UTC) */
static void write_battery(void)
{
    char *av[] = { "/bin/hwclock", "-w", 0 };
    int pid = sys_spawn(av[0], av, 0);
    if (pid < 0 || sys_wait(pid) != 0)
        dprintf(2, "sntp: the battery clock not written (%s)\n", pid < 0 ? "no /bin/hwclock" : "hwclock -w failed");
}

/* --auto (ifup's at boot): ifup -a does not wait for the network, so first wait (up to SNTP_NETWAIT seconds) until an
 * interface that is up, not the loopback, has an address and carries the default route: before that a server's name
 * finds no name server (a DHCP lease brings it) and the asks fail at once. Without the wait the boot's sync failed on
 * the real A1200 (2026-12-21) and the next came only `every` hours later. 0 ready, -1 not within the time */
static int network_ready(void)
{
    static struct unetif rows[8];
    struct usockreq r;
    u32 t0 = now_ms(), until = t0 + SNTP_NETWAIT * 1000;
    for (;;) {
        int s = socket(AF_INET, SOCK_DGRAM, 0);
        if (s >= 0) {
            memset(&r, 0, sizeof r);
            r.buf = (u32)rows;
            r.len = sizeof rows;
            r.flags = sizeof rows[0];
            int n = sys_sock(SOCK_IFLIST | (u32)sizeof r << 16, s, &r);
            sys_close(s);
            for (int i = 0; i < n; i++)
                if ((rows[i].flags & (NETIF_UP | NETIF_LOOPBACK | NETIF_DEFAULT)) == (NETIF_UP | NETIF_DEFAULT) &&
                    rows[i].addr) {
                    if (now_ms() - t0 >= 100)   /* (the boot's: in the kernel log, how long the lease took) */
                        dprintf(1, "sntp: the network came up after %u.%u s\n", (unsigned)((now_ms() - t0) / 1000),
                                (unsigned)((now_ms() - t0) / 100 % 10));
                    return 0;
                }
        }
        if ((int)(until - now_ms()) <= 0)
            return -1;
        sys_sleep(50);
    }
}

static const char USAGE[] = "usage: sntp [-r | --auto]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    static char text[4096];
    char d1[40], d2[40];
    struct sntp_conf c;
    uint32_t file = 0, floor, t;
    int reset = 0, aut = 0, fd, n = 0, i, rtc = have_rtc();
    u32 start, deadline;
    if (argc == 2 && !strcmp(argv[1], "-r"))
        reset = 1;
    else if (argc == 2 && !strcmp(argv[1], "--auto"))
        aut = 1;                        /* D121: ifup's and init's: nothing when /etc/sntp says sync off */
    else if (argc != 1) { if (argv[1][0] == '-') zbadopt(argv[1], USAGE); zusage(USAGE); }
    if (sys_geteuid() != 0) {
        dprintf(2, "sntp: only root may set the clock\n");
        return 1;
    }
    if (reset) {
        int e = clockfile_write(ZENIX_BUILD_DATE);
        civil(ZENIX_BUILD_DATE, d1, sizeof d1);
        if (e < 0) {
            dprintf(2, "sntp: cannot write %s: %s\n", ZC_CLOCK_PATH, zstrerror(e) ? zstrerror(e) : "failed");
            return 1;
        }
        dprintf(1, "sntp: the floor reset to the build date, %s\n", d1);
        return 0;
    }
    if ((fd = sys_open("/etc/sntp", O_RDONLY)) < 0) {
        if (aut)
            return 0;
        dprintf(2, "sntp: no /etc/sntp (a line \"server pool.ntp.org\" names a server)\n");
        return 1;
    }
    while (n < (int)sizeof text && (i = sys_read(fd, text + n, sizeof text - (u32)n)) > 0)
        n += i;
    if (n == (int)sizeof text && sys_read(fd, d1, 1) > 0)
        dprintf(2, "sntp: /etc/sntp: only its first %u bytes read\n", (unsigned)sizeof text);
    sys_close(fd);
    if (sntp_conf_parse(&c, text, (size_t)n, warn, 0) >= 0 && aut && !c.sync)
        return 0;
    if (c.n == 0) {
        dprintf(2, "sntp: /etc/sntp names no server\n");
        return 1;
    }
    if (aut && network_ready() < 0) {
        dprintf(2, "sntp: no network within %d s (no interface with an address and the default route)\n", SNTP_NETWAIT);
        return 1;
    }
    floor = zc_clock_floor(ZENIX_BUILD_DATE, clockfile_read(&file) == 0, file);
    start = now_ms();
    deadline = start + SNTP_MAXWAIT * 1000;
    for (i = 0; i < c.n; i++) {
        u32 at = now_ms();
        int j;
        if ((int)(deadline - at) <= 0)
            break;
        if (ask(c.host[i], at + (deadline - at) / (u32)(c.n - i), &t))
            continue;
        u32 was = sys_time(), wit = was, bt;
        if (battery_now(&bt) == 0)      /* (D121: the battery clock itself, not a time set since) */
            rtc = 1, wit = bt;
        j = sntp_judge(t, floor, rtc, wit);
        civil(t, d1, sizeof d1);
        if (!j) {
            civil(floor, d2, sizeof d2);
            dprintf(2, "sntp: %s: its time %s is before the floor %s: refused\n", c.host[i], d1, d2);
            continue;
        }
        /* only an answer that passed the guard marks the clock trusted (CLOCK_NET): the rest clears the marks, so
         * neither wget's "not before" nor reboot's floor ever leans on an answer the guard did not accept */
        if ((j & SNTP_RAISE ? sys_settime_checked(t) : sys_settime(t)) < 0) {
            dprintf(2, "sntp: cannot set the clock: %s\n", zwhy("refused"));
            return 1;
        }
        dprintf(1, "sntp: the clock set from %s: %s (it was %ld s off)\n", c.host[i], d1, (long)t - (long)was);
        if (j & SNTP_RAISE) {
            int e = clockfile_write(t);     /* t is past the floor (sntp_judge): the file only rises */
            if (e < 0)
                dprintf(2, "sntp: cannot write %s: %s\n", ZC_CLOCK_PATH, zstrerror(e) ? zstrerror(e) : "failed");
            if (c.wrtc)
                write_battery();
        } else {
            civil(floor, d2, sizeof d2);
            dprintf(1, "sntp: the floor stays at %s (the answer is %s)\n", d2,
                   rtc ? "more than 10 minutes from the battery clock" : "more than 400 days past it");
            if (c.wrtc)                 /* (one lying server must not reach AmigaOS's clock too) */
                dprintf(1, "sntp: the battery clock not written (an answer not trusted; hwclock -w writes it)\n");
        }
        return 0;
    }
    dprintf(2, "sntp: no server gave an accepted answer\n");
    return 1;
}
