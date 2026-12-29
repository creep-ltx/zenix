// SPDX-License-Identifier: GPL-2.0-only
/* The clock's calendar pop-up (DESIGN D73, docs/d73-zenith-clock.md 6): a WK_OVERLAY window of the session under the
 * clock: the month's grid with week numbers, today, the chosen day and its events from ~/.local/share/calendar's .ics
 * files, read by /lib/zenith/calday (calday.c, ics.c) started when it opens and ended when it closes (10.3: the
 * reader is never in the always-resident session). Drawn by the session with the theme's parts as the
 * panel's menus are; a change draws only the cells, buttons and lines it touched. Keys: ~/.config/zenith-clock/keys. */
#include "zenith.h"
#include "../keys.h"

/* ---- the keys (the one keys format; `zenith -K` prints them) ---- */
enum { K_NONE, K_DAY, K_WEEK, K_MONTH, K_YEAR, K_TODAY, K_CLOSE, K_KEYS, K_OPEN, K_N };
static const char *const knames[K_N] = { "none", "day", "week", "month", "year", "today", "close", "keys", "open" };
const char cal_keys_def[] =
    "# the clock's calendar (zenith(1), docs/d73-zenith-clock.md 6.4): KEYS ACTION [ARGUMENT]\n"
    "[main]\n"
    "<Left>     day -1\n"
    "<Right>    day 1\n"
    "<Up>       week -1\n"
    "<Down>     week 1\n"
    "<S-Left>   month -1\n"
    "<S-Right>  month 1\n"
    "<S-Up>     year -1\n"
    "<S-Down>   year 1\n"
    "t          today\n"
    "<Return>   open\n"
    "o          open\n"
    "<Esc>      close\n"
    "q          close\n"
    "?          keys\n"
    "<Help>     keys\n"
    "<F1>       keys\n";
static struct kbind kb[24];
static struct keyset K = { knames, K_N, kb, 0, 24, "" };
static int kloaded, kprefix;

/* ---- the state while it is open ---- */
static int cwin;                        /* the overlay (0: closed) */
static int px, py, pw, ph;              /* its place and size */
static int back_focus;                  /* the window focused before it */
static long today, sel, grid0;          /* local days: today, the chosen one, the grid's first */
static int vy, vm;                      /* the month shown */
static unsigned char marks[42];
static int st_state;                    /* 0 none, 1 the helper to be heard after the first drawing, 2 heard, 3 failed */
static int st_files, st_events, st_bad, st_full;
/* the helper (calday): its pid, the pipe to it and from it, the line being read */
static int hpid = -1, hin = -1, hout = -1, hn;
static char hbuf[160], lastline[160];
/* the chosen day's events, as the helper gave them */
#define NOCC 8
static struct { long start, end; unsigned char allday; char sum[44]; } occ[NOCC];
static int nocc, nall;
static int hot = -1, down = -1, showkeys, have_prog;
/* the layout (pixels, inside the window) */
static int P, CW, RH, HH, WH, DH, LH, NEV, gy, ly, ey, bw, obw;
enum { B_PY, B_PM, B_NM, B_NY, B_TODAY, B_OPEN, B_N };  /* the buttons; the cells are 100 + i */
static const char *const blab[B_N] = { "\xC2\xAB", "\xE2\x80\xB9", "\xE2\x80\xBA", "\xC2\xBB", "Today", "Open Calendar" };

int cal_win(int id) { return id > 0 && id == cwin; }
int cal_open_p(void) { return cwin > 0; }
static unsigned C(int r) { return zt_th.col[r]; }
static long now_local(void) { return zc_day(zc_tolocal(&clock_cfg.tz, sys_time())); }
static int has_prog(void)
{
    struct ustat s;
    return sys_stat("/bin/zenith-calendar", &s) == 0;
}

