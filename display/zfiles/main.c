/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-files: the window, its drawing and its events (zfiles.h; docs/man/zenith-files.txt). The window is drawn by
 * the program itself in the theme's way (the kit's parts, icons and smooth text), only what is on view; its dialogs
 * (rename, a new folder, questions, the keys' help) are the kit's windows. Laid out on the theme's grid from the
 * window's size: the places at the left only when there is room (a 640 x 256 screen keeps the path bar, the view and
 * the status line), the icon grid or the list. */
#include "zfiles.h"
#include "../places.h"
#include <stdarg.h>

int verbose, win = -1, W, H;
int vis_first, vis_count;               /* the entries on view (pics.c) */
static int view_list = -1;              /* 0 icons, 1 list (-1: by the window's height) */
static int cur, top;                    /* the cursor (an index into L.vis), the first row shown */
static int active, quit, dirty;         /* dirty: DR_* to draw */
#define DR_BAR 1
#define DR_SIDE 2
#define DR_VIEW 4
#define DR_STATUS 8
#define DR_ALL 15
static char filter[64];
static int filter_on;                   /* the filter field has the keys */
static char msg[120];                   /* the status line's message (shown until the next action) */
static char *hist[32];                  /* the folders before (back) */
static int nhist, hpos;                 /* entries, the place in them */
static int drop_hl = -2;                /* the entry under a drag over us (-1 the folder itself, -2 none) */
static int focus_side;                  /* the keys move in the places, not the view */
static int side_cur;

/* ---- the layout (pixels, inside the window) ---- */
static int U, CTL, barh, stath, sidew, vx, vy, vw, vh, sb, cw, ch, cols, rows, rowh;
static int ffx, ffw, vbx;               /* the filter field, the view's button */
static void layout(void)
{
    U = zt_th.unit;
    CTL = zt_th.control;
    barh = zt_lk.bar > 0 ? zt_lk.bar : CTL + 2 * U;     /* (D108 step 6: the kit's bar and status line) */
    stath = zt_lk.status > 0 ? zt_lk.status : zt_font[ZF_SMALL].height + 2 * U;
    sidew = W >= 120 * U ? 28 * U : 0;  /* (places only with room: not at 640 x 256's half-screen windows) */
    vx = sidew;
    vy = barh;
    vw = W - sidew;
    vh = H - barh - stath;
    if (vh < 1) vh = 1;
    sb = zt_th.scrollbar;
    rowh = zt_th.row;
    int list = view_list < 0 ? H < 75 * U : view_list;
    if (list) {
        cw = vw - sb - 2 * U;
        ch = rowh;
        cols = 1;
    } else {
        cw = zt_iconpx(32) + 14 * U;   /* (the kit's grid cell: the icon and room for its name) */
        ch = 2 * U + zt_iconpx(32) + U + zt_font[ZF_SMALL].height + 2 * U;
        cols = (vw - sb - 2 * U) / cw;
        if (cols < 1) cols = 1;
    }
    rows = (vh - 2 * U) / ch;
    if (rows < 1) rows = 1;
    ffw = W >= 140 * U ? 40 * U : W >= 100 * U ? 28 * U : 20 * U;
    vbx = W - U - CTL;
    ffx = vbx - U - ffw;
}
static int is_list(void) { return cols == 1 && ch == rowh; }
static int nrows_all(void) { return (L.nvis + cols - 1) / cols; }

void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    dirty |= DR_STATUS;
    if (verbose)
        dprintf(1, "zenith-files: say %s\n", msg);
}
void redraw(void) { dirty |= DR_VIEW; }

/* ---- small drawings ---- */
static unsigned C(int role) { return zt_th.col[role]; }
/* text's background: the colour under it when it is plain (the server's fast path, and the pens' look needs it), or
 * on a theme's picture (a selected row) none on a deep screen and its flat colour with the pens */
static int over(int role) { return zt_rgb ? -1 : (int)zt_th.col[role]; }
/* a solid arrow of size s (its long side 2s - 1) centred in the box x, y, bw x bh: 0 left, 1 right, 2 up, 3 down */
static void tri(int x, int y, int bw, int bh, int s, int dir, unsigned c)
{
    int hz = dir < 2, w = hz ? s : 2 * s - 1, h = hz ? 2 * s - 1 : s, x0 = x + (bw - w) / 2, y0 = y + (bh - h) / 2;
    for (int i = 0; i < s; i++) {
        int k = dir == 0 || dir == 2 ? i : s - 1 - i;      /* (the tip at i = 0 for left and up) */
        if (hz)
            zt_fill(win, x0 + i, y0 + (s - 1) - k, 1, 2 * k + 1, c);
        else
            zt_fill(win, x0 + (s - 1) - k, y0 + i, 2 * k + 1, 1, c);
    }
}
/* an icon, or (a server without pictures, the 16 pens) a small drawing of its kind */
static void icon_at(int x, int y, int size, int i)
{
    struct ent *e = &L.e[i];
    int p = zt_iconpx(size);
    if (zt_rgb && e->img && size == 32) {   /* its own picture, centred where the icon goes */
        dpy_rimage(win, e->img, 0, 0, e->iw, e->ih, x + (p - e->iw) / 2, y + (p - e->ih) / 2, 255);
        return;
    }
    int id = zt_icon(kind_icon(e->kind), size);
    if (id) {
        zt_icon_draw(win, id, size, x, y);
        return;
    }
    unsigned c = C(ZC_TEXT), f = e->kind == K_DIR ? C(ZC_ACCENT) : C(ZC_FIELD);
    int m = p / 8;
    if (e->kind == K_DIR) {
        zt_fill(win, x + m, y + 2 * m, p / 2, m + 1, c);
        zt_fill(win, x + m, y + 3 * m, p - 2 * m, p - 5 * m, c);
        zt_fill(win, x + m + 1, y + 3 * m + 1, p - 2 * m - 2, p - 5 * m - 2, f);
    } else {
        zt_fill(win, x + 2 * m, y + m, p - 4 * m, p - 2 * m, c);
        zt_fill(win, x + 2 * m + 1, y + m + 1, p - 4 * m - 2, p - 2 * m - 2, f);
    }
}
static int fit(int font, const char *s, int room)   /* bytes of s (whole UTF-8 characters) that fit in room */
{
    int n = (int)strlen(s);
    if (zt_textw(font, s, n) <= room)
        return n;
    int lo = 0, hi = n;                 /* (a long name: halves, not a byte at a time) */
    while (lo < hi) {
        int m = (lo + hi + 1) / 2;
        while (m > 0 && ((u8)s[m] & 0xC0) == 0x80) m--;
        if (m <= lo) break;
        if (zt_textw(font, s, m) + zt_textw(font, "..", 2) <= room) lo = m; else hi = m - 1;
    }
    return lo;
}
static void text_fit(int font, int x, int y, int room, unsigned fg, int bg, const char *s)
{
    int n = fit(font, s, room), all = n == (int)strlen(s);
    zt_text(win, font, x, y, fg, bg, s, n);
    if (!all)
        zt_text(win, font, x + zt_textw(font, s, n), y, fg, bg, "..", 2);
}
static int ty(int font, int y, int h) { int cap = (zt_font[font].baseline * 3 + 2) / 4; return y + (h + cap) / 2 - zt_font[font].baseline; }
static void sizestr(u32 s, char *o)
{
    if (s < 1024) snprintf(o, 16, "%u B", s);
    else if (s < 1024 * 1024) snprintf(o, 16, "%u.%u KB", s / 1024, s % 1024 * 10 / 1024);
    else snprintf(o, 16, "%u.%u MB", s >> 20, (s & 0xFFFFF) * 10 >> 20);
}

