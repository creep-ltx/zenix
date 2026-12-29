/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-calendar: Zenith Calendar (DESIGN D80, docs/d80-calendar.md; docs/man/zenith-calendar.txt). One window: a
 * month grid, a week or a day of hours (a kit canvas drawn here), the toolbar, an inline bar and a password row. The
 * events are D73's store (~/.local/share/calendar) read by ics.c, shown in the panel clock's time zone; an event is
 * changed by the event window (zcedit.c, net/cal/ical.c); the sync is calsync -Z, a helper started while it runs, so
 * the network code is in memory only then and the window keeps drawing (docs/d80-calendar.md 3, 8). */
#include "zcal.h"

static const char USAGE[] = "usage: zenith-calendar [-v] [-d YYYY-MM-DD] [-at X Y] [-size W H]\n"
                            "       zenith-calendar -K\n";
struct zcal zk_cal[ZK_NCAL];
int zk_ncal, zk_nfile, zk_verbose, zk_defcal;
struct zfile *zk_file;
struct ics_store zk_st;
struct zc_cfg zk_clock;
char zk_store[ZPATH_MAX];

/* ---- the keys (~/.config/zenith-calendar/keys) ---- */
static const char *const actname[A_N] = { "none", "day", "week", "prev", "next", "today", "month", "weekview", "dayview",
                                          "new", "edit", "delete", "sync", "scroll", "quit", "help", "save", "cancel",
                                          "calendars" };
static const char defkeys[] =
    "# zenith-calendar's keys (docs/man/zenith-calendar.txt): KEYS ACTION [COUNT], one a line; ACTION none takes a key away.\n[main]\n"
    "<Left> day -1\n<Right> day 1\n<Up> week -1\n<Down> week 1\n<S-Left> prev\n<S-Right> next\nt today\n"
    "m month\nw weekview\nd dayview\nn new\n<C-n> new\n<Return> edit\n<Del> delete\n<F5> sync\nc calendars\n<C-q> quit\n<C-w> quit\n"
    "<F1> help\n<Help> help\n# in week and day: Up and Down scroll the hours instead\n# in the event window\n<C-s> save\n<Esc> cancel\n";
static struct kbind binds[48];
struct keyset zk_keys = { actname, A_N, binds, 0, 48, "" };

/* ---- saying things ---- */
void zk_vsay(const char *fmt, ...)
{
    if (!zk_verbose) return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}
static struct zt_w *bar;
void zk_say(int kind, const char *fmt, ...)
{
    char b[240];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (bar) {
        zt_info(bar, kind, b, 0, 0, 0);
        if (kind == ZTI_OK) zt_info_timeout(bar, 400);
    }
    zk_vsay("bar %s", b);
}

/* ---- times as the clock shows them ---- */
void zk_dtext(char *o, int cap, long day)
{
    int y, m, d;
    zc_civil(day, &y, &m, &d);
    snprintf(o, (u32)cap, "%04d-%02d-%02d", y, m, d);
}
void zk_ttext(char *o, int cap, long sec) { zc_time(&zk_clock, sec, 0, o, cap); }
static int num(const char **s, int max, long *v)
{
    long n = 0;
    int k = 0;
    while (**s >= '0' && **s <= '9' && k < max) n = n * 10 + (*(*s)++ - '0'), k++;
    *v = n;
    return k;
}
int zk_dparse(const char *s, long *day)
{
    long y, m, d;
    while (*s == ' ') s++;
    if (num(&s, 4, &y) != 4 || *s++ != '-' || !num(&s, 2, &m) || *s++ != '-' || !num(&s, 2, &d)) return -1;
    while (*s == ' ') s++;
    if (*s || m < 1 || m > 12 || d < 1 || d > zc_mdays((int)y, (int)m) || y < 1900 || y > 2100) return -1;
    *day = zc_days((int)y, (int)m, (int)d);
    return 0;
}
int zk_tparse(const char *s, long *sec)
{
    long h, m = 0;
    while (*s == ' ') s++;
    if (!num(&s, 2, &h)) return -1;
    if (*s == ':' || *s == '.') { s++; if (num(&s, 2, &m) != 2) return -1; }
    while (*s == ' ') s++;
    int pm = -1;
    if ((s[0] == 'a' || s[0] == 'A' || s[0] == 'p' || s[0] == 'P') && (s[1] == 'm' || s[1] == 'M')) {
        pm = s[0] == 'p' || s[0] == 'P';
        s += 2;
    }
    while (*s == ' ') s++;
    if (*s || m > 59) return -1;
    if (pm >= 0) {
        if (h < 1 || h > 12) return -1;
        h = h % 12 + (pm ? 12 : 0);
    } else if (h > 23)
        return -1;
    *sec = h * 3600 + m * 60;
    return 0;
}