/* ---- layout ---- */
static void layout(void)
{
    int U = zt_th.unit > 0 ? zt_th.unit : 4, fu = zt_font[ZF_UI].height, fs = zt_font[ZF_SMALL].height;
    P = U * 3;
    CW = zt_textw(ZF_UI, "00", 2) + 3 * U;
    if (CW < zt_px(7)) CW = zt_px(7);
    RH = zt_th.row > fu + 6 ? zt_th.row : fu + 6;
    HH = RH + U;                        /* the header */
    WH = fs + U;                        /* the week-day letters */
    DH = RH + U;                        /* the chosen day's line */
    LH = fu + 3;                        /* an event's line */
    NEV = dpy_h >= 600 ? 4 : dpy_h > 400 ? 3 : 2;
    int room = dpy_h - panel_h - 2;
    for (;;) {
        ph = P + HH + WH + 6 * RH + U + DH + NEV * LH + P;
        if (ph <= room) break;
        if (NEV > 1) NEV--;
        else if (RH > fu + 2) RH--;
        else if (P > U) P--;
        else break;
    }
    pw = 2 * P + 8 * CW;
    gy = P + HH + WH;
    ly = gy + 6 * RH + U;
    ey = ly + DH;
    bw = zt_textw(ZF_UI, "Today", 5) + 4 * U;
    obw = zt_textw(ZF_UI, blab[B_OPEN], (int)strlen(blab[B_OPEN])) + 4 * U;
}
static void btn_rect(int b, int *x, int *y, int *w, int *h)
{
    int U = zt_th.unit > 0 ? zt_th.unit : 4, aw = CW;
    *h = RH - U;
    if (b <= B_NY) {
        *y = P + (HH - *h) / 2;
        *w = aw;
        *x = b == B_PY ? P : b == B_PM ? P + aw : b == B_NM ? pw - P - 2 * aw : pw - P - aw;
    } else {
        *y = ly + (DH - *h) / 2;
        *w = b == B_TODAY ? bw : obw;
        *x = b == B_TODAY ? pw - P - bw : pw - P - bw - U - obw;
    }
}
static int btn_shown(int b) { return b != B_OPEN || have_prog; }
static int cell_at(int i, int *x, int *y)
{
    *x = P + (i % 7 + 1) * CW;
    *y = gy + i / 7 * RH;
    return 1;
}
static int target(int x, int y)         /* the button or cell under x, y (window's); -1 none */
{
    for (int b = 0; b < B_N; b++) {
        int bx, by, w, h;
        if (!btn_shown(b))
            continue;
        btn_rect(b, &bx, &by, &w, &h);
        if (x >= bx && x < bx + w && y >= by && y < by + h)
            return b;
    }
    if (y >= gy && y < gy + 6 * RH && x >= P + CW && x < P + 8 * CW)
        return 100 + (y - gy) / RH * 7 + (x - P - CW) / CW;
    return -1;
}