/* ---- the path bar ---- */
#define NSEG 24
static struct { short x, w; short at; } seg[NSEG];     /* the parts shown: their place, where in L.dir they end */
static int nseg;
static void draw_bar(void)
{
    zt_fill(win, 0, 0, W, barh, C(ZC_WINDOW));
    int y = U, x = U, s = CTL;
    for (int b = 0; b < 3; b++) {       /* back, forward, up */
        int off = b == 0 ? hpos <= 0 : b == 1 ? hpos >= nhist - 1 : !L.dir || !strcmp(L.dir, "/");
        zt_part(win, off ? ZP_BUTTON_D : ZP_BUTTON, x, y, s, s);
        tri(x, y, s, s, s / 5 + 1, b == 0 ? 0 : b == 1 ? 1 : 2, off ? C(ZC_BORDER) : C(ZC_TEXT));
        x += s + (b == 1 ? U : 2 * U);
    }
    /* the folder's parts, the home folder as "Home"; the first ones left out when they do not fit */
    const char *d = L.dir ? L.dir : "/", *h = getenv("HOME");
    int hl = h && strcmp(h, "/") ? (int)strlen(h) : 0, start = hl && !strncmp(d, h, (u32)hl) &&
             (d[hl] == '/' || !d[hl]) ? hl : 0;
    const char *names[NSEG];
    int lens[NSEG], ends[NSEG], n = 0;
    names[n] = start ? "Home" : "System";
    lens[n] = 4 + 2 * !start;
    ends[n++] = start ? start : 1;
    for (const char *p = d + start; *p && n < NSEG;) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *q = strchr(p, '/');
        names[n] = p;
        lens[n] = q ? (int)(q - p) : (int)strlen(p);
        ends[n] = (int)(p - d) + lens[n];
        p += lens[n];
        n++;
    }
    int room = ffx - 2 * U - x, total = 0, first = 0, gap = 3 * U;
    for (int i = 0; i < n; i++)
        total += zt_textw(ZF_BOLD, names[i], lens[i]) + 2 * U + (i ? gap : 0);
    while (first < n - 1 && total > room) {
        total -= zt_textw(ZF_BOLD, names[first], lens[first]) + 2 * U + gap;
        first++;
    }
    nseg = 0;
    if (first) {
        zt_text(win, ZF_BOLD, x, ty(ZF_BOLD, y, s), C(ZC_DIM), (int)C(ZC_WINDOW), "..", 2);
        x += zt_textw(ZF_BOLD, "..", 2) + U;
    }
    dpy_clip(win, x, 0, ffx - U - x > 0 ? ffx - U - x : 1, barh);
    for (int i = first; i < n; i++) {
        int tw = zt_textw(ZF_BOLD, names[i], lens[i]) + 2 * U, last = i == n - 1;
        if (i > first) {                /* a small arrow between parts */
            tri(x, y, gap, s, U, 1, C(ZC_BORDER));
            x += gap;
        }
        zt_text(win, last ? ZF_BOLD : ZF_UI, x + U, ty(ZF_BOLD, y, s), last ? C(ZC_TEXT) : C(ZC_DIM), (int)C(ZC_WINDOW), names[i],
                lens[i]);
        if (nseg < NSEG) {
            seg[nseg].x = (short)x;
            seg[nseg].w = (short)tw;
            seg[nseg++].at = (short)ends[i];
        }
        x += tw;
    }
    dpy_clip(win, 0, 0, 0, 0);
    /* the filter field, and the view's button (icons or a list) */
    zt_part(win, filter_on ? ZP_FIELD_F : ZP_FIELD, ffx, y, ffw, s);
    int fx = ffx + 2 * U;
    dpy_clip(win, fx, y, ffw - 4 * U, s);
    if (filter[0])
        zt_text(win, ZF_UI, fx, ty(ZF_UI, y, s), C(ZC_FIELD_TEXT), over(ZC_FIELD), filter, (int)strlen(filter));
    else
        zt_text(win, ZF_UI, fx, ty(ZF_UI, y, s), C(ZC_DIM), over(ZC_FIELD), "Filter", 6);
    if (filter_on && active)
        zt_fill(win, fx + zt_textw(ZF_UI, filter, (int)strlen(filter)), y + (s - zt_font[ZF_UI].height) / 2,
                (zt_th.q + 1) / 2, zt_font[ZF_UI].height, C(ZC_ACCENT));
    dpy_clip(win, 0, 0, 0, 0);
    zt_part(win, ZP_BUTTON, vbx, y, s, s);
    unsigned c = C(ZC_TEXT);
    int g = s / 4, gx = vbx + (s - 3 * g) / 2 - 1, gy = y + (s - 3 * g) / 2 - 1;
    if (is_list())                      /* (shows what a press gives: icons) */
        for (int k = 0; k < 4; k++)
            zt_fill(win, gx + (k & 1) * (g + 2) + g / 2, gy + (k >> 1) * (g + 2) + g / 2, g, g, c);
    else
        for (int k = 0; k < 3; k++)
            zt_fill(win, gx + g / 2, gy + g / 2 + k * (g + 1), 3 * g, (g + 1) / 2, c);
    zt_fill(win, 0, barh - 1, W, 1, C(ZC_BORDER));
}

/* ---- the places ---- */
#define NPLACE 16
static struct { char path[48]; char label[24]; const char *icon; u8 net; } place[NPLACE];  /* net: D71 12.3 */
static int nplace;
/* DESIGN D71 12.3: the network places zenith-connect remembers (display/places.h): a connected one is its mount's row,
 * named; one not connected a dim row that connects it; then "Connect to server..." (zenith-connect's window) */
static void places_net(void)
{
    struct place np[PLACES_MAX];
    int n = places_load(np, PLACES_MAX);
    for (int i = 0; i < n && nplace < NPLACE - 2; i++) {
        char d[48];
        if (places_dir(&np[i], d, sizeof d)) continue;
        int k = 0;
        while (k < nplace && strcmp(place[k].path, d)) k++;
        if (k == nplace) { snprintf(place[k].path, 48, "%s", np[i].name); place[k].icon = "network"; place[k].net = 1; nplace++; }
        snprintf(place[k].label, 24, "%s", np[i].name);
    }
    if (nplace < NPLACE - 1) {
        place[nplace].path[0] = 0;
        snprintf(place[nplace].label, 24, "Connect to server...");
        place[nplace].icon = "network";
        place[nplace++].net = 2;
    }
}
static void places_click(int k)         /* a place not connected, or the last row: zenith-connect */
{
    char *a1[] = { "/bin/zenith-connect", "-c", place[k].path, 0 }, *a2[] = { "/bin/zenith-connect", 0 };
    int pid = sys_spawn(a1[0], place[k].net == 1 ? a1 : a2, 0);
    if (verbose) dprintf(1, "zenith-files: connect %s: %d\n", place[k].net == 1 ? place[k].path : "(the window)", pid);
}
static void places_read(void)           /* home, the system, every mount the kernel lists, the trash */
{
    const char *h = getenv("HOME");
    nplace = 0;
    if (h && strcmp(h, "/") && strlen(h) < 48) {
        snprintf(place[nplace].path, 48, "%s", h);
        snprintf(place[nplace].label, 24, "Home");
        place[nplace++].icon = "home";
    }
    snprintf(place[nplace].path, 48, "/");
    snprintf(place[nplace].label, 24, "System");
    place[nplace++].icon = "disk";
    struct umountinfo mi;
    for (u32 i = 0; nplace < NPLACE - 1 && sys_mountinfo(i, &mi) == 0; i++) {
        if (!strcmp(mi.path, "/") || !strncmp(mi.path, "/proc", 5) || !strncmp(mi.path, "/dev", 4) ||
            strlen(mi.path) >= 48)        /* (a mount path too long for the place's room: left out, never cut) */
            continue;
        const char *b = strrchr(mi.path, '/');
        snprintf(place[nplace].path, 48, "%s", mi.path);
        snprintf(place[nplace].label, 24, "%s", b && b[1] ? b + 1 : mi.path);
        const char *t = mi.type;
        place[nplace++].icon = !strcmp(t, "iso9660") ? "cd" : !strcmp(t, "nfs") ? "network" :
                               !strncmp(t, "ram", 3) || !strcmp(t, "tmpfs") ? "ram" :
                               !strncmp(mi.dev, "df", 2) || !strncmp(mi.dev, "fd", 2) ? "floppy" : "disk";
    }
    for (int k = 0; k < nplace; k++) place[k].net = 0;
    places_net();                       /* D71 12.3: the remembered network places */
    char td[ZPATH_MAX];
    snprintf(td, sizeof td, "%s/.local/share/Trash/files", h && strcmp(h, "/") ? h : "");
    if (strlen(td) < 48) {
        snprintf(place[nplace].path, 48, "%s", td);
        snprintf(place[nplace].label, 24, "Trash");
        place[nplace++].icon = "trash";
    }
}
static int place_y(int k) { return barh + 2 * U + zt_font[ZF_SMALL].height + U + k * rowh; }
static void draw_side(void)
{
    if (!sidew)
        return;
    zt_fill(win, 0, barh, sidew, H - barh - stath, C(ZC_GROUP));
    zt_text(win, ZF_SMALL, 3 * U, barh + 2 * U, C(ZC_DIM), (int)C(ZC_GROUP), "Places", 6);
    for (int k = 0; k < nplace; k++) {
        int y = place_y(k), here = L.dir && !strcmp(L.dir, place[k].path), hl = drop_hl == -3 - k;
        if (y + rowh > H - stath)
            break;
        if (here || hl || (focus_side && k == side_cur && active))
            zt_part(win, here ? ZP_ROWSEL : ZP_ROWHOV, U, y, sidew - 2 * U, rowh);
        int id = zt_icon(place[k].icon, 16), ip = zt_iconpx(16);
        if (id)
            zt_icon_draw(win, id, 16, 3 * U, y + (rowh - ip) / 2);
        text_fit(ZF_UI, 3 * U + ip + 2 * U, ty(ZF_UI, y, rowh), sidew - 6 * U - ip,
                 here ? C(ZC_SELECT_TEXT) : place[k].net ? C(ZC_DIM) : C(ZC_TEXT), here ? over(ZC_SELECT) : hl || (focus_side && k == side_cur && active) ? over(ZC_GROUP) : (int)C(ZC_GROUP), place[k].label);
    }
    zt_fill(win, sidew - 1, barh, 1, H - barh - stath, C(ZC_BORDER));
}