/* ---- the store ---- */
static const unsigned palette[8] = { 0x3A7BD5, 0xD5553A, 0x2FA36B, 0x9B59B6, 0xE0A030, 0x1ABC9C, 0xC0392B, 0x7F8C8D };
void zk_path(char *p, int cap, int cal, const char *name)
{
    if (cal >= 0 && cal < zk_ncal && !zk_cal[cal].other) snprintf(p, (u32)cap, "%s/%s/%s", zk_store, zk_cal[cal].folder, name);
    else snprintf(p, (u32)cap, "%s/%s", zk_store, name);
}
int zk_cal_of_file(int f) { return f >= 0 && f < zk_nfile ? zk_file[f].cal : -1; }
int zk_writable(int cal) { return cal >= 0 && cal < zk_ncal && !zk_cal[cal].readonly && !zk_cal[cal].sub && !zk_cal[cal].other; }
static int is_ics(const char *n)
{
    int l = (int)strlen(n);
    return l > 4 && l < 64 && !strcmp(n + l - 4, ".ics") && n[0] != '.';
}
static char *small_file(int cal, const char *leaf)
{
    char p[ZPATH_MAX];
    zk_path(p, sizeof p, cal, leaf);
    char *t = zslurp(p, 4096, 0);
    if (t) { char *e = strchr(t, '\n'); if (e) *e = 0; }
    return t;
}
static int nbad, nleft, store_ms;      /* files not read; files past the most events (and events, zk_st.full) */
static void add_file(int cal, const char *name)
{
    if (zk_st.n >= ICS_MAXEV) { nleft++; return; }
    if (zk_nfile % 64 == 0) {
        struct zfile *n = realloc(zk_file, (u32)(zk_nfile + 64) * sizeof *n);
        if (!n) { nbad++; return; }
        zk_file = n;
    }
    char p[ZPATH_MAX];
    zk_path(p, sizeof p, cal, name);
    u32 len;
    char *t = zslurp(p, CAL_EVMAX, &len);
    if (!t) { nbad++; return; }
    zk_st.src = (unsigned short)zk_nfile;
    zk_file[zk_nfile].cal = (unsigned short)cal;
    snprintf(zk_file[zk_nfile].name, sizeof zk_file[0].name, "%s", name);
    zk_nfile++;
    if (ics_parse(&zk_st, t, len) < 0) nbad++;
    free(t);
}
static void read_cal(int cal)
{
    char p[ZPATH_MAX];
    zk_path(p, sizeof p, cal, "");
    struct zdir *d = zdir_open(p);
    const struct udirx *x;
    while (d && (x = zdir_next(d)))
        if (x->type != 2 && is_ics(x->name)) add_file(cal, x->name);
    if (d) zdir_close(d);
}
static void make_personal(void)
{
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%s/personal", zk_store);
    sys_mkdir(p);
    snprintf(p, sizeof p, "%s/personal/displayname", zk_store);
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd >= 0) { sys_write(fd, "Personal\n", 9); sys_close(fd); }
    snprintf(p, sizeof p, "%s/personal/color", zk_store);
    fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd >= 0) { sys_write(fd, "#3A7BD5\n", 8); sys_close(fd); }
    zk_vsay("made the calendar personal");
}
static char defname[80];               /* the setting "calendar FOLDER" */
static int mk(const char *p) { return sys_mkdir(p); }
static void read_store(void)
{
    u32 t0 = sys_hrtime();
    ics_free(&zk_st);
    free(zk_file);
    zk_file = 0;
    zk_nfile = zk_ncal = nbad = nleft = 0;
    for (int pass = 0; pass < 2; pass++) {
        struct zdir *d = zdir_open(zk_store);
        const struct udirx *x;
        int top = 0;
        while (d && (x = zdir_next(d)) && zk_ncal < ZK_NCAL) {
            if (x->name[0] == '.' || strlen(x->name) >= sizeof zk_cal[0].folder) continue;
            if (x->type == 2) {
                struct zcal *c = &zk_cal[zk_ncal];
                memset(c, 0, sizeof *c);
                snprintf(c->folder, sizeof c->folder, "%s", x->name);
                zk_ncal++;
            } else if (is_ics(x->name))
                top = 1;
        }
        if (d) zdir_close(d);
        if (zk_ncal || pass) {
            if (top && zk_ncal < ZK_NCAL) {     /* (the .ics files right in the store: shown, not changed here) */
                struct zcal *c = &zk_cal[zk_ncal++];
                memset(c, 0, sizeof *c);
                c->other = c->readonly = 1;
                snprintf(c->name, sizeof c->name, "Other");
            }
            break;
        }
        cal_mkdirs(zk_store, mk);
        make_personal();
    }
    /* their names, colours and kinds, sorted by name */
    for (int i = 0; i < zk_ncal; i++) {
        struct zcal *c = &zk_cal[i];
        if (c->other) { c->colour = palette[7]; continue; }
        char *n = small_file(i, "displayname"), *col = small_file(i, "color"), *st = small_file(i, ".caldav");
        snprintf(c->name, sizeof c->name, "%s", n && *n ? n : c->folder);
        for (char *q = c->name; *q; q++) if ((unsigned char)*q < 32) *q = ' ';
        c->colour = palette[i % 8];
        if (col && col[0] == '#' && strlen(col) >= 7) c->colour = (unsigned)strtoul(col + 1, 0, 16) & 0xFFFFFF;
        free(n);
        free(col);
        free(st);
        char p[ZPATH_MAX];
        zk_path(p, sizeof p, i, ".caldav");
        char *s = zslurp(p, 1u << 20, 0);
        if (s) {
            c->synced = 1;
            c->sub = strstr(s, "\nkind subscription") != 0;
            c->readonly = c->sub || strstr(s, "\nreadonly 1") != 0;
            free(s);
        }
    }
    for (int i = 1; i < zk_ncal; i++)
        for (int j = i; j > 0 && (zk_cal[j - 1].other || (!zk_cal[j].other && strcmp(zk_cal[j - 1].name, zk_cal[j].name) > 0)); j--) {
            struct zcal t = zk_cal[j];
            zk_cal[j] = zk_cal[j - 1];
            zk_cal[j - 1] = t;
        }
    ics_init(&zk_st);
    for (int i = 0; i < zk_ncal; i++) {
        if (zk_cal[i].other) {
            struct zdir *d = zdir_open(zk_store);
            const struct udirx *x;
            while (d && (x = zdir_next(d))) if (x->type != 2 && is_ics(x->name)) add_file(i, x->name);
            if (d) zdir_close(d);
        } else
            read_cal(i);
    }
    ics_done(&zk_st);
    zk_defcal = -1;
    for (int i = 0; i < zk_ncal; i++) if (zk_writable(i) && !strcmp(zk_cal[i].folder, defname)) zk_defcal = i;
    for (int i = 0; i < zk_ncal && zk_defcal < 0; i++) if (zk_writable(i)) zk_defcal = i;
    store_ms = (int)((sys_hrtime() - t0) / 709u);
    zk_vsay("store read: %d calendars, %d files, %d events, %d not read, %d ms", zk_ncal, zk_nfile, zk_st.n, nbad, store_ms);
}

/* ---- the view ---- */
enum { V_MONTH, V_WEEK, V_DAY };
static int view = V_MONTH, top_hour = 8;
static long sel, today, seltime = -1;
static struct zt_win *win;
static struct zt_w *cv, *seg, *title, *status, *tb_new, *tb_sync, *tb_today, *tb_prev, *tb_next;
static char titletext[80], stext[160];
static struct ics_span *occ;
static int nocc, occcap, occ_day0 = 1 << 30, occ_n;
static long first_day(void)             /* the view's first day */
{
    int ws = zk_clock.wstart;
    if (view == V_DAY) return sel;
    if (view == V_WEEK) return sel - (zc_wday(sel) - ws + 7) % 7;
    int y, m, d;
    zc_civil(sel, &y, &m, &d);
    long f = zc_days(y, m, 1);
    return f - (zc_wday(f) - ws + 7) % 7;
}
static int view_days(void) { return view == V_MONTH ? 42 : view == V_WEEK ? 7 : 1; }
static long occ_start_day(const struct ics_span *o) { return o->allday ? (long)o->a : zc_day(o->a); }
static int occ_cmp(const void *a, const void *b)
{
    const struct ics_span *x = a, *y = b;
    long dx = occ_start_day(x), dy = occ_start_day(y);
    if (dx != dy) return dx < dy ? -1 : 1;
    if (x->allday != y->allday) return x->allday ? -1 : 1;
    if (x->a != y->a) return x->a < y->a ? -1 : 1;
    return strcmp(zk_st.ev[x->ev].sum, zk_st.ev[y->ev].sum);
}
static void on_occ(void *u, const struct ics_span *o)
{
    (void)u;
    if (nocc == occcap) {
        int nc = occcap ? occcap * 2 : 128;
        if (nc > 4000) return;
        struct ics_span *n = realloc(occ, (u32)nc * sizeof *n);
        if (!n) return;
        occ = n;
        occcap = nc;
    }
    occ[nocc++] = *o;
}
static void expand(int force)           /* the occurrences of the view's days (kept until the range changes) */
{
    long d0 = first_day();
    int n = view_days();
    if (!force && d0 == occ_day0 && n == occ_n) return;
    occ_day0 = d0;
    occ_n = n;
    nocc = 0;
    u32 t0 = sys_hrtime();
    ics_span(&zk_st, &zk_clock.tz, d0, n, on_occ, 0);
    if (nocc > 1) qsort(occ, (u32)nocc, sizeof *occ, occ_cmp);
    zk_vsay("view %s from %ld: %d occurrences in %u ms", view == V_MONTH ? "month" : view == V_WEEK ? "week" : "day", d0, nocc,
            (sys_hrtime() - t0) / 709u);
}
static int on_day(const struct ics_span *o, long day)
{
    if (o->allday) return o->a <= day && day < o->b;
    zc_t s = (zc_t)day * 86400, e = s + 86400;
    return (o->a < e && o->b > s) || (o->a == o->b && o->a >= s && o->a < e);
}
static unsigned colour_of(const struct ics_span *o)
{
    int c = zk_cal_of_file(zk_st.ev[o->ev].src);
    return c >= 0 ? zk_cal[c].colour : palette[0];
}
static unsigned ink_on(unsigned rgb)    /* black or white text on a colour */
{
    unsigned l = ((rgb >> 16 & 255) * 299 + (rgb >> 8 & 255) * 587 + (rgb & 255) * 114) / 1000;
    return l > 150 ? 0x000000 : 0xFFFFFF;
}

