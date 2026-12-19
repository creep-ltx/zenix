/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-mdview: Zenith's Markdown viewer (DESIGN D71 4.5, docs/d71-zenith-tools.md; docs/man/zenith-mdview.txt). One
 * window: a header (Back, the document's name, find), the page laid out by mdr.c in a column of a comfortable width,
 * a scroll bar, a status line (a link's target under the pointer, the matches). A local .md link opens in the window
 * (Back returns), #anchor scrolls to the heading, an address is shown with Copy (no browser yet); pictures come from
 * the decoder programs while the text is already readable. */
#include "zx.h"
#include "mdr.h"

static const char USAGE[] = "usage: zenith-mdview [-v] [-at X Y] [-size W H] FILE\n       zenith-mdview -K\n";

static struct md_doc *doc;
static char path[ZPATH_MAX], title[96];
#define NHIST 16
static struct { char path[ZPATH_MAX]; int sy; } hist[NHIST];
static int nhist;
static int sy;                          /* the page's scroll */
static struct zx_scroll sb;
static struct zx_bar bar;
static struct zx_field findf;
static int finding, nmatch;
static char status[200];
static char addr[256];                  /* an address shown in the bar (Copy) */
enum { D_HEAD = 1, D_BAR = 2, D_PAGE = 4, D_STAT = 8 };
static int hh, stath, py0, ph, colx, colw, hot = -1;

/* ================================================================ the document */
static void layout(void);
static int open_doc(const char *p, int push)
{
    char real[ZPATH_MAX];
    if (zrealpath(p, real, sizeof real) < 0) snprintf(real, sizeof real, "%s", p);
    u32 len = 0;
    char *t = zslurp(real, 4u << 20, &len);
    if (!t) {
        zx_bar_set(&bar, ZXI_ERR, "%s: %s", p, zerrno == EFBIG ? "larger than 4 MB" : zwhy("cannot be read"));
        return -1;
    }
    if (push && path[0]) {
        if (nhist == NHIST) { memmove(&hist[0], &hist[1], sizeof hist[0] * (NHIST - 1)); nhist--; }
        snprintf(hist[nhist].path, sizeof hist[0].path, "%s", path);
        hist[nhist].sy = sy;
        nhist++;
    }
    char dir[ZPATH_MAX];
    snprintf(dir, sizeof dir, "%s", real);
    char *sl = strrchr(dir, '/');
    if (sl && sl != dir) *sl = 0; else snprintf(dir, sizeof dir, "/");
    u32 t0 = sys_hrtime();
    struct md_doc *d = md_parse(t, len, dir);
    free(t);
    if (!d) { zx_bar_set(&bar, ZXI_ERR, "%s: out of memory", p); return -1; }
    md_free(doc);
    doc = d;
    snprintf(path, sizeof path, "%s", real);
    const char *b = strrchr(real, '/');
    snprintf(title, sizeof title, "%s", b ? b + 1 : real);
    dpy_title(zx_win, title);
    sy = 0;
    if (findf.e.n) snprintf(doc->find, sizeof doc->find, "%s", findf.e.b);
    layout();
    u32 ms = (sys_hrtime() - t0) / 709u;
    if (zx_verbose) {
        char *x = md_text_of(doc, 0, 4);
        zx_say_verbose("opened %s: %u bytes, laid out %dx%d in %u ms%s", real, len, colw, doc->height, ms,
                       doc->failed ? " (cut short: out of memory)" : "");
        zx_say_verbose("text: %s", x ? x : "");
        free(x);
    }
    if (doc->failed) zx_bar_set(&bar, ZXI_ERR, "Out of memory: the document is cut short");
    zx_dirty = ZX_ALL;
    return 0;
}

/* ================================================================ layout and drawing */
static void layout(void)
{
    int ch = zt_th.control, sbw = zt_th.scrollbar > 0 ? zt_th.scrollbar : 3 * U;
    hh = zx_head_h();
    stath = zx_fh(ZF_SMALL) + 2 * U;
    py0 = hh + (bar.kind ? zx_bar_h() : 0);
    ph = zx_H - py0 - stath;
    int room = zx_W - sbw - 12 * U;
    colw = room > 180 * U ? 180 * U : room;
    if (colw < 40 * U) colw = room;
    colx = (zx_W - sbw - colw) / 2;
    findf.h = ch;
    findf.w = zx_W >= 140 * U ? 50 * U : 34 * U;
    findf.x = zx_W - 3 * U - findf.w;
    findf.y = (hh - ch) / 2;
    if (doc && doc->width != colw) {
        int old = doc->height, osy = sy;
        md_layout(doc, colw);
        if (old > 0) sy = (int)((long long)osy * doc->height / old);   /* (about the same place) */
    }
    sb = (struct zx_scroll){ zx_W - sbw, py0, sbw, ph, doc ? doc->height : 0, ph, sy, sb.drag, sb.dy };
    zx_scroll_clamp(&sb);
    sy = sb.pos;
}
static void draw_head(void)
{
    unsigned bg = C(ZC_WINDOW);
    int ch = zt_th.control, y = (hh - ch) / 2, bw = ch + 2 * U;
    zt_fill(zx_win, 0, 0, zx_W, hh, bg);
    zt_fill(zx_win, 0, hh - 1, zx_W, 1, C(ZC_BORDER));
    zx_button(3 * U, y, bw, ch, "<", (nhist ? 0 : ZXB_OFF) | (hot == 1 ? ZXB_HOT : 0), bg);
    int tx = 3 * U + bw + 3 * U, room = (finding ? findf.x : zx_W) - tx - 3 * U;
    zx_text(ZF_BOLD, tx, zx_ty(ZF_BOLD, y, ch), room, C(ZC_TEXT), (int)bg, title[0] ? title : "No document");
    if (finding) {
        findf.focus = 1;
        zx_field_draw(&findf, bg);
    }
}
static void draw_page(void)
{
    unsigned bg = C(ZC_FIELD);
    if (!doc) {
        zt_fill(zx_win, 0, py0, zx_W, ph, bg);
        zx_text(ZF_HEAD, 6 * U, py0 + 6 * U, zx_W - 12 * U, C(ZC_DIM), (int)bg, "No document");
        zx_text(ZF_UI, 6 * U, py0 + 7 * U + zx_fh(ZF_HEAD), zx_W - 12 * U, C(ZC_DIM), (int)bg,
                "Open a .md file from Files, or drop one here.");
        return;
    }
    zt_fill(zx_win, 0, py0, colx, ph, bg);
    zt_fill(zx_win, colx + colw, py0, sb.x - colx - colw, ph, bg);
    md_draw(doc, zx_win, colx, py0, colw, ph, sy, bg);
    sb.total = doc->height; sb.view = ph; sb.pos = sy;
    zx_scroll_draw(&sb, bg);
}
static void draw_stat(void)
{
    int y = zx_H - stath;
    unsigned bg = C(ZC_WINDOW);
    zt_fill(zx_win, 0, y, zx_W, stath, bg);
    zt_fill(zx_win, 0, y, zx_W, 1, C(ZC_BORDER));
    char t[240];
    if (status[0]) snprintf(t, sizeof t, "%s", status);
    else if (finding && findf.e.n) snprintf(t, sizeof t, nmatch ? "%d lines with \"%s\" (Return: the next, Shift+Return: the one before)" : "\"%s\" is not in the document", nmatch ? nmatch : 0, findf.e.b);
    else if (doc) snprintf(t, sizeof t, "%s", path);
    else t[0] = 0;
    if (finding && findf.e.n && !nmatch) snprintf(t, sizeof t, "\"%s\" is not in the document", findf.e.b);
    zx_text(ZF_SMALL, 3 * U, y + U, zx_W - 6 * U, C(ZC_DIM), (int)bg, t);
}
static void draw(unsigned d)
{
    if (d & D_HEAD) draw_head();
    if (d & D_BAR) { bar.x = 0; bar.y = hh; bar.w = zx_W; bar.h = bar.kind ? zx_bar_h() : 0; zx_bar_draw(&bar); }
    if (d & D_PAGE) draw_page();
    if (d & D_STAT) draw_stat();
}
static void scroll_to(int y)
{
    if (!doc) return;
    int o = sy;
    sy = y;
    if (sy > doc->height - ph) sy = doc->height - ph;
    if (sy < 0) sy = 0;
    if (sy != o) zx_dirty |= D_PAGE;
}

/* ================================================================ links */
static void follow(const char *l)
{
    zx_say_verbose("link %s", l);
    if (l[0] == '#') {
        int y = md_anchor(doc, l + 1);
        if (y >= 0) scroll_to(y - 2 * U);
        else zx_bar_set(&bar, ZXI_ERR, "No heading %s in this document", l);
        return;
    }
    if (strstr(l, "://") || !strncmp(l, "mailto:", 7)) {
        snprintf(addr, sizeof addr, "%s", l);
        zx_bar_set(&bar, ZXI_ASK, "%s", l);
        bar.btn[0] = "Close"; bar.btn[1] = "Copy address"; bar.nbtn = 2;
        layout();
        zx_dirty = ZX_ALL;
        return;
    }
    char p[ZPATH_MAX], frag[96] = "";
    snprintf(p, sizeof p, "%s%s%s", l[0] == '/' ? "" : doc->dir, l[0] == '/' ? "" : "/", l);
    char *h = strchr(p, '#');
    if (h) { snprintf(frag, sizeof frag, "%s", h + 1); *h = 0; }
    const char *e = strrchr(p, '.');
    if (e && (!strcmp(e, ".md") || !strcmp(e, ".markdown") || !strcmp(e, ".txt"))) {
        if (open_doc(p, 1) == 0 && frag[0]) { int y = md_anchor(doc, frag); if (y >= 0) scroll_to(y - 2 * U); }
        return;
    }
    const char *kind = imgl_kind(p);    /* a picture: the viewer; anything else: Files' rule (its .app types) */
    char *av[] = { kind ? "/bin/zenith-view" : "/bin/zenith-files", kind ? p : "-o", kind ? 0 : p, 0 };
    int pid = sys_spawn(av[0], av, 0);
    if (pid < 0) zx_bar_set(&bar, ZXI_ERR, "%s: %s", p, zstrerror(pid) ? zstrerror(pid) : "cannot be opened");
}
static void back(void)
{
    if (!nhist) return;
    nhist--;
    int s = hist[nhist].sy;
    if (open_doc(hist[nhist].path, 0) == 0) { sy = s; layout(); zx_dirty = ZX_ALL; }
}

/* ================================================================ keys and the mouse */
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
static void find_go(int dir)
{
    if (!doc) return;
    snprintf(doc->find, sizeof doc->find, "%s", findf.e.b);
    nmatch = md_matches(doc);
    int y = md_find_next(doc, dir);
    if (y >= 0 && (y < sy || y > sy + ph - 4 * U)) scroll_to(y - ph / 3);
    zx_say_verbose("find \"%s\": %d lines, at %d", findf.e.b, nmatch, y);
    zx_dirty |= D_PAGE | D_STAT;
}
static void act(int a)
{
    int line = zx_fh(ZF_UI) + U;
    switch (a) {
    case A_UP: scroll_to(sy - 3 * line); break;
    case A_DOWN: scroll_to(sy + 3 * line); break;
    case A_PGUP: scroll_to(sy - ph + line); break;
    case A_PGDN: scroll_to(sy + ph - line); break;
    case A_TOP: scroll_to(0); break;
    case A_END: scroll_to(doc ? doc->height : 0); break;
    case A_BACK: back(); break;
    case A_FIND: finding = 1; zx_dirty |= D_HEAD | D_STAT; break;
    case A_NEXT: if (findf.e.n) find_go(1); break;
    case A_PREV: if (findf.e.n) find_go(-1); break;
    case A_RELOAD: if (path[0]) { int s = sy; char p[ZPATH_MAX]; snprintf(p, sizeof p, "%s", path); if (!open_doc(p, 0)) scroll_to(s); } break;
    case A_COPY:
        if (addr[0] && bar.kind == ZXI_ASK) { zx_copy(addr); zx_bar_set(&bar, ZXI_OK, "Copied %s", addr); }
        else if (path[0]) { zx_copy(path); zx_bar_set(&bar, ZXI_OK, "Copied the file's path"); }
        break;
    case A_HELP:
        zx_bar_set(&bar, ZXI_INFO, "Space and arrows scroll, BS back, Ctrl+F find, F3 next, Ctrl+R read again, q closes");
        bar.until = sys_ticks() + 1200;
        break;
    case A_LINK: case A_LINKB:
        if (doc) {
            int y = md_link_next(doc, a == A_LINK ? 1 : -1);
            if (y >= 0 && (y < sy || y > sy + ph - 4 * U)) scroll_to(y - ph / 3);
            const char *l = md_link(doc, doc->hl);
            snprintf(status, sizeof status, "%s", l ? l : "");
            zx_dirty |= D_PAGE;
        }
        break;
    case A_FOLLOW: if (doc && doc->hl >= 0) follow(md_link(doc, doc->hl)); break;
    case A_QUIT: zx_quit = 1; break;
    case A_CANCEL:
        if (bar.kind) bar.kind = 0;
        else if (finding) { finding = 0; findf.focus = 0; if (doc) doc->find[0] = 0; nmatch = 0; zx_dirty |= D_PAGE; }
        else zx_quit = 1;
        break;
    }
    layout();
    zx_dirty |= D_HEAD | D_BAR | D_STAT | (a == A_HELP || a == A_CANCEL || a == A_COPY ? D_PAGE : 0);
}
static void key(const struct dpyev *e, int code)
{
    if (finding && code != 27 && code != KM_F1 + 2) {   /* the find field takes what it can */
        if (code == 13) { find_go(e->qual & (GQ_LSHIFT | GQ_RSHIFT) ? -1 : 1); return; }
        int r = zx_field_key(&findf, code);
        if (r == ZLED_MORE) {
            if (doc) { doc->fpc = -1; }
            find_go(1);
            zx_dirty |= D_HEAD;
            return;
        }
        if (r != ZLED_OTHER) return;
    }
    if (bar.kind == ZXI_ASK && code == 13) { act(A_COPY); return; }
    int a = zx_action(&K, code);
    if (a) act(a);
}
static int hit(int x, int y)
{
    int ch = zt_th.control, by = (hh - ch) / 2;
    if (y >= by && y < by + ch && x >= 3 * U && x < 3 * U + ch + 2 * U) return 1;
    return -1;
}
static void button(const struct dpyev *e)
{
    if ((e->code & 0x7F) != 1) return;
    int x = e->x, y = e->y, b;
    if (e->code & 0x80) {
        if (sb.drag) { sb.drag = 0; zx_dirty |= D_PAGE; }
        if (bar.down >= 0) {
            int k = zx_bar_at(&bar, x, y), was = bar.down;
            bar.down = -1;
            if (k == was) { if (k == 1) act(A_COPY); else { bar.kind = 0; layout(); zx_dirty = ZX_ALL; } }
        }
        return;
    }
    if ((b = zx_bar_at(&bar, x, y)) >= 0) { bar.down = b; zx_dirty |= D_BAR; return; }
    if (hit(x, y) == 1) { back(); return; }
    if (finding && y < hh && x >= findf.x) { zx_field_click(&findf, x); zx_dirty |= D_HEAD; return; }
    if (doc && zx_scroll_press(&sb, x, y)) { scroll_to(sb.pos); return; }
    if (doc && y >= py0 && y < py0 + ph) {
        int l = md_link_at(doc, x - colx, y - py0 + sy);
        if (l >= 0) follow(md_link(doc, l));
    }
}
static void motion(const struct dpyev *e)
{
    if (sb.drag) { if (zx_scroll_motion(&sb, e->y)) scroll_to(sb.pos); return; }
    int h = hit(e->x, e->y);
    if (h != hot) { hot = h; zx_dirty |= D_HEAD; }
    int bh = zx_bar_at(&bar, e->x, e->y);
    if (bh != bar.hot) { bar.hot = bh; zx_dirty |= D_BAR; }
    const char *l = doc && e->y >= py0 && e->y < py0 + ph ? md_link(doc, md_link_at(doc, e->x - colx, e->y - py0 + sy)) : 0;
    char s[200];
    snprintf(s, sizeof s, "%s", l ? l : "");
    if (strcmp(s, status)) { snprintf(status, sizeof status, "%s", s); zx_dirty |= D_STAT; }
}
static void dropped(const char *paths)
{
    char p[ZPATH_MAX];
    const char *nl = strchr(paths, '\n');
    int n = nl ? (int)(nl - paths) : (int)strlen(paths);
    snprintf(p, sizeof p, "%.*s", n, paths);
    if (p[0] == '/') open_doc(p, 1);
}
static void menu(int m, int item)
{
    static const u8 map[2][5] = { { A_BACK, A_RELOAD, A_COPY, A_QUIT }, { A_FIND, A_NEXT, A_PREV, A_TOP, A_END } };
    if (m >= 0 && m < 2 && item >= 0 && item < 5 && map[m][item]) act(map[m][item]);
}
static int lastbar;
static void idle(void)
{
    if (doc && md_pics_step(doc)) {
        int oh = sb.total;
        layout();
        zx_dirty |= D_PAGE;
        if (oh != doc->height) zx_dirty |= D_STAT;
    }
    if (zx_bar_tick(&bar) || (bar.kind != 0) != lastbar) { lastbar = bar.kind != 0; layout(); zx_dirty = ZX_ALL; }
}
static struct zx_app app = { "zenith-mdview", "Markdown", 0, 0, 0, 0, layout, draw, key, button, motion, menu, dropped,
                             idle, 0 };

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) {
        dprintf(1, "%s", defaults);
        return 0;
    }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) zx_verbose++;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1) zusage(USAGE);
    u32 t0 = sys_hrtime();
    zx_field_init(&findf, "", "Find");
    app.w = 170 * 4;
    app.h = 150 * 4;
    app.minw = 70 * 4;
    app.minh = 50 * 4;
    if (zx_open(&app, ax, ay, ww, wh) < 0)
        return 1;
    zx_keys(&K, defaults, sizeof defaults - 1);
    static const char m[] = "Document\tBack\tRead again\tCopy\tClose\nFind\tFind\tNext\tPrevious\tTop\tEnd\n";
    dpy_menu(zx_win, m, (int)sizeof m - 1);
    if (a < argc) open_doc(argv[a], 0);
    layout();
    zx_step(0, 0, 0);
    zx_say_verbose("shown in %u ms", (sys_hrtime() - t0) / 709u);
    for (;;) {
        int fd = doc ? md_pics_fd(doc) : -1;
        if (!zx_step(&fd, fd >= 0 ? 1 : 0, 50)) break;
    }
    md_free(doc);
    zx_end();
    return 0;
}
