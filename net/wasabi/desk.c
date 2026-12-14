/* SPDX-License-Identifier: GPL-2.0-only */
/* wasabid's desktop (DESIGN D24, docs/d24-remote.md "Parity with the AmigaOS Wasabi"): GRAB (a console's or the
 * desktop's picture, a region of it, as RGB or QOI), SUM and WINDOWS of the desktop, MOUSE, UI and UIACT, and the
 * timed player of INPUTS' events (keys, characters through the keymap, the pointer). The desktop is the display
 * server's (the OS layer's wsb_os_dpy_*: DPY_REMOTE); every byte read back from it (titles, menus, a program's
 * widgets) is a program's and untrusted: lengths bounded, tabs and newlines replaced. */
#include "wasabi_int.h"
#include "../../display/menutext.h"
#include "../../display/proto.h"

#define FNV_BASIS 2166136261u
#define FNV_PRIME 16777619u
#define BTN_MS    40                    /* a pointer's button change stands at least this long (two frames: the
                                         * kernel samples the buttons once a vertical blank) */
#define UI_MS     1000                  /* UI: how long the programs' answers are waited for */
#define UI_OUT    49152                 /* UI's lines at most (AmigaOS's 48 KB): the rest is an ERR after them */

/* the desktop when it is on the display -> 1 (d filled) */
int desk_on(struct wsb_dpy *d)
{
    return !wsb_os_dpy_info(d) && (d->flags & WSB_DPY_SHOWN) && d->w && d->h;
}

/* how many times the client doubles a screen's rows in its picture (its row_scale: 640 x 256 is 2) */
int row_scale(int w, int h)
{
    int k = 1;
    while (h && w >= 2 * h * k)
        k *= 2;
    return k;
}

/* UTF-8 to Latin-1 in place (Wasabi's strings are Latin-1): a character past U+00FF becomes '?', a tab or a line
 * end a space; n bytes at most -> the new length */
static uint32_t lat1(char *s, uint32_t n)
{
    uint32_t i = 0, o = 0;
    while (i < n && s[i]) {
        uint8_t ch = (uint8_t)s[i];
        uint32_t cp = ch, k = 1;
        if (ch >= 0xC0 && ch < 0xE0 && i + 1 < n && ((uint8_t)s[i + 1] & 0xC0) == 0x80)
            cp = (uint32_t)(ch & 0x1F) << 6 | ((uint8_t)s[i + 1] & 0x3F), k = 2;
        else if (ch >= 0xE0) {                  /* (only its continuation bytes skipped: never past the 0) */
            uint32_t want = ch >= 0xF0 ? 4 : 3;
            cp = '?';
            while (k < want && i + k < n && ((uint8_t)s[i + k] & 0xC0) == 0x80)
                k++;
        } else if (ch >= 0x80)
            cp = '?';
        s[o++] = cp == '\t' || cp == '\n' || cp == '\r' ? ' ' : cp > 0xFF ? '?' : (char)cp;
        i += k;
    }
    s[o] = 0;
    return o;
}

/* ---- GRAB: a source of rows (a console's pens, the desktop's RGB), sent as RGB or QOI ---- */
struct grab {
    int desk, con;                      /* the desktop, or the console */
    int x, y, w, h;                     /* the region */
    int row, nb, bp;                    /* the next row to read; pixels in the band; the next one sent */
    int qoi, done;                      /* QOI's stream; the end marker sent */
    uint32_t left;                      /* pixels still to send */
    uint32_t changes, gen;              /* at the start (the note) */
    uint32_t idx[64], prev;             /* QOI's index and its previous pixel */
    int run;
    uint32_t cap;                       /* the band's room, pixels */
    uint8_t *pens;                      /* a console line's pens (after the band) */
    uint32_t band[];
};

