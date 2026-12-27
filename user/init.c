/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
#include "../kernel/cardproto.h"
#include "../net/sntp/sntp.h"

/* init: print /etc/motd, mount what /etc/fstab lists, then keep a login prompt on the virtual consoles, like a
 * Unix init with a getty on each terminal. Console 1 (/dev/tty1) gets its login at once; console N (2..10) the first
 * time it is shown (Amiga+FN: the kernel tells init through sys_waitcon, like Linux's autovt). A login that lets a user
 * in starts the shell and steps aside (login --init, DESIGN D18): the shell becomes init's child, and its end (the user
 * logged out) starts a new login on its console. /etc/autologin applies to console 1 only (login.c).
 * The servers nobody calls (network listeners such as wasabid) are init's too (DESIGN D24 7): the lines of
 * /etc/daemons are started after `ifup -a` and started again when they end, with D11's numbers. Before the first login,
 * zpkg --staged installs what waited for a new system (DESIGN D22 amendment 3), when /var/lib/zpkg/stage says so. */
#define NCON 10
static int pid[NCON + 1];               /* the session on console n, its login and then its shell; 0 = none */
static int graphical;                   /* /etc/console "login graphical": console 1's login is dlogin (D38 rev. 3) */
static int dl_pid, dl_quick;            /* dlogin's pid; how many times it ended within 30 s of its start */
static u32 dl_start;

static void start(int n, int again)
{
    char dev[12] = "/dev/tty";
    if (n == 10) { dev[8] = '1'; dev[9] = '0'; dev[10] = 0; }
    else { dev[8] = (char)('0' + n); dev[9] = 0; }
    int fd = sys_open(dev, O_RDWR);
    if (fd < 0) { dprintf(1, "init: cannot open %s\n", dev); oflush(); return; }
    if (again) {                        /* audit 2026-12-24 CON-01: the console hangs up: what the last session left
                                         * running loses it (SIGHUP, its descriptors dead), the screen is cleared */
        sys_ttyctl(fd, TTYC_HANGUP, 0);
        dprintf(fd, "init: session ended, starting another\n");
    }
    struct ustat st;
    const char *prog = n == 1 && graphical && sys_stat("/sbin/dlogin", &st) == 0 ? "/sbin/dlogin" : "/bin/login";
    char *argv[] = { (char *)prog, "--init", 0 };
    int io[3] = { fd, fd, fd };
    pid[n] = sys_spawn(prog, argv, io);
    if (pid[n] < 0 && prog[1] == 's') { /* dlogin would not start: the text login, at once */
        dprintf(1, "init: cannot start /sbin/dlogin: %s: the text login on console 1\n", zstrerror(pid[n]));
        prog = argv[0] = "/bin/login";
        pid[n] = sys_spawn(prog, argv, io);
    }
    if (prog[1] == 's') { dl_pid = pid[n]; dl_start = sys_ticks(); }
    if (pid[n] < 0) {                   /* said on that console and on init's own output (flushed: init never ends) */
        const char *why = zstrerror(pid[n]); if (!why) why = "failed";
        dprintf(fd, "init: cannot start %s: %s\n", prog, why);
        dprintf(1, "init: cannot start %s on %s: %s\n", prog, dev, why);
        oflush();
        pid[n] = 0;
    }
    sys_close(fd);
}

/* The console's settings (D14 section 11, D28 7 and 22; DESIGN D62: docs/d62-screen-modes.md 6), read once here,
 * before anything else takes chip RAM, at every start of init (a change counts from the next boot):
 * /etc/console (its "login text|graphical" and "serial-input on|off", and before D62 "colours N", "font NAME", "mode hires|hires-lace|auto"),
 * then /etc/screen, whose "console-colours", "console-font", "console" and "video auto|pal|ntsc" win over the old
 * lines (its desktop's and the card's lines are displayd's and screenprefs'). No file, no line, auto: the machine's
 * default. The colours are applied first, then the mode and the video standard in one CON_MODE; the font after
 * mount -a (font_setup). */
