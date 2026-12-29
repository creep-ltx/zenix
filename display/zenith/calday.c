// SPDX-License-Identifier: GPL-2.0-only
/* calday, /lib/zenith/calday: the clock's calendar pop-up's events (DESIGN D73, docs/d73-zenith-clock.md 6.5 and
 * 10.3). Started by the session (zenith) when the pop-up opens, ended when it closes: the .ics reader is in memory only
 * while the pop-up is open, never in the always-resident session. It reads ~/.local/share/calendar (ics.c), says
 *     s FILES EVENTS NOTREAD LEFTOUT MS
 * and then answers one request a line on its standard input:
 *     m DAY0 N        ->  m CCC...   N (1-42) characters 0/1: the days from DAY0 with an event
 *     d DAY MAX       ->  d COUNT, then up to MAX (1-8) lines "e ALLDAY START END SUMMARY"
 * DAY is a day count from 1970-01-01 in the clock's zone (ZONE, its setting's value: a name or a POSIX rule); START and
 * END are seconds from that day's midnight. The end of its input ends it. */
#include "libz.h"
#include "ics.h"

static struct ics_store st;
static int nfiles, nbad, nbig;

static void read_file(const char *path)
{
    u32 len;
    char *t = zslurp(path, 512u << 10, &len);
    if (!t) {
        if (zerrno == EFBIG) nbig++;
        else nbad++;
        return;
    }
    nfiles++;
    if (ics_parse(&st, t, len) < 0)
        nbad++;
    free(t);
}
static int is_ics(const char *n)
{
    int l = (int)strlen(n);
    return l > 4 && !strcmp(n + l - 4, ".ics");
}
static void read_dir(const char *dir, int depth)
{
    struct zdir *d = zdir_open(dir);
    const struct udirx *x;
    char p[ZPATH_MAX];
    if (!d)
        return;
    while ((x = zdir_next(d))) {
        if (x->name[0] == '.' || strlen(dir) + strlen(x->name) + 2 > sizeof p)
            continue;
        snprintf(p, sizeof p, "%s/%s", dir, x->name);
        if (x->type == 2 && depth == 0)
            read_dir(p, 1);             /* (a calendar's folder: one level) */
        else if (x->type != 2 && is_ics(x->name)) {
            if (st.n >= ICS_MAXEV) st.full++;   /* (said by the calendar) */
            else read_file(p);
        }
    }
    zdir_close(d);
}
static void say(const char *b, int n)
{
    if (sys_write(1, b, (u32)n) != n)
        sys_exit(1);                    /* (the session has gone) */
}

static const char USAGE[] = "usage: calday [ZONE]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc > 2 || (argc == 2 && argv[1][0] == '-' && argv[1][1]))
        zusage(USAGE);
    struct zc_rule tz;
    zc_zone(&tz, argc == 2 ? argv[1] : "UTC");
    u32 t0 = sys_hrtime();
    ics_init(&st);
    const char *h = getenv("HOME");
    char dir[ZPATH_MAX];
    if (h && strlen(h) < 200) {
        snprintf(dir, sizeof dir, "%s/.local/share/calendar", h);
        read_dir(dir, 0);
    }
    ics_done(&st);
    char b[160];
    int n = snprintf(b, sizeof b, "s %d %d %d %d %u\n", nfiles, st.n, nbad + nbig, st.full, (u32)(sys_hrtime() - t0) / 709u);
    say(b, n);
    static char in[256];
    int have = 0;
    for (;;) {
        char *nl = 0;
        for (int i = 0; i < have && !nl; i++)  /* (libz has no memchr) */
            if (in[i] == '\n')
                nl = in + i;
        if (!nl) {
            if (have == (int)sizeof in)
                have = 0;               /* (a line too long: dropped) */
            int r = sys_read(0, in + have, (u32)(sizeof in - (u32)have));
            if (r <= 0)
                return 0;
            have += r;
            continue;
        }
        *nl = 0;
        char *e;
        long day = strtol(in + 1, &e, 10), k = strtol(e, &e, 10);
        if (in[0] == 'm' && k >= 1 && k <= 42) {
            unsigned char mk[42];
            ics_marks(&st, &tz, day, (int)k, mk);
            b[0] = 'm';
            b[1] = ' ';
            for (int i = 0; i < k; i++)
                b[2 + i] = mk[i] ? '1' : '0';
            b[2 + k] = '\n';
            say(b, (int)k + 3);
        } else if (in[0] == 'd' && k >= 1 && k <= 8) {
            struct ics_occ o[8];
            int c = ics_day(&st, &tz, day, o, (int)k);
            n = snprintf(b, sizeof b, "d %d\n", c);
            say(b, n);
            for (int i = 0; i < c && i < k; i++) {
                n = snprintf(b, sizeof b, "e %d %d %d %s\n", o[i].allday, (int)o[i].start, (int)o[i].end, o[i].sum);
                say(b, n);
            }
        } else
            say("?\n", 2);
        have -= (int)(nl + 1 - in);
        memmove(in, nl + 1, (u32)have);
    }
}