static int band_fill(struct grab *gr)
{
    int rows = (int)(gr->cap / (uint32_t)gr->w), e;
    if (rows > gr->y + gr->h - gr->row)
        rows = gr->y + gr->h - gr->row;
    if (gr->desk) {
        e = wsb_os_dpy_pixels(gr->x, gr->row, gr->w, rows, gr->band, gr->cap * 4);
        if (e < 0)
            return e;
    } else {
        struct wsb_con_disp d;
        rows = 1;
        if ((e = wsb_os_con_line(gr->con, gr->row, gr->pens, (uint32_t)(gr->x + gr->w), &d)) < 0)
            return e;
        if (d.width < gr->x + gr->w)
            return -EAGAIN;
        for (int i = 0; i < gr->w; i++) {
            const uint8_t *c = d.rgb[gr->pens[gr->x + i] & 15];
            gr->band[i] = (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
        }
    }
    gr->row += rows;
    gr->nb = rows * gr->w;
    gr->bp = 0;
    return 0;
}

/* QOI's operations for pixel p (RGB, alpha 255) into o -> bytes (at most 5) */
static int qoi_px(struct grab *gr, uint32_t p, uint8_t *o, int last)
{
    int n = 0;
    if (p == gr->prev) {
        if (++gr->run == 62 || last) {
            o[n++] = (uint8_t)(0xC0 | (gr->run - 1));
            gr->run = 0;
        }
        return n;
    }
    if (gr->run) {
        o[n++] = (uint8_t)(0xC0 | (gr->run - 1));
        gr->run = 0;
    }
    int r = (int)(p >> 16 & 255), gg = (int)(p >> 8 & 255), b = (int)(p & 255);
    int h = (r * 3 + gg * 5 + b * 7 + 255 * 11) & 63;
    if (gr->idx[h] == (p | 0xFF000000u))
        o[n++] = (uint8_t)h;
    else {
        gr->idx[h] = p | 0xFF000000u;
        int dr = r - (int)(gr->prev >> 16 & 255), dg = gg - (int)(gr->prev >> 8 & 255), db = b - (int)(gr->prev & 255);
        int dr_dg = dr - dg, db_dg = db - dg;
        dr = (int8_t)dr, dg = (int8_t)dg, db = (int8_t)db, dr_dg = (int8_t)dr_dg, db_dg = (int8_t)db_dg;
        if (dr >= -2 && dr <= 1 && dg >= -2 && dg <= 1 && db >= -2 && db <= 1)
            o[n++] = (uint8_t)(0x40 | (dr + 2) << 4 | (dg + 2) << 2 | (db + 2));
        else if (dg >= -32 && dg <= 31 && dr_dg >= -8 && dr_dg <= 7 && db_dg >= -8 && db_dg <= 7) {
            o[n++] = (uint8_t)(0x80 | (dg + 32));
            o[n++] = (uint8_t)((dr_dg + 8) << 4 | (db_dg + 8));
        } else {
            o[n++] = 0xFE;
            o[n++] = (uint8_t)r;
            o[n++] = (uint8_t)gg;
            o[n++] = (uint8_t)b;
        }
    }
    gr->prev = p;
    return n;
}

static int grab_changed(struct grab *gr)
{
    if (gr->desk) {
        struct wsb_dpy d;
        return wsb_os_dpy_info(&d) || d.changes != gr->changes;
    }
    struct wsb_con_head h;
    struct wsb_con_disp d;
    return wsb_os_con_read(gr->con, &h, 0, 0) || h.changes != gr->changes ||
           (!wsb_os_con_line(gr->con, 0, gr->pens, (uint32_t)(gr->x + gr->w), &d) && d.generation != gr->gen);
}

void produce_grab(struct conn *c)
{
    struct grab *gr = (struct grab *)c->buf;
    while (!gr->done) {
        uint32_t room = qroom(c), n = 0;
        if (room < 64)
            return;
        uint8_t *o = qres(c, room);
        while (n + 8 <= room) {
            if (gr->bp == gr->nb) {
                if (gr->row == gr->y + gr->h) {
                    if (gr->qoi) {
                        static const uint8_t end[8] = { 0, 0, 0, 0, 0, 0, 0, 1 };
                        memcpy(o + n, end, 8);
                        n += 8;
                    }
                    gr->done = 1;
                    break;
                }
                int e = band_fill(gr);
                if (e) {
                    int dk = gr->desk;
                    if (n)
                        qcommit(c, WT_DATA, n);
                    conn_jobdone(c);
                    qerr(c, e == -EAGAIN ? 0 : e, 0, dk ? "the desktop changed its size during the grab" :
                         "the console was switched or changed its mode during the grab");
                    return;
                }
            }
            uint32_t p = gr->band[gr->bp++];
            gr->left--;
            if (gr->qoi)
                n += (uint32_t)qoi_px(gr, p, o + n, !gr->left);
            else {
                o[n++] = (uint8_t)(p >> 16);
                o[n++] = (uint8_t)(p >> 8);
                o[n++] = (uint8_t)p;
            }
        }
        qcommit(c, WT_DATA, n);
    }
    static const char note[] = "the picture changed while it was read (each line is right; the picture may mix "
                               "moments)";
    if (qroom(c) < sizeof note)
        return;
    if (grab_changed(gr)) {
        say("GRAB:", note);
        if (c->xflags & WG_NOTES)
            q(c, WT_STDERR, note, sizeof note - 1);
    }
    qend(c);
    conn_jobdone(c);
}

int name_con(const char *s)
{
    int n = 0;
    if (strncmp(s, "tty", 3) || !s[3])
        return -1;
    for (s += 3; *s; s++) {
        if (*s < '0' || *s > '9' || n > 10)
            return -1;
        n = n * 10 + (*s - '0');
    }
    return n >= 1 && n <= WSB_NCONS ? n : -1;
}
int shown_con(struct wsb_con_head *h)
{
    for (int n = 1; n <= WSB_NCONS; n++)
        if (!wsb_os_con_read(n, h, 0, 0) && h->shown)
            return n;
    return -1;
}
int desk_name(const char *s) { return !strcmp(s, "Zenith") || !strcmp(s, "Desktop") || !strcmp(s, "desktop"); }

void cmd_grab(struct conn *c, const uint8_t *p, uint32_t len)
{
    uint32_t off = 0, fl = 0, rx = 0, ry = 0, rw = 0, rh = 0;
    char name[64];
    struct wsb_con_head h;
    struct wsb_con_disp d;
    struct wsb_dpy dp;
    int con = -1, desk, W, H;
    if (!len || wsb_getstr(p, len, &off, name, sizeof name))
        name[0] = 0;
    else if (off < len && wsb_get32(p, len, &off, &fl))
        fl = 0;                                 /* the flags word (caps zenix): WG_NOTES, WG_REGION, WG_QOI */
    if ((fl & WG_REGION) && (wsb_get32(p, len, &off, &rx) || wsb_get32(p, len, &off, &rw))) {
        qerr(c, 0, 0, "bad GRAB region");
        return;
    }
    ry = rx & 0xFFFF, rx >>= 16, rh = rw & 0xFFFF, rw >>= 16;     /* (four i16, read as two u32) */
    desk = desk_on(&dp) && (!name[0] || desk_name(name));
    if (!desk) {
        if ((con = shown_con(&h)) < 0) { qerr(c, 0, 0, "no console is shown"); return; }
        if (name[0] && name_con(name) != con) {
            qerr(c, 0, 0, name_con(name) < 0 ? "no screen with that name (tty1-tty10, or Desktop)" :
                                               "only the console on the display can be grabbed");
            return;
        }
        uint8_t none;
        int e = wsb_os_con_line(con, 0, &none, 0, &d);
        if (e || !d.width || !d.height) { qerr(c, e, 0, "cannot read the display"); return; }
        W = d.width, H = d.height;
    } else
        W = dp.w, H = dp.h;
    int x = 0, y = 0, w = W, hh = H;
    if (fl & WG_REGION) {                       /* clipped to the screen, as SUM's */
        x = (int16_t)rx, y = (int16_t)ry, w = (int16_t)rw, hh = (int16_t)rh;
        int x1 = x + w > W ? W : x + w, y1 = y + hh > H ? H : y + hh;
        x = x < 0 ? 0 : x, y = y < 0 ? 0 : y;
        if (w <= 0 || hh <= 0 || x >= x1 || y >= y1) { qerr(c, 0, 0, "the region is off the screen"); return; }
        w = x1 - x, hh = y1 - y;
    }
    uint32_t cap = WSB_DPY_PIXMAX / 4;
    if (cap < (uint32_t)w)
        cap = (uint32_t)w;
    struct grab *gr = 0;
    while (!(gr = wsb_os_alloc(sizeof *gr + cap * 4 + (uint32_t)W)) && cap > (uint32_t)w * 2)
        cap /= 2;                               /* (a small machine: smaller bands) */
    if (!gr) { qerr(c, -ENOMEM, 0, "out of memory"); return; }
    memset(gr, 0, sizeof *gr);
    gr->desk = desk, gr->con = con;
    gr->x = x, gr->y = y, gr->w = w, gr->h = hh, gr->row = y;
    gr->cap = desk ? cap : (uint32_t)w;
    gr->pens = (uint8_t *)(gr->band + cap);
    gr->qoi = (fl & WG_QOI) != 0;
    gr->left = (uint32_t)w * (uint32_t)hh;
    gr->prev = 0;
    if (desk)
        gr->changes = dp.changes;
    else
        gr->changes = h.changes, gr->gen = d.generation;
    c->buf = (char *)gr;
    c->xflags = fl;
    uint8_t hd[14];
    if (gr->qoi) {
        memcpy(hd, "qoif", 4);
        put32(hd + 4, (uint32_t)w);
        put32(hd + 8, (uint32_t)hh);
        hd[12] = 3;
        hd[13] = 0;
        q(c, WT_DATA, hd, 14);
    } else {
        put32(hd, (uint32_t)w);
        put32(hd + 4, (uint32_t)hh);
        put32(hd + 8, 3);
        q(c, WT_DATA, hd, 12);
    }
    if (desk && (dp.flags & WSB_DPY_SCREEN)) {  /* (RM_PIXELS reads the desktop, not a program's own screen) */
        static const char sn[] = "a program's own screen is in front: this is the desktop behind it";
        say("GRAB:", sn);
        if (fl & WG_NOTES)
            q(c, WT_STDERR, sn, sizeof sn - 1);
    }
    c->job = J_GRAB;
}

/* ---- SUM of the desktop: FNV-1a over the region's RGB, read in bands ---- */
int desk_sum(struct conn *c, struct wsb_dpy *dp, int x, int y, int w, int h)
{
    if (!w || !h) { x = y = 0; w = dp->w; h = dp->h; }
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > dp->w ? dp->w : x + w, y1 = y + h > dp->h ? dp->h : y + h;
    if (x0 >= x1 || y0 >= y1) { qerr(c, 0, 0, "the region is off the screen"); return 0; }
    uint32_t cap = WSB_DPY_PIXMAX / 4, rw = (uint32_t)(x1 - x0);
    uint32_t *b;
    while (!(b = wsb_os_alloc(cap * 4)) && cap > rw * 2)
        cap /= 2;
    if (!b || cap < rw) { wsb_os_free(b); qerr(c, -ENOMEM, 0, "out of memory"); return 0; }
    uint32_t s = FNV_BASIS, n = 0;
    for (int ln = y0; ln < y1;) {
        int rows = (int)(cap / rw), e;
        if (rows > y1 - ln)
            rows = y1 - ln;
        if ((e = wsb_os_dpy_pixels(x0, ln, (int)rw, rows, b, cap * 4)) < 0) {
            wsb_os_free(b);
            qerr(c, e, 0, "cannot read the desktop");
            return 0;
        }
        for (uint32_t i = 0; i < (uint32_t)rows * rw; i++, n++) {
            s = (s ^ (b[i] >> 16 & 255)) * FNV_PRIME;
            s = (s ^ (b[i] >> 8 & 255)) * FNV_PRIME;
            s = (s ^ (b[i] & 255)) * FNV_PRIME;
        }
        ln += rows;
    }
    wsb_os_free(b);
    g.now = wsb_os_now();
    c->last = g.now;                            /* (a long sum on a slow machine is progress, not a stall) */
    uint8_t a[8];
    put32(a, s);
    put32(a + 4, n);
    q(c, WT_DATA, a, 8);
    qend(c);
    return 1;
}

/* ---- WINDOWS and UI: the desktop's lines ---- */
static void s_line(struct wsb_buf *b, const struct wsb_dpy *d)
{
    bs(b, "S\t"); bx8(b, d->con); bs(b, "\t0\t0\t");
    bu(b, d->w); bc(b, '\t'); bu(b, d->h); bc(b, '\t'); bu(b, d->depth); bc(b, '\t');
    bs(b, d->flags & WSB_DPY_DEEP ? "Zenith" : "Desktop"); bc(b, '\t');
    bi(b, d->x); bc(b, '\t'); bi(b, d->y); bc(b, '\n');
}
static void w_line(struct wsb_buf *b, struct wsb_win *w)
{
    bs(b, "W\t"); bx8(b, w->id); bc(b, '\t');
    bi(b, w->fx); bc(b, '\t'); bi(b, w->fy); bc(b, '\t'); bu(b, w->fw); bc(b, '\t'); bu(b, w->fh); bc(b, '\t');
    bi(b, w->ix - w->fx); bc(b, '\t'); bi(b, w->iy - w->fy); bc(b, '\t');
    bi(b, w->fx + w->fw - w->ix - w->iw); bc(b, '\t'); bi(b, w->fy + w->fh - w->iy - w->ih); bc(b, '\t');
    uint32_t k = b->n;
    if (w->state & WSB_WST_FOCUS) bc(b, 'a');
    if (w->kind == WSB_WK_DESKTOP) bc(b, 'b');
    if (w->state & WSB_WST_MIN) bc(b, 'm');
    else if (!(w->state & WSB_WST_SHOWN)) bc(b, 'h');
    if (b->n == k) bc(b, '-');
    bc(b, '\t');
    w->name[16] = w->title[40] = 0;
    lat1(w->name, 16);
    lat1(w->title, 40);
    bs(b, w->name[0] ? w->name : "-"); bc(b, '\t');
    bs(b, w->title[0] ? w->title : w->kind == WSB_WK_BAR ? "bar" : w->kind == WSB_WK_DESKTOP ? "desktop" : "");
    bc(b, '\n');
}
/* the windows' lines after the S line -> 0, or -ENOMEM; ws (WSB_NWIN entries) filled, *nw their count */
static int desk_lines(struct wsb_buf *b, struct wsb_dpy *d, struct wsb_win *ws, int *nw)
{
    s_line(b, d);
    int n = wsb_os_dpy_wins(ws, WSB_NWIN);
    *nw = n < 0 ? 0 : n;
    return 0;
}
void desk_windows(struct conn *c, struct wsb_dpy *d)
{
    struct wsb_win *ws = wsb_os_alloc(sizeof *ws * WSB_NWIN);
    char *t = wsb_os_alloc(WSB_NWIN * 160 + 128);
    struct wsb_buf b = { t, 0, WSB_NWIN * 160 + 128 };
    int n;
    if (!ws || !t) { wsb_os_free(ws); wsb_os_free(t); qerr(c, -ENOMEM, 0, "out of memory"); return; }
    desk_lines(&b, d, ws, &n);
    for (int i = 0; i < n; i++)
        w_line(&b, &ws[i]);
    wsb_os_free(ws);
    qlines(c, t, b.n, 0);
}

/* UI: the WF_UI windows are asked (EV_UI) and their answers awaited (J_UI, at most UI_MS); then every window's line,
 * its widgets (G) and its menus (M) */
struct ui {
    struct wsb_dpy d;
    int n;
    uint32_t asked;                     /* bit i: ws[i] asked, its answer not read yet */
    uint32_t until;
    struct wsb_win ws[WSB_NWIN];
    char *ans[WSB_NWIN];
    int nans[WSB_NWIN];
};
void cmd_ui(struct conn *c, const uint8_t *p, uint32_t len)
{
    (void)p; (void)len;                         /* (flags bit 0, every screen: the desktop is the only one) */
    struct ui *u = wsb_os_alloc(sizeof *u);
    if (!u) { qerr(c, -ENOMEM, 0, "out of memory"); return; }
    memset(u, 0, sizeof *u);
    if (!desk_on(&u->d)) {
        wsb_os_free(u);
        qerr(c, 0, 0, "no desktop is shown (the consoles have no gadgets)");
        return;
    }
    int n = wsb_os_dpy_wins(u->ws, WSB_NWIN);
    u->n = n < 0 ? 0 : n;
    for (int i = 0; i < u->n; i++)
        if ((u->ws[i].flags & WSB_WF_UI) && (u->ws[i].state & WSB_WST_SHOWN) && !wsb_os_dpy_uiask(u->ws[i].id))
            u->asked |= 1u << i;
    u->until = g.now + UI_MS;
    c->buf = (char *)u;
    c->until = g.now;
    c->job = J_UI;
}

/* the menus' text (DPY_MENU's grammar) as M lines: code (menu | item << 5 | sub << 11, 31 no sub), flags, key, path */
static void m_name(struct wsb_buf *b, const char *s, int n)
{
    char t[64];
    if (n > 63)
        n = 63;
    memcpy(t, s, (uint32_t)n);
    t[n] = 0;
    lat1(t, (uint32_t)n);
    for (char *q = t; *q; q++)
        bc(b, *q == '/' ? '|' : *q);
}
static void m_line(struct wsb_buf *b, int code, int off, const struct mitem *it, const char *title, int tl,
                   const struct mitem *parent)
{
    bs(b, "M\t"); bu(b, (uint32_t)code); bc(b, '\t');
    uint32_t k = b->n;
    if (off || it->off) bc(b, 'd');
    if (it->chk) bc(b, 'c');
    if (it->ckd) bc(b, 'x');
    if (it->bar) bc(b, 'b');
    if (b->n == k) bc(b, '-');
    bc(b, '\t');
    if (it->klen) m_name(b, it->key, it->klen); else bc(b, '-');
    bc(b, '\t');
    m_name(b, title, tl);
    if (parent) { bc(b, '/'); m_name(b, parent->lab, parent->llen); }
    bc(b, '/');
    m_name(b, it->lab, it->llen);
    bc(b, '\n');
}
static void m_lines(struct wsb_buf *b, const char *menus)
{
    for (int m = 0; m < 31; m++) {
        const char *t = mnu_title(menus, m);
        if (!t)
            break;
        int off = *t == MNU_OFF, tl = mnu_seglen(t + off);
        struct mitem it, sub;
        for (int i = 0; i < 63 && mnu_item(t, i, &it); i++) {
            if (!it.sub) {
                m_line(b, m | i << 5 | 31 << 11, off, &it, t + off, tl, 0);
                continue;
            }
            for (int j = 0; j < 31 && mnu_sub(&it, j, &sub); j++)
                m_line(b, m | i << 5 | j << 11, off || it.off, &sub, t + off, tl, &it);
        }
    }
}
/* a program's WS_UI text as G lines: its boxes made window-relative */
static void g_lines(struct wsb_buf *b, const struct wsb_win *w, char *t, int n)
{
    int dx = w->ix - w->fx, dy = w->iy - w->fy;
    char *e = t + n;
    while (t < e) {
        char *l = t, *f[9];
        while (t < e && *t != '\n')
            t++;
        *t = 0;                                 /* (the answer's buffer has a byte past its end) */
        t++;
        int k = 0;
        f[k++] = l;
        for (char *q = l; *q && k < 9; q++)
            if (*q == '\t') {
                *q = 0;
                f[k++] = q + 1;
            }
        if (k < 9)
            continue;                           /* (a line it cannot use: skipped) */
        for (char *q = f[8]; *q; q++)
            if (*q == '\t')
                *q = 0;                         /* (a later field: not Wasabi's) */
        int v[4];
        for (int i = 0; i < 4; i++) {
            const char *q = f[1 + i];
            int neg = *q == '-', x = 0;
            q += neg;
            while (*q >= '0' && *q <= '9' && x < 100000)
                x = x * 10 + (*q++ - '0');
            v[i] = neg ? -x : x;
        }
        int row = !strcmp(f[0], "row") && !v[2] && !v[3];
        lat1(f[0], 12);
        lat1(f[5], 8);
        lat1(f[7], 200);
        lat1(f[8], 200);
        bs(b, "G\t"); bx8(b, w->id); bc(b, '\t');
        bi(b, row ? 0 : v[0] + dx); bc(b, '\t'); bi(b, row ? 0 : v[1] + dy); bc(b, '\t');
        bi(b, v[2]); bc(b, '\t'); bi(b, v[3]); bc(b, '\t');
        bs(b, f[0]); bc(b, '\t'); bs(b, f[5]); bc(b, '\t');
        uint32_t id = 0;
        for (const char *q = f[6]; *q >= '0' && *q <= '9' && id < 100000000; q++)
            id = id * 10 + (uint32_t)(*q - '0');
        bu(b, id); bs(b, "\t-\t"); bs(b, f[7]); bc(b, '\t'); bs(b, f[8]); bc(b, '\n');
    }
}
static void ui_end(struct conn *c)
{
    struct ui *u = (struct ui *)c->buf;
    char *t = wsb_os_alloc(UI_OUT), *mb = wsb_os_alloc(4097);
    struct wsb_buf b = { t, 0, UI_OUT };
    if (!t || !mb) {
        wsb_os_free(t); wsb_os_free(mb);
        for (int i = 0; i < u->n; i++)
            wsb_os_free(u->ans[i]);
        conn_jobdone(c);
        qerr(c, -ENOMEM, 0, "out of memory");
        return;
    }
    s_line(&b, &u->d);
    for (int i = 0; i < u->n; i++) {
        struct wsb_win *w = &u->ws[i];
        w_line(&b, w);
        if (u->ans[i])
            g_lines(&b, w, u->ans[i], u->nans[i]);
        if (w->state & WSB_WST_SHOWN) {         /* D70 29: the frame's gadgets (close, minimize, maximize) */
            int k = wsb_os_dpy_gadgets(w->id, mb, 4096);
            if (k > 0) {
                struct wsb_win fw = *w;
                fw.ix = fw.fx, fw.iy = fw.fy;   /* (their boxes are from the frame's top left) */
                mb[k] = 0;
                g_lines(&b, &fw, mb, k);
            }
        }
        int m = wsb_os_dpy_menus(w->id, mb, 4096);
        if (m > 0) {
            mb[m] = 0;
            m_lines(&b, mb);
        }
        wsb_os_free(u->ans[i]);
        u->ans[i] = 0;
    }
    wsb_os_free(mb);
    int full = b.n >= UI_OUT - 1;
    if (full)                                   /* (the lines so far, whole ones, then ERR) */
        while (b.n && t[b.n - 1] != '\n')
            b.n--;
    conn_jobdone(c);
    qlines(c, t, b.n, full ? "the windows' gadgets fill more than 48 KB" : 0);
}
static void ui_tick(struct conn *c, uint32_t *tmo)
{
    struct ui *u = (struct ui *)c->buf;
    if (!DUE(c->until)) {
        TMO(tmo, LEFT(c->until));
        return;
    }
    for (int i = 0; i < u->n; i++) {
        if (!(u->asked >> i & 1))
            continue;
        char *a = wsb_os_alloc(8193);
        int r = a ? wsb_os_dpy_uiget(u->ws[i].id, a, 8192) : -ENOMEM;
        if (r == -EAGAIN) {
            wsb_os_free(a);
            continue;
        }
        u->asked &= ~(1u << i);
        if (r > 0) {
            u->ans[i] = a;
            u->nans[i] = r;
        } else
            wsb_os_free(a);
    }
    if (!u->asked || DUE(u->until)) {
        ui_end(c);
        return;
    }
    c->until = g.now + 20;
    TMO(tmo, 20);
}

/* ---- UIACT: op 1 a menu pick (FULLMENUNUM), op 2 to the front ---- */
void cmd_uiact(struct conn *c, const uint8_t *p, uint32_t len)
{
    uint32_t off = 0, op, win, arg;
    struct wsb_dpy d;
    if (wsb_get32(p, len, &off, &op) || wsb_get32(p, len, &off, &win) || wsb_get32(p, len, &off, &arg)) {
        qerr(c, 0, 0, "bad UIACT header");
        return;
    }
    if (!desk_on(&d)) { qerr(c, 0, 0, "no desktop is shown"); return; }
    if (!win || win > 0xFFFF) { qerr(c, 0, 0, "no such window"); return; }
    int e;
    if (op == 1) {
        uint32_t m = arg & 31, i = arg >> 5 & 63, s = arg >> 11 & 31;
        char *mb = wsb_os_alloc(4097);
        struct mitem it, sub;
        const char *t;
        if (!mb) { qerr(c, -ENOMEM, 0, "out of memory"); return; }
        e = wsb_os_dpy_menus((int)win, mb, 4096);
        if (e < 0) { wsb_os_free(mb); qerr(c, e, 0, "no such window"); return; }
        mb[e] = 0;
        int ok = (t = mnu_title(mb, (int)m)) && *t != MNU_OFF && mnu_item(t, (int)i, &it) && !it.off && !it.bar &&
                 ((s == 31 && !it.sub) || (s != 31 && mnu_sub(&it, (int)s, &sub) && !sub.off && !sub.bar));
        wsb_os_free(mb);
        if (!ok) { qerr(c, 0, 0, "no such menu item, or it is disabled"); return; }
        e = wsb_os_dpy_pick((int)win, (int)m, (int)(i | (s == 31 ? 0 : (s + 1) << 8)));
    } else if (op == 2)
        e = wsb_os_dpy_front((int)win);
    else {
        qerr(c, 0, 0, "UIACT op 1 (a menu item) or 2 (to the front)");
        return;
    }
    if (e < 0) { qerr(c, e, 0, "the window refused it"); return; }
    qok(c);
}

/* ---- the player: INPUTS' and MOUSE's events, timed ---- */
struct op { uint8_t kind, code; uint16_t wait; int16_t x, y; uint32_t bits; };   /* (12 bytes) */
#define OP_KEY  0                       /* code a raw key */
#define OP_CHAR 1                       /* code a Latin-1 character (through the keymap on the desktop) */
#define OP_PTR  2                       /* code 0 move (x, y), 1 a button down, 2 up (bits its GQ_ bit); x -32768: no move */

/* a character -> raw codes through the keymap: [modifiers down] key up [modifiers up]; 0 when the keymap cannot type it */
static int key_of(uint8_t ch, uint8_t *k)
{
    static const uint8_t fixed[][2] = { { '\r', 0x44 }, { '\n', 0x44 }, { '\t', 0x42 }, { 8, 0x41 }, { 27, 0x45 },
                                        { 127, 0x46 }, { ' ', 0x40 } };
    for (unsigned i = 0; i < sizeof fixed / 2; i++)
        if (fixed[i][0] == ch) {
            k[0] = fixed[i][1];
            k[1] = (uint8_t)(fixed[i][1] | 0x80);
            return 2;
        }
    static uint8_t map[4][64];
    static uint32_t at;
    if (!at || (uint32_t)(g.now - at) > 2000) { /* (read again now and then: a keymap may be loaded meanwhile) */
        if (wsb_os_keymap(map))
            return 0;
        at = g.now | 1;
    }
    for (int l = 0; l < 4; l++)
        for (int code = 0; code < 64; code++)
            if (map[l][code] == ch && ch) {
                int n = 0;
                if (l & 1) k[n++] = 0x60;
                if (l & 2) k[n++] = 0x64;
                k[n++] = (uint8_t)code;
                k[n++] = (uint8_t)(code | 0x80);
                if (l & 2) k[n++] = 0xE4;
                if (l & 1) k[n++] = 0xE0;
                return n;
            }
    return 0;
}
/* KEY's text on the desktop: every character checked first (none typed when one cannot be), then typed */
int desk_type(struct conn *c, int con, const uint8_t *t, uint32_t n)
{
    uint8_t k[256], one[8];
    uint32_t m = 0;
    for (uint32_t i = 0; i < n; i++)
        if (!key_of(t[i], one)) {
            char w[64];
            struct wsb_buf b = { w, 0, sizeof w };
            bs(&b, "the keymap cannot type the character 0x");
            bc(&b, "0123456789abcdef"[t[i] >> 4]); bc(&b, "0123456789abcdef"[t[i] & 15]);
            qerr(c, 0, 0, w);
            return -1;
        }
    for (uint32_t i = 0; i <= n; i++) {
        int kn = i < n ? key_of(t[i], one) : 0;
        if ((i == n || m + (uint32_t)kn > 240) && m) {
            uint32_t done = 0;
            for (int tries = 0; done < m; tries++) {
                int r = raw_keys(c, con, k + done, (int)(m - done));
                if (r < 0 || (!r && tries > 50)) { qerr(c, r, 0, "the keyboard refused the keys"); return -1; }
                done += (uint32_t)r;            /* (0: a busy machine took none this time) */
            }
            m = 0;
        }
        memcpy(k + m, one, (uint32_t)kn);
        m += (uint32_t)kn;
    }
    return 0;
}

static int op_add(struct op *o, int *n, int max, int kind, int code, int x, int y, uint32_t bits, uint32_t wait)
{
    if (*n >= max)
        return -1;
    o[*n] = (struct op){ (uint8_t)kind, (uint8_t)code, (uint16_t)(wait > 60000 ? 60000 : wait), (int16_t)x,
                         (int16_t)y, bits };
    (*n)++;
    return 0;
}
static const uint32_t btnbit[3] = { 0x4000, 0x2000, 0x1000 };  /* GQ_LBUTTON, GQ_RBUTTON, GQ_MBUTTON */
/* a mouse event (MOUSE's, INPUTS' kind 2) as the player's steps: action 0 move, 1 click (count), 2 down, 3 up */
static int mouse_ops(struct op *o, int *n, int max, int action, int button, int count, int x, int y, uint32_t wait,
                     int k)
{
    uint32_t bit = btnbit[button];
    if (y != -32768)
        y /= k;                                 /* (the picture's rows: 640 x 256 doubled) */
    int r = 0;
    if (action == 0 || x != -32768)
        r |= op_add(o, n, max, OP_PTR, 0, x, y, 0, action == 0 ? wait : 20);
    if (action == 2 || action == 3)
        r |= op_add(o, n, max, OP_PTR, action == 2 ? 1 : 2, -32768, 0, bit, wait > BTN_MS ? wait : BTN_MS);
    int cnt = count ? count : 1;
    if (action == 1)
        for (int i = 0; i < cnt; i++) {
            r |= op_add(o, n, max, OP_PTR, 1, -32768, 0, bit, BTN_MS);
            r |= op_add(o, n, max, OP_PTR, 2, -32768, 0, bit, i == cnt - 1 && wait > BTN_MS ? wait : BTN_MS);
        }
    return r;
}

void cmd_mouse(struct conn *c, const uint8_t *p, uint32_t len)
{
    struct wsb_dpy d;
    if (len < 10) { qerr(c, 0, 0, "bad MOUSE header"); return; }
    int action = p[0] << 8 | p[1], button = p[2] << 8 | p[3], count = p[4] << 8 | p[5];
    int x = (int16_t)(p[6] << 8 | p[7]), y = (int16_t)(p[8] << 8 | p[9]);
    if (action > 3 || button > 2 || count > 3) { qerr(c, 0, 0, "bad MOUSE action, button or count"); return; }
    if (!desk_on(&d)) { qerr(c, 0, 0, "the mouse needs the desktop (a console has no pointer)"); return; }
    struct op *o = wsb_os_alloc(8 * sizeof *o);
    int n = 0;
    if (!o) { qerr(c, -ENOMEM, 0, "out of memory"); return; }
    mouse_ops(o, &n, 8, action, button, count, x, y, 0, row_scale(d.w, d.h));
    c->buf = (char *)o;
    c->blen = (uint32_t)n;
    c->bpos = 0;
    c->con = d.con;
    c->mods = 0;
    c->until = g.now;
    c->xflags = 1;                              /* the desktop's */
    c->changes = 0;
    c->job = J_INPUTS;
}

void cmd_inputs(struct conn *c, const uint8_t *p, uint32_t len)
{
    uint32_t n = len / 12, ticks = 0;
    struct wsb_con_head h;
    struct wsb_dpy d;
    int desk = desk_on(&d);
    if (!len || len % 12 || n > WSB_INPUTS) {
        qerr(c, 0, 0, "INPUTS takes 1 to 340 records of 12 bytes");
        return;
    }
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *r = p + 12 * i;
        uint32_t a = (uint32_t)r[4] << 8 | r[5], b = (uint32_t)r[6] << 8 | r[7];
        ticks += (uint32_t)r[2] << 8 | r[3];
        if (r[0] == 2 && !desk) { qerr(c, 0, 0, "the mouse needs the desktop (kind 2)"); return; }
        if (r[0] > 2) { qerr(c, 0, 0, "unknown kind of event (0 a raw key, 1 a character, 2 the mouse)"); return; }
        if (r[0] == 2 && (a > 3 || b > 3 || r[1] > 2)) { qerr(c, 0, 0, "a mouse event's action, count or button is out of range"); return; }
        if (r[0] < 2 && (a > 0xFF || (r[0] == 1 && !a))) { qerr(c, 0, 0, "an event's key or character is out of range"); return; }
        uint8_t k[8];
        if (r[0] == 1 && desk && !key_of((uint8_t)a, k)) { qerr(c, 0, 0, "the keymap cannot type a character of it"); return; }
    }
    if (ticks > WSB_INPUTS_TICKS) { qerr(c, 0, 0, "the waits add up to more than 250 ticks (5 s)"); return; }
    if (desk)
        c->con = d.con;
    else if ((c->con = shown_con(&h)) < 0) { qerr(c, 0, 0, "no console is shown"); return; }
    int max = (int)n * 7 + 1, k = 0;
    struct op *o = wsb_os_alloc((uint32_t)max * sizeof *o);
    if (!o) { qerr(c, -ENOMEM, 0, "out of memory"); return; }
    int rs = desk ? row_scale(d.w, d.h) : 1;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *r = p + 12 * i;
        uint32_t wait = ((uint32_t)r[2] << 8 | r[3]) * 20u;
        if (r[0] == 2)
            mouse_ops(o, &k, max, (r[4] << 8 | r[5]), r[1], (r[6] << 8 | r[7]), (int16_t)(r[8] << 8 | r[9]),
                      (int16_t)(r[10] << 8 | r[11]), wait, rs);
        else
            op_add(o, &k, max, r[0], r[5], 0, 0, 0, wait);
    }
    c->buf = (char *)o;
    c->blen = (uint32_t)k;
    c->bpos = 0;
    c->mods = 0;
    c->until = g.now;
    c->xflags = desk;
    c->changes = 0;
    c->job = J_INPUTS;
}