/* ---- drawing ---- */
static int ty(int f, int y, int h)
{
    int cap = (zt_font[f].baseline * 3 + 2) / 4;
    return y + (h + cap) / 2 - zt_font[f].baseline;
}
static int fitn(int f, const char *s, int n, int w)     /* the bytes of s (whole characters) that fit in w pixels */
{
    if (w <= 0) return 0;
    if (zt_textw(f, s, n) <= w) return n;
    int k = 0;
    while (k < n) {
        int j = k + 1;
        while (j < n && ((unsigned char)s[j] & 0xC0) == 0x80) j++;
        if (zt_textw(f, s, j) > w) break;
        k = j;
    }
    return k;
}
static void text_in(int id, int f, int x, int y, int w, int h, unsigned fg, const char *s)   /* cut with "…" */
{
    int n = (int)strlen(s), k = fitn(f, s, n, w);
    if (k < n) {
        int ell = zt_textw(f, "\xe2\x80\xa6", 3);
        k = fitn(f, s, n, w - ell);
        while (k > 0 && s[k - 1] == ' ') k--;
        if (k <= 0) return;
        char b[128];
        if (k > (int)sizeof b - 4) k = sizeof b - 4;
        memcpy(b, s, (u32)k);
        memcpy(b + k, "\xe2\x80\xa6", 3);
        zt_text(id, f, x, ty(f, y, h), fg, -1, b, k + 3);
        return;
    }
    if (k > 0) zt_text(id, f, x, ty(f, y, h), fg, -1, s, k);
}
struct hit { short x, y, w, h; int occ; };
static struct hit hits[400];
static int nhit;
static void hit_add(int x, int y, int w, int h, int o)
{
    if (nhit < (int)(sizeof hits / sizeof *hits)) hits[nhit++] = (struct hit){ (short)x, (short)y, (short)w, (short)h, o };
}
/* the month's geometry */
static int g_wk, g_wkn, g_cw, g_ch, g_hr;
static void month_geom(struct zt_w *w)
{
    g_wkn = zk_clock.week ? zt_textw(ZF_SMALL, "53", 2) + zt_px(4) : 0;   /* the week numbers' own gutter */
    g_hr = zt_font[ZF_SMALL].height + zt_px(2);
    g_cw = (w->w - g_wkn) / 7;
    g_wk = w->w - 7 * g_cw;             /* (the gutter takes the remainder: the last day reaches the edge) */
    g_ch = (w->h - g_hr) / 6;
}
static void cell_rect(struct zt_w *w, int i, int *x, int *y)
{
    *x = w->x + g_wk + (i % 7) * g_cw;
    *y = w->y + g_hr + (i / 7) * g_ch;
}
static void paint_month(struct zt_w *w, int id)
{
    month_geom(w);
    long d0 = first_day();
    int sy, sm, sd;
    zc_civil(sel, &sy, &sm, &sd);
    unsigned field = zt_th.col[ZC_FIELD], text = zt_th.col[ZC_FIELD_TEXT], dim = zt_th.col[ZC_DIM], line = zt_th.col[ZC_BORDER];
    zt_fill(id, w->x, w->y, w->w, w->h, field);
    for (int c = 0; c < 7; c++) {       /* the weekday names */
        const char *n = zc_wdname[(zk_clock.wstart + c) % 7];
        int k = g_cw > zt_textw(ZF_SMALL, n, (int)strlen(n)) + zt_px(4) ? (int)strlen(n) : 3;
        zt_text(id, ZF_SMALL, w->x + g_wk + c * g_cw + zt_px(2), ty(ZF_SMALL, w->y, g_hr), dim, -1, n, k);
    }
    zt_fill(id, w->x, w->y + g_hr - 1, w->w, 1, line);
    int lh = zt_font[ZF_SMALL].height + 1, nh = zt_font[ZF_UI].height + zt_px(1);
    for (int i = 0; i < 42; i++) {
        long day = d0 + i;
        int x, y, yy, mm, dd;
        cell_rect(w, i, &x, &y);
        zc_civil(day, &yy, &mm, &dd);
        int issel = day == sel, other = mm != sm;
        if (issel) zt_fill(id, x + 1, y + 1, g_cw - 1, g_ch - 1, zt_th.col[ZC_SELECT]);
        unsigned fg = issel ? zt_th.col[ZC_SELECT_TEXT] : other ? dim : text;
        char b[48];
        int n = snprintf(b, sizeof b, "%d", dd);
        if (day == today) {             /* today: the accent's ring around its number */
            int tw = zt_textw(ZF_BOLD, b, n) + zt_px(2);
            zt_fill(id, x + zt_px(1), y + zt_px(1), tw + zt_px(1), nh, zt_th.col[ZC_ACCENT]);
            zt_text(id, ZF_BOLD, x + zt_px(1) + zt_px(1), ty(ZF_BOLD, y + zt_px(1), nh), zt_th.col[ZC_ACCENT_TEXT], -1, b, n);
        } else
            zt_text(id, ZF_UI, x + zt_px(2), ty(ZF_UI, y + zt_px(1), nh), fg, -1, b, n);
        if (i % 7 == 0 && g_wkn) {     /* the week number in its gutter, right-aligned against the day */
            n = snprintf(b, sizeof b, "%d", zc_week(day, zk_clock.wstart));
            zt_text(id, ZF_SMALL, x - zt_px(2) - zt_textw(ZF_SMALL, b, n), ty(ZF_SMALL, y + zt_px(1), nh), dim, -1, b, n);
        }
        /* the day's events: as many lines as fit, "+N more" */
        int room = (g_ch - nh - zt_px(2)) / lh, cnt = 0, shown = 0;
        for (int k = 0; k < nocc; k++) if (on_day(&occ[k], day)) cnt++;
        if (room < 1 && cnt) {          /* (a small screen: a dot) */
            zt_fill(id, x + g_cw - zt_px(3), y + zt_px(2), zt_px(2), zt_px(2), zt_th.col[ZC_ACCENT]);
            continue;
        }
        int ly = y + nh + zt_px(2);
        for (int k = 0; k < nocc && shown < room; k++) {
            if (!on_day(&occ[k], day)) continue;
            if (shown == room - 1 && cnt > room) {
                n = snprintf(b, sizeof b, "+%d more", cnt - shown);
                zt_text(id, ZF_SMALL, x + zt_px(2), ty(ZF_SMALL, ly, lh), issel ? fg : dim, -1, b, n);
                break;
            }
            const struct ics_span *o = &occ[k];
            unsigned col = colour_of(o);
            int bx = x + zt_px(1), bw = g_cw - zt_px(2);
            if (o->allday) {
                zt_fill(id, bx, ly, bw, lh - 1, col);
                text_in(id, ZF_SMALL, bx + zt_px(1), ly, bw - zt_px(2), lh, ink_on(col), zk_st.ev[o->ev].sum);
            } else {
                zt_fill(id, bx, ly + 1, zt_px(1), lh - 3, col);
                char t[16];
                zk_ttext(t, sizeof t, (long)(o->a - (zc_t)zc_day(o->a) * 86400));
                n = snprintf(b, sizeof b, "%s %s", o->a < (zc_t)day * 86400 ? "..." : t, zk_st.ev[o->ev].sum);
                text_in(id, ZF_SMALL, bx + zt_px(2), ly, bw - zt_px(3), lh, fg, b);
            }
            hit_add(bx, ly, bw, lh, k);
            ly += lh;
            shown++;
        }
    }
    for (int r = 1; r < 6; r++) zt_fill(id, w->x + g_wk, w->y + g_hr + r * g_ch, 7 * g_cw, 1, line);
    for (int c = 1; c < 7; c++) zt_fill(id, w->x + g_wk + c * g_cw, w->y + g_hr, 1, 6 * g_ch, line);
}
/* the week's (and the day's) geometry */
static int k_gw, k_hh, k_ah, k_nall, k_gy, k_rh, k_vis, k_colw;
static void week_geom(struct zt_w *w)
{
    int n = view_days();
    long d0 = first_day();
    k_gw = zt_textw(ZF_SMALL, zk_clock.h12 ? "12 PM" : "00:00", 5) + zt_px(4);
    k_hh = zt_font[ZF_UI].height + zt_px(3);
    k_ah = zt_font[ZF_SMALL].height + zt_px(1);
    k_nall = 0;
    for (int d = 0; d < n; d++) {
        int c = 0;
        for (int k = 0; k < nocc; k++) if (occ[k].allday && on_day(&occ[k], d0 + d)) c++;
        if (c > k_nall) k_nall = c;
    }
    if (k_nall > 3) k_nall = 3;
    k_gy = w->y + k_hh + k_nall * k_ah + (k_nall ? zt_px(1) : 0);
    k_rh = zt_font[ZF_SMALL].height * 2 + zt_px(2);
    k_vis = (w->y + w->h - k_gy) / k_rh;
    if (k_vis >= 24) { k_vis = 24; k_rh = (w->y + w->h - k_gy) / 24; }
    if (k_vis < 1) k_vis = 1;
    if (top_hour > 24 - k_vis) top_hour = 24 - k_vis;
    if (top_hour < 0) top_hour = 0;
    k_colw = (w->w - k_gw) / n;
    k_gw = w->w - n * k_colw;           /* (the remainder to the hours' gutter: the last day reaches the edge) */
}
static void paint_week(struct zt_w *w, int id)
{
    week_geom(w);
    int n = view_days();
    long d0 = first_day();
    unsigned field = zt_th.col[ZC_FIELD], text = zt_th.col[ZC_FIELD_TEXT], dim = zt_th.col[ZC_DIM], line = zt_th.col[ZC_BORDER];
    zt_fill(id, w->x, w->y, w->w, w->h, field);
    char b[80];
    for (int d = 0; d < n; d++) {       /* the days' heads */
        long day = d0 + d;
        int x = w->x + k_gw + d * k_colw, y0, m, dd;
        zc_civil(day, &y0, &m, &dd);
        if (n == 1) zc_datestr(&zk_clock, day, 1, b, sizeof b);
        else snprintf(b, sizeof b, "%.3s %d", zc_wdname[zc_wday(day)], dd);
        if (day == sel && n > 1) zt_fill(id, x + 1, w->y, k_colw - 1, k_hh - 1, zt_th.col[ZC_SELECT]);
        text_in(id, day == today ? ZF_BOLD : ZF_UI, x + zt_px(2), w->y, k_colw - zt_px(3), k_hh,
                day == today ? zt_th.col[ZC_ACCENT] : day == sel && n > 1 ? zt_th.col[ZC_SELECT_TEXT] : text, b);
        /* the all-day strip */
        int row = 0, cnt = 0;
        for (int k = 0; k < nocc; k++) if (occ[k].allday && on_day(&occ[k], day)) cnt++;
        for (int k = 0; k < nocc && row < k_nall; k++) {
            const struct ics_span *o = &occ[k];
            if (!o->allday || !on_day(o, day)) continue;
            int y = w->y + k_hh + row * k_ah;
            if (row == k_nall - 1 && cnt > k_nall) {
                int m2 = snprintf(b, sizeof b, "+%d", cnt - row);
                zt_text(id, ZF_SMALL, x + zt_px(2), ty(ZF_SMALL, y, k_ah), dim, -1, b, m2);
                break;
            }
            unsigned col = colour_of(o);
            zt_fill(id, x + zt_px(1), y, k_colw - zt_px(2), k_ah - 1, col);
            text_in(id, ZF_SMALL, x + zt_px(2), y, k_colw - zt_px(4), k_ah, ink_on(col), zk_st.ev[o->ev].sum);
            hit_add(x + zt_px(1), y, k_colw - zt_px(2), k_ah - 1, k);
            row++;
        }
    }
    zt_fill(id, w->x, k_gy - 1, w->w, 1, line);
    for (int h = 0; h < k_vis; h++) {   /* the hours */
        int y = k_gy + h * k_rh;
        if (h) zt_fill(id, w->x + k_gw, y, w->w - k_gw, 1, line);
        zk_ttext(b, sizeof b, (top_hour + h) * 3600L);
        if (zk_clock.h12) {             /* ("9 AM": the minutes said nothing) */
            char *c = strchr(b, ':');
            if (c && c[1] == '0' && c[2] == '0') memmove(c, c + 3, strlen(c + 3) + 1);
        }
        zt_text(id, ZF_SMALL, w->x + zt_px(1), y + zt_px(1), dim, -1, b, (int)strlen(b));
    }
    for (int d = 0; d <= n; d++) zt_fill(id, w->x + k_gw + d * k_colw, w->y, 1, w->h, line);
    /* the timed events: boxes, side by side where they overlap */
    long tlo = top_hour * 3600L, thi = (top_hour + k_vis) * 3600L;
    for (int d = 0; d < n; d++) {
        long day = d0 + d;
        int x0 = w->x + k_gw + d * k_colw;
        int idx[64], col[64], ncol[64], m = 0;
        for (int k = 0; k < nocc && m < 64; k++) if (!occ[k].allday && on_day(&occ[k], day)) idx[m++] = k;
        for (int i = 0; i < m;) {       /* a cluster of overlapping ones: columns */
            zc_t cend = occ[idx[i]].b;
            int j = i, used = 0;
            zc_t ends[64];
            while (j < m && (j == i || occ[idx[j]].a < cend)) {
                int c = 0;
                while (c < used && ends[c] > occ[idx[j]].a) c++;
                if (c == used) used++;
                ends[c] = occ[idx[j]].b > occ[idx[j]].a ? occ[idx[j]].b : occ[idx[j]].a + 900;
                col[j] = c;
                if (occ[idx[j]].b > cend) cend = occ[idx[j]].b;
                j++;
            }
            for (int q = i; q < j; q++) ncol[q] = used;
            i = j;
        }
        for (int i = 0; i < m; i++) {
            const struct ics_span *o = &occ[idx[i]];
            zc_t ds = (zc_t)day * 86400;
            long s = (long)((o->a > ds ? o->a : ds) - ds), e = (long)((o->b < ds + 86400 ? o->b : ds + 86400) - ds);
            if (e <= s) e = s + 900;
            unsigned c = colour_of(o);
            int cw = (k_colw - zt_px(2)) / ncol[i], bx = x0 + zt_px(1) + col[i] * cw;
            if (e <= tlo || s >= thi) {         /* above or below what is shown: a mark at the edge */
                int my = e <= tlo ? k_gy + 1 : k_gy + k_vis * k_rh - zt_px(1) - 1;
                zt_fill(id, bx, my, cw - 1, zt_px(1), c);
                continue;
            }
            long vs = s < tlo ? tlo : s, ve = e > thi ? thi : e;
            int y = k_gy + (int)((vs - tlo) * k_rh / 3600), h = (int)((ve - vs) * k_rh / 3600);
            if (h < k_ah) h = k_ah;
            zt_fill(id, bx, y + 1, cw - 1, h - 1, c);
            char t[16];
            zk_ttext(t, sizeof t, s);
            snprintf(b, sizeof b, "%s %s", t, zk_st.ev[o->ev].sum);
            text_in(id, ZF_SMALL, bx + zt_px(1), y + 1, cw - zt_px(2), k_ah, ink_on(c), h >= 2 * k_ah ? t : b);
            if (h >= 2 * k_ah) text_in(id, ZF_SMALL, bx + zt_px(1), y + 1 + k_ah, cw - zt_px(2), k_ah, ink_on(c), zk_st.ev[o->ev].sum);
            hit_add(bx, y + 1, cw - 1, h - 1, idx[i]);
        }
        if (day == today) {             /* now: a line across today */
            zc_t now = zc_tolocal(&zk_clock.tz, (zc_t)sys_time());
            long ns = (long)(now - (zc_t)day * 86400);
            if (ns >= tlo && ns < thi) zt_fill(id, x0, k_gy + (int)((ns - tlo) * k_rh / 3600), k_colw, 1, zt_th.col[ZC_DANGER]);
        }
    }
}
static void paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    (void)x; (void)y; (void)ww; (void)hh;
    int id = w->win->id;
    expand(0);
    nhit = 0;
    if (view == V_MONTH) paint_month(w, id);
    else paint_week(w, id);
}