static char ufont[24] = "auto";
static int lace, video, colours;        /* D28 22: hires-lace; D62: 1 PAL, 2 NTSC (0 as it is); 0 auto */
/* a line not understood: the first said (at the end, with how many more), so a broken file is one line (D28 22) */
static char bad_l[48];                  /* the first: "FILE: the line's words" */
static int nbad;
static void bad(const char *f, const char *w, const char *v)
{
    if (nbad++)
        return;
    const char *part[4] = { f, ": ", w, *v ? " " : "" };   /* "FILE: WORD VALUE", cut to the room */
    bad_l[0] = 0;
    for (int i = 0; i < 5; i++) {
        const char *t = i < 4 ? part[i] : v;
        u32 l = strlen(bad_l), k = strlen(t);
        if (l + k >= sizeof bad_l) k = sizeof bad_l - 1 - l;
        memcpy(bad_l + l, t, k);
        bad_l[l + k] = 0;
    }
}
static void setting(const char *f, int scr, char *w, char *v)
{
    char *x = v;
    while (*x && *x != ' ' && *x != '\t' && *x != '\r') x++;
    *x = 0;
    if (scr == 2) {     /* /etc/limits (audit 2026-12-24 K-04, K-05): "reserve KB", "processes N" */
        int which = !strcmp(w, "reserve") ? LIM_RESERVE : !strcmp(w, "processes") ? LIM_UPROCS : -1;
        if (which < 0 || *v < '0' || *v > '9' || sys_limit((u32)which, (u32)atoi(v)) < 0) bad(f, w, v);
        return;
    }
    if (!strcmp(w, scr ? "console-font" : "font")) {    /* D28: one word, a plain name (no path) */
        if (!*v || strchr(v, '/') || x - v > (int)sizeof ufont - 1) bad(f, w, v);
        else strcpy(ufont, v);
    } else if (!scr && !strcmp(w, "login")) {           /* D38 revision 3: text (the default) or graphical */
        if (!strcmp(v, "graphical")) graphical = 1;
        else if (strcmp(v, "text")) bad(f, w, v);
    } else if (!scr && !strcmp(w, "serial-input")) {    /* D131, CON-11: the serial port as a keyboard: on, or off */
        int off = !strcmp(v, "off");
        if (!off && strcmp(v, "on")) bad(f, w, v);
        else sys_serialin(!off);
    } else if (!strcmp(w, scr ? "console" : "mode")) {  /* D28 22: hires (the default, auto) or hires-lace */
        if (!strcmp(v, "hires-lace")) lace = 1;
        else if (strcmp(v, "hires") && strcmp(v, "auto")) bad(f, w, v);
        else lace = 0;
    } else if (scr && !strcmp(w, "video")) {            /* D62: the video standard (ECS/AGA) */
        if (!strcmp(v, "pal")) video = 1;
        else if (!strcmp(v, "ntsc")) video = 2;
        else if (strcmp(v, "auto")) bad(f, w, v);
        else video = 0;
    } else if (scr ? !strcmp(w, "console-colours") : !strcmp(w, "colours") || !strcmp(w, "colors")) {
        int c = atoi(v);
        if (c == 2 || c == 4 || c == 8 || c == 16 || !strcmp(v, "auto")) colours = c;
        else bad(f, w, v);
    } else if (!scr || (strncmp(w, "desktop", 7) && strcmp(w, "rtg")))
        bad(f, w, "");
}
static void settings(const char *f, int scr)
{
    char b[257];                        /* a line at a time (init's stack is 4 KB): a longer line is skipped */
    int fd = sys_open(f, O_RDONLY), n = 0, r, skip = 0;
    if (fd < 0) return;
    while ((r = sys_read(fd, b + n, (u32)(sizeof b - 1 - n))) > 0 || n) {
        n += r > 0 ? r : 0;
        b[n] = 0;
        char *e = strchr(b, '\n');
        if (!e && r > 0 && n < (int)sizeof b - 1) continue;
        if (!e && n == (int)sizeof b - 1) { skip = 1; n = 0; continue; }
        if (e) *e = 0;
        char *w = b, *v;
        while (*w == ' ' || *w == '\t') w++;
        for (v = w; *v && *v != ' ' && *v != '\t'; v++)
            ;
        if (*v) *v++ = 0;
        while (*v == ' ' || *v == '\t') v++;
        if (!skip && *w && *w != '#' && *w != '\r') setting(f, scr, w, v);
        skip = 0;
        int used = e ? (int)(e - b) + 1 : n;
        memmove(b, b + used, (u32)(n - used));
        n -= used;
        if (r <= 0 && !e) n = 0;
    }
    sys_close(fd);
}
static void console_setup(void)
{
    settings("/etc/console", 0);
    settings("/etc/screen", 1);
    settings("/etc/limits", 2);         /* (no file: the kernel's defaults) */
    if (colours) {
        int r = sys_console(CON_COLOURS, colours);
        if (r < 0) dprintf(1, "init: the console's colours %d: %s, staying at %d\n", colours, zstrerror(r), sys_console(CON_COLOURS, 0));
        else if (r != colours) dprintf(1, "init: the console's colours %d: this machine shows %d\n", colours, r);
    }
    if (lace || video) {                /* after the colours: the screen made once more, for the mode */
        int r = sys_console(CON_MODE, lace | (video == 1 ? CONM_PAL : video == 2 ? CONM_NTSC : 0));
        if (r == -EINVAL && !video)
            dprintf(1, "init: the console's mode hires-lace: this kernel has no interlaced console, staying hires\n");
        else if (r < 0)
            dprintf(1, "init: the console's mode %s%s: %s, staying as it is\n", video == 2 ? "ntsc " : video ? "pal " : "",
                    lace ? "hires-lace" : "hires", r == -EINVAL ? "this kernel cannot switch the video standard"
                    : r == -ENODEV ? "this Agnus shows only its own standard" : zstrerror(r));
    }
    if (nbad)
        dprintf(1, "init: %s: not understood%s\n", bad_l, nbad > 1 ? " (and more lines)" : "");
    oflush();
}