/* ---- drawing ---- */
static void text_c(int f, int x, int y, int w, int h, unsigned fg, int bg, const char *s)
{
    int n = (int)strlen(s), tw = zt_textw(f, s, n);
    zt_text(cwin, f, x + (w - tw) / 2, y + (h - zt_font[f].height) / 2, fg, bg, s, n);
}
static void draw_btn(int b)
{
    int x, y, w, h;
    if (!btn_shown(b))
        return;
    btn_rect(b, &x, &y, &w, &h);
    int off = b == B_TODAY && sel == today;    /* (dim while today is the chosen day) */
    zt_fill(cwin, x - 2, y - 2, w + 4, h + 4, C(ZC_FIELD));
    zt_part(cwin, down == b && hot == b ? ZP_BUTTON_P : hot == b ? ZP_BUTTON_H : ZP_BUTTON, x, y, w, h);
    text_c(b <= B_NY ? ZF_BOLD : ZF_UI, x, y, w, h, off ? C(ZC_DIM) : C(ZC_TEXT), -1, blab[b]);
}
static void draw_title(void)
{
    char t[40];
    int x0 = P + 2 * CW + 2, x1 = pw - P - 2 * CW - 2;
    zt_fill(cwin, x0, P, x1 - x0, HH, C(ZC_FIELD));
    snprintf(t, sizeof t, "%s %d", zc_mname[vm - 1], vy);
    text_c(ZF_BOLD, x0, P, x1 - x0, HH, C(ZC_TEXT), (int)C(ZC_FIELD), t);
}
static void draw_wdays(void)
{
    int y = P + HH;
    zt_fill(cwin, P, y, 8 * CW, WH, C(ZC_FIELD));
    text_c(ZF_SMALL, P, y, CW, WH, C(ZC_DIM), (int)C(ZC_FIELD), "Wk");
    for (int c = 0; c < 7; c++) {
        char t[3];
        const char *n = zc_wdname[(clock_cfg.wstart + c) % 7];
        t[0] = n[0], t[1] = n[1], t[2] = 0;
        text_c(ZF_SMALL, P + (c + 1) * CW, y, CW, WH, C(ZC_DIM), (int)C(ZC_FIELD), t);
    }
}
static void draw_week(int r)
{
    char t[4];
    int y = gy + r * RH;
    zt_fill(cwin, P, y, CW, RH, C(ZC_FIELD));
    snprintf(t, sizeof t, "%d", zc_week(grid0 + r * 7, clock_cfg.wstart));
    text_c(ZF_SMALL, P, y, CW, RH, C(ZC_DIM), (int)C(ZC_FIELD), t);
}
static void draw_cell(int i)
{
    int x, y, yy, mm, dd;
    long day = grid0 + i;
    cell_at(i, &x, &y);
    zc_civil(day, &yy, &mm, &dd);
    int in = mm == vm && yy == vy, U = zt_th.unit > 0 ? zt_th.unit : 4;
    unsigned bg = C(ZC_FIELD), fg = in ? C(ZC_TEXT) : C(ZC_DIM);
    zt_fill(cwin, x, y, CW, RH, bg);
    int ix = x + 1, iy = y + 1, iw = CW - 2, ih = RH - 2;
    int on = day == sel;
    if (on) {
        zt_part(cwin, ZP_ROWSEL, ix, iy, iw, ih);
        fg = C(ZC_SELECT_TEXT);
    } else if (hot == 100 + i)
        zt_part(cwin, ZP_ROWHOV, ix, iy, iw, ih);
    if (day == today) {                 /* today: the accent's ring */
        unsigned a = C(ZC_ACCENT);
        zt_fill(cwin, ix, iy, iw, 2, a);
        zt_fill(cwin, ix, iy + ih - 2, iw, 2, a);
        zt_fill(cwin, ix, iy, 2, ih, a);
        zt_fill(cwin, ix + iw - 2, iy, 2, ih, a);
    }
    char t[4];
    snprintf(t, sizeof t, "%d", dd);
    text_c(day == today ? ZF_BOLD : ZF_UI, x, y - (marks[i] ? 1 : 0), CW, RH, fg, -1, t);
    if (marks[i]) {                     /* a day with events: a dot under its number */
        int d = U > 2 ? 3 : 2;
        zt_fill(cwin, x + (CW - d) / 2, y + RH - d - 3, d, d, on ? C(ZC_SELECT_TEXT) : C(ZC_ACCENT));
    }
}
static void draw_day(void)
{
    char t[64];
    int U = zt_th.unit > 0 ? zt_th.unit : 4, bx, by, w, h;
    btn_rect(have_prog ? B_OPEN : B_TODAY, &bx, &by, &w, &h);
    zt_fill(cwin, P, ly, bx - 2 - P, DH, C(ZC_FIELD));
    zc_datestr(&clock_cfg, sel, 1, t, sizeof t);
    int n = (int)strlen(t);
    while (n > 0 && zt_textw(ZF_BOLD, t, n) > bx - P - 2 * U)       /* (the year goes first when it does not fit) */
        n--;
    zt_text(cwin, ZF_BOLD, P, ly + (DH - zt_font[ZF_BOLD].height) / 2, C(ZC_TEXT), (int)C(ZC_FIELD), t, n);
}
static void line_text(int f, int x, int y, int room, unsigned fg, const char *s)
{
    int n = (int)strlen(s);
    while (n > 0 && zt_textw(f, s, n) > room) {
        n--;
        while (n > 0 && ((u8)s[n] & 0xC0) == 0x80) n--;
    }
    zt_text(cwin, f, x, y, fg, (int)C(ZC_FIELD), s, n);
}
static void draw_events(void)
{
    int U = zt_th.unit > 0 ? zt_th.unit : 4, w = pw - 2 * P, y = ey;
    zt_fill(cwin, P, ey, w, NEV * LH, C(ZC_FIELD));
    zt_fill(cwin, P, ly - U / 2 - 1, w, 1, C(ZC_BORDER));
    if (showkeys) {
        static const char *const kl[] = { "Arrows: day, week   Shift+arrows: month, year", "t: today   Esc, q: close",
                                          "Keys: ~/.config/zenith-clock/keys" };
        for (int i = 0; i < NEV && i < 3; i++)
            line_text(ZF_SMALL, P, y + i * LH, w, C(ZC_DIM), kl[i]);
        return;
    }
    if (st_state < 2) {
        line_text(ZF_UI, P, y, w, C(ZC_DIM), "Reading the calendars...");
        return;
    }
    if (st_state == 3) {
        line_text(ZF_UI, P, y, w, C(ZC_WARN), "The calendars could not be read (/lib/zenith/calday)");
        return;
    }
    #define o occ
    int n = nall, tw = 0, kept = nocc;
    char tm[24], lab[NOCC][24], sum[64];
    for (int i = 0; i < kept; i++) {    /* the time column: all day, "until" (began the day before), the start */
        if (o[i].allday || (o[i].start < 0 && o[i].end >= 86400))
            snprintf(lab[i], sizeof lab[i], "All day");
        else if (o[i].start < 0)
            snprintf(lab[i], sizeof lab[i], "Until");
        else
            zc_time(&clock_cfg, o[i].start, 0, lab[i], sizeof lab[i]);
        int ww = zt_textw(ZF_UI, lab[i], (int)strlen(lab[i]));
        if (ww > tw) tw = ww;
    }
    int shown = n <= NEV ? n : NEV - 1, line = 0;
    for (int i = 0; i < shown && i < kept; i++, line++) {
        int yy = y + line * LH;
        zt_text(cwin, ZF_UI, P, yy, C(ZC_DIM), (int)C(ZC_FIELD), lab[i], (int)strlen(lab[i]));
        const char *t = o[i].sum[0] ? o[i].sum : "(no title)";
        if (!o[i].allday && o[i].start < 0 && o[i].end < 86400) {
            char e[16];
            zc_time(&clock_cfg, o[i].end, 0, e, sizeof e);
            snprintf(sum, sizeof sum, "%s  %s", e, t);
        } else
            snprintf(sum, sizeof sum, "%s", t);
        line_text(ZF_UI, P + tw + 2 * U, yy, w - tw - 2 * U, C(ZC_TEXT), sum);
    }
    if (n > shown) {
        snprintf(tm, sizeof tm, "+%d more", n - shown);
        line_text(ZF_UI, P, y + line * LH, w, C(ZC_DIM), tm);
        line++;
    }
    if (!n) {
        line_text(ZF_UI, P, y, w, C(ZC_DIM), st_files || st_bad ? "No events" :
                  "No events (no calendars in ~/.local/share/calendar)");
        line = 1;
    }
    if ((st_bad || st_full) && line < NEV) {
        char t[64];
        snprintf(t, sizeof t, st_full ? "%d events left out (too many)" : "%d calendar files not read",
                 st_full ? st_full : st_bad);
        line_text(ZF_SMALL, P, y + line * LH, w, C(ZC_WARN), t);
    }
    #undef o
}
static void draw_grid(void)
{
    for (int r = 0; r < 6; r++)
        draw_week(r);
    for (int i = 0; i < 42; i++)
        draw_cell(i);
}
static void draw_all(void)
{
    zt_fill(cwin, 0, 0, pw, ph, C(ZC_FIELD));
    zt_part(cwin, ZP_MENU, 0, 0, pw, ph);
    int U = zt_th.unit > 0 ? zt_th.unit : 4;   /* (the inside one colour: the menu picture's may differ) */
    zt_fill(cwin, U, U, pw - 2 * U, ph - 2 * U, C(ZC_FIELD));
    for (int b = 0; b < B_N; b++)
        draw_btn(b);
    draw_title();
    draw_wdays();
    draw_grid();
    draw_day();
    draw_events();
}