/* ---- the view ---- */
static void cell_rect(int k, int *x, int *y)   /* k an index into L.vis */
{
    int r = k / cols - top, c = k % cols;
    *x = vx + U + (is_list() ? 0 : (vw - sb - 2 * U - cols * cw) / 2) + c * cw;
    *y = vy + U + r * ch;
}
static void draw_cell(int k)
{
    if (k < 0 || k >= L.nvis || k / cols < top || k / cols >= top + rows)
        return;
    int i = L.vis[k], x, y, sel = (L.e[i].fl & F_SEL) != 0, isc = k == cur && active && !focus_side && !filter_on;
    struct ent *e = &L.e[i];
    cell_rect(k, &x, &y);
    zt_fill(win, x, y, cw, ch, C(ZC_FIELD));
    int hl = drop_hl == i;
    if (sel || hl)
        zt_part(win, hl ? ZP_ROWHOV : ZP_ROWSEL, x + (is_list() ? 0 : U), y + (is_list() ? 0 : U),
                cw - (is_list() ? 0 : 2 * U), ch - (is_list() ? 0 : 2 * U));
    unsigned fg = sel ? C(ZC_SELECT_TEXT) : C(ZC_FIELD_TEXT);
    int tb = sel ? over(ZC_SELECT) : hl ? over(ZC_FIELD) : (int)C(ZC_FIELD);
    const char *nm = NM(&L, i);
    if (is_list()) {
        int ip = zt_iconpx(16), cx = x + 2 * U;
        icon_at(cx, y + (ch - ip) / 2, 16, i);
        cx += ip + 2 * U;
        int wide = cw >= 130 * U, mid = cw >= 80 * U;
        int namew = cw - (cx - x) - (mid ? 18 * U : 0) - (wide ? 52 * U : 0) - 2 * U;
        text_fit(ZF_UI, cx, ty(ZF_UI, y, ch), namew, fg, tb, nm);
        ent_stat(i);
        char b[40];
        if (mid) {
            if (e->kind == K_DIR) strcpy(b, "-"); else sizestr(e->size, b);
            int bw = zt_textw(ZF_UI, b, (int)strlen(b));
            zt_text(win, ZF_UI, cx + namew + 16 * U - bw, ty(ZF_UI, y, ch), sel ? fg : C(ZC_DIM), tb, b, (int)strlen(b));
        }
        if (wide) {
            struct zdt d;
            zldate(e->mtime, &d);
            snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d", d.year, d.mon, d.day, d.hour, d.min);
            int dx = cx + namew + 20 * U;
            zt_text(win, ZF_UI, dx, ty(ZF_UI, y, ch), sel ? fg : C(ZC_DIM), tb, b, (int)strlen(b));
            text_fit(ZF_UI, dx + 32 * U, ty(ZF_UI, y, ch), 18 * U, sel ? fg : C(ZC_DIM), tb, kind_word(e->kind));
        }
    } else {
        int ip = zt_iconpx(32);
        icon_at(x + (cw - ip) / 2, y + 2 * U, 32, i);
        int room = cw - 2 * U, n = fit(ZF_SMALL, nm, room), all = n == (int)strlen(nm);
        int tw = zt_textw(ZF_SMALL, nm, n) + (all ? 0 : zt_textw(ZF_SMALL, "..", 2));
        text_fit(ZF_SMALL, x + (cw - tw) / 2, y + 3 * U + ip, room, fg, tb, nm);
    }
    if (isc)
        zt_part(win, ZP_FOCUS, x + (is_list() ? 1 : U), y + (is_list() ? 1 : U), cw - (is_list() ? 2 : 2 * U),
                ch - (is_list() ? 2 : 2 * U));
}
static int bar_geom(int *ty0, int *th0)       /* the view's scroll bar: its thumb (0: none needed) */
{
    int all = nrows_all();
    if (all <= rows)
        return 0;
    int track = vh - 2, len = track * rows / all;
    if (len < 2 * U + 4) len = 2 * U + 4;
    int range = all - rows;
    *th0 = len;
    *ty0 = vy + 1 + (track - len) * (top > range ? range : top) / range;
    return 1;
}
static void draw_view(void)
{
    zt_fill(win, vx, vy, vw, vh, C(ZC_FIELD));
    if (drop_hl == -1)                  /* a drag over the folder itself */
        zt_part(win, ZP_FOCUS, vx + 2, vy + 2, vw - 4, vh - 4);
    vis_first = top * cols;
    vis_count = rows * cols;
    dpy_clip(win, vx, vy, vw - sb, vh);
    for (int k = vis_first; k < vis_first + vis_count && k < L.nvis; k++)
        draw_cell(k);
    if (!L.nvis) {
        const char *t = L.z ? "Reading..." : filter[0] ? "Nothing matches the filter" : "This folder is empty";
        int tw = zt_textw(ZF_UI, t, (int)strlen(t));
        zt_text(win, ZF_UI, vx + (vw - tw) / 2, vy + vh / 3, C(ZC_DIM), (int)C(ZC_FIELD), t, (int)strlen(t));
    }
    dpy_clip(win, 0, 0, 0, 0);
    int t0, t1;
    if (bar_geom(&t0, &t1)) {
        zt_part(win, ZP_TRACK, vx + vw - sb, vy, sb, vh);
        zt_part(win, ZP_THUMB, vx + vw - sb, t0, sb, t1);
    }
    if (verbose > 1)
        dprintf(1, "zenith-files: view top %d cols %d rows %d cw %d ch %d at %d,%d\n", top, cols, rows, cw, ch, vx, vy);
}
/* D72 6 (docs/d72-zenith-kit.md 6): the view moved by fewer rows than it shows: the rows that stay copied by the
 * server (one order), the rows that came in, the scroll bar and the cursor's cell drawn; else (or with the view
 * to draw whole anyway) the view whole */
static void view_scrolled(int ot)
{
    int d = top - ot, n = d < 0 ? -d : d;
    if (!d || win < 0)
        return;
    if ((dirty & DR_VIEW) || n >= rows || rows < 2 || drop_hl == -1) {
        dirty |= DR_VIEW;
        return;
    }
    int y0 = vy + U, keep = (rows - n) * ch, w = vw - sb;
    if (d > 0) dpy_copy(win, vx, y0 + n * ch, w, keep, vx, y0);
    else dpy_copy(win, vx, y0, w, keep, vx, y0 + n * ch);
    vis_first = top * cols;
    vis_count = rows * cols;
    dpy_clip(win, vx, vy, vw - sb, vh);
    for (int r = d > 0 ? rows - n : 0; r < (d > 0 ? rows : n); r++)
        for (int c = 0; c < cols; c++) {
            int k = (top + r) * cols + c;
            if (k < L.nvis) draw_cell(k);
            else {                      /* (past the last entry: the view's background) */
                int x, y;
                cell_rect(k, &x, &y);
                zt_fill(win, x, y, cw, ch, C(ZC_FIELD));
            }
        }
    draw_cell(cur);
    dpy_clip(win, 0, 0, 0, 0);
    int t0, t1;
    if (bar_geom(&t0, &t1)) {
        zt_part(win, ZP_TRACK, vx + vw - sb, vy, sb, vh);
        zt_part(win, ZP_THUMB, vx + vw - sb, t0, sb, t1);
    }
}
/* D72 6: the selection's change drawn as the cells whose state changed (a snapshot of the view's before it) */
static unsigned char snap[512];
static int snapn, snapf;
static void sel_snap(void)
{
    snapf = top * cols;
    snapn = rows * cols <= (int)sizeof snap ? rows * cols : -1;
    for (int k = 0; k < snapn; k++)
        snap[k] = snapf + k < L.nvis ? L.e[L.vis[snapf + k]].fl & F_SEL : 0;
}
static void sel_changed(void)
{
    if (snapn < 0 || top * cols != snapf) {
        dirty |= DR_VIEW;
        return;
    }
    dpy_clip(win, vx, vy, vw - sb, vh);
    for (int k = 0; k < snapn && snapf + k < L.nvis; k++)
        if ((L.e[L.vis[snapf + k]].fl & F_SEL) != snap[k])
            draw_cell(snapf + k);
    dpy_clip(win, 0, 0, 0, 0);
    dirty |= DR_STATUS;
}
void draw_status(void) { dirty |= DR_STATUS; }
static void draw_stat(void)
{
    int y = H - stath;
    zt_fill(win, 0, y, W, stath, C(ZC_WINDOW));
    zt_fill(win, 0, y, W, 1, C(ZC_BORDER));
    char b[160];
    int ns = 0;
    u32 bytes = 0;
    for (int k = 0; k < L.nvis; k++)
        if (L.e[L.vis[k]].fl & F_SEL) {
            ns++;
            bytes += L.e[L.vis[k]].size;
        }
    if (op_busy())
        snprintf(b, sizeof b, "%s", op_line);
    else if (msg[0])
        snprintf(b, sizeof b, "%s", msg);
    else if (L.z)
        snprintf(b, sizeof b, "Reading... %d", L.n);
    else if (ns) {
        char sz[16];
        sizestr(bytes, sz);
        snprintf(b, sizeof b, "%d of %d selected (%s)", ns, L.nvis, sz);
    } else
        snprintf(b, sizeof b, "%d %s%s%s", L.nvis, L.nvis == 1 ? "item" : "items",
                 filter[0] ? " match" : "", L.cut ? " (more not read: the folder is too big)" : "");
    int pw = op_busy() && op_total ? 40 * U : 0;
    text_fit(ZF_SMALL, 2 * U, y + U, W - 4 * U - pw, C(ZC_TEXT), (int)C(ZC_WINDOW), b);
    if (pw) {
        int ph = zt_th.part[ZP_PTRACK].h ? zt_th.part[ZP_PTRACK].h : 8, px = W - 2 * U - pw, py = y + (stath - ph) / 2;
        zt_part(win, ZP_PTRACK, px, py, pw, ph);
        int f = (int)((long)pw * (op_done < op_total ? op_done : op_total) / op_total);
        if (f > 0)
            zt_part(win, ZP_PFILL, px, py, f, ph);
    }
}
static struct zt_dmg xd;                /* (D70 29) exposed rectangles: drawn there only */
static void draw_parts(int d)
{
    if (d & DR_BAR) draw_bar();
    if (d & DR_SIDE) draw_side();
    if (d & DR_VIEW) draw_view();
    if (d & (DR_STATUS | DR_VIEW)) draw_stat();
}
static void draw_exposed(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; draw_parts(DR_ALL); }
static void draw_dirty(void)
{
    if ((!dirty && !xd.n) || win < 0)
        return;
    draw_parts(dirty);
    dirty = 0;
    zt_dmg_draw(win, &xd, draw_exposed);
    dpy_flush();
}