/* a player that ends early (an error, its client gone): what its click held is let go, the qualifiers' hold ended.
 * A MOUSE "down" of its own (the job's last step done) stays held across commands, as Wasabi's */
static void play_stop(struct conn *c)
{
    if (c->job != J_INPUTS || !(c->xflags & 1))
        return;
    if (c->bpos < c->blen && c->changes) {
        g.dbtn = (uint16_t)(g.dbtn & ~c->changes);
        c->changes = 0;
    }
    wsb_os_dpy_pointer(0, 0, g.dbtn);
}
/* the player's next steps when due (screen_tick's for J_INPUTS) -> 1 when it ended (answered) */
int play_tick(struct conn *c, uint32_t *tmo)
{
    while (DUE(c->until)) {
        if (c->bpos >= c->blen) {
            if (c->xflags & 1)                  /* the qualifiers' hold ends with the command */
                wsb_os_dpy_pointer(0, 0, g.dbtn);
            qok(c);
            conn_jobdone(c);
            return 1;
        }
        const struct op *o = (const struct op *)c->buf + c->bpos;
        int e;
        uint8_t ch = o->code, k[8];
        if (o->kind == OP_PTR) {
            if (o->code == 1) {
                g.dbtn = (uint16_t)(g.dbtn | o->bits);
                c->changes |= o->bits;          /* (pressed by this command: let go if it ends early) */
            } else if (o->code == 2) {
                g.dbtn = (uint16_t)(g.dbtn & ~o->bits);
                c->changes &= ~o->bits;
            }
            e = wsb_os_dpy_pointer(o->x, o->y, g.dbtn | (c->mods & 0xFBu) |
                                   (o->code == 0 && o->x != -32768 ? WSB_PTR_MOVE : 0u));
        } else if (o->kind == OP_CHAR && (c->xflags & 1)) {
            int kn = key_of(ch, k), d = 0;
            e = 0;
            for (int tries = 0; d < kn && tries < 50 && (e = raw_keys(c, c->con, k + d, kn - d)) >= 0; tries++)
                d += e;                         /* (0: a busy machine took none this time) */
            e = d == kn ? 1 : -1;
        } else
            e = o->kind == OP_CHAR ? wsb_os_con_input(c->con, WSB_IN_TEXT, &ch, 1) : raw_keys(c, c->con, &ch, 1);
        if (e < 0 || (o->kind != OP_PTR && e != 1)) {
            play_stop(c);
            char m[48];
            struct wsb_buf w = { m, 0, sizeof m };
            bs(&w, "input event write failed at event ");
            bu(&w, c->bpos + 1);
            qerr(c, 0, 0, m);
            conn_jobdone(c);
            return 1;
        }
        c->bpos++;
        c->until = g.now + o->wait;
    }
    TMO(tmo, LEFT(c->until));
    return 0;
}

void desk_tick(struct conn *c, uint32_t *tmo)
{
    if (c->job == J_UI)
        ui_tick(c, tmo);
}
void desk_free(struct conn *c)
{
    play_stop(c);
    if (c->job == J_UI && c->buf) {
        struct ui *u = (struct ui *)c->buf;
        for (int i = 0; i < u->n; i++)
            wsb_os_free(u->ans[i]);
    }
}