/* ---- the month and the choice ---- */
static int ask_marks(void);
static void ask_day(void);
static void month_set(int y, int m)
{
    vy = y;
    vm = m;
    long first = zc_days(y, m, 1);
    grid0 = first - (zc_wday(first) - clock_cfg.wstart + 7) % 7;
    if (!ask_marks())
        memset(marks, 0, sizeof marks);
}
static void say_sel(void)
{
    if (verbose) {
        int y, m, d;
        zc_civil(sel, &y, &m, &d);
        dprintf(1, "zenith: calendar %04d-%02d shown, day %04d-%02d-%02d chosen, %d events\n", vy, vm, y, m, d,
                st_state == 2 ? nall : 0);
    }
}
static void choose(long day)            /* a day chosen: the same month draws two cells, another the grid */
{
    int y, m, d;
    zc_civil(day, &y, &m, &d);
    long old = sel;
    sel = day;
    if (y != vy || m != vm) {
        month_set(y, m);
        draw_title();
        draw_grid();
    } else {
        if (old >= grid0 && old < grid0 + 42)
            draw_cell((int)(old - grid0));
        draw_cell((int)(day - grid0));
    }
    ask_day();
    draw_day();
    draw_btn(B_TODAY);
    draw_events();
    dpy_flush();
    say_sel();
}
static void move_months(int dm)         /* a month or year away: the same day of the month (or its last) */
{
    int y, m, d;
    zc_civil(sel, &y, &m, &d);
    long mi = (long)y * 12 + (m - 1) + dm;
    if (mi < 1601 * 12 || mi > 2105 * 12)
        return;
    y = (int)(mi / 12);
    m = (int)(mi % 12) + 1;
    if (d > zc_mdays(y, m)) d = zc_mdays(y, m);
    choose(zc_days(y, m, d));
}