/* ---- moving about ---- */
static void title_set(void)
{
    char t[DPY_TITLE];
    const char *b = L.dir ? strrchr(L.dir, '/') : 0;
    snprintf(t, sizeof t, "%s", !b || !b[1] ? "System" : b + 1);
    dpy_title(win, t);
}
static void show_cur(void)
{
    if (cur >= L.nvis) cur = L.nvis - 1;
    if (cur < 0) cur = 0;
    int r = cur / cols;
    if (r < top) top = r;
    if (r >= top + rows) top = r - rows + 1;
    int mx = nrows_all() - rows;
    if (top > mx) top = mx;
    if (top < 0) top = 0;
}
static u32 read_t0;                     /* (when the folder's reading began: -v says how long it took) */
static int go_to(const char *dir, const char *sel, int push)
{
    read_t0 = sys_hrtime();
    char real[ZPATH_MAX];
    if (zrealpath(dir, real, sizeof real) < 0)
        snprintf(real, sizeof real, "%s", dir);
    pics_forget();
    int r = list_open(real);
    if (r < 0) {
        say("%s: %s", dir, zstrerror(r) ? zstrerror(r) : "cannot be read");
        if (!L.dir)
            list_open("/");
        return r;
    }
    if (push) {
        while (nhist > hpos + 1)
            free(hist[--nhist]);
        if (nhist == 32) {
            free(hist[0]);
            memmove(hist, hist + 1, 31 * sizeof *hist);
            nhist--;
        }
        hist[nhist++] = strdup(real);
        hpos = nhist - 1;
    }
    filter[0] = 0;
    msg[0] = 0;
    cur = top = 0;
    while (list_step(512))              /* (a small folder whole at once; a big one goes on in the loop) */
        if (L.n >= 512) break;
    list_filter(filter);
    if (sel)
        for (int k = 0; k < L.nvis; k++)
            if (!strcmp(NM(&L, L.vis[k]), sel)) cur = k;
    show_cur();
    title_set();
    dirty = DR_ALL;
    if (verbose)
        dprintf(1, "zenith-files: folder %s, %d entries%s\n", L.dir, L.n, L.z ? " so far" : "");
    return 0;
}
void reload(void)
{
    if (!L.dir)
        return;
    char *d = strdup(L.dir), sel[256] = "";
    if (cur < L.nvis)
        snprintf(sel, sizeof sel, "%s", NM(&L, L.vis[cur]));
    int keep = top;
    char f[64];
    memcpy(f, filter, sizeof f);
    if (d) {
        go_to(d, sel, 0);
        free(d);
    }
    memcpy(filter, f, sizeof f);
    list_filter(filter);
    top = keep;
    show_cur();
}
static void go_parent(void)
{
    if (!L.dir || !strcmp(L.dir, "/"))
        return;
    char d[ZPATH_MAX];
    snprintf(d, sizeof d, "%s", L.dir);
    char *s = strrchr(d, '/');
    const char *b = s ? s + 1 : "";
    char sel[256];
    snprintf(sel, sizeof sel, "%s", b);
    if (s == d) d[1] = 0; else if (s) *s = 0;
    go_to(d, sel, 1);
}

/* ---- the selection ---- */
static int sel_count(void)
{
    int n = 0;
    for (int k = 0; k < L.nvis; k++)
        n += (L.e[L.vis[k]].fl & F_SEL) != 0;
    return n;
}
/* the selected entries' paths, else the cursor's (malloc'd), each with its Amiga NAME.info (an icon goes with its file,
 * as on Workbench) -> how many */
static int sel_paths(char ***out)
{
    int n = sel_count(), any = n;
    if (!n) n = L.nvis ? 1 : 0;
    if (!n) return 0;
    char **v = calloc((u32)n * 2, sizeof *v);
    if (!v) return 0;
    int k2 = 0;
    for (int k = 0; k < L.nvis && k2 < 2 * n; k++)
        if (any ? L.e[L.vis[k]].fl & F_SEL : k == cur) {
            if (!(v[k2] = ent_path(L.vis[k])))
                continue;
            if (strchr(v[k2], '\n')) {    /* (a name with a newline cannot travel as a line: left out, said) */
                say("%s: a name with a line break is left out", NM(&L, L.vis[k]));
                free(v[k2]);
                v[k2] = 0;
                continue;
            }
            k2++;
            if (L.e[L.vis[k]].fl & F_INFO) {
                char *q = malloc(strlen(v[k2 - 1]) + 6);
                if (q) {
                    strcpy(q, v[k2 - 1]);
                    strcat(q, ".info");
                    v[k2++] = q;
                }
            }
        }
    *out = v;
    return k2;
}
static void paths_free(char **v, int n)
{
    for (int i = 0; i < n; i++)
        free(v[i]);
    free(v);
}
static void sel_clear(void)
{
    for (int i = 0; i < L.n; i++)
        L.e[i].fl &= (u8)~F_SEL;
}

