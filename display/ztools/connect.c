/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-connect: network places (DESIGN D71 12.3, docs/d71-zenith-tools.md; docs/man/zenith-connect.txt). The
 * remembered NFS exports (display/places.h, the file zenith-files' sidebar reads) in a table: add, remove, connect,
 * disconnect, open in Files. Connecting makes ~/Network/NAME (the user's own folder) and mounts the export there with
 * the system's mount, as root through sudo when the user is not root (the password asked in the window, never kept);
 * disconnecting is umount the same way. -c NAME connects one place at once and ends when it is connected. An SFTP
 * address opens Zenith Transfer there (D79 6; SFTP places in Files: docs/d71-zenith-tools.md 12.4). The keyring (DESIGN D75, docs/d75-keyring.md 5): sudo's
 * question is answered from the user's keyring when it holds the password (`sudo`, the user, the machine's name); the
 * question's bar has a tick box "Remember the password", and a password sudo accepted is then saved there. */
#include "zx.h"
#include "zrun.h"
#include "../places.h"
#include "../../user/zkr.h"

static const char USAGE[] = "usage: zenith-connect [-v] [-at X Y] [-size W H] [-c NAME]\n"
                            "       zenith-connect -K\n";
#define ME "zenith-connect"

static struct place P[PLACES_MAX];
static int np, mounted[PLACES_MAX];
static const struct zx_col cols[] = { { "Name", 34, 0 }, { "Address", 0, 0 }, { "State", 26, 0 } };
static struct zx_table T = { 0, 0, 0, 0, cols, 3, 0, -1, 0, 0, 0, -1, 0, 0, 0, { 0 }, { 0 } };
static struct zx_bar bar;
static struct zx_field addrf, pass;
static int ask;                         /* 1 the address of a new place, 2 remove? */
static struct zrun job;
static char job_what[80], job_last[160];
static int job_kind, job_place = -1, connect_only = -1;
/* the keyring: tried once a job; the password to save once sudo took it (wiped after); sudo said it was wrong */
static int kr_tried, kr_used, kr_refused;
static char kr_pending[ZKR_PWMAX + 1];
static void kr_wipe(void) { volatile char *v = kr_pending; for (u32 i = 0; i < sizeof kr_pending; i++) v[i] = 0; }
static const char *kr_user(void) { const char *u = getenv("USER"); return u && *u ? u : "user"; }
static const char *kr_host(void) { const char *h = getenv("HOSTNAME"); return h && *h ? h : "localhost"; }
enum { D_HEAD = 1, D_BAR = 2, D_TABLE = 4, D_FOOT = 8 };

static void read_places(void)
{
    np = places_load(P, PLACES_MAX);
    for (int i = 0; i < np; i++) mounted[i] = places_mounted(&P[i]);
    T.count = np;
    if (T.sel >= np) T.sel = np - 1;
    if (T.sel < 0 && np) T.sel = 0;
}
static const char *cell(int r, int c)
{
    if (c == 0) return P[r].name;
    if (c == 1) return P[r].addr;
    return job.pid && !job.done && job_place == r ? (job_kind == 1 ? "connecting" : "disconnecting") :
           mounted[r] ? "connected" : "";
}
static unsigned colour(int r, int c) { return c == 2 && mounted[r] ? C(ZC_OK) : c == 1 ? C(ZC_DIM) : 0; }
static int icon(int r) { (void)r; return zt_icon("network", 16); }

static int hh, fh, hot = -1, bx[4], bw[4];
static const char *const bl[4] = { "Add", "Remove", "Open", "Connect" };
static void layout(void)
{
    int ch = zt_th.control;
    hh = ch + 3 * U;
    fh = zx_fh(ZF_SMALL) * 2 + 4 * U;
    int x = zx_W - 3 * U;
    for (int i = 3; i >= 0; i--) {
        const char *l = i == 3 && T.sel >= 0 && T.sel < np && mounted[T.sel] ? "Disconnect" : bl[i];
        bw[i] = zx_buttonw(i == 3 ? "Disconnect" : l);
        x -= bw[i];
        bx[i] = x;
        x -= 2 * U;
    }
    bar.x = 0; bar.y = hh; bar.w = zx_W; bar.h = bar.kind ? zx_bar_h() : 0;
    if (bar.field) bar.field = ask == 1 ? &addrf : &pass;
    T.x = 0; T.y = hh + bar.h; T.w = zx_W; T.h = zx_H - T.y - fh;
    T.cell = cell; T.colour = colour; T.icon = icon;
    T.count = np;
}
static void draw_head(void)
{
    unsigned bg = C(ZC_WINDOW);
    int ch = zt_th.control, y = (hh - ch) / 2, busy = job.pid && !job.done, sel = T.sel >= 0 && T.sel < np;
    zt_fill(zx_win, 0, 0, zx_W, hh, bg);
    zt_fill(zx_win, 0, hh - 1, zx_W, 1, C(ZC_BORDER));
    zx_text(ZF_BOLD, 3 * U, zx_ty(ZF_BOLD, 0, hh), bx[0] - 6 * U, C(ZC_TEXT), (int)bg, "Network places");
    for (int i = 0; i < 4; i++) {
        const char *l = i == 3 && sel && mounted[T.sel] ? "Disconnect" : bl[i];
        int off = busy || (i && !sel) || (i == 2 && !mounted[T.sel]);
        zx_button(bx[i], y, bw[i], ch, l, (off ? ZXB_OFF : i == 3 ? ZXB_DEF : 0) | (hot == i ? ZXB_HOT : 0), bg);
    }
}
static void draw_table(void)
{
    if (!np) {
        unsigned bg = C(ZC_FIELD);
        zt_fill(zx_win, T.x, T.y, T.w, T.h, bg);
        zx_text(ZF_UI, 4 * U, T.y + 6 * U, T.w - 8 * U, C(ZC_DIM), (int)bg, "No network places yet. Add one: an NFS export as HOST:/EXPORT.");
        return;
    }
    zx_table_draw(&T);
}
static void draw_foot(void)
{
    unsigned bg = C(ZC_GROUP);
    int y = zx_H - fh;
    zt_fill(zx_win, 0, y, zx_W, fh, bg);
    zt_fill(zx_win, 0, y, zx_W, 1, C(ZC_BORDER));
    char s[160];
    if (T.sel >= 0 && T.sel < np) {
        char d[ZPATH_MAX];
        places_dir(&P[T.sel], d, sizeof d);
        snprintf(s, sizeof s, "%s: in %s%s", P[T.sel].name, d, mounted[T.sel] ? "" : " when connected");
    } else
        snprintf(s, sizeof s, "Places appear in Files' sidebar.");
    zx_text(ZF_SMALL, 3 * U, y + 2 * U, zx_W - 6 * U, C(ZC_TEXT), (int)bg, s);
    zx_text(ZF_SMALL, 3 * U, y + 2 * U + zx_fh(ZF_SMALL), zx_W - 6 * U, C(ZC_DIM), (int)bg,
            "NFS is not encrypted: use it at home, not over the Internet. An SFTP address opens Zenith Transfer.");
}
static void draw(unsigned d)
{
    if (d & D_HEAD) draw_head();
    if (d & D_BAR) zx_bar_draw(&bar);
    if (d & D_TABLE) draw_table();
    if (d & D_FOOT) draw_foot();
}

/* ---- connecting: mount and umount as root ---- */
static void on_line(struct zrun *r, const char *l)
{
    (void)r;
    if (!strcmp(l, "sudo: wrong password")) kr_refused = 1;
    snprintf(job_last, sizeof job_last, "%s", l);
    zx_say_verbose("job: %s", l);
}
static void start(int kind, int i)
{
    if (job.pid && !job.done) return;
    char d[ZPATH_MAX];
    if (places_dir(&P[i], d, sizeof d)) { zx_bar_set(&bar, ZXI_ERR, "%s: the name is too long for a mount", P[i].name); return; }
    static char dir[ZPATH_MAX], addr[96];
    snprintf(dir, sizeof dir, "%s", d);
    snprintf(addr, sizeof addr, "%s", P[i].addr);
    if (kind == 1) {                    /* ~/Network and ~/Network/NAME: the user's own */
        char n[ZPATH_MAX];
        snprintf(n, sizeof n, "%s", d);
        *strrchr(n, '/') = 0;
        sys_mkdir(n);
        sys_mkdir(d);
    }
    char *mnt[] = { "/bin/mount", "-t", "nfs", addr, dir, 0 }, *um[] = { "/bin/umount", dir, 0 };
    job.on_line = on_line;
    job_last[0] = 0;
    kr_tried = kr_used = kr_refused = 0;
    kr_wipe();
    job_kind = kind;
    job_place = i;
    snprintf(job_what, sizeof job_what, "%s %s", kind == 1 ? "Connecting to" : "Disconnecting", P[i].name);
    int r = zrun_start(&job, zrun_root(kind == 1 ? mnt : um));
    zx_bar_set(&bar, ZXI_INFO, "%s...", job_what);
    bar.until = 0;
    if (r < 0) zx_bar_set(&bar, ZXI_ERR, "%s: %s", job_what, zstrerror(r) ? zstrerror(r) : "cannot start");
    zx_say_verbose("job %s: %s %s %s%s", job_what, kind == 1 ? "mount -t nfs" : "umount", kind == 1 ? addr : "", dir,
                   sys_getuid() ? " (through sudo)" : "");
    layout();
    zx_dirty = ZX_ALL;
}
static void job_end(void)
{
    int i = job_place, k = job_kind;
    if (kr_pending[0] && !kr_refused && job.status == 0) {    /* sudo took it and did the work: remembered as asked */
        int r = zkr_put("sudo", kr_user(), kr_host(), kr_pending);
        zx_say_verbose("keyring: sudo's password %s", r < 0 ? zkr_why(r) : "saved");
    }
    kr_wipe();
    read_places();
    zx_say_verbose("job %s ended: status %d", job_what, job.status);
    if (job.status == 0 && i >= 0 && i < np) {
        if (k == 1) zx_bar_set(&bar, ZXI_OK, "Connected: %s is in Files' places", P[i].name);
        else zx_bar_set(&bar, ZXI_OK, "Disconnected %s", P[i].name);
        bar.until = sys_ticks() + 600;
        if (connect_only >= 0) zx_quit = 1;
    } else {
        const char *w = job_last;
        if (!strncmp(w, "mount: ", 7) || !strncmp(w, "umount: ", 8)) w = strchr(w, ' ') + 1;
        zx_bar_set(&bar, ZXI_ERR, "%s: %s", job_what, *w ? w : "failed");
    }
    job_place = -1;
    layout();
    zx_dirty = ZX_ALL;
}
static void add_place(const char *a)
{
    char addr[96], name[PLACE_NAME];
    snprintf(addr, sizeof addr, "%s", a);
    while (*addr && addr[strlen(addr) - 1] == ' ') addr[strlen(addr) - 1] = 0;
    if (!strncmp(addr, "sftp:", 5) || (strchr(addr, '@') && !strchr(addr, ':'))) {
        /* D79 6: an SFTP address opens Zenith Transfer there (an SFTP place in Files is sftpfsd's, D71 12.4) */
        char url[110];
        snprintf(url, sizeof url, "%s%s", strncmp(addr, "sftp:", 5) ? "sftp://" : "", addr);
        char *av[] = { "/bin/zenith-transfer", url, 0 };
        int pid = sys_spawn(av[0], av, 0);
        zx_say_verbose("open %s in zenith-transfer: %d", url, pid);
        if (pid < 0) zx_bar_set(&bar, ZXI_ERR, "Zenith Transfer could not start: %s (the package zenith-transfer)", zstrerror(pid) ? zstrerror(pid) : "?");
        else { zx_bar_set(&bar, ZXI_OK, "Opened %s in Zenith Transfer", addr); bar.until = sys_ticks() + 600; }
        return;
    }
    const char *e = strrchr(addr, '/');           /* the name: the export's last part, made unique */
    snprintf(name, sizeof name, "%s", e && e[1] ? e + 1 : "nfs");
    for (char *c = name; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_' || *c == '-')) *c = '-';
    char base[PLACE_NAME];
    snprintf(base, sizeof base, "%.16s", name);
    for (int k = 2, dup = 1; dup && k < 99;) {
        dup = 0;
        for (int i = 0; i < np; i++) if (!strcmp(P[i].name, name)) dup = 1;
        if (dup) snprintf(name, sizeof name, "%s-%d", base, k++);
    }
    if (np >= PLACES_MAX) { zx_bar_set(&bar, ZXI_ERR, "At most %d places", PLACES_MAX); return; }
    if (!places_valid("nfs", name, addr)) { zx_bar_set(&bar, ZXI_ERR, "Write the address as HOST:/EXPORT (for example nas:/volume1/music)"); return; }
    memset(&P[np], 0, sizeof P[np]);
    snprintf(P[np].kind, sizeof P[np].kind, "nfs");
    snprintf(P[np].name, sizeof P[np].name, "%s", name);
    snprintf(P[np].addr, sizeof P[np].addr, "%s", addr);
    int r = places_save(P, np + 1);
    if (r) { zx_bar_set(&bar, ZXI_ERR, "The places could not be saved: %s", zstrerror(r) ? zstrerror(r) : "?"); return; }
    zx_say_verbose("added %s %s", name, addr);
    read_places();
    T.sel = np - 1;
    zx_bar_set(&bar, ZXI_OK, "Added %s. Connect mounts it.", name);
    bar.until = sys_ticks() + 600;
}
static void remove_place(void)
{
    int i = T.sel;
    if (i < 0 || i >= np) return;
    if (mounted[i]) { zx_bar_set(&bar, ZXI_ERR, "Disconnect %s first", P[i].name); return; }
    char n[PLACE_NAME];
    snprintf(n, sizeof n, "%s", P[i].name);
    memmove(&P[i], &P[i + 1], (u32)(np - i - 1) * sizeof *P);
    int r = places_save(P, np - 1);
    zx_say_verbose("removed %s: %d", n, r);
    read_places();
    char d[ZPATH_MAX];                  /* its empty folder goes too */
    struct place q;
    memset(&q, 0, sizeof q);
    snprintf(q.name, sizeof q.name, "%s", n);
    if (!places_dir(&q, d, sizeof d)) sys_rmdir(d);
    zx_bar_set(&bar, r ? ZXI_ERR : ZXI_OK, r ? "The places could not be saved" : "Removed %s", n);
    bar.until = sys_ticks() + 600;
}
static void bar_answer(int b)
{
    if (b == ZX_BAR_CHECK) {            /* the tick box: changed, the question stays */
        bar.checked = !bar.checked;
        zx_say_verbose("remember %s", bar.checked ? "on" : "off");
        zx_dirty |= D_BAR;
        return;
    }
    if (job.asked && bar.field == &pass) {
        kr_wipe();
        if (b == bar.nbtn - 1) {
            if (bar.checked && pass.e.b[0] && strlen(pass.e.b) <= ZKR_PWMAX) snprintf(kr_pending, sizeof kr_pending, "%s", pass.e.b);
            kr_refused = 0;
            zrun_answer(&job, pass.e.b);
        } else zrun_stop(&job);
        memset(pass.buf, 0, sizeof pass.buf);
        zx_field_set(&pass, "");
        bar.field = 0;
        bar.check = 0;
        bar.kind = ZXI_INFO;
        snprintf(bar.msg, sizeof bar.msg, "%s...", job_what);
        bar.nbtn = 0;
    } else {
        int a = ask;
        ask = 0;
        bar.field = 0;
        bar.kind = 0;
        if (a == 1 && b == 1) add_place(addrf.e.b);
        if (a == 2 && b == 1) remove_place();
    }
    layout();
    zx_dirty = ZX_ALL;
}

/* ---- keys and the mouse ---- */
enum { A_NONE, A_ADD, A_REMOVE, A_OPEN, A_CONNECT, A_RELOAD, A_HELP, A_QUIT, A_CANCEL, A_REMEMBER, A_N };
static const char *const actname[A_N] = { "none", "add", "remove", "open", "connect", "reload", "help", "quit", "cancel",
                                          "remember" };
static const char defaults[] =
    "# zenith-connect's keys (docs/man/zenith-connect.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "[main]\n<C-n> add\n<Del> remove\n<C-o> open\n<Return> connect\n<C-r> reload\n<F1> help\n<Help> help\n"
    "<C-q> quit\n<C-w> quit\n<Esc> cancel\n<C-k> remember\n";
static struct kbind binds[24];
static struct keyset K = { actname, A_N, binds, 0, 24, "" };
static void act(int a)
{
    int busy = job.pid && !job.done, sel = T.sel >= 0 && T.sel < np;
    switch (a) {
    case A_ADD:
        zx_field_set(&addrf, "");
        zx_bar_set(&bar, ZXI_ASK, "NFS export");
        bar.until = 0;
        bar.field = &addrf; addrf.focus = 1;
        bar.btn[0] = "Cancel"; bar.btn[1] = "Add"; bar.nbtn = 2;
        ask = 1;
        break;
    case A_REMOVE:
        if (!sel || busy) break;
        zx_bar_set(&bar, ZXI_ASK, "Forget the place %s?", P[T.sel].name);
        bar.until = 0;
        bar.btn[0] = "Cancel"; bar.btn[1] = "Remove"; bar.nbtn = 2;
        ask = 2;
        break;
    case A_OPEN:
        if (sel && mounted[T.sel]) {
            static char d[ZPATH_MAX];
            places_dir(&P[T.sel], d, sizeof d);
            char *av[] = { "/bin/zenith-files", d, 0 };
            zx_say_verbose("open %s: %d", d, sys_spawn(av[0], av, 0));
        }
        break;
    case A_CONNECT: if (sel && !busy) start(mounted[T.sel] ? 2 : 1, T.sel); break;
    case A_RELOAD: read_places(); break;
    case A_HELP:
        zx_bar_set(&bar, ZXI_INFO, "Ctrl+N adds a place, Return connects or disconnects, Ctrl+O opens it in Files, Del forgets it");
        bar.until = sys_ticks() + 1200;
        break;
    case A_QUIT: zx_quit = 1; break;
    case A_CANCEL:
        if (bar.kind == ZXI_ASK) bar_answer(0);
        else bar.kind = 0;
        break;
    }
    layout();
    zx_dirty = ZX_ALL;
}
static void key(const struct dpyev *e, int code)
{
    (void)e;
    if (bar.field) {
        if (bar.check && zx_action(&K, code) == A_REMEMBER) { bar_answer(ZX_BAR_CHECK); return; }
        if (code == 13) { bar_answer(bar.nbtn - 1); return; }
        if (code == 27) { bar_answer(0); return; }
        zx_field_key(bar.field, code);
        zx_dirty |= D_BAR;
        return;
    }
    if (bar.kind == ZXI_ASK && (code == 13 || code == 27)) { bar_answer(code == 13 ? bar.nbtn - 1 : 0); return; }
    if (zx_table_key(&T, code)) { layout(); zx_dirty = ZX_ALL; return; }
    int a = zx_action(&K, code);
    if (a) act(a);
}
static int hit(int x, int y)
{
    int ch = zt_th.control;
    if (y >= (hh - ch) / 2 && y < (hh + ch) / 2)
        for (int i = 0; i < 4; i++) if (x >= bx[i] && x < bx[i] + bw[i]) return i;
    return -1;
}
static int downh = -1;
static void button(const struct dpyev *e)
{
    if ((e->code & 0x7F) != 1) return;
    int x = e->x, y = e->y, h = hit(x, y), b;
    if (e->code & 0x80) {
        if (bar.down >= 0) { int k = zx_bar_at(&bar, x, y), was = bar.down; bar.down = -1; if (k == was) bar_answer(k); zx_dirty = ZX_ALL; return; }
        int was = downh;
        downh = -1;
        if (h >= 0 && h == was) act((int[]){ A_ADD, A_REMOVE, A_OPEN, A_CONNECT }[h]);
        return;
    }
    if ((b = zx_bar_at(&bar, x, y)) >= 0) { bar.down = b; zx_dirty |= D_BAR; return; }
    if (bar.field && x >= bar.field->x && x < bar.field->x + bar.field->w && y >= bar.field->y && y < bar.field->y + bar.field->h) {
        zx_field_click(bar.field, x);
        zx_dirty |= D_BAR;
        return;
    }
    downh = h;
    if (h >= 0) return;
    int r = zx_table_at(&T, x, y);
    if (r >= 0) {
        T.sel = r;
        layout();
        zx_dirty = ZX_ALL;
        if (e->arg == 2) act(mounted[r] ? A_OPEN : A_CONNECT);
    }
}
static void motion(const struct dpyev *e)
{
    int h = hit(e->x, e->y);
    if (h != hot) { hot = h; zx_dirty |= D_HEAD; }
    int bh = zx_bar_at(&bar, e->x, e->y);
    if (bh != bar.hot) { bar.hot = bh; zx_dirty |= D_BAR; }
    int r = zx_table_at(&T, e->x, e->y);
    if (r != T.hot && np) { int o = T.hot; T.hot = r; zx_table_row(&T, o); zx_table_row(&T, r); }
}
static void menu(int m, int item)
{
    static const u8 map[6] = { A_ADD, A_REMOVE, A_CONNECT, A_OPEN, A_RELOAD, A_QUIT };
    if (m == 0 && item >= 0 && item < 6) act(map[item]);
}
static int lastbar, polls;
static void idle(void)
{
    if (job.pid && !job.done) {
        if (zrun_poll(&job)) zx_dirty |= D_BAR;
        if (job.asked && bar.field != &pass && !kr_tried) {
            kr_tried = 1;                       /* the keyring first, once a job */
            char pw[ZKR_PWMAX + 1];
            int r = zkr_get("sudo", kr_user(), kr_host(), pw, sizeof pw);
            if (r > 0) {
                kr_used = 1;
                kr_refused = 0;
                zrun_answer(&job, pw);
                zx_say_verbose("sudo's password answered from the keyring");
            } else
                zx_say_verbose("keyring: %s", r == -ENOENT ? "no saved password" : zkr_why(r));
            volatile char *v = pw;
            for (u32 k = 0; k < sizeof pw; k++) v[k] = 0;
        }
        if (job.asked && bar.field != &pass) {
            int refused = kr_used && kr_refused;
            zx_bar_set(&bar, ZXI_ASK, refused ? "The saved password was refused: %s needs your password (sudo)" :
                       "%s needs your password (sudo)", job_what);
            bar.check = "Remember the password";
            bar.checked = 0;
            kr_used = 0;
            bar.until = 0;
            bar.field = &pass; pass.secret = 1; pass.focus = 1;
            bar.btn[0] = "Cancel"; bar.btn[1] = "OK"; bar.nbtn = 2;
            zx_say_verbose("sudo asked for a password");
            layout();
            zx_dirty = ZX_ALL;
        }
        if (job.done) job_end();
    } else if (++polls >= 100) {        /* (every 2 s: a mount made elsewhere shows) */
        polls = 0;
        int ch = 0;
        for (int i = 0; i < np; i++) { int m = places_mounted(&P[i]); if (m != mounted[i]) { mounted[i] = m; ch = 1; } }
        if (ch) { layout(); zx_dirty = ZX_ALL; }
    }
    if (zx_bar_tick(&bar) || (bar.kind != 0) != lastbar) { lastbar = bar.kind != 0; layout(); zx_dirty = ZX_ALL; }
}
static struct zx_app app = { ME, "Network places", 0, 0, 0, 0, layout, draw, key, button, motion, menu, 0, idle, 0 };

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    const char *only = 0;
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) zx_verbose++;
        else if (!strcmp(argv[a], "-c") && a + 1 < argc) only = argv[++a];
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (a < argc) zusage(USAGE);
    u32 t0 = sys_hrtime();
    read_places();
    if (only) {
        for (int i = 0; i < np; i++) if (!strcmp(P[i].name, only)) connect_only = i;
        if (connect_only < 0) { dprintf(2, "%s: %s: no such place\n", ME, only); return 1; }
        if (mounted[connect_only]) return 0;
    }
    zx_field_init(&addrf, "", "HOST:/EXPORT");
    zx_field_init(&pass, "", "Password");
    app.w = 150 * 4;
    app.h = 80 * 4;
    app.minw = 90 * 4;
    app.minh = 40 * 4;
    if (zx_open(&app, ax, ay, ww, wh) < 0) return 1;
    zx_keys(&K, defaults, sizeof defaults - 1);
    static const char m[] = "Places\tAdd...\tRemove\tConnect or disconnect\tOpen in Files\tRead again\tQuit\n";
    dpy_menu(zx_win, m, (int)sizeof m - 1);
    if (connect_only >= 0) { T.sel = connect_only; start(1, connect_only); }
    layout();
    zx_step(0, 0, 0);
    zx_say_verbose("shown in %u ms: %d places", (sys_hrtime() - t0) / 709u, np);
    for (;;) {
        int fds[1] = { job.out };
        if (!zx_step(fds, job.pid && !job.done && job.out >= 0 ? 1 : 0, 20)) break;
    }
    if (job.pid && !job.done) zrun_stop(&job);
    zx_end();
    return connect_only >= 0 && !mounted[connect_only] ? 1 : 0;
}