/* ---- the helper: /lib/zenith/calday reads ~/.local/share/calendar (6.5, 10.3) ---- */
static void helper_end(void)
{
    if (hin >= 0) sys_close(hin);
    if (hout >= 0) sys_close(hout);
    if (hpid > 0) {
        sys_killsig(hpid, SIGTERM);
        sys_wait(hpid);
    }
    hin = hout = hpid = -1;
    hn = 0;
}
static void helper_start(void)
{
    int a[2], b[2];
    if (sys_pipe(a) < 0)
        return;
    if (sys_pipe(b) < 0) {
        sys_close(a[0]);
        sys_close(a[1]);
        return;
    }
    char *av[] = { "/lib/zenith/calday", clock_cfg.tzname, 0 };
    int io[3] = { a[0], b[1], 2 };
    hpid = sys_spawn(av[0], av, io);
    sys_close(a[0]);
    sys_close(b[1]);
    hin = a[1];
    hout = b[0];
    if (hpid < 0) {
        dprintf(2, "zenith: /lib/zenith/calday: %s\n", zstrerror(hpid) ? zstrerror(hpid) : "cannot be started");
        helper_end();
    }
}
/* the helper's next line into hbuf (0-ended, no newline) -> 1, 0 nothing within ticks or it ended (then: no helper) */
static int helper_line(int ticks)
{
    u32 t0 = sys_ticks();
    for (;;) {
        for (int i = 0; i < hn; i++)
            if (hbuf[i] == '\n') {
                memcpy(lastline, hbuf, (u32)i);
                lastline[i] = 0;
                hn -= i + 1;
                memmove(hbuf, hbuf + i + 1, (u32)hn);
                return 1;
            }
        if (hout < 0 || hn == (int)sizeof hbuf)
            break;
        int left = ticks - (int)(sys_ticks() - t0);
        struct pollfd p = { hout, POLLIN, 0 };
        if (left <= 0 || sys_evwait(&p, 1, left) <= 0)
            break;
        int r = sys_read(hout, hbuf + hn, (u32)(sizeof hbuf - (u32)hn));
        if (r <= 0)
            break;
        hn += r;
    }
    helper_end();
    st_state = 3;
    return 0;
}
static int ask(const char *req)          /* a request written -> 1, 0 (no helper) */
{
    int n = (int)strlen(req);
    if (hin < 0 || sys_write(hin, req, (u32)n) != n) {
        helper_end();
        st_state = 3;
        return 0;
    }
    return 1;
}
/* the helper's first line "s FILES EVENTS NOTREAD LEFTOUT MS": the counts kept, lastline left holding the MS -> 0, -1 */
static int sscanf_s(char *l)
{
    if (l[0] != 's')
        return -1;
    char *e;
    st_files = (int)strtol(l + 1, &e, 10);
    st_events = (int)strtol(e, &e, 10);
    st_bad = (int)strtol(e, &e, 10);
    st_full = (int)strtol(e, &e, 10);
    while (*e == ' ') e++;
    memmove(l, e, strlen(e) + 1);
    return 0;
}
static int ask_marks(void)               /* the grid's marks from the helper -> 1, 0 none */
{
    char r[32];
    if (st_state != 2)
        return 0;
    snprintf(r, sizeof r, "m %ld 42\n", grid0);
    if (!ask(r) || !helper_line(500) || lastline[0] != 'm' || strlen(lastline) != 44)
        return 0;
    for (int i = 0; i < 42; i++)
        marks[i] = lastline[2 + i] == '1';
    return 1;
}
static void ask_day(void)                /* the chosen day's events from the helper */
{
    char r[32];
    nocc = nall = 0;
    if (st_state != 2)
        return;
    snprintf(r, sizeof r, "d %ld %d\n", sel, NOCC);
    if (!ask(r) || !helper_line(500) || lastline[0] != 'd')
        return;
    nall = atoi(lastline + 2);
    for (int i = 0; i < nall && i < NOCC; i++) {
        if (!helper_line(500) || lastline[0] != 'e')
            return;
        char *p = lastline + 2, *e;
        occ[i].allday = (unsigned char)strtol(p, &e, 10);
        occ[i].start = strtol(e, &e, 10);
        occ[i].end = strtol(e, &e, 10);
        if (*e == ' ') e++;
        snprintf(occ[i].sum, sizeof occ[i].sum, "%s", e);
        nocc = i + 1;
    }
}