/* DESIGN D28 7: the console's Unicode font (/etc/console's font line), after mount -a (a separately mounted /usr
 * holds it): auto loads microknight7.zcf of /usr/share/consolefonts, else zenix-8x8.zcf (the RAM floppy has none: silent), NAME
 * that font's NAME.zcf, none nothing (11 KB of memory saved; the widths stay right). The file is read into a memory
 * region of its own (sys_memalloc: not malloc, whose code init does not otherwise need), given back after the call
 * (init never ends). What fails is said on the console; the console then shows the box for what it cannot draw.
 * Audit OS-5: at BOOT on a machine without fast RAM the font is only found; the kernel asks for it at the first
 * character that needs it (CONUF_LAZY: sys_waitcon's ST_CONSOLE + 0), and this loads it then (10 KB saved until).
 * DESIGN D133: microknight7 is the 7 x 7 font (91 columns): it draws every character, so it is loaded at once, also
 * without fast RAM; where the kernel refuses it (a graphics card's consoles: -EBUSY; a kernel before D133: -EINVAL)
 * the 8 x 8 font is loaded in its place. The kernel asks again when the consoles come back from a card. */
#define SEVEN "microknight7"
#define EIGHT "zenix-8x8"
static int font_load(const char *name, int boot, int say)    /* 0 loaded, or a negative error (say: said) */
{
    char path[64] = "/usr/share/consolefonts/";
    strcat(path, name);
    strcat(path, ".zcf");
    struct ustat st;
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0) {
        if (say) dprintf(1, "init: /etc/console: font %s: no file %s\n", name, path);
        return fd;
    }
    int r = sys_conufont(0, 0);                         /* a kernel before D28 refuses the op itself */
    u32 mi[4];
    char *b = 0;
    if (r == -EINVAL)
        dprintf(1, "init: this kernel has no Unicode font: %s not loaded\n", path);
    else if (r == -ENODEV)
        ;                                               /* no display */
    else if (boot && strcmp(name, SEVEN) && sys_meminfo(mi) == 0 && !mi[1])
        r = sys_conufont(0, CONUF_LAZY);                /* chip RAM only: when a character needs it */
    else if (sys_fstat(fd, &st) < 0 || st.size > 98848 || st.size < 544) {
        dprintf(1, "init: %s: not a console font (ZCF1)\n", path);
        r = -EIO;
    } else if (!(b = sys_memalloc(st.size))) {
        dprintf(1, "init: %s: no memory for it\n", path);
        r = -ENOMEM;
    } else if (sys_read(fd, b, st.size) != (int)st.size) {
        dprintf(1, "init: %s: could not be read\n", path);
        r = -EIO;
    } else if ((r = sys_conufont(b, st.size)) < 0 && (r != -EBUSY || strcmp(name, SEVEN)))
        dprintf(1, "init: %s: %s\n", path, r == -EINVAL ? "not a console font this kernel takes (ZCF1)" : zstrerror(r) ? zstrerror(r) : "failed");
    if (b) sys_memfree(b);
    sys_close(fd);
    return r;
}
static void font_setup(int boot)
{
    if (boot)
        sys_unlink("/var/run/console");                /* the last boot's Use (conprefs, D28 22): gone */
    if (!strcmp(ufont, "none"))
        return;
    int a = !strcmp(ufont, "auto");
    const char *f = a ? SEVEN : ufont;
    if (font_load(f, boot, !a) < 0 && !strcmp(f, SEVEN))        /* D133: a card has the consoles, an older kernel, no memory, no file */
        font_load(EIGHT, boot, 0);
    oflush();
}

