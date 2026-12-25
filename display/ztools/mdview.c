/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-mdview: Zenith's Markdown viewer (DESIGN D71 4.5, docs/d71-zenith-tools.md; docs/man/zenith-mdview.txt). One
 * window: a header (Back, the document's name, find), the page laid out by mdr.c in a column of a comfortable width,
 * a scroll bar, a status line (a link's target chosen, the matches). A local .md link opens in the window (Back
 * returns), #anchor scrolls to the heading, an address is shown with Copy (no browser yet); pictures come from the
 * decoder programs while the text is already readable.
 * D112 (docs/d112-zenith-prefs.md 10.4 A): made of the kit's classes (a toolbar row, the inline bar, a document view
 * with the kit's scroll bar, a status label); only the page itself is drawn here, inside the document view. */
#include "libz.h"
void zx_size_load(const char *prog, int *w, int *h);    /* (zx.c: the remembered size) */
void zx_size_save(const char *prog, int w, int h);
#include "../zt/zt.h"
#include "../keys.h"
#include "mdr.h"
#include <stdarg.h>

typedef unsigned char u8;
static const char USAGE[] = "usage: zenith-mdview [-v] [-at X Y] [-size W H] FILE\n       zenith-mdview -K\n";
#define ME "zenith-mdview"
int zx_copy(const char *text);          /* (zx.c: the clipboard) */

static int verbose, quit;
static void say(const char *fmt, ...)
{
    if (!verbose)
        return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}

static struct md_doc *doc;
static char path[ZPATH_MAX], title[96];
#define NHIST 16
static struct { char path[ZPATH_MAX]; int sy; } hist[NHIST];
static int nhist;
static char status[240], addr[256];
static char findbuf[64], found[64];
static int finding, nmatch;

static struct zt_win *win;
static struct zt_w *back_b, *title_l, *find_f, *bar, *view, *stat_l;
static const char *const linkbtn[2] = { "Close", "Copy address" };

static void info(int kind, int secs, const char *fmt, ...)
{
    static char msg[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    zt_info(bar, kind, msg, 0, 0, 0);
    if (secs) zt_info_timeout(bar, secs * 100);
    say("bar %s", msg);
}
static int colx(void)                   /* the page's column inside the view: a comfortable width, centred */
{
    int room = view->w - zt_th.scrollbar - 12 * zt_th.unit, cw = room > 180 * zt_th.unit ? 180 * zt_th.unit : room;
    if (cw < 40 * zt_th.unit) cw = room;
    return cw;
}
static void set_status(void)
{
    char t[240];
    if (status[0]) snprintf(t, sizeof t, "%s", status);
    else if (finding && findbuf[0]) snprintf(t, sizeof t, nmatch ? "%d lines with \"%s\" (Return: the next, Shift+Return: the one before)" : "\"%s\" is not in the document", nmatch ? nmatch : 0, findbuf);
    else if (doc) snprintf(t, sizeof t, "%s", path);
    else t[0] = 0;
    if (finding && findbuf[0] && !nmatch) snprintf(t, sizeof t, "\"%s\" is not in the document", findbuf);
    static char shown[240];
    if (strcmp(t, shown)) {
        snprintf(shown, sizeof shown, "%s", t);
        zt_settext(stat_l, shown);
    }
}
static void relay(void)                 /* the page laid out for the view's width (about the same place kept) */
{
    if (!doc || view->w <= 0) return;
    int cw = colx();
    if (doc->width != cw) {
        int old = doc->height, osy = view->top;
        md_layout(doc, cw);
        zt_docview_set(view, doc->height, old > 0 ? (int)((long long)osy * doc->height / old) : 0);
    } else if (view->count != doc->height)
        zt_docview_set(view, doc->height, view->top);
}
static void scroll_to(int y) { if (doc) zt_docview_set(view, doc->height, y); }

/* ---- the page: drawn inside the document view (its content) ---- */
static void paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    unsigned bg = zt_th.col[ZC_FIELD];
    int cw = w->w - zt_th.scrollbar;
    if (!doc) {
        zt_fill(w->win->id, x, y, ww, hh, bg);
        zt_text(w->win->id, ZF_HEAD, w->x + 6 * zt_th.unit, w->y + 6 * zt_th.unit, zt_th.col[ZC_DIM], (int)bg,
                "No document", 11);
        const char *m = "Open a .md file from Files, or drop one here.";
        zt_text(w->win->id, ZF_UI, w->x + 6 * zt_th.unit, w->y + 7 * zt_th.unit + zt_font[ZF_HEAD].height,
                zt_th.col[ZC_DIM], (int)bg, m, (int)strlen(m));
        return;
    }
    int col = colx(), cx = w->x + (cw - col) / 2;
    if (doc->width != col) {            /* (a resize: laid out again before it is drawn) */
        int old = doc->height;
        md_layout(doc, col);
        w->count = doc->height;
        if (old > 0) w->top = (int)((long long)w->top * doc->height / old);
        int most = w->count - w->h;
        if (w->top > most) w->top = most;
        if (w->top < 0) w->top = 0;
    }
    zt_fill(w->win->id, w->x, w->y, cx - w->x, w->h, bg);
    zt_fill(w->win->id, cx + col, w->y, w->x + cw - cx - col, w->h, bg);
    md_draw(doc, w->win->id, cx, w->y, col, w->h, w->top, bg);
}
static void link_follow(const char *l);
static void set_status(void);
static int page_input(struct zt_w *w, const struct dpyev *e)
{
    if (!doc) return 0;
    int col = colx(), cx = w->x + (w->w - zt_th.scrollbar - col) / 2;
    int l = md_link_at(doc, e->x - cx, e->y - w->y + w->top);
    if (e->type == EV_MOTION) {         /* the link under the pointer: its target in the status line */
        const char *t = md_link(doc, l);
        if (strcmp(t ? t : "", status)) { snprintf(status, sizeof status, "%s", t ? t : ""); set_status(); }
        return 1;
    }
    if (e->type != EV_BUTTON || (e->code & 0x80) || (e->code & 0x7F) != 1) return 0;
    if (l >= 0) link_follow(md_link(doc, l));
    return 1;
}
static void scrolled(struct zt_w *w) { (void)w; }

/* ---- the document ---- */
static int open_doc(const char *p, int push)
{
    char real[ZPATH_MAX];
    if (zrealpath(p, real, sizeof real) < 0) snprintf(real, sizeof real, "%s", p);
    u32 len = 0;
    char *t = zslurp(real, 4u << 20, &len);
    if (!t) {
        info(ZTI_ERROR, 0, "%s: %s", p, zerrno == EFBIG ? "larger than 4 MB" : zwhy("cannot be read"));
        return -1;
    }
    if (push && path[0]) {
        if (nhist == NHIST) { memmove(&hist[0], &hist[1], sizeof hist[0] * (NHIST - 1)); nhist--; }
        snprintf(hist[nhist].path, sizeof hist[0].path, "%s", path);
        hist[nhist].sy = view->top;
        nhist++;
    }
    char dir[ZPATH_MAX];
    snprintf(dir, sizeof dir, "%s", real);
    char *sl = strrchr(dir, '/');
    if (sl && sl != dir) *sl = 0; else snprintf(dir, sizeof dir, "/");
    u32 t0 = sys_hrtime();
    struct md_doc *d = md_parse(t, len, dir);
    free(t);
    if (!d) { info(ZTI_ERROR, 0, "%s: out of memory", p); return -1; }
    md_free(doc);
    doc = d;
    snprintf(path, sizeof path, "%s", real);
    const char *b = strrchr(real, '/');
    snprintf(title, sizeof title, "%s", b ? b + 1 : real);
    zt_settext(title_l, title);
    if (win) dpy_title(win->id, title);
    if (findbuf[0]) snprintf(doc->find, sizeof doc->find, "%s", findbuf);
    int cw = colx() > 0 ? colx() : 160 * zt_th.unit;
    md_layout(doc, cw);
    zt_docview_set(view, doc->height, 0);
    u32 ms = (sys_hrtime() - t0) / 709u;
    if (verbose) {
        char *x = md_text_of(doc, 0, 4);
        say("opened %s: %u bytes, laid out %dx%d in %u ms%s", real, len, cw, doc->height, ms,
            doc->failed ? " (cut short: out of memory)" : "");
        say("text: %s", x ? x : "");
        free(x);
    }
    if (doc->failed) info(ZTI_ERROR, 0, "Out of memory: the document is cut short");
    zt_enable(back_b, nhist > 0);
    zt_draw(view);
    return 0;
}
static void copy_answer(struct zt_w *w)
{
    if (w->value == 1 && addr[0]) { zx_copy(addr); info(ZTI_OK, 6, "Copied %s", addr); }
    addr[0] = 0;
}
static void link_follow(const char *l)
{
    say("link %s", l);
    if (l[0] == '#') {
        int y = md_anchor(doc, l + 1);
        if (y >= 0) scroll_to(y - 2 * zt_th.unit);
        else info(ZTI_ERROR, 0, "No heading %s in this document", l);
        return;
    }
    if (strstr(l, "://") || !strncmp(l, "mailto:", 7)) {
        snprintf(addr, sizeof addr, "%s", l);
        zt_info(bar, ZTI_INFO, addr, linkbtn, 2, copy_answer);
        say("bar %s", addr);
        return;
    }
    char p[ZPATH_MAX], frag[96] = "";
    snprintf(p, sizeof p, "%s%s%s", l[0] == '/' ? "" : doc->dir, l[0] == '/' ? "" : "/", l);
    char *h = strchr(p, '#');
    if (h) { snprintf(frag, sizeof frag, "%s", h + 1); *h = 0; }
    const char *e = strrchr(p, '.');
    if (e && (!strcmp(e, ".md") || !strcmp(e, ".markdown") || !strcmp(e, ".txt"))) {
        if (open_doc(p, 1) == 0 && frag[0]) { int y = md_anchor(doc, frag); if (y >= 0) scroll_to(y - 2 * zt_th.unit); }
        return;
    }
    const char *kind = imgl_kind(p);    /* a picture: the viewer; anything else: Files' rule (its .app types) */
    char *av[] = { kind ? "/bin/zenith-view" : "/bin/zenith-files", kind ? p : "-o", kind ? 0 : p, 0 };
    int pid = sys_spawn(av[0], av, 0);
    if (pid < 0) info(ZTI_ERROR, 0, "%s: %s", p, zstrerror(pid) ? zstrerror(pid) : "cannot be opened");
}
static void back(void)
{
    if (!nhist) return;
    nhist--;
    int s = hist[nhist].sy;
    if (open_doc(hist[nhist].path, 0) == 0) scroll_to(s);
}

/* ---- finding ---- */
static void find_go(int dir)
{
    if (!doc) return;
    snprintf(doc->find, sizeof doc->find, "%s", findbuf);
    nmatch = md_matches(doc);
    int y = md_find_next(doc, dir);
    if (y >= 0 && (y < view->top || y > view->top + view->h - 4 * zt_th.unit)) scroll_to(y - view->h / 3);
    say("find \"%s\": %d lines, at %d", findbuf, nmatch, y);
    zt_draw(view);
}
static void find_show(int on)
{
    finding = on;
    find_f->flags = (u8)(on ? find_f->flags & ~ZWF_HIDE : find_f->flags | ZWF_HIDE);
    if (!on) {
        if (doc) doc->find[0] = 0;
        nmatch = 0;
        findbuf[0] = found[0] = 0;
        find_f->len = find_f->cur = 0;
        zt_draw(view);
    }
    zt_relayout(win);
    win->focus = on ? find_f : view;
}
static void find_enter(struct zt_w *w) { (void)w; find_go(1); }

/* ---- keys, buttons, the menu ---- */
enum { A_NONE, A_UP, A_DOWN, A_PGUP, A_PGDN, A_TOP, A_END, A_BACK, A_FIND, A_NEXT, A_PREV, A_RELOAD, A_COPY, A_HELP,
       A_QUIT, A_CANCEL, A_LINK, A_LINKB, A_FOLLOW, A_N };
static const char *const actname[A_N] = { "none", "up", "down", "page-up", "page-down", "top", "end", "back", "find",
                                          "next", "previous", "reload", "copy", "help", "quit", "cancel",
                                          "next-link", "previous-link", "follow" };
static const char defaults[] =
    "# zenith-mdview's keys (docs/man/zenith-mdview.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n[main]\n"
    "<Up> up\nk up\n<Down> down\nj down\n<S-Up> page-up\n<S-Down> page-down\n<Space> page-down\nb page-up\n"
    "<C-Up> top\ng top\n<C-Down> end\nG end\n<BS> back\n<S-Left> back\n<C-f> find\n/ find\n<F3> next\nn next\nN previous\n"
    "<C-r> reload\n<C-c> copy\n<Tab> next-link\n<C-p> previous-link\n<Return> follow\n? help\n<F1> help\n<Help> help\nq quit\n<C-q> quit\n<C-w> quit\n<Esc> cancel\n";
static struct kbind binds[48];
static struct keyset K = { actname, A_N, binds, 0, 48, "" };
static void act(int a)
{
    int line = zt_font[ZF_UI].height + zt_th.unit, ph = view->h, sy = view->top;
    switch (a) {
    case A_UP: scroll_to(sy - 3 * line); break;
    case A_DOWN: scroll_to(sy + 3 * line); break;
    case A_PGUP: scroll_to(sy - ph + line); break;
    case A_PGDN: scroll_to(sy + ph - line); break;
    case A_TOP: scroll_to(0); break;
    case A_END: scroll_to(doc ? doc->height : 0); break;
    case A_BACK: back(); break;
    case A_FIND: find_show(1); break;
    case A_NEXT: if (findbuf[0]) find_go(1); break;
    case A_PREV: if (findbuf[0]) find_go(-1); break;
    case A_RELOAD: if (path[0]) { char p[ZPATH_MAX]; snprintf(p, sizeof p, "%s", path); if (!open_doc(p, 0)) scroll_to(sy); } break;
    case A_COPY:
        if (addr[0]) { zx_copy(addr); info(ZTI_OK, 6, "Copied %s", addr); addr[0] = 0; }
        else if (path[0]) { zx_copy(path); info(ZTI_OK, 6, "Copied the file's path"); }
        break;
    case A_HELP:
        info(ZTI_INFO, 12, "Space and arrows scroll, BS back, Ctrl+F find, F3 next, Ctrl+R read again, q closes");
        break;
    case A_LINK: case A_LINKB:
        if (doc) {
            int y = md_link_next(doc, a == A_LINK ? 1 : -1);
            if (y >= 0 && (y < sy || y > sy + ph - 4 * zt_th.unit)) scroll_to(y - ph / 3);
            const char *l = md_link(doc, doc->hl);
            snprintf(status, sizeof status, "%s", l ? l : "");
            zt_draw(view);
        }
        break;
    case A_FOLLOW: if (doc && doc->hl >= 0) link_follow(md_link(doc, doc->hl)); break;
    case A_QUIT: quit = 1; break;
    case A_CANCEL:
        if (bar->text) { zt_info(bar, 0, 0, 0, 0, 0); addr[0] = 0; }
        else if (finding) find_show(0);
        else quit = 1;
        break;
    }
    set_status();
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id)
        return 0;
    int k = keys_code(e);
    if (!k) return 0;
    if (finding && win->focus == find_f) {      /* the find field takes what it can: Return finds, Esc closes */
        if (k == 13) { find_go(e->qual & (GQ_LSHIFT | GQ_RSHIFT) ? -1 : 1); set_status(); return 1; }
        if (k != 27 && k != KM_F1 + 2) return 0;
    }
    if (addr[0] && bar->text && k == 13) { act(A_COPY); return 1; }
    const struct kbind *b;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (keys_prefix(&K, k)) { prefix = k; return 1; }
    else b = keys_find(&K, k, 0);
    if (!b || !b->act) return 0;
    act(b->act);
    return 1;
}
static void b_back(struct zt_w *w) { (void)w; back(); }
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[2][5] = { { A_BACK, A_RELOAD, A_COPY, A_QUIT }, { A_FIND, A_NEXT, A_PREV, A_TOP, A_END } };
    if (m >= 0 && m < 2 && item >= 0 && item < 5 && map[m][item]) act(map[m][item]);
}
static void on_close(struct zt_win *w) { (void)w; quit = 1; }
static void on_drop(struct zt_win *w, const char *paths)
{
    (void)w;
    char p[ZPATH_MAX];
    const char *nl = strchr(paths, '\n');
    int n = nl ? (int)(nl - paths) : (int)strlen(paths);
    snprintf(p, sizeof p, "%.*s", n, paths);
    if (p[0] == '/') open_doc(p, 1);
}
static void idle(void)
{
    if (doc && md_pics_step(doc)) { relay(); zt_draw(view); }
    if (finding && strcmp(findbuf, found)) {     /* (each change of the find field: the matches found again) */
        snprintf(found, sizeof found, "%s", findbuf);
        if (doc) { doc->fpc = -1; find_go(1); }
    }
    relay();
    set_status();
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1) zusage(USAGE);
    u32 t0 = sys_hrtime();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: %s\n", ME, K.bad);

    struct zt_w *root = zt_vbox(), *head = zt_add(root, zt_hbox());
    back_b = zt_add(head, zt_button("<", b_back));
    title_l = zt_add(head, zt_label("No document"));
    title_l->flags |= ZWF_GROW;
    find_f = zt_add(head, zt_field(findbuf, sizeof findbuf, find_enter));
    find_f->flags |= ZWF_HIDE;
    find_f->sw = (short)(40 * zt_th.unit);
    bar = zt_add(root, zt_infobar());
    view = zt_add(root, zt_docview(paint, page_input, scrolled));
    stat_l = zt_add(root, zt_label(""));
    stat_l->flags |= ZWF_SMALL | ZWF_DIM;
    zt_enable(back_b, 0);

    if (ww <= 0 || wh <= 0) {          /* (the size it had when it last closed, else a default) */
        int sw = 170 * zt_th.unit, sh = 150 * zt_th.unit;
        zx_size_load(ME, &sw, &sh);
        ww = ww > 0 ? ww : sw;
        wh = wh > 0 ? wh : sh;
    }
    win = zt_window_at("Markdown", root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = view;
    zt_event_hook = keyhook;
    zt_accept_drops(win, on_drop);
    zt_menu(win, "Document\tBack\tRead again\tCopy\tClose\nFind\tFind\tNext\tPrevious\tTop\tEnd\n");
    zt_step(0);
    if (a < argc) open_doc(argv[a], 0);
    set_status();
    zt_step(0);
    say("shown in %u ms", (sys_hrtime() - t0) / 709u);
    while (!quit && zt_step(doc && md_pics_left(doc) ? 5 : -1) > 0)    /* (asleep until an event once the pictures are read) */
        idle();
    md_free(doc);
    if (win) zx_size_save(ME, win->w, win->h);
    zt_end();
    return 0;
}