/* ---- moving through time ---- */
static void set_title(void)
{
    long d0 = first_day();
    int y, m, d, y2, m2, d2;
    zc_civil(sel, &y, &m, &d);
    int nar = win && win->w < 900;     /* (shorter: the title must leave the toolbar its room) */
    if (view == V_MONTH) snprintf(titletext, sizeof titletext, "%s %d", zc_mname[m - 1], y);
    else if (view == V_DAY) zc_datestr(&zk_clock, sel, !nar, titletext, sizeof titletext);
    else {
        zc_civil(d0, &y, &m, &d);
        zc_civil(d0 + 6, &y2, &m2, &d2);
        char wk[16] = "";
        if (zk_clock.week) snprintf(wk, sizeof wk, "  W%d", zc_week(d0, zk_clock.wstart));
        if (m == m2) snprintf(titletext, sizeof titletext, nar ? "%d - %d %.3s %d%s" : "%d - %d %s %d%s", d, d2, zc_mname[m - 1], y, wk);
        else if (y == y2) snprintf(titletext, sizeof titletext, "%d %.3s - %d %.3s %d%s", d, zc_mname[m - 1], d2, zc_mname[m2 - 1], y, wk);
        else snprintf(titletext, sizeof titletext, "%d %.3s %d - %d %.3s %d%s", d, zc_mname[m - 1], y, d2, zc_mname[m2 - 1], y2, wk);
    }
    zt_settext(title, titletext);
}
static void redraw_view(void) { expand(0); set_title(); zt_draw(cv); }
static void go(long day)
{
    long old0 = first_day(), olds = sel;
    sel = day;
    seltime = -1;
    if (first_day() == old0 && view == V_MONTH) {     /* the same month: only the two cells */
        month_geom(cv);
        int i = (int)(olds - old0), j = (int)(sel - old0), x, y;
        cell_rect(cv, i, &x, &y);
        zt_draw_part(cv, x - cv->x, y - cv->y, g_cw + 1, g_ch + 1);
        cell_rect(cv, j, &x, &y);
        zt_draw_part(cv, x - cv->x, y - cv->y, g_cw + 1, g_ch + 1);
        return;
    }
    if (first_day() == old0 && view == V_WEEK) { zt_draw(cv); return; }
    redraw_view();
    zk_vsay("showing %s", titletext);
}
static void step(int dir)               /* a month, a week or a day */
{
    if (view == V_MONTH) {
        int y, m, d;
        zc_civil(sel, &y, &m, &d);
        m += dir;
        if (m < 1) { m = 12; y--; }
        if (m > 12) { m = 1; y++; }
        if (d > zc_mdays(y, m)) d = zc_mdays(y, m);
        go(zc_days(y, m, d));
    } else
        go(sel + (view == V_WEEK ? 7 : 1) * dir);
}
static void set_view(int v)
{
    if (v == view) return;
    view = v;
    zt_set(seg, v);
    occ_day0 = 1 << 30;
    redraw_view();
    zk_vsay("view %s: %s", v == V_MONTH ? "month" : v == V_WEEK ? "week" : "day", titletext);
}
static void new_event(void)
{
    if (zk_defcal < 0) { zk_say(ZTI_ERROR, "No calendar to write to: every calendar here is read-only"); return; }
    long s = seltime >= 0 ? seltime : 9 * 3600L;
    zk_edit(-1, 0, sel, s, 0);
}
static void open_occ(int k)
{
    if (k < 0 || k >= nocc) return;
    const struct ics_span *o = &occ[k];
    long day = occ_start_day(o);
    zk_edit(o->ev, o->eday, day, o->allday ? 0 : (long)(o->a - (zc_t)day * 86400), o->allday);
}