/* ---- opening ---- */
/* .app files with a "types" line: the kinds (words of kind_word, lower case, or an extension) they open */
static int app_for(const char *kindw, const char *ext, char *exec, int cap)
{
    char **names;
    int n = dir_list("/usr/share/zenith/apps", &names), found = 0;
    for (int i = 0; i < n && !found; i++) {
        char p[ZPATH_MAX];
        snprintf(p, sizeof p, "/usr/share/zenith/apps/%s", names[i]);
        char *f = zslurp(p, 4096, 0);
        char ex[160] = "";
        for (char *l = f, *e; l && *l && !found; l = e) {
            e = strchr(l, '\n');
            if (e) *e++ = 0; else e = l + strlen(l);
            if (!strncmp(l, "exec ", 5))
                snprintf(ex, sizeof ex, "%s", l + 5);
            if (!strncmp(l, "types ", 6))
                for (char *w = l + 6; *w && !found;) {
                    while (*w == ' ' || *w == '\t') w++;
                    char *we = w;
                    while (*we && *we != ' ' && *we != '\t') we++;
                    char c = *we;
                    *we = 0;
                    found = *w && (!strcmp(w, kindw) || (ext && !strcmp(w, ext)));
                    *we = c;
                    w = we;
                }
        }
        if (found && ex[0])
            snprintf(exec, (u32)cap, "%s", ex);
        else
            found = 0;
        free(f);
    }
    if (n >= 0)
        dir_free(names, n);
    return found;
}
static int run(char **av, const char *dir)
{
    char cwd[ZPATH_MAX];
    int back = dir && sys_getcwd(cwd, sizeof cwd) >= 0 && sys_chdir(dir) == 0;
    int pid = sys_spawn(av[0], av, 0);
    if (back)
        sys_chdir(cwd);
    if (verbose)
        dprintf(1, "zenith-files: start %s%s%s\n", av[0], av[1] ? " " : "", av[1] ? av[1] : "");
    if (pid < 0)
        say("%s: %s", av[0], zwhy("cannot start"));
    return pid;
}
/* a file's kind by its first bytes (files' rule, D48 5): 1 text, 2 program, 3 data, 4 IFF/GIF picture */
static int sniff(const char *path, const struct ustat *st)
{
    u8 b[512];
    int fd = sys_open(path, O_RDONLY), n = fd < 0 ? -1 : sys_read(fd, b, sizeof b);
    if (fd >= 0)
        sys_close(fd);
    if (n < 0)
        return -1;
    if ((st->mode & 0111) && ((n >= 8 && (!memcmp(b + 4, "ZEXE", 4) || !memcmp(b + 4, "ZEX2", 4))) ||
                              (n >= 4 && b[0] == 0 && b[1] == 0 && b[2] == 3 && b[3] == 0xF3) || (n >= 2 && b[0] == '#' && b[1] == '!')))
        return 2;
    if ((n >= 12 && !memcmp(b, "FORM", 4) && !memcmp(b + 8, "ILBM", 4)) || (n >= 6 && !memcmp(b, "GIF8", 4)))
        return 4;
    if (n >= 8 && b[0] == 0x89 && b[1] == 'P')
        return 5;
    int ctl = 0;
    for (int i = 0; i < n; i++) {
        if (!b[i])
            return 3;
        if (b[i] < 32 && b[i] != '\n' && b[i] != '\r' && b[i] != '\t' && b[i] != 27)
            ctl++;
    }
    return ctl * 32 > n ? 3 : 1;
}
void open_paths(char **p, int n)
{
    for (int i = 0; i < n; i++) {
        struct ustat st;
        if (sys_stat(p[i], &st) < 0) {
            say("%s: %s", p[i], zwhy("cannot open"));
            continue;
        }
        char dir[ZPATH_MAX];
        snprintf(dir, sizeof dir, "%s", p[i]);
        char *s = strrchr(dir, '/');
        if (s && s != dir) *s = 0; else strcpy(dir, "/");
        if ((st.mode & S_IFMT) == S_IFDIR) {
            if (win >= 0 && n == 1) {
                go_to(p[i], 0, 1);
            } else {
                char *av[] = { "/bin/zenith-files", p[i], 0 };
                run(av, 0);
            }
            continue;
        }
        if ((st.mode & S_IFMT) != S_IFREG) {
            say("%s: not a file to open", p[i]);
            continue;
        }
        const char *nm = strrchr(p[i], '/') ? strrchr(p[i], '/') + 1 : p[i], *ext = strrchr(nm, '.');
        int k = kind_of_name(nm, 1, st.mode), sn = sniff(p[i], &st);
        char ex[160], lw[24];
        snprintf(lw, sizeof lw, "%s", kind_word(k));
        for (char *c = lw; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32; else if (*c == ' ') *c = '-';
        if (sn == 2 && win < 0) {       /* (-o, a drop on the desktop: a program is never started that way) */
            say("%s: a program: open it in Files to start it", nm);
        } else if (sn == 2) {           /* a program: run in its folder */
            char *av[] = { p[i], 0 };
            run(av, dir);
        } else if (app_for(lw, ext ? ext + 1 : 0, ex, sizeof ex) || (sn == 1 && app_for("text", 0, ex, sizeof ex))) {
            char *av[] = { "/bin/sh", "-c", 0, 0 }, line[4 * ZPATH_MAX + 200];
            int o = snprintf(line, sizeof line, "%s '", ex);
            for (const char *c = p[i]; *c && o < (int)sizeof line - 8; c++)    /* (quoted for the shell: a ' as '\'') */
                if (*c == '\'') { memcpy(line + o, "'\\''", 4); o += 4; } else line[o++] = *c;
            line[o++] = '\'';
            line[o] = 0;
            av[2] = line;
            run(av, dir);
        } else if (sn == 4 && sys_stat("/bin/show", &st) == 0) {
            char *av[] = { "/bin/show", p[i], 0 };
            run(av, dir);
        } else if (sn == 1) {
            char *av[] = { "/bin/term", "-H", "-e", "/bin/less", p[i], 0 };
            run(av, dir);
        } else
            say("%s: no program opens this kind of file yet", nm);
    }
}
static void open_cur(void)
{
    if (cur >= L.nvis)
        return;
    char *p = ent_path(L.vis[cur]);
    if (p)
        open_paths(&p, 1);
    free(p);
}

/* ---- dialogs (the kit's windows) ---- */
static struct zt_win *dlg;
static char dlg_buf[256], dlg_from[ZPATH_MAX];   /* the field; the file a rename is for */
static int dlg_what;                    /* 'r' rename, 'n' a new folder, 'd' delete, 'p' paste over, 'e' empty trash */
static char **dlg_src;
static int dlg_n, dlg_op;
static char dlg_dest[ZPATH_MAX];
static void dlg_close(struct zt_win *z)
{
    (void)z;
    if (dlg) {
        zt_close(dlg);
        dlg = 0;
    }
    if (dlg_src)
        paths_free(dlg_src, dlg_n);
    dlg_src = 0;
    dlg_n = 0;
}
static void dlg_key(struct zt_win *z, int k) { if (k == 27) dlg_close(z); }
static int name_ok(const char *n)
{
    return n[0] && strcmp(n, ".") && strcmp(n, "..") && !strchr(n, '/') && strlen(n) < 200;
}
static void dlg_ok(struct zt_w *w)
{
    (void)w;
    int what = dlg_what;
    if (what == 'r' || what == 'n') {
        if (!name_ok(dlg_buf)) {
            say("\"%s\" cannot be a name", dlg_buf);
            return;
        }
        char *t = path_join(L.dir, dlg_buf);
        struct ustat st;
        int r = !t ? -ENAMETOOLONG : sys_lstat(t, &st) == 0 ? -EEXIST : 0;
        if (!r && what == 'r') {
            r = dlg_from[0] ? sys_rename(dlg_from, t) : -ENOENT;    /* (the file the question named, wherever the
                                                                     * cursor went meanwhile) */
        } else if (!r)
            r = sys_mkdir(t);
        free(t);
        if (r < 0) {
            say("%s: %s", dlg_buf, zstrerror(r) ? zstrerror(r) : "failed");
            return;
        }
        if (verbose)
            dprintf(1, "zenith-files: %s %s\n", what == 'r' ? "renamed to" : "new folder", dlg_buf);
        char nm[256];
        snprintf(nm, sizeof nm, "%s", dlg_buf);
        dlg_close(0);
        reload();
        for (int k = 0; k < L.nvis; k++)
            if (!strcmp(NM(&L, L.vis[k]), nm)) cur = k;
        show_cur();
        return;
    }
    int r = 0;
    if (what == 'd') {
        for (int i = 0; in_trash() && i < dlg_n; i++) {     /* (in the trash: their .trashinfo go too) */
            const char *b = strrchr(dlg_src[i], '/');
            char ip[ZPATH_MAX + 32];
            snprintf(ip, sizeof ip, "%.*s/info/%s.trashinfo", (int)strlen(L.dir) - 6, L.dir, b ? b + 1 : dlg_src[i]);
            sys_unlink(ip);
        }
        r = op_start(OP_DELETE, dlg_src, dlg_n, 0);
    }
    else if (what == 'p')
        r = op_start(dlg_op, dlg_src, dlg_n, dlg_dest);
    else if (what == 'e')
        r = trash_empty();
    if (r < 0)
        say("%s", zstrerror(r) ? zstrerror(r) : "failed");
    dlg_close(0);
    dirty |= DR_STATUS;
}
static void dlg_cancel(struct zt_w *w) { (void)w; dlg_close(0); }
static void dialog(const char *title, const char *text, int field, const char *okname)
{
    if (dlg) {                          /* (the old one goes, its paths kept: the caller set the new ones) */
        zt_close(dlg);
        dlg = 0;
    }
    struct zt_w *box = zt_vbox(), *row;
    zt_add(box, zt_label(text));
    struct zt_w *f = 0;
    if (field)
        f = zt_add(box, zt_field(dlg_buf, sizeof dlg_buf, dlg_ok));
    row = zt_add(box, zt_hbox());
    row->flags |= ZWF_FILL;
    zt_add(row, zt_space());
    zt_add(row, zt_button("Cancel", dlg_cancel));
    zt_add(row, zt_button(okname, dlg_ok))->flags |= ZWF_DEFAULT;
    dlg = zt_window(title, box, 0, 0);
    if (dlg) {
        dlg->close = dlg_close;
        dlg->key = dlg_key;
        if (f)
            dlg->focus = f;
    }
}
static char dlg_text[160];
static void dlg_new(int what, char **src, int n)   /* a question's paths (the last question's given back) */
{
    if (dlg_src && dlg_src != src)
        paths_free(dlg_src, dlg_n);
    dlg_what = what;
    dlg_src = src;
    dlg_n = n;
}
static void ask_rename(void)
{
    if (cur >= L.nvis)
        return;
    dlg_new('r', 0, 0);
    char *from = ent_path(L.vis[cur]);
    snprintf(dlg_from, sizeof dlg_from, "%s", from ? from : "");
    free(from);
    snprintf(dlg_buf, sizeof dlg_buf, "%s", NM(&L, L.vis[cur]));
    snprintf(dlg_text, sizeof dlg_text, "A new name for %.60s:", dlg_buf);
    dialog("Rename", dlg_text, 1, "Rename");
}
static void ask_mkdir(void)
{
    dlg_new('n', 0, 0);
    snprintf(dlg_buf, sizeof dlg_buf, "New folder");
    dialog("New folder", "The new folder's name:", 1, "Create");
}
/* copy or move the paths into dest; asks first when names are there already */
static void put_into(int op, char **src, int n, const char *dest)
{
    char rd[ZPATH_MAX], rs[ZPATH_MAX];
    if (zrealpath(dest, rd, sizeof rd) < 0)
        snprintf(rd, sizeof rd, "%s", dest);
    int exist = 0, rl = (int)strlen(rd);
    for (int i = 0; i < n; i++) {
        char pd[ZPATH_MAX];
        snprintf(pd, sizeof pd, "%s", src[i]);
        char *s = strrchr(pd, '/');
        if (s == pd) pd[1] = 0; else if (s) *s = 0;
        if (zrealpath(pd, rs, sizeof rs) == 0 && !strcmp(rs, rd) && op != OP_LINK) {
            say("%s is already here", strrchr(src[i], '/') + 1);
            paths_free(src, n);
            return;
        }
        if (zrealpath(src[i], rs, sizeof rs) == 0) {
            int sl = (int)strlen(rs);
            if (!strncmp(rd, rs, (u32)sl) && (rd[sl] == '/' || !rd[sl] || (sl == 1 && rl > 1))) {
                say("%s cannot go into itself", strrchr(src[i], '/') + 1);
                paths_free(src, n);
                return;
            }
        }
        char *t = path_join(dest, strrchr(src[i], '/') + 1);
        struct ustat st;
        exist += t && sys_lstat(t, &st) == 0;
        free(t);
    }
    if (exist && op != OP_LINK) {
        dlg_new('p', src, n);
        dlg_op = op;
        snprintf(dlg_dest, sizeof dlg_dest, "%s", dest);
        snprintf(dlg_text, sizeof dlg_text, "%d of the names %s in %.40s already. Replace %s?", exist,
                 exist == 1 ? "is" : "are", strrchr(dest, '/') && strrchr(dest, '/')[1] ? strrchr(dest, '/') + 1 : dest,
                 exist == 1 ? "it" : "them");
        dialog("Replace?", dlg_text, 0, "Replace");
        return;
    }
    int r = op_start(op, src, n, dest);
    if (r < 0)
        say("%s", zstrerror(r) ? zstrerror(r) : "failed");
    paths_free(src, n);
    dirty |= DR_STATUS;
}

/* ---- the clipboard: ~/.cache/zenith/clipboard ("copy" or "cut", then the paths), so windows share it ---- */
static void clip_path(char *o, int cap)
{
    const char *h = getenv("HOME");
    snprintf(o, (u32)cap, "%s/.cache/zenith/clipboard", h && strcmp(h, "/") ? h : "");
}
static void clip_put(int cut)
{
    char **v, p[ZPATH_MAX];
    int n = sel_paths(&v);
    if (!n)
        return;
    u32 bytes = 8;
    for (int i = 0; i < n; i++)
        bytes += (u32)strlen(v[i]) + 1;
    if (n > 1024 || bytes > (64u << 10)) {
        say("at most 1024 items and 64 KB of paths at once (%d selected)", n);
        paths_free(v, n);
        return;
    }
    clip_path(p, sizeof p);
    char d[ZPATH_MAX];
    snprintf(d, sizeof d, "%s", p);
    *strrchr(d, '/') = 0;
    sys_mkdir(d);
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd >= 0) {
        dprintf(fd, "%s\n", cut ? "cut" : "copy");
        for (int i = 0; i < n; i++)
            dprintf(fd, "%s\n", v[i]);
        sys_close(fd);
    }
    say("%d %s %s: paste with Ctrl-V", n, n == 1 ? "item" : "items", cut ? "cut" : "copied");
    paths_free(v, n);
}
static void clip_paste(void)
{
    char p[ZPATH_MAX];
    clip_path(p, sizeof p);
    u32 len;
    char *f = zslurp(p, 64u << 10, &len);
    if (!f) {
        say("nothing copied or cut");
        return;
    }
    int cut = !strncmp(f, "cut\n", 4), n = 0;
    char **v = calloc(1024, sizeof *v);
    int lost = 0;
    for (char *l = strchr(f, '\n'), *e; v && l && *++l; l = e) {
        e = strchr(l, '\n');
        if (!e) break;
        *e = 0;
        if (l[0] == '/' && (n == 1024 || !(v[n] = strdup(l))))
            lost++;
        else if (l[0] == '/')
            n++;
    }
    if (lost) {                         /* (a limit is said, never a silent part of the paste) */
        say("%d paths over the limit of 1024 or no memory: nothing pasted", lost);
        paths_free(v, n);
        free(f);
        return;
    }
    free(f);
    if (cut)
        sys_unlink(p);                  /* (a cut is pasted once) */
    if (v && n)
        put_into(cut ? OP_MOVE : OP_COPY, v, n, L.dir);
    else
        free(v);
}

