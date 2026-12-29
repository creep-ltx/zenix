/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-mail's compose window (DESIGN D77 3): To, Cc, Subject (kit fields), the text in a canvas of the program's own
 * (a small editor: typing, Return, Backspace, Del, the arrows, Ctrl+A/E the row's ends, Page keys, a click, Ctrl+V
 * pastes the desktop's clipboard; rows wrapped to the window, only the rows from an edit down drawn again), the files
 * attached (the kit's file dialog; a forward carries the original's). The draft starts as net/mail's mail_draft makes
 * it (the reply's quote, Re:, the references), and is sent as mail_build2 builds it, through zm_send. */
#include "zmail.h"

/* ---- wrapping (shared with the reader) ---- */
int zm_wrap(const char *s, int n, int f, int room, int *cut)
{
    int x = 0, i = 0, last = 0, sp = zt_textw(f, " ", 1);
    *cut = 0;
    while (i < n) {
        if (s[i] == ' ') {
            x += sp;
            i++;
            last = i;
            if (x > room) { *cut = 1; return last; }
            continue;
        }
        int j = i;
        while (j < n && s[j] != ' ') j++;
        int w = zt_textw(f, s + i, j - i);
        if (x + w <= room) { x += w; i = j; continue; }
        if (last) { *cut = 1; return last; }
        /* one word wider than the row: cut between characters */
        int k = i;
        while (k < j) {
            int m = k + 1;
            while (m < j && ((unsigned char)s[m] & 0xC0) == 0x80) m++;
            if (x + zt_textw(f, s + i, m - i) > room && k > i) return k;
            k = m;
        }
        return j;
    }
    return n;
}

/* ---- the window's state (one compose window at a time) ---- */
static struct zt_win *cw;
static struct zt_w *cto, *ccc, *csubj, *ced, *cbar, *catt, *catrow, *csend;
static char *bto, *bcc, *bsubj;         /* the fields' texts (the heap: the draft's own length and room to type) */
static int capto, capcc, capsubj;
static char *hdrx;                      /* In-Reply-To, References (as the draft had them) */
static int ckind;
static u32 cuid;
static char *tb;                        /* the text, tlen bytes (NUL after) */
static u32 tlen, tcap, cur;
struct vrow { u32 off, len; unsigned char nl; };
static struct vrow *vr;
static int nvr, vcap, vtop, wrapw, changed;
static int wantx = -1;                  /* the column kept by Up and Down */
static struct { char name[96]; char *data; u32 len; } att[ZM_NATT];
static int natt;
static u32 attsum;

int zm_compose_open(void) { return cw != 0; }
static int rh(void) { return zt_font[ZF_UI].height + zt_px(1); }
static int vis(void) { int n = (ced->h - zt_px(2)) / rh(); return n < 1 ? 1 : n; }
static void say(int kind, const char *m) { zt_info(cbar, kind, m, 0, 0, 0); zm_vsay("compose: %s", m); }

/* ---- rows ---- */
static int vgrow(int n)
{
    if (n <= vcap) return 0;
    int nc = vcap ? vcap : 128;
    while (nc < n) nc *= 2;
    struct vrow *p = realloc(vr, (u32)nc * sizeof *p);
    if (!p) return -1;
    vr = p;
    vcap = nc;
    return 0;
}
static int para(u32 o, struct vrow *out, int max, u32 *next)    /* the rows of the paragraph from o -> their count */
{
    u32 e = o;
    while (e < tlen && tb[e] != '\n') e++;
    int k = 0, room = wrapw - zt_px(6);
    u32 a = o;
    do {
        int cut, n = zm_wrap(tb + a, (int)(e - a), ZF_UI, room, &cut);
        if (n <= 0) n = (int)(e - a);
        if (k < max) { out[k].off = a; out[k].len = (u32)n; out[k].nl = 0; }
        k++;
        a += (u32)n;
    } while (a < e);
    if (k <= max) out[k - 1].nl = e < tlen;
    *next = e < tlen ? e + 1 : tlen + 1;
    return k;
}
static void rewrap_all(void)
{
    nvr = 0;
    u32 o = 0, nx;
    static struct vrow tmp[256];
    while (o <= tlen) {
        int k = para(o, tmp, 256, &nx);
        if (k > 256 || vgrow(nvr + k) < 0) {        /* (a paragraph of more than 256 rows: done row by row) */
            if (vgrow(nvr + k) < 0) return;
            para(o, vr + nvr, k, &nx);
        } else
            memcpy(vr + nvr, tmp, (u32)k * sizeof *tmp);
        nvr += k;
        o = nx;
        if (nx > tlen) break;
    }
}
/* after an edit at pos (rem bytes taken, ins put in): the paragraphs from pos's wrapped again until one starts where an
 * old one did (shifted), the rest of the rows moved */
static void rewrap_edit(u32 pos, u32 rem, u32 ins)
{
    if (!nvr) { rewrap_all(); return; }
    long d = (long)ins - (long)rem;
    u32 ps = pos;
    while (ps > 0 && tb[ps - 1] != '\n') ps--;
    int r0 = 0;
    while (r0 < nvr - 1 && vr[r0 + 1].off <= ps) r0++;
    if (vr[r0].off != ps) { rewrap_all(); return; }
    static struct vrow *nw;
    static int nwcap;
    int k = 0, j = r0;
    u32 o = ps, nx;
    for (;;) {
        u32 e = o;
        while (e < tlen && tb[e] != '\n') e++;
        int need = (int)(e - o) / 8 + 4, got;
        for (;;) {
            if (k + need > nwcap) {
                int nc = (k + need) * 2;
                struct vrow *p = realloc(nw, (u32)nc * sizeof *p);
                if (!p) { rewrap_all(); return; }
                nw = p;
                nwcap = nc;
            }
            if ((got = para(o, nw + k, nwcap - k, &nx)) <= nwcap - k) break;
            need = got;                 /* (narrow rows: more than guessed) */
        }
        k += got;
        if (nx > tlen) { j = nvr; break; }
        /* an old paragraph start past the edit that is this one, moved by d: the rest kept */
        while (j < nvr && (long)vr[j].off + (vr[j].off >= pos + rem ? d : 0) < (long)nx) j++;
        if (j < nvr && vr[j].off >= pos + rem && (long)vr[j].off + d == (long)nx && (j == 0 || vr[j - 1].nl)) break;
        o = nx;
    }
    int tail = nvr - j;
    if (vgrow(r0 + k + tail) < 0) { rewrap_all(); return; }
    memmove(vr + r0 + k, vr + j, (u32)tail * sizeof *vr);
    for (int i = r0 + k; i < r0 + k + tail; i++) vr[i].off = (u32)((long)vr[i].off + d);
    memcpy(vr + r0, nw, (u32)k * sizeof *nw);
    nvr = r0 + k + tail;
}
static int row_of(u32 p)                /* the row the cursor at p is on */
{
    int lo = 0, hi = nvr - 1;
    while (lo < hi) {
        int m = (lo + hi + 1) / 2;
        if (vr[m].off <= p) lo = m; else hi = m - 1;
    }
    return lo;
}
static int x_of(int r, u32 p) { return zt_textw(ZF_UI, tb + vr[r].off, (int)(p - vr[r].off)); }
static u32 at_x(int r, int x)           /* the byte of row r nearest to x pixels */
{
    u32 o = vr[r].off, e = o + vr[r].len, best = o;
    if (!vr[r].nl && r + 1 < nvr && e > o && tb[e - 1] == ' ') e--;     /* (a wrapped row: not after its space) */
    int bd = x < 0 ? -x : x;
    for (u32 i = o; i < e;) {
        u32 m = i + 1;
        while (m < e && ((unsigned char)tb[m] & 0xC0) == 0x80) m++;
        int dx = zt_textw(ZF_UI, tb + o, (int)(m - o)) - x;
        if (dx < 0) dx = -dx;
        if (dx < bd) { bd = dx; best = m; }
        i = m;
    }
    return best;
}

/* ---- drawing ---- */
static void paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    int id = w->win->id;
    zt_fill(id, x, y, ww, hh, zt_th.col[ZC_FIELD]);
    zt_part(id, ZP_FIELD, w->x, w->y, w->w, w->h);
    if (wrapw != w->w) { wrapw = w->w; rewrap_all(); }
    int cr = row_of(cur), h = rh();
    for (int r = vtop; r < nvr; r++) {
        int ry = w->y + zt_px(1) + (r - vtop) * h;
        if (ry >= y + hh || ry + h > w->y + w->h) break;
        if (ry + h <= y) continue;
        const char *s = tb + vr[r].off;
        unsigned fg = s[0] == '>' ? zt_th.col[ZC_DIM] : zt_th.col[ZC_FIELD_TEXT];
        zt_text(id, ZF_UI, w->x + zt_px(3), ry, fg, -1, s, (int)vr[r].len);
        if (r == cr && w->win->focus == w)
            zt_fill(id, w->x + zt_px(3) + x_of(r, cur), ry, 2, h - 1, zt_th.col[ZC_ACCENT]);
    }
}
static void draw_rows(int r0, int r1)   /* rows r0..r1 (r1 -1: to the bottom) */
{
    int h = rh(), y0 = ced->y + zt_px(1) + (r0 - vtop) * h;
    if (r0 < vtop) y0 = ced->y;
    int y1 = r1 < 0 ? ced->y + ced->h : ced->y + zt_px(1) + (r1 - vtop + 1) * h;
    if (y1 > ced->y + ced->h) y1 = ced->y + ced->h;
    if (y1 > y0) zt_draw_part(ced, ced->x, y0, ced->w, y1 - y0);
}
static int show_cursor(void)            /* the view moved so that the cursor is in it -> 1 moved (drawn whole) */
{
    int r = row_of(cur), t = vtop;
    if (r < t) t = r;
    if (r >= t + vis()) t = r - vis() + 1;
    if (t == vtop) return 0;
    vtop = t;
    zt_draw(ced);
    return 1;
}

/* ---- editing ---- */
static int grow(u32 n)
{
    if (n + 1 <= tcap) return 0;
    u32 nc = tcap ? tcap : 4096;
    while (nc < n + 1) nc *= 2;
    char *p = realloc(tb, nc);
    if (!p) return -1;
    tb = p;
    tcap = nc;
    return 0;
}
static int has_nl(const char *s, u32 n) { while (n--) if (*s++ == '\n') return 1; return 0; }
static void edit(u32 pos, u32 rem, const char *ins, u32 n)
{
    if (tlen - rem + n > MAIL_TEXTMAX - 4096) { say(ZTI_ERROR, "The text is as long as a message may be"); return; }
    if (grow(tlen - rem + n) < 0) { say(ZTI_ERROR, "Out of memory"); return; }
    int r0 = row_of(pos), old = nvr;
    memmove(tb + pos + n, tb + pos + rem, tlen - pos - rem + 1);
    memcpy(tb + pos, ins, n);
    tlen = tlen - rem + n;
    cur = pos + n;
    changed = 1;
    rewrap_edit(pos, rem, n);
    wantx = -1;
    if (r0 > 0) r0--;                   /* (the row above may take a word back) */
    if (!show_cursor()) draw_rows(r0, nvr == old && !has_nl(ins, n) && !rem ? row_of(cur) + 1 : -1);
}
static void move_to(u32 p, int keepx)
{
    int a = row_of(cur);
    cur = p;
    if (!keepx) wantx = -1;
    if (!show_cursor()) { int b = row_of(cur); draw_rows(a < b ? a : b, a < b ? b : a); }
}
static int ed_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type == EV_BUTTON) {
        if ((e->code & 0x80) || !nvr) return 1;
        int r = vtop + (e->y - w->y - zt_px(1)) / rh();
        if (r >= nvr) r = nvr - 1;
        if (r < 0) r = 0;
        move_to(at_x(r, e->x - w->x - zt_px(3)), 0);
        return 1;
    }
    if (e->type != EV_KEY || (e->code & 0x80)) return 0;
    if (!nvr) { if (!wrapw) return 0; rewrap_all(); if (!nvr) return 0; }
    int k = keys_code(e), r = row_of(cur), d = keys_wheel(e);
    if (d) {                            /* (D135) */
        int t = vtop + d > nvr - vis() ? nvr - vis() : vtop + d;
        if (t < 0) t = 0;
        if (t != vtop) { vtop = t; zt_draw(ced); }
        return 1;
    }
    switch (k) {
    case 13: edit(cur, 0, "\n", 1); return 1;
    case 8:
        if (cur) { u32 p = cur - 1; while (p && ((unsigned char)tb[p] & 0xC0) == 0x80) p--; edit(p, cur - p, "", 0); }
        return 1;
    case 127:
        if (cur < tlen) { u32 p = cur + 1; while (p < tlen && ((unsigned char)tb[p] & 0xC0) == 0x80) p++; edit(cur, p - cur, "", 0); }
        return 1;
    case ZK_LEFT: if (cur) { u32 p = cur - 1; while (p && ((unsigned char)tb[p] & 0xC0) == 0x80) p--; move_to(p, 0); } return 1;
    case ZK_RIGHT: if (cur < tlen) { u32 p = cur + 1; while (p < tlen && ((unsigned char)tb[p] & 0xC0) == 0x80) p++; move_to(p, 0); } return 1;
    case ZK_UP: case ZK_DOWN: case ZK_SUP: case ZK_SDOWN: {
        int d = k == ZK_UP ? -1 : k == ZK_DOWN ? 1 : k == ZK_SUP ? -vis() : vis(), t = r + d;
        if (wantx < 0) wantx = x_of(r, cur);
        if (t < 0) t = 0;
        if (t >= nvr) t = nvr - 1;
        if (t != r) move_to(at_x(t, wantx), 1);
        else move_to(d < 0 ? 0 : tlen, 0);
        return 1;
    }
    case 1: move_to(vr[r].off, 0); return 1;                     /* Ctrl+A, Ctrl+E: the row's ends */
    case 5: move_to(vr[r].off + vr[r].len - (!vr[r].nl && r + 1 < nvr && vr[r].len && tb[vr[r].off + vr[r].len - 1] == ' '), 0); return 1;
    case 22: {                                                    /* Ctrl+V: the clipboard's text */
        char ty[16];
        unsigned n = 0;
        char *b = malloc(65536);
        if (b && dpy_clip_get(ty, b, 65535, &n) >= 0 && n) {
            u32 o = 0;
            for (u32 i = 0; i < n; i++) {                         /* clean: no controls but the line break and the tab */
                unsigned char c = (unsigned char)b[i];
                if (c == '\r') continue;
                if (c == '\t') c = ' ';
                if (c < 32 && c != '\n') continue;
                b[o++] = (char)c;
            }
            edit(cur, 0, b, o);
        }
        free(b);
        return 1;
    }
    }
    unsigned char c = (unsigned char)e->ch[0];
    if (c >= 32 && c != 127 && !(e->qual & GQ_CTRL)) {
        int n = 1;
        while (n < 4 && e->ch[n]) n++;
        edit(cur, 0, (const char *)e->ch, (u32)n);
        return 1;
    }
    return 0;
}