/* ---- the helper: calsync -Z ---- */
static int hpid = -1, hin = -1, hout = -1, hn;
static char hb[600];
static char pend_folder[80], pend_acct[CAL_NAMEMAX + 1];
static int pend = 0;
static char give_acct[CAL_NAMEMAX + 1], give_pw[256];  /* a password the form gave, for that account's question */
static int give_rem, in_, out_, gone_, conf_, errs, got_end;
static u32 last_sync;
static int sync_min = 15;
static struct zt_w *pwrow, *pwlabel, *pwfield, *pwcheck;
static char pwbuf[256], pwtext[200];
static void wipe(char *p, u32 n) { volatile char *v = p; while (n--) *v++ = 0; }
int zk_busy(void) { return hpid > 0; }
static void hsend(const char *s)
{
    if (hin >= 0) sys_write(hin, s, (u32)strlen(s));
}
static void set_status(void)
{
    char t[16];
    int nsync = 0;
    for (int i = 0; i < zk_ncal; i++) nsync += zk_cal[i].synced;
    if (hpid > 0) snprintf(stext, sizeof stext, "%d calendar%s  -  syncing (Esc cancels)", zk_ncal, zk_ncal == 1 ? "" : "s");
    else if (last_sync && nsync) {
        zc_t now = zc_tolocal(&zk_clock.tz, (zc_t)sys_time());
        zk_ttext(t, sizeof t, (long)(now - (zc_t)zc_day(now) * 86400));
        snprintf(stext, sizeof stext, "%d calendar%s  -  synced at %s%s", zk_ncal, zk_ncal == 1 ? "" : "s", t, errs ? " (with errors)" : "");
    } else
        snprintf(stext, sizeof stext, "%d calendar%s  -  %d event%s", zk_ncal, zk_ncal == 1 ? "" : "s", zk_st.n, zk_st.n == 1 ? "" : "s");
    if (nleft + zk_st.full) snprintf(stext + strlen(stext), sizeof stext - strlen(stext), "  -  %d more not shown (at most %d events)", nleft + zk_st.full, ICS_MAXEV);
    if (nbad) snprintf(stext + strlen(stext), sizeof stext - strlen(stext), "  -  %d file%s not read", nbad, nbad == 1 ? "" : "s");
    zt_settext(status, stext);
    if (tb_sync) zt_enable(tb_sync, hpid <= 0);
}
void zk_sync(const char *folder, const char *account, const char *pw, int remember)
{
    if (pw && account) {
        snprintf(give_acct, sizeof give_acct, "%s", account);
        snprintf(give_pw, sizeof give_pw, "%s", pw);
        give_rem = remember;
    }
    if (hpid > 0) {                     /* one at a time: the next waits (two different ones: everything) */
        if (pend && (strcmp(pend_folder, folder ? folder : "") || strcmp(pend_acct, account ? account : ""))) {
            pend_folder[0] = pend_acct[0] = 0;
        } else {
            snprintf(pend_folder, sizeof pend_folder, "%s", folder ? folder : "");
            snprintf(pend_acct, sizeof pend_acct, "%s", account && !folder ? account : "");
        }
        pend = 1;
        return;
    }
    int in[2] = { -1, -1 }, out[2] = { -1, -1 };
    if (sys_pipe(in) < 0 || sys_pipe(out) < 0) {
        if (in[0] >= 0) { sys_close(in[0]); sys_close(in[1]); }
        zk_say(ZTI_ERROR, "The sync could not start: %s", zwhy("no pipes"));
        return;
    }
    char *av[6];
    int n = 0;
    av[n++] = "calsync";
    av[n++] = "-Z";
    if (folder) { av[n++] = "-o"; av[n++] = (char *)folder; }
    else if (account) av[n++] = (char *)account;
    av[n] = 0;
    int io[3] = { in[0], out[1], 2 };
    hpid = sys_spawn("/bin/calsync", av, io);
    sys_close(in[0]);
    sys_close(out[1]);
    if (hpid < 0) {
        sys_close(in[1]);
        sys_close(out[0]);
        zk_say(ZTI_ERROR, "The sync could not start: /bin/calsync: %s", zstrerror(hpid) ? zstrerror(hpid) : "missing");
        hpid = -1;
        return;
    }
    hin = in[1];
    hout = out[0];
    hn = 0;
    in_ = out_ = gone_ = conf_ = errs = got_end = 0;
    zk_vsay("sync started (%s)", folder ? folder : account ? account : "everything");
    set_status();
}
static void pw_show(int on)
{
    int hid = (pwrow->flags & ZWF_HIDE) != 0;
    if (on == !hid) return;
    if (on) pwrow->flags &= ~ZWF_HIDE;
    else pwrow->flags |= ZWF_HIDE;
    zt_relayout(win);
    if (on) { win->focus = pwfield; zt_draw(pwfield); }
    else win->focus = cv;
}
static void pw_go(struct zt_w *w)
{
    (void)w;
    if (hpid <= 0) { pw_show(0); return; }
    char l[300];
    snprintf(l, sizeof l, "password %d %s\n", pwcheck->value ? 1 : 0, pwbuf);
    hsend(l);
    wipe(l, sizeof l);
    wipe(pwbuf, sizeof pwbuf);
    pwfield->len = pwfield->cur = 0;
    zk_vsay("password typed (remember: %s)", pwcheck->value ? "yes" : "no");
    pw_show(0);
}
static void pw_skip(struct zt_w *w) { (void)w; hsend("skip\n"); pw_show(0); zk_vsay("password skipped"); }
static int refused;
static void helper_line(char *l)
{
    if (strncmp(l, "password ", 9)) zk_vsay("helper: %s", l);
    if (!strncmp(l, "info ", 5)) zk_say(ZTI_INFO, "%s (Esc cancels)", l + 5);
    else if (!strncmp(l, "password ", 9)) {
        char acct[32] = "", user[128] = "", host[128] = "";
        const char *p = l + 9;
        int i = 0;
        while (*p && *p != ' ' && i < 31) acct[i++] = *p++;
        acct[i] = 0;
        while (*p == ' ') p++;
        i = 0;
        while (*p && *p != ' ' && i < 127) user[i++] = *p++;
        user[i] = 0;
        while (*p == ' ') p++;
        snprintf(host, sizeof host, "%s", p);
        zk_vsay("helper: password asked for %s", acct);
        if (give_pw[0] && !strcmp(give_acct, acct) && !refused) {
            char a[300];
            snprintf(a, sizeof a, "password %d %s\n", give_rem, give_pw);
            hsend(a);
            wipe(a, sizeof a);
            wipe(give_pw, sizeof give_pw);
            zk_vsay("password given from the form");
            return;
        }
        snprintf(pwtext, sizeof pwtext, "%sPassword for %s on %s:", refused ? "The server refused the password. " : "", user, host);
        zt_settext(pwlabel, pwtext);
        zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
        pw_show(1);
        refused = 0;
    } else if (!strncmp(l, "refused ", 8)) {
        refused = 1;
        wipe(give_pw, sizeof give_pw);
    } else if (!strncmp(l, "done ", 5)) {
        const char *q = l + 5;
        int v[4], ok = 1;
        while (*q && *q != ' ') q++;
        for (int i = 0; i < 4 && ok; i++) {
            char *e;
            v[i] = (int)strtol(q, &e, 10);
            ok = e != q;
            q = e;
        }
        if (ok) { in_ += v[0]; out_ += v[1]; gone_ += v[2]; conf_ += v[3]; }
    } else if (!strncmp(l, "error ", 6)) {
        errs++;
        const char *t = strchr(l + 6, ' ');
        zk_say(ZTI_ERROR, "%s", t ? t + 1 : l + 6);
    } else if (!strncmp(l, "end ", 4))
        got_end = 1;                    /* (the helper ends now: helper_poll sees its end) */
}
static void helper_end(void)
{
    if (hin >= 0) sys_close(hin);
    if (hout >= 0) sys_close(hout);
    hin = hout = -1;
    int st = hpid > 0 ? sys_wait(hpid) : 0;
    hpid = -1;
    if (!got_end) {                     /* (it died: said, never taken for a sync that went well) */
        errs++;
        zk_say(ZTI_ERROR, "The sync stopped without finishing (calsync ended with %d)", st);
    }
    refused = 0;
    wipe(give_pw, sizeof give_pw);
    pw_show(0);
    last_sync = sys_ticks();
    zk_vsay("sync done: %d in, %d out, %d removed, %d conflicts, %d errors", in_, out_, gone_, conf_, errs);
    if (!errs) {
        if (in_ || out_ || gone_) zk_say(ZTI_OK, "Synced: %d in, %d out, %d removed%s", in_, out_, gone_, conf_ ? " (conflicts kept)" : "");
        else zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
    }
    if (in_ || gone_ || conf_ || out_) zk_reload();
    set_status();
    if (pend) {
        pend = 0;
        zk_sync(pend_folder[0] ? pend_folder : 0, pend_acct[0] ? pend_acct : 0, 0, 0);
    }
}
static void helper_poll(void)
{
    if (hout < 0) return;
    for (;;) {
        struct pollfd p = { hout, POLLIN, 0 };
        if (poll(&p, 1, 0) <= 0) return;
        if (hn == (int)sizeof hb - 1) hn = 0;
        int k = sys_read(hout, hb + hn, (u32)(sizeof hb - 1 - (u32)hn));
        if (k <= 0) { helper_end(); return; }
        hn += k;
        char *nl;
        hb[hn] = 0;
        while ((nl = strchr(hb, '\n'))) {
            *nl = 0;
            helper_line(hb);
            int used = (int)(nl + 1 - hb);
            memmove(hb, nl + 1, (u32)(hn - used + 1));
            hn -= used;
            if (hout < 0) return;
        }
    }
}