/* the network at boot (D19 6.3): /etc/network/interfaces has an "auto" line (its first word is auto), or there is no
 * such file and there is a netd (it looks for a card, and stops when it finds none); a file without an auto line
 * starts nothing. Read in small pieces: init lives for ever */
static int auto_iface(void)
{
    char b[128];
    struct ustat st;
    int fd = sys_open("/etc/network/interfaces", O_RDONLY), n, k = 0;   /* k: letters of "auto" seen, -1: not this line */
    if (fd == -ENOENT) return sys_stat("/sbin/netd", &st) == 0;
    if (fd < 0) return 0;
    while ((n = sys_read(fd, b, sizeof b)) > 0)
        for (int i = 0; i < n; i++) {
            char c = b[i];
            if (c == '\n') k = 0;
            else if (k == 4 && (c == ' ' || c == '\t')) { sys_close(fd); return 1; }
            else if (k >= 0 && k < 4 && c == "auto"[k]) k++;
            else if (!(k == 0 && (c == ' ' || c == '\t'))) k = -1;
        }
    sys_close(fd);
    return 0;
}

/* /etc/daemons (DESIGN D24 7): "NAME NICE PROGRAM [ARGUMENTS]" a line (svctab's layout and limits: the program text
 * at most 79 characters, six words), at most NDAEMON lines, root's and not writable by others (else ignored). Each
 * runs as root, standard input /dev/null, output and errors /dev/kmsg (the kernel log: never a console), and is
 * started again when it ends, as D11 does for services: status 0 is a stop (not again until the next boot), any other
 * end is counted and waits 0, 1, 2, 4 s before the next start, five ends within 60 s give it up; status 75 is init's
 * own "start me again at once": no wait, and counted only when the daemon ran under 5 s (a quick restart loop is still
 * given up; five RESTARTs of a daemon that ran a while are not: audit block 2, B2-5). The waits are an alarm whose handler only makes sys_waitcon
 * return (-EINTR, no SA_RESTART): it arms itself again one tick later, so an alarm that came just before the wait
 * still ends it; the loop cancels it after every wait. */
#define NDAEMON 4
static struct daemon {
    int pid;                            /* running; 0 none */
    unsigned char state;                        /* 0 unused, 1 runs or waits for its start, 2 stopped, 3 given up */
    unsigned char nends;                        /* ends counted in this window */
    signed char nice;
    u32 due, win;                       /* the tick of its next start; of the first end of the window */
    u32 began;                          /* the tick it was last started */
    char name[16], text[80];
} dm[NDAEMON];
static int kmsg = -1;