/* ---- opening and closing ---- */
void cal_close(void)
{
    if (!cwin)
        return;
    dpy_destroy(cwin);
    cwin = 0;
    helper_end();
    st_state = 0;
    nocc = nall = 0;
    hot = down = -1;
    if (verbose)
        dprintf(1, "zenith: calendar closed\n");
    struct zw *w = zw_get(back_focus);
    focus_win(w && !w->min && w->ws == cur_ws ? back_focus : 0);
    if (!w)
        focus_other(0);
}
void cal_open(int right)                /* under the panel, its right edge at `right` (the clock's) */
{
    if (cwin)
        return;
    menu_close();
    if (!kloaded) {
        keys_load(&K, cal_keys_def, sizeof cal_keys_def - 1, "zenith-clock");
        if (K.bad[0])
            dprintf(2, "zenith: ~/.config/zenith-clock/%s\n", K.bad);
        kloaded = 1;
    }
    layout();
    have_prog = has_prog();
    showkeys = 0;
    today = sel = now_local();
    int y, m, d;
    zc_civil(today, &y, &m, &d);
    st_state = 1;
    nocc = nall = 0;
    month_set(y, m);
    helper_start();                     /* (it reads the calendars while the grid is drawn) */
    px = (right - pw) & ~7;
    if (px + pw > dpy_w) px = (dpy_w - pw) & ~7;
    if (px < 0) px = 0;
    py = zt_lk.panel_pos ? panel_y - ph : panel_h;     /* (D112 step 6: over a panel at the bottom) */
    back_focus = focus_id;
    cwin = dpy_window(WK_OVERLAY, "Calendar", px, py, pw, ph, WF_MOTION);
    if (cwin < 0) {
        dprintf(2, "zenith: the calendar's window: %s\n", zstrerror(cwin) ? zstrerror(cwin) : "refused");
        cwin = 0;
        return;
    }
    if (verbose)
        dprintf(1, "zenith: calendar open at %d %d %d %d, %04d-%02d-%02d, week %d\n", px, py, pw, ph, y, m, d,
                zc_week(today, clock_cfg.wstart));
}
void cal_toggle(int right) { if (cwin) cal_close(); else cal_open(right); }
void cal_poll(void)                     /* after each pass: the helper heard once the grid is on the screen */
{
    if (!cwin || st_state != 1)
        return;
    if (hpid < 0 || !helper_line(3000)) {  /* (30 s: a large store on a 68020) */
        st_state = 3;
        dprintf(2, "zenith: the calendars: /lib/zenith/calday %s\n", hpid < 0 ? "did not start" : "did not answer");
    } else if (sscanf_s(lastline) < 0) {
        st_state = 3;
    } else {
        st_state = 2;
        if (verbose)
            dprintf(1, "zenith: calendar read %d files, %d events, %d not read, in %s ms (calday)\n", st_files,
                    st_events, st_bad, lastline);
    }
    ask_day();
    month_set(vy, vm);                  /* (the marks) */
    draw_grid();
    draw_events();
    dpy_flush();
    say_sel();
}
void cal_tick(void)                     /* the day changed while open: today moves */
{
    if (!cwin)
        return;
    long t = now_local();
    if (t == today)
        return;
    long old = today;
    today = t;
    if (old >= grid0 && old < grid0 + 42) draw_cell((int)(old - grid0));
    if (t >= grid0 && t < grid0 + 42) draw_cell((int)(t - grid0));
    dpy_flush();
}