/* ---- the canvas's input ---- */
static int at_occ(int x, int y)
{
    for (int i = nhit - 1; i >= 0; i--)
        if (x >= hits[i].x && x < hits[i].x + hits[i].w && y >= hits[i].y && y < hits[i].y + hits[i].h) return hits[i].occ;
    return -1;
}
static void act(int a, int arg);
static int cv_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type == EV_KEY) {
        if (e->code & 0x80) return 0;
        int d = keys_wheel(e);
        if (d) { if (view == V_MONTH) step(d / 3); else act(A_SCROLL, d / 3); return 1; }
        const struct kbind *b = keys_find(&zk_keys, keys_code(e), 0);
        if (!b || !b->act) return 0;
        act(b->act, atoi(b->arg));
        return 1;
    }
    if (e->type != EV_BUTTON || (e->code & 0x80) || (e->code & 0x7F) != 1) return 0;
    int dbl = e->arg == 2, k = at_occ(e->x, e->y);
    if (k >= 0) { open_occ(k); return 1; }
    if (view == V_MONTH) {
        month_geom(w);
        int cx = (e->x - w->x - g_wk) / (g_cw ? g_cw : 1), cy = (e->y - w->y - g_hr) / (g_ch ? g_ch : 1);
        if (e->x < w->x + g_wk || e->y < w->y + g_hr || cx > 6 || cy > 5) return 1;
        long day = first_day() + cy * 7 + cx;
        if (dbl) { sel = day; set_view(V_DAY); return 1; }
        go(day);
        return 1;
    }
    week_geom(w);
    int c = (e->x - w->x - k_gw) / (k_colw ? k_colw : 1);
    if (e->x < w->x + k_gw || c >= view_days()) return 1;
    long day = first_day() + c;
    long t = e->y >= k_gy ? (top_hour + (e->y - k_gy) / k_rh) * 3600L : -1;
    if (dbl && t >= 0) { sel = day; seltime = t; new_event(); return 1; }
    if (day != sel) go(day);
    seltime = t;
    return 1;
}
static const char helptext[] =
    "Keys: arrows move, Shift+arrows a month/week/day, t today, m w d the views, n new, Return opens, Del deletes, "
    "F5 syncs, c the calendars (~/.config/zenith-calendar/keys)";