static volatile int alarm_wanted;       /* set only around sys_waitcon: the handler arms again only then */
static void on_alarm(int sig) { (void)sig; if (alarm_wanted) sys_alarm(1); }

static void daemons_load(void)
{
    char chunk[128], line[128];
    int fd = sys_open("/etc/daemons", O_RDONLY), n, k = 0, nd = 0, skip = 0;
    struct ustat st;
    if (fd < 0) return;
    if (sys_fstat(fd, &st) < 0 || st.uid != 0 || (st.mode & 022)) {
        sys_close(fd);
        dprintf(1, "init: /etc/daemons is not root's or others may write it: ignored\n");
        oflush();
        if ((fd = sys_open("/dev/kmsg", O_WRONLY)) >= 0) {
            dprintf(fd, "init: /etc/daemons is not root's or others may write it: ignored\n");
            sys_close(fd);
        }
        return;
    }
    if ((kmsg = sys_open("/dev/kmsg", O_WRONLY)) < 0) {
        sys_close(fd);
        dprintf(1, "init: /etc/daemons: no /dev/kmsg for their output (%s): none started\n", zstrerror(kmsg));
        oflush();
        kmsg = -1;
        return;
    }
    while ((n = sys_read(fd, chunk, sizeof chunk)) > 0 || k) {
        for (int i = 0; i < n || (n <= 0 && i == 0); i++) {
            char c = n > 0 ? chunk[i] : '\n';   /* a last line without a newline */
            if (c != '\n') {
                if (k < (int)sizeof line - 1) line[k++] = c; else skip = 1;
                continue;
            }
            line[k] = 0;
            if (skip) {                         /* a long comment is still a comment */
                char *f = line;
                while (*f == ' ' || *f == '\t') f++;
                if (*f == '#') skip = 0;
            }
            k = 0;
            char *name = "(a line over 127 characters)", *prog;
            int nice, words = 0, r = skip ? -1 : svc_line(line, &name, &nice, &prog);
            skip = 0;
            if (!r) continue;
            if (r > 0)
                for (char *p = prog; *p; ) { while (*p == ' ') p++; if (*p) words++; while (*p && *p != ' ') p++; }
            if (r < 0 || strlen(name) > 15 || strlen(prog) > 79 || words > 6 || prog[0] != '/' || nice < -20 || nice > 19) {
                dprintf(kmsg, "init: /etc/daemons: line skipped: %s\n", name);
                continue;
            }
            if (nd == NDAEMON) { dprintf(kmsg, "init: /etc/daemons: more than %d daemons: %s ignored\n", NDAEMON, name); continue; }
            struct daemon *d = &dm[nd++];
            strcpy(d->name, name);
            strcpy(d->text, prog);
            d->nice = (signed char)nice;
            d->state = 1;
            d->due = sys_ticks();
        }
        if (n <= 0) break;
    }
    sys_close(fd);
}

static void daemon_start(struct daemon *d)
{
    char t[80], *argv[7];
    int n = 0;
    strcpy(t, d->text);
    for (char *p = t; *p && n < 6; ) {
        while (*p == ' ') p++;
        if (!*p) break;
        argv[n++] = p;
        while (*p && *p != ' ') p++;
        if (*p) *p++ = 0;
    }
    argv[n] = 0;
    int null = sys_open("/dev/null", O_RDONLY), io[3] = { null, kmsg, kmsg };
    d->pid = null < 0 ? null : sys_spawn(argv[0], argv, io);
    if (null >= 0) sys_close(null);
    if (d->pid > 0) {
        d->began = sys_ticks();
        sys_setpriority(PRIO_PROCESS, d->pid, d->nice);
        dprintf(kmsg, "init: %s: started %s (pid %d)\n", d->name, d->text, d->pid);
        return;
    }
    const char *why = zstrerror(d->pid);
    dprintf(kmsg, "init: %s: cannot start %s: %s\n", d->name, argv[0], why ? why : "failed");
    d->pid = 0;
}