/* ---- attachments ---- */
static void att_shown(void);
/* the files attached: buttons in a row, each with an x that takes it away (a click) */
static int chip(int i, char *b, int cap)        /* its text -> the chip's width */
{
    u32 n = att[i].len;
    if (n < 1024) snprintf(b, (u32)cap, "%s (%u bytes)  x", att[i].name, n);
    else snprintf(b, (u32)cap, "%s (%u KB)  x", att[i].name, (n + 1023) / 1024);
    return zt_textw(ZF_UI, b, (int)strlen(b)) + zt_iconpx(16) + zt_px(8);
}
static void paint_att(struct zt_w *w, int x, int y, int ww, int hh)
{
    int id = w->win->id, cx = w->x, ip = zt_iconpx(16);
    zt_fill(id, x, y, ww, hh, zt_th.col[ZC_WINDOW]);
    for (int i = 0; i < natt && cx < w->x + w->w; i++) {
        char b[140];
        int cw2 = chip(i, b, sizeof b);
        zt_part(id, ZP_BUTTON, cx, w->y, cw2, zt_th.control);
        zt_icon_draw(id, zt_icon("file", 16), 16, cx + zt_px(2), w->y + (zt_th.control - ip) / 2);
        zt_text(id, ZF_UI, cx + ip + zt_px(4), w->y + (zt_th.control - zt_font[ZF_UI].height) / 2, zt_th.col[ZC_TEXT], -1, b,
                (int)strlen(b));
        cx += cw2 + zt_px(2);
    }
}
static int att_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type != EV_BUTTON || (e->code & 0x80)) return 0;
    int cx = w->x;
    for (int i = 0; i < natt; i++) {
        char b[140];
        int cw2 = chip(i, b, sizeof b);
        if (e->x >= cx && e->x < cx + cw2) {
            attsum -= att[i].len;
            free(att[i].data);
            zm_vsay("compose: %s taken away", att[i].name);
            memmove(&att[i], &att[i + 1], (u32)(natt - i - 1) * sizeof att[0]);
            natt--;
            att_shown();
            return 1;
        }
        cx += cw2 + zt_px(2);
    }
    return 1;
}
static void att_shown(void)
{
    int h = natt == 0;
    if (!!(catrow->flags & ZWF_HIDE) != h) {
        if (h) catrow->flags |= ZWF_HIDE; else catrow->flags &= ~ZWF_HIDE;
        zt_relayout(cw);
    }
    zt_draw(catt);
}
static int att_add(const char *name, char *data, u32 len)      /* (data taken) */
{
    if (natt >= ZM_NATT || attsum + len > ZM_ATTMAX) { free(data); return -1; }
    const char *b = strrchr(name, '/');
    b = b ? b + 1 : name;
    int k = 0;
    for (; *b && k < (int)sizeof att[0].name - 1; b++)
        att[natt].name[k++] = (unsigned char)*b < 32 || *b == 127 ? '_' : *b;
    att[natt].name[k] = 0;
    if (!k) snprintf(att[natt].name, sizeof att[0].name, "attachment");
    att[natt].data = data;
    att[natt].len = len;
    attsum += len;
    natt++;
    return 0;
}
static void chosen(const char *path)
{
    if (!path || !cw) return;
    u32 n = 0;
    char *d = zslurp(path, ZM_ATTMAX - attsum + 1, &n);
    char m[200];
    if (!d) { snprintf(m, sizeof m, "%s: %s", path, zwhy("cannot read")); say(ZTI_ERROR, m); return; }
    if (n > ZM_ATTMAX - attsum || natt >= ZM_NATT) {
        free(d);
        snprintf(m, sizeof m, "Too much attached: at most %d files and %u MB together", ZM_NATT, ZM_ATTMAX >> 20);
        say(ZTI_ERROR, m);
        return;
    }
    att_add(path, d, n);
    zm_vsay("compose: attached %s (%u bytes)", path, n);
    att_shown();
}
static void b_attach(struct zt_w *w)
{
    (void)w;
    const char *h = getenv("HOME");
    zt_choose("Attach a file", h && *h ? h : "/", "", 0, chosen);
}
/* ---- the end ---- */
static void fields_free(void)
{
    free(bto); free(bcc); free(bsubj);
    bto = bcc = bsubj = 0;
}
static void drop_all(void)              /* everything the window held */
{
    for (int i = 0; i < natt; i++) free(att[i].data);
    natt = 0;
    attsum = 0;
    free(tb); tb = 0; tlen = tcap = 0;
    free(vr); vr = 0; nvr = vcap = 0;
    free(hdrx); hdrx = 0;
    fields_free();
}
static void close_now(void)
{
    if (!cw) return;
    zt_close(cw);
    cw = 0;
    drop_all();
}
static void discard_answer(struct zt_w *w) { if (w->value == 0) { zm_vsay("compose: discarded"); close_now(); } }
static void ask_discard(void)
{
    if (zm_quiet) { zm_later = ask_discard; return; }
    if (zm_busy) return;
    if (!changed && !natt && !bto[0]) { close_now(); return; }
    static const char *const b[2] = { "Discard", "Keep writing" };
    zt_info(cbar, ZTI_WARN, "Discard this message?", b, 2, discard_answer);
}
static void b_discard(struct zt_w *w) { (void)w; ask_discard(); }
static void c_closed(struct zt_win *z) { (void)z; ask_discard(); }