static void open_sel(int del)            /* the chosen day's first event opened (del: its delete asked) */
{
    for (int k = 0; k < nocc; k++)
        if (on_day(&occ[k], sel)) {
            open_occ(k);
            if (del) zk_edit_delete();
            return;
        }
    zk_say(ZTI_INFO, "No event on this day");
}
static void act(int a, int arg)
{
    switch (a) {
    case A_DAY: go(sel + (arg ? arg : 1)); break;
    case A_WEEK:
        if (view == V_MONTH) go(sel + 7 * (arg ? arg : 1));
        else { top_hour += arg ? arg : 1; zt_draw(cv); }
        break;
    case A_SCROLL: top_hour += arg ? arg : 1; zt_draw(cv); break;
    case A_PREV: step(-1); break;
    case A_NEXT: step(1); break;
    case A_TODAY: go(today); break;
    case A_MONTH: set_view(V_MONTH); break;
    case A_WEEKVIEW: set_view(V_WEEK); break;
    case A_DAYVIEW: set_view(V_DAY); break;
    case A_NEW: new_event(); break;
    case A_EDIT: open_sel(0); break;
    case A_DELETE: open_sel(1); break;
    case A_SYNC: zk_sync(0, 0, 0, 0); break;
    case A_CALS: zk_accounts(); break;
    case A_QUIT: zt_quit(); break;
    case A_HELP: zt_info(bar, ZTI_INFO, helptext, 0, 0, 0); zt_info_timeout(bar, 1000); break;
    }
}
static void key(struct zt_win *z, int code)
{
    (void)z;
    if (code == 27 && hpid > 0) { hsend("stop\n"); zk_say(ZTI_INFO, "Cancelling the sync"); return; }
    const struct kbind *b = keys_find(&zk_keys, code, 0);
    if (b && b->act) act(b->act, atoi(b->arg));
}
static void b_prev(struct zt_w *w) { (void)w; step(-1); }
static void b_next(struct zt_w *w) { (void)w; step(1); }
static void b_today(struct zt_w *w) { (void)w; go(today); }
static void b_new(struct zt_w *w) { (void)w; new_event(); }
static void b_sync(struct zt_w *w) { (void)w; zk_sync(0, 0, 0, 0); }
static void b_view(struct zt_w *w) { set_view(w->value); }
static void menu(struct zt_win *z, int m, int item)
{
    (void)z;
    if (m == 0) {
        switch (item) {
        case 0: new_event(); break;
        case 1: zk_import(); break;
        case 2: zk_export(); break;
        case 3: zk_accounts(); break;
        case 4: zk_sync(0, 0, 0, 0); break;
        case 5: zt_quit(); break;
        }
    } else if (m == 1) {
        if (item >= 0 && item <= 2) set_view(item);
        else if (item == 3) go(today);
    }
}
void zk_reload(void)
{
    read_store();
    occ_day0 = 1 << 30;
    redraw_view();
    set_status();
}