/* ---- input ---- */
static void act(int a, const char *arg)
{
    int n = arg && arg[0] ? atoi(arg) : 1;
    switch (a) {
    case K_DAY: choose(sel + n); break;
    case K_WEEK: choose(sel + 7 * n); break;
    case K_MONTH: move_months(n); break;
    case K_YEAR: move_months(12 * n); break;
    case K_TODAY: choose(now_local()); break;
    case K_CLOSE: cal_close(); break;
    case K_KEYS:
        showkeys = !showkeys;
        draw_events();
        dpy_flush();
        break;
    case K_OPEN:
        if (have_prog) {
            int y, m, d;
            char c[64];
            zc_civil(sel, &y, &m, &d);
            snprintf(c, sizeof c, "zenith-calendar -d %04d-%02d-%02d", y, m, d);
            cal_close();
            run(c);
        }
        break;
    }
}
static void press(int t)
{
    if (t >= 100) {
        showkeys = 0;
        choose(grid0 + (t - 100));
        return;
    }
    switch (t) {
    case B_PY: move_months(-12); break;
    case B_PM: move_months(-1); break;
    case B_NM: move_months(1); break;
    case B_NY: move_months(12); break;
    case B_TODAY: act(K_TODAY, 0); break;
    case B_OPEN: act(K_OPEN, 0); break;
    }
}
static void hover(int t)
{
    if (t == hot)
        return;
    int old = hot;
    hot = t;
    if (old >= 100) draw_cell(old - 100);
    else if (old >= 0) draw_btn(old);
    if (t >= 100) draw_cell(t - 100);
    else if (t >= 0) draw_btn(t);
    dpy_flush();
}
void cal_event(const struct dpyev *e)
{
    if (!cwin || (int)e->win != cwin)
        return;
    switch (e->type) {
    case EV_EXPOSE:
        dpy_clip_base(cwin, e->x, e->y, e->w, e->h);
        draw_all();
        dpy_clip_base(cwin, 0, 0, 0, 0);
        dpy_flush();
        break;
    case EV_MOTION:
        hover(target(e->x, e->y));
        break;
    case EV_BUTTON: {
        int t = target(e->x, e->y);
        if ((e->code & 0x7F) != 1)
            break;
        if (!(e->code & 0x80)) {
            down = t;
            if (t >= 0 && t < 100) draw_btn(t), dpy_flush();
            break;
        }
        int was = down;
        down = -1;
        if (was >= 0 && was < 100) draw_btn(was);
        if (t >= 0 && t == was)
            press(t);
        else
            dpy_flush();
        break;
    }
    case EV_KEY: {
        if (e->code & 0x80)
            break;
        int k = keys_code(e), d = keys_wheel(e);
        if (d)                          /* (D135) the wheel: a month a step */
            move_months(d / 3);
        if (!k)
            break;
        const struct kbind *b;
        if (kprefix) {
            b = keys_find(&K, kprefix, k);
            kprefix = 0;
        } else if (keys_prefix(&K, k)) {
            kprefix = k;
            break;
        } else
            b = keys_find(&K, k, 0);
        if (b && b->act)
            act(b->act, b->arg);
        break;
    }
    case EV_CLOSE:
        cal_close();
        break;
    }
}