/* one of them ended with status st: a stop, or an end counted against the window */
static void daemon_ended(struct daemon *d, int st)
{
    int pid = d->pid;
    char prog[80], *e;
    strcpy(prog, d->text);
    for (e = prog; *e && *e != ' '; e++)
        ;
    *e = 0;
    d->pid = 0;
    if (pid > 0 && st == 0) {
        d->state = 2;
        dprintf(kmsg, "init: %s: %s (pid %d) stopped (status 0): not started again until the next boot\n", d->name, prog, pid);
        return;
    }
    u32 now = sys_ticks();
    if (pid > 0)
        dprintf(kmsg, "init: %s: %s (pid %d) ended, status %d%s\n", d->name, prog, pid, st,
                st == 75 ? " (start me again)" : "");
    if (pid > 0 && st == 75 && now - d->began >= 500) {        /* ran 5 s or more: not counted */
        d->due = now;
        return;
    }
    if (!d->nends || now - d->win >= 6000) { d->win = now; d->nends = 0; }
    d->nends++;
    if (d->nends >= 5) {
        d->state = 3;
        dprintf(kmsg, "init: %s: given up after 5 ends in 60 s (the next boot starts it again)\n", d->name);
        return;
    }
    static const unsigned short wait[4] = { 0, 100, 200, 400 };
    d->due = now + (st == 75 ? 0 : wait[d->nends - 1]);
}

/* start what is due; the ticks to the next start (0: none waits) */
static u32 daemons_due(void)
{
    u32 next = 0;
    for (int i = 0; i < NDAEMON; i++) {
        struct daemon *d = &dm[i];
        if (d->state != 1 || d->pid)
            continue;
        int left = (int)(d->due - sys_ticks());
        if (left <= 0) {
            daemon_start(d);
            if (!d->pid)
                daemon_ended(d, -1);        /* it could not start: counted, as D11 counts a failed start */
            i--;                            /* again: started, or waiting */
            continue;
        }
        if (!next || (u32)left < next)
            next = (u32)left;
    }
    return next;
}

/* DESIGN D121 (docs/d121-time.md 5.3): the time. Before the network, `hwclock -s` turns a battery clock kept in local
 * time (AmigaOS's way; /etc/clock) into UTC; it is loaded only when the boot read a battery clock. After `ifup -a` (which
 * starts the first sync) init starts `sntp --auto` every `every` hours of /etc/sntp, read again at each check with
 * sntp's own parser: the check is the loop's alarm, at most an hour away, so a changed file counts within the hour.
 * No process waits in between; the sync's output goes to the kernel log. */
#ifndef DIAG_SYNC_HOUR
#define DIAG_SYNC_HOUR 3600             /* (a test build's shorter "hour": UDIAG=-DDIAG_SYNC_HOUR=20, d121-test) */
#endif
static int sync_on, sync_pid;
static u32 sync_last;                   /* seconds since boot of the last sync started (ifup's: the boot) */
static void hwclock_setup(void)
{
    struct ustat st;
    int b = sys_clockbits();
    if (b < 0 || !(b & CLOCK_RTC) || sys_stat("/bin/hwclock", &st) < 0)
        return;
    char *av[] = { "/bin/hwclock", "-s", 0 };
    int k = sys_open("/dev/kmsg", O_WRONLY), io[3] = { 0, k, k };   /* (its line in the kernel log: dmesg) */
    int p = sys_spawn(av[0], av, k >= 0 ? io : 0);
    if (k >= 0) sys_close(k);
    if (p >= 0) sys_wait(p);
}
/* the ticks to the next check (0: none, the sync is not set up) */
static u32 sync_due(void)
{
    if (!sync_on)
        return 0;
    u32 now = sys_uptime(), wait = DIAG_SYNC_HOUR;
    static struct sntp_conf c;          /* (1 KB: not on the stack) */
    char t[768];                        /* (no allocator in init: a longer file's start is read, and that is said) */
    int fd = sys_open("/etc/sntp", O_RDONLY), k = fd < 0 ? 0 : sys_read(fd, t, sizeof t), more = 0;
    if (k == (int)sizeof t) { char x; more = sys_read(fd, &x, 1) > 0; }
    if (fd >= 0) sys_close(fd);
    if (more && kmsg >= 0) dprintf(kmsg, "init: /etc/sntp: only its first %u bytes read\n", (unsigned)sizeof t);
    int n = k > 0 ? sntp_conf_parse(&c, t, (size_t)k, 0, 0) : 0;
    if (n > 0 && c.sync && c.every) {
        u32 every = (u32)c.every * DIAG_SYNC_HOUR, ran = now - sync_last;
        if (ran >= every && !sync_pid) {
            int null = sys_open("/dev/null", O_RDWR), out = kmsg >= 0 ? kmsg : null, io[3] = { null, out, out };
            char *av[] = { "/bin/sntp", "--auto", 0 };
            sync_pid = null < 0 ? 0 : sys_spawn(av[0], av, io);
            if (sync_pid < 0) sync_pid = 0;
            if (null >= 0) sys_close(null);
            sync_last = now;
            ran = 0;
        }
        if (every - ran < wait)
            wait = every - ran;
    }
    return (wait ? wait : 1) * 100;
}