static int ctl_free(const char *s)
{
    for (; *s; s++) if ((unsigned char)*s < 32 || *s == 127) return 0;
    return 1;
}
static void b_send(struct zt_w *w);
static void send_later(void) { if (cw) b_send(0); }
static void b_send(struct zt_w *w)
{
    (void)w;
    if (zm_quiet) { zm_later = send_later; say(ZTI_INFO, "Looking for new mail, then it is sent"); return; }
    if (zm_busy) return;
    if (!zm_cf.from) { say(ZTI_ERROR, "No sender: set up the account first (Mail, Account)"); return; }
    if (!bto[0] && !bcc[0]) { say(ZTI_ERROR, "Who is it to? Fill in To"); cw->focus = cto; zt_draw(cto); return; }
    if (!ctl_free(bto) || !ctl_free(bcc) || !ctl_free(bsubj)) { say(ZTI_ERROR, "A control character in To, Cc or Subject"); return; }
    struct sb t;
    sb_init(&t, MAIL_TEXTMAX + 8192);
    sb_printf(&t, "From: %s\nTo: %s\n", zm_cf.from, bto);
    if (bcc[0]) sb_printf(&t, "Cc: %s\n", bcc);
    sb_printf(&t, "Subject: %s\n", bsubj);
    if (hdrx) sb_puts(&t, hdrx);
    sb_puts(&t, "\n");
    sb_put(&t, tb, tlen);
    sb_puts(&t, "\n");
    if (t.full || t.nomem) { sb_free(&t); say(ZTI_ERROR, "Out of memory"); return; }
    static struct matt ma[ZM_NATT];
    for (int i = 0; i < natt; i++) { ma[i].name = att[i].name; ma[i].type = 0; ma[i].data = att[i].data; ma[i].len = att[i].len; }
    static char *rcpt[MAIL_RCPTMAX], rb[MAIL_RCPTMAX * 64], from[300], err[200];
    int nr = 0;
    u32 n = 0;
    char *m = mail_build2(t.p, sys_time(), sys_hrtime() ^ (u32)sys_getpid() << 16, &n, rcpt, &nr, rb, sizeof rb, from,
                          sizeof from, err, sizeof err, ma, natt);
    sb_free(&t);
    if (!m) { say(ZTI_ERROR, err); return; }
    zm_vsay("compose: sending %u bytes, %d attachment%s", n, natt, natt == 1 ? "" : "s");
    zm_curbar(cbar);
    int r = zm_send(m, n, rcpt, nr, from, cuid, ckind, err, sizeof err);
    zm_curbar(0);
    free(m);
    if (r < 0) { say(ZTI_ERROR, err); return; }
    close_now();
}
static void c_key(struct zt_win *z, int code)
{
    (void)z;
    if (code == 27) { ask_discard(); return; }
    const struct kbind *b = keys_find(&zm_keys, code, 0);
    if (!b) return;
    if (b->act == A_SEND) b_send(0);
    else if (b->act == A_ATTACH) b_attach(0);
}