/* ---- drag and drop (DPY_DND) ---- */
static int press_k = -1, press_x, press_y, thumb_drag, thumb_dy, drag_h;
static void drag_start(void)
{
    char **v;
    int n = sel_paths(&v);
    if (!n)
        return;
    u32 len = 0;
    for (int i = 0; i < n; i++)
        len += (u32)strlen(v[i]) + 1;
    char *d = len <= DPY_DNDMAX ? malloc(len + 1) : 0;
    if (!d) {
        say(len > DPY_DNDMAX ? "too many to drag at once: copy and paste them" : "no memory");
        paths_free(v, n);
        return;
    }
    u32 o = 0;
    for (int i = 0; i < n; i++)
        o += (u32)sprintf(d + o, "%s\n", v[i]);
    struct dpydnd q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.flags = n > 1 ? DNDF_MANY : 0;
    struct ent *e = &L.e[L.vis[cur]];
    int big = zt_iconpx(32) > 32;           /* (the server takes a picture of 32 x 32 at most: at 2x the 16's) */
    q.image = (u16)(e->img && e->iw <= 32 && e->ih <= 32 ? e->img : zt_icon(kind_icon(e->kind), big ? 16 : 32));
    q.dx = (signed char)(-zt_iconpx(32) / 2);
    q.dy = 4;
    q.count = (u16)n;
    strcpy(q.type, DND_PATHS);
    q.data = (unsigned)d;
    q.len = len;
    int r = dpy_call(DPY_DND, DND_START, (unsigned)&q, 0, 0);
    drag_h = r > 0 ? r : 0;
    if (verbose)
        dprintf(1, "zenith-files: drag %d items: %d\n", n, r);
    if (r < 0 && r != -EBUSY)           /* (-EBUSY: the button was let go before the server saw the drag) */
        say("drag: %s", zstrerror(r) ? zstrerror(r) : "refused");
    free(d);
    paths_free(v, n);
}
static int entry_at(int x, int y)       /* the entry (L index) under x, y in the view, -1 none */
{
    if (x < vx || x >= vx + vw - sb || y < vy || y >= vy + vh)
        return -1;
    for (int k = top * cols; k < (top + rows) * cols && k < L.nvis; k++) {
        int cx, cy;
        cell_rect(k, &cx, &cy);
        if (x >= cx && x < cx + cw && y >= cy && y < cy + ch)
            return k;
    }
    return -1;
}
static int place_at(int x, int y)
{
    if (!sidew || x >= sidew || y < place_y(0))
        return -1;
    int k = (y - place_y(0)) / rowh;
    return k < nplace ? k : -1;
}
static void drop_event(const struct dpyev *e)
{
    if (e->code == DROP_END) {          /* our drag ended: a move elsewhere changed this folder */
        drag_h = 0;
        if (verbose)
            dprintf(1, "zenith-files: drag ended on window %d\n", e->w);
        return;
    }
    int hl = -2;
    if (e->code == DROP_OVER || e->code == DROP_DROP) {
        int k = entry_at(e->x, e->y), p = place_at(e->x, e->y);
        hl = p >= 0 && place[p].net ? -2 : p >= 0 ? -3 - p : k >= 0 && L.e[L.vis[k]].type == 2 ? L.vis[k] : e->y >= vy ? -1 : -2;
    }
    if (e->code != DROP_DROP) {
        if (hl != drop_hl) {
            drop_hl = hl;
            dirty |= DR_VIEW | DR_SIDE;
        }
        return;
    }
    drop_hl = -2;
    dirty |= DR_VIEW | DR_SIDE;
    struct dpydnd q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    char *buf = malloc(DPY_DNDMAX + 1);
    q.data = (unsigned)buf;
    q.len = DPY_DNDMAX;
    int r = buf ? dpy_call(DPY_DND, DND_GET, e->arg, (unsigned)&q, 0) : -ENOMEM;
    if (r < 0 || strcmp(q.type, DND_PATHS) || hl == -2) {
        free(buf);
        if (r < 0) say("the drop: %s", zstrerror(r) ? zstrerror(r) : "failed");
        return;
    }
    buf[r] = 0;
    char dest[ZPATH_MAX];
    if (hl <= -3)
        snprintf(dest, sizeof dest, "%s", place[-3 - hl].path);
    else if (hl >= 0) {
        char *p = ent_path(hl);
        snprintf(dest, sizeof dest, "%s", p ? p : L.dir);
        free(p);
    } else
        snprintf(dest, sizeof dest, "%s", L.dir);
    char **v = calloc(1024, sizeof *v);
    int n = 0, lost = 0;
    for (char *l = buf, *nl; v && *l; l = nl + 1) {
        if (!(nl = strchr(l, '\n'))) break;
        *nl = 0;
        if (l[0] != '/' || !strcmp(l, dest))
            continue;
        if (n == 1024 || !(v[n] = strdup(l)))
            lost++;
        else
            n++;
    }
    free(buf);
    if (lost || !v) {
        say("the drop: %d paths over the limit of 1024 or no memory: nothing done", lost);
        if (v) paths_free(v, n);
        return;
    }
    int op = e->qual & (GQ_LSHIFT | GQ_RSHIFT) ? OP_MOVE : e->qual & (GQ_LALT | GQ_RALT) ? OP_LINK : OP_COPY;
    if (hl <= -3 && !strcmp(place[-3 - hl].icon, "trash")) {   /* (onto the trash: moved there, restorable) */
        if (n) op_start(OP_TRASH, v, n, 0);
        paths_free(v, n);
        return;
    }
    if (verbose)
        dprintf(1, "zenith-files: drop of %d items into %s (%s; qualifiers 0x%x)\n", n, dest,
                op == OP_MOVE ? "move" : op == OP_LINK ? "link" : "copy", e->qual);
    if (n)
        put_into(op, v, n, dest);
    else
        free(v);
}

/* ---- keys (display/keys.h: ~/.config/zenith-files/keys) ---- */
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_PGUP, A_PGDN, A_OPEN, A_PARENT, A_BACK, A_FORWARD, A_SELECT,
       A_ALL, A_COPY, A_CUT, A_PASTE, A_TRASH, A_DELETE, A_RENAME, A_MKDIR, A_NEWWIN, A_FILTER, A_VIEW, A_HIDDEN,
       A_RELOAD, A_HOME, A_PLACES, A_HELP, A_CANCEL, A_CLOSE, A_RESTORE, A_FIRST, A_LAST, A_N };
static const char *const actname[A_N] = {
    "none", "up", "down", "left", "right", "page-up", "page-down", "open", "parent", "back", "forward", "select",
    "select-all", "copy", "cut", "paste", "trash", "delete", "rename", "new-folder", "new-window", "filter", "view",
    "hidden", "reload", "home", "places", "help", "cancel", "close", "restore", "first", "last" };
static const char defaults[] =
    "# zenith-files' keys (docs/man/zenith-files.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "# Letters typed without a key of their own go into the filter.\n[main]\n"
    "<Up> up\n<Down> down\n<Left> left\n<Right> right\n<S-Up> page-up\n<S-Down> page-down\n<S-Left> first\n"
    "<S-Right> last\n<Return> open\n<BS> parent\n<C-Up> parent\n<C-Left> back\n<C-Right> forward\n<Space> select\n"
    "<C-a> select-all\n<C-c> copy\n<C-x> cut\n<C-v> paste\n<Del> trash\n<C-d> delete\n<F2> rename\n"
    "<C-k> new-folder\n<C-n> new-window\n<C-f> filter\n<C-l> view\n<F9> hidden\n<F5> reload\n<C-o> home\n"
    "<Tab> places\n<Help> help\n<F1> help\n<Esc> cancel\n<C-w> close\n<C-q> close\n<C-r> restore\n";