/* DESIGN D65: a graphics card's driver into the kernel (/sbin/gfxcard), only where the kernel finds a board one may
 * serve; then the door is closed: no kernel code is loaded after this, by anyone */
static void card_setup(void)
{
    if (sys_concard(-1, 0, CARD_PROBE) > 0) {
        char *ga[] = { "/sbin/gfxcard", 0 };
        int gp = sys_spawn("/sbin/gfxcard", ga, 0);
        if (gp >= 0) sys_wait(gp);
    }
    sys_concard(-1, 0, CARD_CLOSE);
}

/* DESIGN D70 stage 12 (docs/d70-zenith.md 28.2): /etc/keymap's keymap and repeat, by /bin/keymap -b (a separately
 * mounted /usr holds the keymaps: after mount -a), only when the file sets one (a line that is not a comment) */
static void keymap_setup(void)
{
    char b[512];
    int fd = sys_open("/etc/keymap", O_RDONLY), n = fd < 0 ? 0 : sys_read(fd, b + 1, sizeof b - 2), set = 0;
    if (fd >= 0) sys_close(fd);
    b[0] = '\n';
    b[n > 0 ? n + 1 : 1] = 0;
    for (char *p = b; (p = strchr(p, '\n')) && !set; p++)
        set = p[1] == 'k' || p[1] == 'r';
    if (set) {
        char *ka[] = { "/bin/keymap", "-b", 0 };
        int kp = sys_spawn("/bin/keymap", ka, 0);
        if (kp >= 0) sys_wait(kp);
    }
}
/* the service tables' drop-ins' messages (libz's svc_dropins): on console 1 and in the kernel's log */
static void svc_out(const char *m)
{
    sys_write(1, m, strlen(m));
    int k = sys_open("/dev/kmsg", O_WRONLY);
    if (k >= 0) {
        sys_write(k, m, strlen(m));
        sys_close(k);
    }
}
int main(void)
{
    console_setup();
    sys_mkdir("/dev");                                  /* where the kernel lists its devices (there already: no matter) */
    sys_mkdir("/dev/pts");
    card_setup();
    svc_dropins("init", svc_out);                       /* D70 4.2: before anything calls a service */
    int fd = sys_open("/etc/motd", 0);
    if (fd >= 0) {
        char b[256]; int n;
        while ((n = sys_read(fd, b, sizeof b)) > 0) sys_write(1, b, (u32)n);
        sys_close(fd);
    }
    int fs = sys_open("/etc/fstab", 0);                 /* mount what /etc/fstab lists (see mount(8)) */
    if (fs >= 0) {
        sys_close(fs);
        char *ma[] = { "/bin/mount", "-a", 0 };
        int mp = sys_spawn("/bin/mount", ma, 0);
        if (mp >= 0) sys_wait(mp);
    }
    font_setup(1);                                      /* D28: after mount -a, before the first login */
    keymap_setup();                                     /* D70 stage 12: the keymap and repeat of /etc/keymap */
    hwclock_setup();                                    /* D121: before anything takes the time from the network */
    if (auto_iface()) {                                 /* the network (DESIGN D19 6.3): started, never waited for */
        char *ia[] = { "/bin/ifup", "-a", "--boot", 0 };
        struct ustat ss;
        sys_spawn("/bin/ifup", ia, 0);
        sync_on = sys_stat("/bin/sntp", &ss) == 0;      /* D121: ifup starts the first sync; init the next ones */
        sync_last = sys_uptime();
    }
    struct ustat zs;                                    /* DESIGN D22 amendment 3: what waited for this system */
    if (sys_stat("/var/lib/zpkg/stage", &zs) == 0 && sys_stat("/bin/zpkg", &zs) == 0) {
        char *za[] = { "/bin/zpkg", "--staged", 0 };    /* (after ifup: it may fetch what the cache lost) */
        int zp = sys_spawn("/bin/zpkg", za, 0);
        if (zp >= 0) sys_wait(zp);
    }
    daemons_load();                                     /* DESIGN D24 7: started in the loop, never waited for */
    if (kmsg >= 0 || sync_on) {
        struct sigaction sa = { on_alarm, 0, 0 };       /* no SA_RESTART: the alarm ends sys_waitcon */
        sigaction(SIGALRM, &sa, 0);
    }
    sys_setfg(0);
    int again = 0;
    for (;;) {
        while (!pid[1]) {                               /* console 1 always has a login */
            if (again) sys_sleep(50);                   /* a login that fails at once must not keep the CPU busy */
            start(1, again);
            if (!pid[1]) sys_sleep(500);
        }
        again = 1;
        u32 next = kmsg >= 0 ? daemons_due() : 0, ns = sync_due();
        if (ns && (!next || ns < next)) next = ns;
        alarm_wanted = next != 0;
        if (next) sys_alarm(next);
        int r = sys_waitcon();                          /* a child ended (taken: r is its status), or a console wants a
                                                         * login; -EINTR: a daemon's start is due (nothing was taken,
                                                         * so the loops below find nothing; never a "continue": a
                                                         * child's own exit(-4) also reads -4) */
        alarm_wanted = 0;
        sys_alarm(0);                                   /* always: its handler may have armed it again */
        if (r == ST_CONSOLE) {                          /* the console needs its Unicode font now (OS-5) */
            font_setup(0);
            continue;
        }
        if (r >= ST_CONSOLE + 1 && r <= ST_CONSOLE + NCON) {
            int n = r - ST_CONSOLE;
            if (!pid[n]) start(n, 0);
            continue;
        }
        for (int n = 1; n <= NCON; n++) {               /* which session's process ended? */
            if (!pid[n]) continue;
            int st = sys_waitnb(pid[n]);
            if (st == -2) continue;                     /* still running */
            if (st == -1) st = r;                       /* the one waitcon took (each call takes one: exactly one -1) */
            if (st & ST_HANDED) {                       /* login handed its shell to us: the session goes on in it */
                int sh = st & ~ST_HANDED;
                if (sys_waitnb(sh) == -2) { pid[n] = sh; continue; }
            }                                           /* else (or the shell already ended): the session is over */
            if (n == 1 && pid[1] == dl_pid && (u32)(sys_ticks() - dl_start) < 3000 && ++dl_quick >= 3) {
                graphical = 0;                          /* dlogin keeps ending at once: text until the next boot */
                dprintf(1, "init: dlogin ended 3 times within 30 s of starting: the text login on console 1\n");
                oflush();
            }
            pid[n] = 0;
            if (n > 1) { sys_sleep(50); start(n, 1); }  /* console 1: the loop above */
        }
        if (sync_pid && sys_waitnb(sync_pid) != -2)     /* D121: the sync's end */
            sync_pid = 0;
        for (int i = 0; i < NDAEMON; i++) {             /* a daemon's end, the same way */
            if (!dm[i].pid) continue;
            int st = sys_waitnb(dm[i].pid);
            if (st == -2) continue;
            daemon_ended(&dm[i], st == -1 ? r : st);
        }
    }
}