static struct zt_w *frow(struct zt_w *box, const char *label, char *buf, int cap)
{
    struct zt_w *h = zt_add(box, zt_hbox());
    h->flags |= ZWF_FILL;
    zt_add(h, zt_label(label))->sw = (short)zt_px(18);
    struct zt_w *f = zt_add(h, zt_field(buf, cap, 0));
    f->flags |= ZWF_GROW;
    return f;
}
/* a field's text, whole (an address cut short is another address), with room to type more: 0, or -1 no memory */
static int field_from(char **buf, int *cap, const char *v)
{
    u32 n = (u32)strlen(v);
    if (n > 60000) return -1;           /* (a kit field counts in 16 bits) */
    char *b = malloc(n + 1024);
    if (!b) return -1;
    memcpy(b, v, n + 1);
    free(*buf);
    *buf = b;
    *cap = (int)n + 1024;
    return 0;
}

void zm_compose(int kind, const struct mmsg *m, u32 uid)
{
    if (cw) { dpy_call(DPY_WIN_SET, (u32)cw->id, WS_STACK, 0, 0); return; }
    char *d = mail_draft(kind, m, zm_cf.from ? zm_cf.from : "", 0);
    if (!d) return;
    ckind = kind;
    cuid = uid;
    changed = 0;
    int bad = field_from(&bto, &capto, "") | field_from(&bcc, &capcc, "") | field_from(&bsubj, &capsubj, "");
    struct sb x;
    sb_init(&x, 8192);
    char *p = d;
    while (*p && *p != '\n') {          /* the draft's headers: the fields, the rest kept as they are */
        char *e = strchr(p, '\n');
        if (!e) e = p + strlen(p);
        char c = *e;
        *e = 0;
        if (!strncmp(p, "To:", 3)) bad |= field_from(&bto, &capto, p[3] == ' ' ? p + 4 : p + 3);
        else if (!strncmp(p, "Cc:", 3)) bad |= field_from(&bcc, &capcc, p[3] == ' ' ? p + 4 : p + 3);
        else if (!strncmp(p, "Subject:", 8)) bad |= field_from(&bsubj, &capsubj, p[8] == ' ' ? p + 9 : p + 8);
        else if (strncmp(p, "From:", 5) && strncmp(p, "Bcc:", 4)) { sb_puts(&x, p); sb_puts(&x, "\n"); }
        *e = c;
        p = *e ? e + 1 : e;
    }
    if (*p == '\n') p++;
    bad |= x.nomem | x.full;
    hdrx = x.n ? sb_take(&x) : 0;
    if (!hdrx) sb_free(&x);
    u32 bl = (u32)strlen(p), lead = kind == ZC_REPLY || kind == ZC_ALL ? 2 : 0;
    tlen = 0;
    if (bad || grow(bl + lead) < 0) { free(d); drop_all(); zm_say("Not written: out of memory, or too many addresses"); return; }
    memcpy(tb, "\n\n", lead);
    memcpy(tb + lead, p, bl);
    tlen = bl + lead;
    while (tlen > lead && tb[tlen - 1] == '\n' && tlen > 1 && tb[tlen - 2] == '\n') tlen--;
    tb[tlen] = 0;
    free(d);
    cur = 0;
    vtop = 0;
    wrapw = 0;
    const char *cutname = 0;            /* an attachment that is not whole (the message was read in part) */
    int left = kind == ZC_FWD && m ? m->moreatt : 0;    /* attachments a forward has no room for */
    if (kind == ZC_FWD && m)            /* a forward carries the original's files */
        for (int i = 0; i < m->natt; i++) {
            u32 n;
            char *b = mime_decode_part(&m->att[i], &n);
            if (b && zm_rawcut && mime_att_cut(m, i, zm_raw, zm_rawcut)) cutname = m->att[i].name[0] ? m->att[i].name : "attachment";
            if (!b || att_add(m->att[i].name[0] ? m->att[i].name : "attachment", b, n) < 0) left++;
        }

    struct zt_w *root = zt_vbox(), *tbx = zt_add(root, zt_hbox());
    tbx->flags |= ZWF_FILL;
    csend = zt_add(tbx, zt_button("Send", b_send));
    csend->flags |= ZWF_DEFAULT;
    zt_add(tbx, zt_button("Attach", b_attach));
    zt_add(tbx, zt_space());
    zt_add(tbx, zt_button("Discard", b_discard));
    cbar = zt_add(root, zt_infobar());
    cbar->flags |= ZWF_FILL;
    cto = frow(root, "To", bto, capto);
    ccc = frow(root, "Cc", bcc, capcc);
    csubj = frow(root, "Subject", bsubj, capsubj);
    ced = zt_add(root, zt_canvas(zt_px(120), zt_px(50), paint, ed_input));
    catrow = zt_add(root, zt_hbox());
    catrow->flags |= ZWF_FILL | (natt ? 0 : ZWF_HIDE);
    zt_add(catrow, zt_label("Attached"))->sw = (short)zt_px(18);
    catt = zt_add(catrow, zt_canvas(zt_px(40), zt_th.control, paint_att, att_input));
    catt->flags &= ~ZWF_FILL;
    static const char *const title[4] = { "New message", "Reply", "Reply to all", "Forward" };
    cw = zt_window(title[kind & 3], root, zt_px(150), zt_px(110));
    if (!cw) { drop_all(); return; }
    cw->close = c_closed;
    if (left) {
        char t[200];
        snprintf(t, sizeof t, "%d of the message's attachments %s not in this forward (at most %d files, %u MB together)", left,
                 left == 1 ? "is" : "are", ZM_NATT, ZM_ATTMAX >> 20);
        zt_info(cbar, ZTI_WARN, t, 0, 0, 0);
        zm_vsay("compose: %s", t);
    } else if (cutname) {
        char t[200];
        snprintf(t, sizeof t, "%.96s is not whole: only the first %u KB of the message were read", cutname, MAIL_MSGMAX / 1024);
        zt_info(cbar, ZTI_WARN, t, 0, 0, 0);
    }
    cw->key = c_key;
    cw->focus = kind == ZC_REPLY || kind == ZC_ALL ? ced : cto;
    zm_vsay("compose: %s window open", title[kind & 3]);
}