static struct kbind binds[96];
static struct keyset K = { actname, A_N, binds, 0, 96, "" };
static struct zt_win *helpw;
static const char *help_item(struct zt_w *w, int i)
{
    (void)w;
    static char b[80];
    int k = 0;
    for (int j = 0; j < K.n; j++)
        if (K.b[j].act && k++ == i) {
            char n1[12], n2[12] = "";
            keys_name(K.b[j].k1, n1);
            if (K.b[j].k2) keys_name(K.b[j].k2, n2);
            snprintf(b, sizeof b, "%-10s%-4s %s", n1, n2, actname[K.b[j].act]);
            return b;
        }
    return "";
}
static void help_close(struct zt_win *z) { (void)z; if (helpw) zt_close(helpw); helpw = 0; }
static void help_key(struct zt_win *z, int k) { if (k == 27 || k == 'q') help_close(z); }
static void help(void)
{
    if (helpw)
        return;
    int n = 0;
    for (int j = 0; j < K.n; j++)
        n += K.b[j].act != 0;
    struct zt_w *box = zt_vbox();
    zt_add(box, zt_head("Keys"));
    zt_add(box, zt_label("~/.config/zenith-files/keys changes them. Esc closes this."))->flags |= ZWF_DIM | ZWF_SMALL;
    struct zt_w *l = zt_add(box, zt_list(n, help_item, 0));
    l->sh = (short)(10 * zt_th.row);
    helpw = zt_window("zenith-files keys", box, 0, 0);
    if (helpw) {
        helpw->close = help_close;
        helpw->key = help_key;
        helpw->focus = l;
    }
}
static void move_cur(int d, int extend)
{
    int o = cur;
    cur += d;
    if (cur < 0) cur = 0;
    if (cur >= L.nvis) cur = L.nvis - 1;
    if (cur < 0) cur = 0;
    if (extend)
        sel_snap();
    if (extend && L.nvis)
        for (int k = o < cur ? o : cur; k <= (o < cur ? cur : o); k++)
            L.e[L.vis[k]].fl |= F_SEL;
    if (extend)
        sel_changed();                  /* (D72 6: the cells newly selected, before any scroll) */
    int ot = top;
    show_cur();
    if (top != ot)
        view_scrolled(ot);              /* (D72 6: the rows that stay copied) */
    draw_cell(o);
    draw_cell(cur);
    dirty |= DR_STATUS;
}
static void filter_changed(void)
{
    list_filter(filter);
    cur = top = 0;
    dirty |= DR_BAR | DR_VIEW;
}
static void act(int a)
{
    msg[0] = 0;
    if (verbose)
        dprintf(1, "zenith-files: act %s\n", actname[a]);
    char **v;
    int n;
    switch (a) {
    case A_UP: if (focus_side) { if (side_cur > 0) side_cur--; dirty |= DR_SIDE; } else move_cur(-cols, 0); break;
    case A_DOWN: if (focus_side) { if (side_cur < nplace - 1) side_cur++; dirty |= DR_SIDE; } else move_cur(cols, 0); break;
    case A_LEFT: if (!focus_side) move_cur(-1, 0); break;
    case A_RIGHT: if (!focus_side) move_cur(1, 0); break;
    case A_PGUP: move_cur(-rows * cols, 0); break;
    case A_PGDN: move_cur(rows * cols, 0); break;
    case A_FIRST: move_cur(-cur, 0); break;
    case A_LAST: move_cur(L.nvis - 1 - cur, 0); break;
    case A_OPEN:
        if (focus_side) { focus_side = 0; if (place[side_cur].net) places_click(side_cur); else go_to(place[side_cur].path, 0, 1); }
        else if (sel_count() > 1 && (n = sel_paths(&v))) { open_paths(v, n); paths_free(v, n); }
        else open_cur();
        break;
    case A_PARENT: go_parent(); break;
    case A_BACK: if (hpos > 0) { hpos--; go_to(hist[hpos], 0, 0); } break;
    case A_FORWARD: if (hpos < nhist - 1) { hpos++; go_to(hist[hpos], 0, 0); } break;
    case A_SELECT:
        if (cur < L.nvis) { L.e[L.vis[cur]].fl ^= F_SEL; draw_cell(cur); move_cur(1, 0); }    /* (D72 6) */
        break;
    case A_ALL: {
        int all = sel_count() == L.nvis;
        sel_snap();
        for (int k = 0; k < L.nvis; k++)
            L.e[L.vis[k]].fl = (u8)(all ? L.e[L.vis[k]].fl & ~F_SEL : L.e[L.vis[k]].fl | F_SEL);
        sel_changed();
        break;
    }
    case A_COPY: clip_put(0); break;
    case A_CUT: clip_put(1); break;
    case A_PASTE: clip_paste(); break;
    case A_TRASH:
        if ((n = sel_paths(&v))) {
            if (in_trash()) {           /* (in the trash: for good, after asking) */
                dlg_new('d', v, n);
                snprintf(dlg_text, sizeof dlg_text, "Delete %d %s for good?", n, n == 1 ? "item" : "items");
                dialog("Delete", dlg_text, 0, "Delete");
            } else {
                op_start(OP_TRASH, v, n, 0);
                paths_free(v, n);
            }
        }
        break;
    case A_DELETE:
        if ((n = sel_paths(&v))) {
            dlg_new('d', v, n);
            if (n == 1)
                snprintf(dlg_text, sizeof dlg_text, "Delete %.60s for good (not to the trash)?", strrchr(v[0], '/') + 1);
            else
                snprintf(dlg_text, sizeof dlg_text, "Delete %d items for good (not to the trash)?", n);
            dialog("Delete", dlg_text, 0, "Delete");
        }
        break;
    case A_RESTORE:
        if (in_trash()) {
            int ok;
            if (!sel_count() && cur < L.nvis) L.e[L.vis[cur]].fl |= F_SEL;
            trash_restore(&ok);
            if (ok) say("%d restored", ok);
            reload();
        } else
            say("restore: only in the trash");
        break;
    case A_RENAME: ask_rename(); break;
    case A_MKDIR: ask_mkdir(); break;
    case A_NEWWIN: { char *av[] = { "/bin/zenith-files", L.dir, 0 }; run(av, 0); break; }
    case A_FILTER: filter_on = 1; dirty |= DR_BAR | DR_VIEW; break;
    case A_VIEW: view_list = !is_list(); layout(); show_cur(); dirty = DR_ALL; break;
    case A_HIDDEN: show_hidden = !show_hidden; reload(); break;
    case A_RELOAD: reload(); break;
    case A_HOME: if (getenv("HOME")) go_to(getenv("HOME"), 0, 1); break;
    case A_PLACES: if (sidew) { focus_side = !focus_side; dirty |= DR_SIDE | DR_VIEW; } break;
    case A_HELP: help(); break;
    case A_CANCEL:
        if (op_busy()) op_cancel();
        else if (filter[0] || filter_on) { filter[0] = 0; filter_on = 0; filter_changed(); }
        else if (sel_count()) { sel_snap(); sel_clear(); sel_changed(); }
        else quit = 1;                  /* (nothing to cancel: the window closes, as every Zenith program's, D70 29) */
        break;
    case A_CLOSE: quit = 1; break;
    }
    if (verbose && (a <= A_PGDN || a == A_FIRST || a == A_LAST) && cur < L.nvis)
        dprintf(1, "zenith-files: cursor %d %s\n", cur, NM(&L, L.vis[cur]));
}
static int prefix;
static void key(const struct dpyev *e)
{
    if (e->code & 0x80)
        return;
    int k = keys_code(e), d = keys_wheel(e);
    if (d) {                            /* (D135) the view scrolls, the cursor stays */
        int ot = top, mx = nrows_all() - rows;
        top += is_list() ? d : d / 3;
        if (top > mx) top = mx;
        if (top < 0) top = 0;
        if (top != ot) view_scrolled(ot);
        return;
    }
    if (!k)
        return;
    if (filter_on) {                    /* the filter field has the keys it can use */
        int fl = (int)strlen(filter);
        if (k == 8 || k == 127) {
            while (fl > 0 && ((u8)filter[--fl] & 0xC0) == 0x80) ;
            filter[fl] = 0;
            filter_changed();
            return;
        }
        if (k == 13 || k == ZK_DOWN || k == 9) {
            filter_on = 0;
            dirty |= DR_BAR | DR_VIEW;
            if (k == 13 && L.nvis == 1) open_cur();
            return;
        }
    }
    const struct kbind *b = 0;
    if (prefix) {
        b = keys_find(&K, prefix, k);
        prefix = 0;
    } else if (keys_prefix(&K, k)) {
        prefix = k;
        return;
    } else
        b = keys_find(&K, k, 0);
    if (b && b->act && !(filter_on && k < 256 && k >= 32)) {
        act(b->act);
        return;
    }
    int n = 0;                          /* a typed character: into the filter (search as you type) */
    while (n < 4 && e->ch[n]) n++;
    if (n && (u8)e->ch[0] >= 0x20 && e->ch[0] != 0x7F) {
        int fl = (int)strlen(filter);
        if (fl + n < (int)sizeof filter) {
            memcpy(filter + fl, e->ch, (u32)n);
            filter[fl + n] = 0;
            filter_on = 1;
            filter_changed();
            if (verbose)
                dprintf(1, "zenith-files: filter \"%s\": %d match\n", filter, L.nvis);
        }
    }
}