/* ---- the window's settings (~/.config/zenith-calendar/settings) ---- */
static int win_w, win_h;
static void settings_path(char *p, int n, const char *leaf)
{
    const char *h = getenv("HOME");
    snprintf(p, (u32)n, "%s/.config/zenith-calendar%s%s", h && *h ? h : "", leaf ? "/" : "", leaf ? leaf : "");
}
static void settings_read(void)
{
    char p[ZPATH_MAX];
    settings_path(p, sizeof p, "settings");
    char *t = zslurp(p, 4096, 0);
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        if (!strncmp(l, "sync ", 5)) { sync_min = atoi(l + 5); if (sync_min < 0) sync_min = 0; if (sync_min > 1440) sync_min = 1440; }
        else if (!strncmp(l, "view ", 5)) view = !strcmp(l + 5, "week") ? V_WEEK : !strcmp(l + 5, "day") ? V_DAY : V_MONTH;
        else if (!strncmp(l, "calendar ", 9)) snprintf(defname, sizeof defname, "%s", l + 9);
        else if (!strncmp(l, "hour ", 5)) top_hour = atoi(l + 5);
        else if (!strncmp(l, "window ", 7)) {
            win_w = atoi(l + 7);
            const char *s = strchr(l + 7, ' ');
            win_h = s ? atoi(s + 1) : 0;
        }
        l = e ? e + 1 : l + strlen(l);
    }
    free(t);
}
static void settings_write(void)
{
    char p[ZPATH_MAX], b[400];
    settings_path(p, sizeof p, 0);
    cal_mkdirs(p, mk);
    settings_path(p, sizeof p, "settings");
    int n = snprintf(b, sizeof b, "# zenith-calendar's settings (docs/man/zenith-calendar.txt)\n# synced every N minutes while open (0: never)\n"
                     "sync %d\nview %s\ncalendar %s\nhour %d\nwindow %d %d\n", sync_min,
                     view == V_WEEK ? "week" : view == V_DAY ? "day" : "month",
                     zk_defcal >= 0 && zk_defcal < zk_ncal ? zk_cal[zk_defcal].folder : defname, top_hour,
                     win ? win->w : win_w, win ? win->h : win_h);
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd >= 0) { sys_write(fd, b, (u32)n); sys_close(fd); }
}
static int accounts_count(void)
{
    u32 len;
    char *t = zslurp(zk_accpath, 1u << 16, &len), e[120];
    if (!t) return 0;
    struct cal_cfg c;
    int n = cal_cfg_parse(&c, t, e, sizeof e) == 0 ? c.n : 0;
    cal_cfg_free(&c);
    return n;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int ax = -1, ay = -1, sw = 0, sh = 0;
    const char *start = 0;
    for (int i = 1; i < argc; i++) {
        const char *o = argv[i];
        if (!strcmp(o, "-K")) { sys_write(1, defkeys, sizeof defkeys - 1); return 0; }
        else if (!strcmp(o, "-v")) zk_verbose = 1;
        else if (!strcmp(o, "-d") && i + 1 < argc) start = argv[++i];
        else if (!strcmp(o, "-at") && i + 2 < argc) { ax = atoi(argv[i + 1]); ay = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(o, "-size") && i + 2 < argc) { sw = atoi(argv[i + 1]); sh = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(o, "--")) { if (i + 1 < argc) zusage(USAGE); break; }
        else zbadopt(o, USAGE);
    }
    const char *home = getenv("HOME");
    if (!home || !*home || strlen(home) > 180) { dprintf(2, "%s: no HOME\n", ME); return 2; }
    snprintf(zk_store, sizeof zk_store, "%s/.local/share/calendar", home);
    snprintf(zk_accpath, sizeof zk_accpath, "%s/.config/calendar/accounts", home);
    signal(SIGPIPE, SIG_IGN);
    if (keys_load(&zk_keys, defkeys, sizeof defkeys - 1, ME) && zk_verbose) zk_vsay("wrote ~/.config/zenith-calendar/keys");
    if (zk_keys.bad[0]) dprintf(2, "%s: keys: %s\n", ME, zk_keys.bad);
    settings_read();
    zc_cfg_default(&zk_clock);
    zc_cfg_read(&zk_clock);
    today = zc_day(zc_tolocal(&zk_clock.tz, (zc_t)sys_time()));
    sel = today;
    if (start && zk_dparse(start, &sel) < 0) { dprintf(2, "%s: -d %s: not a date (YYYY-MM-DD)\n", ME, start); return 2; }
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    read_store();

    struct zt_w *root = zt_vbox(), *tb = zt_add(root, zt_hbox());
    tb->flags |= ZWF_FILL;
    int narrow = (sw ? sw : dpy_w) < 640;
    tb_prev = zt_add(tb, zt_button("<", b_prev));
    tb_today = zt_add(tb, zt_button(narrow ? "Now" : "Today", b_today));
    tb_next = zt_add(tb, zt_button(">", b_next));
    title = zt_add(tb, zt_head(""));
    title->flags |= ZWF_GROW;
    static const char *const vl[3] = { "Month", "Week", "Day" };
    seg = zt_add(tb, zt_segment(vl, 3, view, b_view));
    tb_new = zt_add(tb, zt_button(narrow ? "+" : "New", b_new));
    tb_new->flags |= ZWF_DEFAULT;
    tb_sync = zt_add(tb, zt_button("Sync", b_sync));
    bar = zt_add(root, zt_infobar());
    bar->flags |= ZWF_FILL;
    pwrow = zt_add(root, zt_hbox());
    pwrow->flags |= ZWF_FILL | ZWF_HIDE;
    pwlabel = zt_add(pwrow, zt_label(""));
    pwfield = zt_add(pwrow, zt_field(pwbuf, sizeof pwbuf, pw_go));
    pwfield->flags |= ZWF_GROW;
    pwfield->sw = (short)zt_px(30);
    zt_secret(pwfield, 1);
    pwcheck = zt_add(pwrow, zt_check("Remember the password", 1, 0));
    zt_add(pwrow, zt_button("Skip", pw_skip));
    zt_add(pwrow, zt_button("Log in", pw_go))->flags |= ZWF_DEFAULT;
    cv = zt_add(root, zt_canvas(zt_px(100), zt_px(60), paint, cv_input));
    cv->flags |= ZWF_GROW | ZWF_FILL;
    status = zt_add(root, zt_label(""));
    status->flags |= ZWF_FILL | ZWF_DIM | ZWF_SMALL;
    if (!sw) { sw = win_w; sh = win_h; }
    if (sw < 200 || sh < 150) {
        sw = dpy_w >= 1024 ? 960 : dpy_w > 80 ? dpy_w - 40 : 600;
        sh = dpy_h >= 700 ? 600 : dpy_h > 100 ? dpy_h - 60 : 400;
    }
    set_title();
    win = zt_window_at("Calendar", root, ax, ay, sw, sh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->key = key;
    win->menu = menu;
    win->focus = cv;
    zt_menu(win, "Calendar\tNew event\tImport...\tExport...\tAccounts...\tSync now\tQuit\nView\tMonth\tWeek\tDay\tToday");
    set_status();
    zt_step(0);
    zk_vsay("window shown: %d x %d, %s", win->w, win->h, titletext);
    if (zk_keys.bad[0]) zk_say(ZTI_ERROR, "keys: %s", zk_keys.bad);
    if (accounts_count()) zk_sync(0, 0, 0, 0);       /* the sync when the window opens */
    last_sync = sys_ticks();
    for (;;) {
        struct pollfd p[2] = { { dpy_port(), POLLPORT | POLLRDBAND, 0 }, { hout, POLLIN, 0 } };
        /* (audit 2026-12-24, desktop-16: twice a second for ever) while no sync runs: woken by events and at the
         * next minute's start (the day's change, the next sync's time) */
        sys_evwait(p, hout >= 0 ? 2 : 1, hout >= 0 ? 50 : (int)(60 - sys_time() % 60) * 100 + 5);
        if (zt_step(0) <= 0) break;
        helper_poll();
        static u32 zone;                /* (D128: the zone changed in Settings) */
        if (ztz_gen() != zone) {
            if (zone) { zc_cfg_read(&zk_clock); zt_draw(cv); }
            zone = ztz_gen();
        }
        long t = zc_day(zc_tolocal(&zk_clock.tz, (zc_t)sys_time()));
        if (t != today) { today = t; zt_draw(cv); }
        static int lastw;
        if (win->w != lastw) { lastw = win->w; set_title(); }   /* (resized: the title's length follows) */
        if (sync_min && hpid <= 0 && sys_ticks() - last_sync >= (u32)sync_min * 6000) {
            last_sync = sys_ticks();
            if (accounts_count()) zk_sync(0, 0, 0, 0);
        }
    }
    if (hpid > 0) {                     /* a sync running: asked to stop, given a moment */
        hsend("stop\n");
        for (u32 t0 = sys_ticks(); hpid > 0 && sys_ticks() - t0 < 500;) { sys_sleep(5); helper_poll(); }
        if (hpid > 0) { sys_kill(hpid); helper_end(); }
    }
    settings_write();
    wipe(pwbuf, sizeof pwbuf);
    wipe(give_pw, sizeof give_pw);
    ics_free(&zk_st);
    zt_end();
    zk_vsay("closed");
    return 0;
}