/* ---- the mouse ---- */
static void click(const struct dpyev *e)
{
    int x = e->x, y = e->y, down = !(e->code & 0x80), dbl = e->arg == 2;
    if ((e->code & 0x7F) != 1)
        return;
    if (!down) {
        press_k = -1;
        thumb_drag = 0;
        return;
    }
    msg[0] = 0;
    if (y < barh) {                     /* the path bar */
        int s = CTL;
        if (x >= U && x < U + s) act(A_BACK);
        else if (x >= 2 * U + s && x < 2 * U + 2 * s) act(A_FORWARD);
        else if (x >= 4 * U + 2 * s && x < 4 * U + 3 * s) act(A_PARENT);
        else if (x >= ffx && x < ffx + ffw) { filter_on = 1; dirty |= DR_BAR | DR_VIEW; }
        else if (x >= vbx) act(A_VIEW);
        else
            for (int i = 0; i < nseg; i++)
                if (x >= seg[i].x && x < seg[i].x + seg[i].w) {
                    char d[ZPATH_MAX];
                    snprintf(d, sizeof d, "%.*s", seg[i].at, L.dir);
                    go_to(d[0] ? d : "/", 0, 1);
                    break;
                }
        return;
    }
    if (filter_on) {
        filter_on = 0;
        dirty |= DR_BAR;
    }
    int p = place_at(x, y);
    if (p >= 0) {
        focus_side = 0;
        if (place[p].net) places_click(p); else go_to(place[p].path, 0, 1);
        return;
    }
    if (x >= vx + vw - sb && x < vx + vw && y >= vy && y < vy + vh) {   /* the scroll bar */
        int t0, t1;
        if (bar_geom(&t0, &t1)) {
            if (y >= t0 && y < t0 + t1) {
                thumb_drag = 1;
                thumb_dy = y - t0;
            } else {                    /* (a page: the view whole) */
                top += y < t0 ? -rows : rows;
                int mx = nrows_all() - rows;
                if (top > mx) top = mx;
                if (top < 0) top = 0;
                dirty |= DR_VIEW;
            }
        }
        return;
    }
    focus_side = 0;
    int k = entry_at(x, y);
    if (k < 0) {
        if (!(e->qual & (GQ_LSHIFT | GQ_RSHIFT)) && sel_count()) {
            sel_snap();
            sel_clear();
            sel_changed();
        }
        return;
    }
    int i = L.vis[k], o = cur;
    sel_snap();                         /* (D72 6: the cells whose selection changes, the cursor's old and new) */
    if (e->qual & (GQ_LSHIFT | GQ_RSHIFT))
        L.e[i].fl ^= F_SEL;             /* Shift: one more (or one less), as Workbench */
    else if (!(L.e[i].fl & F_SEL)) {
        sel_clear();
        L.e[i].fl |= F_SEL;
    }
    cur = k;
    press_k = k;
    press_x = x;
    press_y = y;
    if (verbose)
        dprintf(1, "zenith-files: click %s%s\n", NM(&L, i), dbl ? " (double)" : "");
    if (dbl && !(e->qual & (GQ_LSHIFT | GQ_RSHIFT))) {
        press_k = -1;
        sel_clear();
        open_cur();
        dirty |= DR_VIEW;
        return;
    }
    sel_changed();
    draw_cell(o);
    draw_cell(k);
}
static void motion(const struct dpyev *e)
{
    if (thumb_drag) {
        int all = nrows_all(), track = vh - 2, t0, t1;
        if (!bar_geom(&t0, &t1))
            return;
        int nt = (int)((long)(e->y - thumb_dy - vy - 1) * (all - rows) / (track - t1 > 0 ? track - t1 : 1));
        if (nt < 0) nt = 0;
        if (nt > all - rows) nt = all - rows;
        if (nt != top) {
            int ot = top;
            top = nt;
            view_scrolled(ot);          /* (D72 6) */
        }
        return;
    }
    if (press_k >= 0 && (e->qual & GQ_LBUTTON) && !drag_h &&
        (e->x - press_x > 4 || press_x - e->x > 4 || e->y - press_y > 4 || press_y - e->y > 4)) {
        press_k = -1;
        drag_start();
    }
}

/* ---- events ---- */
static void menus(void)
{
    static const char m[] = "File\tOpen\tNew window\tNew folder\tRename\tMove to the trash\tDelete for good\tClose\n"
                  "Edit\tCut\tCopy\tPaste\tSelect all\n"
                  "View\tIcons or list\tShow hidden files\tReload\n"
                  "Go\tBack\tForward\tUp\tHome\tTrash\n"
                  "Trash\tRestore\tEmpty the trash";
    dpy_menu(win, m, (int)sizeof m - 1);
}
static void menu_pick(int m, int item)
{
    static const u8 map[5][8] = {
        { A_OPEN, A_NEWWIN, A_MKDIR, A_RENAME, A_TRASH, A_DELETE, A_CLOSE },
        { A_CUT, A_COPY, A_PASTE, A_ALL },
        { A_VIEW, A_HIDDEN, A_RELOAD },
        { A_BACK, A_FORWARD, A_PARENT, A_HOME, 0 },
        { A_RESTORE, 0 },
    };
    if (m == 3 && item == 4) {
        for (int k = 0; k < nplace; k++)
            if (!strcmp(place[k].icon, "trash")) go_to(place[k].path, 0, 1);
        return;
    }
    if (m == 4 && item == 1) {
        dlg_new('e', 0, 0);
        dialog("Empty the trash", "Delete everything in the trash for good?", 0, "Empty");
        return;
    }
    if (m >= 0 && m < 5 && item >= 0 && item < 8 && map[m][item])
        act(map[m][item]);
}
static u32 last_check;
static int event(struct dpyev *e)
{
    if (e->win != (unsigned)win || win < 0)
        return 0;                       /* (a dialog's: the kit's) */
    switch (e->type) {
    case EV_EXPOSE: zt_dmg_add(&xd, e->x, e->y, e->w, e->h); break;
    case EV_RESIZE: W = e->w; H = e->h; layout(); show_cur(); dirty = DR_ALL; break;
    case EV_FOCUS:
        active = e->arg;
        if (active)                     /* (another window may have changed the folder) */
            last_check = 0;
        if (active) {                   /* (zenith-connect may have connected a place: D71 12.3) */
            places_read();
            if (side_cur >= nplace) side_cur = nplace ? nplace - 1 : 0;
        }
        dirty |= DR_VIEW | DR_BAR | DR_SIDE;
        break;
    case EV_KEY: key(e); break;
    case EV_BUTTON: click(e); break;
    case EV_MOTION: motion(e); break;
    case EV_DROP: drop_event(e); break;
    case EV_CLOSE: quit = 1; break;
    case EV_MENU: menu_pick(e->code, e->arg & 0xFF); break;
    }
    return 1;
}
static void theme_changed(void) { layout(); show_cur(); dirty = DR_ALL; }

static const char USAGE[] = "usage: zenith-files [-v] [-at X Y] [-size W H] [FOLDER]\n"
                            "       zenith-files -o PATH...\n       zenith-files -K\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) {
        dprintf(1, "%s", defaults);
        return 0;
    }
    int opening = 0;
    for (; a < argc && argv[a][0] == '-'; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-o")) opening = 1;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (opening) {                      /* each path with its program (the session's desktop drops come here) */
        if (a >= argc)
            zusage(USAGE);
        if (zt_open("zenith-files") < 0) { /* (the theme's kinds only; no window) */ }
        open_paths(argv + a, argc - a);
        if (msg[0])
            dprintf(2, "zenith-files: %s\n", msg);
        return msg[0] ? 1 : 0;
    }
    if (argc - a > 1)
        zusage(USAGE);
    const char *start = a < argc ? argv[a] : getenv("HOME") ? getenv("HOME") : "/";
    u32 t0 = sys_hrtime();
    int r = zt_open("zenith-files");
    if (r < 0) {
        dprintf(2, "zenith-files: the display server: %s\n", zstrerror(r) ? zstrerror(r) : "not reachable");
        return 1;
    }
    u32 t1 = sys_hrtime();
#ifdef ZT_PROFILE
    zt_prof();
#endif
    if (keys_load(&K, defaults, sizeof defaults - 1, "zenith-files") && verbose)
        dprintf(1, "zenith-files: wrote ~/.config/zenith-files/keys\n");
    if (K.bad[0])
        dprintf(2, "zenith-files: keys: %s\n", K.bad);
    places_read();
    W = ww > 0 ? ww : dpy_w >= 800 ? 600 : dpy_w * 3 / 4;
    H = wh > 0 ? wh : dpy_h >= 600 ? 400 : dpy_h * 2 / 3;
    win = dpy_window(WK_NORMAL, "Files", ax, ay, W, H, WF_DROP);
    if (win < 0) {
        dprintf(2, "zenith-files: the window: %s\n", zstrerror(win) ? zstrerror(win) : "refused");
        return 1;
    }
    struct dpyinfo in;
    if (dpy_info(win, &in) == 0) {
        W = in.w;
        H = in.h;
    }
    zt_event_hook = event;
    zt_theme_hook = theme_changed;
    zt_lost_hook = redraw;
    layout();
    menus();
    if (go_to(start, 0, 1) < 0 && !L.dir)
        go_to("/", 0, 1);
    draw_dirty();
    if (verbose && dpy_info(win, &in) == 0)
        dprintf(1, "zenith-files: window %d at %d,%d inside %dx%d, view at %d,%d, %s %dx%d cells of %dx%d, status %d, "
                "drawn in %u ms (the kit's theme %u ms)\n", win, in.ix, in.iy, W, H, vx, vy, is_list() ? "list" : "grid",
                cols, rows, cw, ch, stath, (sys_hrtime() - t0) / 709u, (t1 - t0) / 709u);
    u32 shown = sys_ticks();
    while (!quit) {
        int busy = L.z || op_busy();
        if (!busy && pics_fd() >= 0) {  /* a thumbnail's decoder: woken by its pipe or the display, not each tick */
            struct pollfd pf[2] = { { dpy_port(), POLLPORT | POLLRDBAND, 0 }, { pics_fd(), POLLIN, 0 } };
            sys_evwait(pf, 2, 25);
            if (zt_step(0) < 0)
                break;
        } else {                        /* (idle: woken for the folder's look every two seconds, not four times
                                         * a second: audit 2026-12-24, desktop-16) */
            int w = busy ? 1 : pics_busy() ? 25 : (int)(last_check + 200 - sys_ticks());
            if (zt_step(w < 1 ? 1 : w > 200 ? 200 : w) <= 0)
                break;
        }
        if (L.z) {                      /* a big folder: the next records, drawn a few times a second */
            list_step(256);
            if (!L.z || sys_ticks() - shown >= 25) {
                list_filter(filter);
                show_cur();
                dirty |= DR_VIEW;
                shown = sys_ticks();
                if (!L.z && verbose)
                    dprintf(1, "zenith-files: folder %s read, %d entries, in %u ms\n", L.dir, L.n,
                            (sys_hrtime() - read_t0) / 709u);
            }
        }
        op_poll();
        if (op_busy())
            dirty |= DR_STATUS;
        pics_step();
        if (!L.z && !op_busy() && sys_ticks() - last_check >= 200) {  /* the folder changed by someone else? */
            last_check = sys_ticks();
            struct ustat st;
            if (L.dir && sys_stat(L.dir, &st) == 0 && st.mtime != L.dmtime)
                reload();
        }
        if (!op_busy() && !pics_busy())        /* (the programs opened; never a child op or pics waits for) */
            while (sys_waitnb(-1) >= 0)
                ;
        draw_dirty();
    }
    pics_forget();
    zt_end();
    return 0;
}
