// SPDX-License-Identifier: GPL-2.0-only
/* ztgallery: every widget of libzt in a theme (DESIGN D70 stages 4-5, docs/d70-zenith.md 21), for tools/zt-test.sh
 * and the screenshots. It is the window manager too (stage 6's session is not built yet): it names the theme's
 * pictures, sends the frames, places, raises and focuses windows, drags them by their titles, and draws a desktop
 * from the theme's wallpaper setting. Not a command of the system: the test copies it onto its image.
 *
 *   ztgallery [-fb WxHxB] [-s] [SCRIPT]
 *   ztgallery -remote    (D72 5) DPY_REMOTE's reads and a root-only op asked as the caller, each answer said
 *
 * -s: a client of Zenith's session (D70 stage 6, tools/zsession-test.sh) instead of the window manager: the script's
 * "session" starts /bin/zenith -v, which then manages the gallery's windows.
 * -fb: a pretend graphics card, as dpytest -fb (B 4, 3, 2 R5G6B5, 2p R5G6B5PC, 1 the 8-bit fallback). SCRIPT:
 * one command a line, run in turn between the event passes
 * ('#' comments); each answers "ztgallery: ..." on its standard output:
 *   theme NAME           the theme from now on (written into the settings, named, every window drawn again)
 *   gallery | check      the gallery's windows, or the check scene (one window, one empty button, no titles)
 *   flat 0|1             the desktop plain (its colour) or the wallpaper
 *   moveto X Y           the pointer to X, Y (CON_INPUT, acceleration off)
 *   left 0|1             the left button down or up there
 *   key CODE [QUAL]      a raw key pressed and let go (QUAL: a qualifier's raw code held around it, 0x60 Shift,
 *                        0x66 the left Amiga key; any other word: Shift)
 *   right 0|1            the right button down or up
 *   sleep TICKS          events for TICKS hundredths of a second
 *   shown N              until N of its windows are shown (a session placed them; at most 60 s)
 *   arm | await          a theme switch is coming | until it has come (DPYS_THEME; at most 120 s)
 *   session              (-s) /bin/zenith -v started; the commands go on when its theme has come (DPYS_THEME)
 *   place TITLE X Y      a window's frame to X, Y; raise TITLE; focus TITLE
 *   info                 every window's place: "ztgallery: win TITLE frame X Y inside X Y W H active A"
 *   where                the check scene's button: "ztgallery: button X Y W H" (on the screen)
 *   wait TICKS           events only
 *   dump PATH            the pretend card's bytes, its rows one after another
 *   serve DIR SECS       (D24 parity, tools/remote-test.sh z) events until DIR/done exists (at most SECS); whenever
 *                        DIR/dump exists it is removed and the card dumped to DIR/card.raw, then DIR/dumped made
 *   bench-move N | bench-raise N | bench-redraw N | bench-theme
 *                        timed in the E-clock (an emulator's figure there), with DPY_STAT's counts
 *   mem [all]            this program's memory and the server's (all: every process's)
 *   stat [WHAT]          DPY_STAT's counts since the last (the server's profile too in a ZT_PROFILE build)
 *   kit                  (D72) the kit's table, segments, inline bar, canvas and a secret field in a window "Kit"
 *   kitinfo TAG          their places and values: "ztgallery: kit table X Y W H value V sort C D widths ... TAG"
 *   kitbar TICKS         the inline bar showing "Saved" for TICKS (0: hidden)
 *   overlay              (D72) a WK_OVERLAY window: in front, focused, frameless; a second one refused
 *   pixcheck             (D78 12.5) DPY_PIXELS' kept picture and its straight path onto the card: a 96 x 64 picture
 *                        drawn whole, changed in some blocks, under a window that goes, under an O_RFILL, with another
 *                        palette, with the pointer over it, doubled: every card pixel of it checked after each
 *                        ("ztgallery: pixcheck N steps, P pixels, W wrong")
 *   pix32check           (D113) DPY_PIXELS' PIXF_ARGB32 (a canvas frame read from the program's memory): a 64 x 48
 *                        picture stretched to 150 x 101, again inside a clip, with rows half see-through, every card
 *                        pixel against the nearest-pixel model; and six bad requests refused
 *                        ("ztgallery: pix32check N steps, P pixels, W wrong, R of 9 refused")
 *                        D137: then the three card formats (PIXF_RGB32 with rubbish in the top byte, PIXF_RGB16 at twice
 *                        its size, PIXF_LUT8 clipped), and three bad requests more: "6 steps", "9 of 9 refused"
 *   pixplanar            (D113) DPY_PIXELS on the chipset's screen (the classic display server, no -fb): an 8-bit
 *                        picture of the screen's pen colours doubled, and a 32-bit one stretched and clipped, each
 *                        pen's colour read back through DPY_REMOTE's RM_PIXELS against the nearest-pixel model
 *                        ("ztgallery: pixplanar N steps, P pixels, W wrong")
 *   pixtime [N]          (D114) the time of N (10) DPY_PIXELS frames on the chipset's screen, a 320 x 256 32-bit
 *                        picture 1:1 and stretched to 400 x 300 ("ztgallery: pixtime WxH N frames, U us a frame")
 *   sessionuid UID       (D72) DPY_SESSION: UID's programs may use the desktop (its remote reads too)
 *   kitclick PART [DX|dbl] a click on a kit widget's part (head0, head1, edge0 dragged DX pixels, rowN, seg0, btn0,
 *                        canvas, field; dbl a double click)
 *   kitrows N            (D135) the kit's table with N rows (its six again and again): something to scroll
 *   wheel N              (D135) the mouse's wheel N steps down (up: negative) where the pointer is, then the kit's
 *                        table: "ztgallery: wheel N: table top T value V"
 *   kitfield             the kit window's (secret) field's text: "ztgallery: kitfield 'TEXT'"
 *   waitfile SECS PATH BYTES  until the file has that many bytes, at most SECS ("ztgallery: waitfile PATH: there")
 *   waitwin SECS [!]TITLE  until a window whose title starts so is shown (!: is gone), at most SECS
 *   waitpixel SECS X Y RRGGBB [TOL]  until the screen's pixel X, Y has that colour (TOL a channel, 8), at most SECS:
 *                        another program's drawing waited for ("ztgallery: waitpixel X Y C: shown" or "not in time")
 *   menus TITLE [M ITEM] a window's menus, said ("-" and "*" for check marks), and a pick (menu 1 item 2 by default)
 *   endall               (D109) every program "session" and "run" started ends (SIGTERM to its process group, SIGKILL
 *                        after 2 s, or up to 15 s while one still closes its windows): the next ztgallery in the same boot starts clean (without it zenith, the
 *                        browser and their display server outlive the gallery)
 *   look [TAG]           (D112) the look in use: "ztgallery: look unit U control C row R pad P gap G margin M bar B status S
 *                        scrollbar W fonts NAME/SIZE x7 sum X colours text C window C accent C accent-text C TAG"
 *   setline LINE...      (D112) a line into the user's settings (its key's lines replaced: "@NAME KEY" for a program's)
 *   etcline LINE...      (D112) a line added to /etc/zenith; reload: the kit's theme and settings read again (zt_reload)
 *   hupsession           (D112) SIGHUP to the session "session" started: its settings read again
 *   lookbg [TAG]         (D112) the background pictures: how each class's is laid, the window's and the group's named
 *                        by the window manager, their sizes, the panel's colour
 *   lookstyle [TAG]      (D112) the frames' styles in use, the scroll bars' width, the gap, the margin, whether the
 *                        button and the field are drawn from the theme's pictures
 *   order                (D122) the shown windows front first, by RM_WINS: "ztgallery: order T1|T2|..."
 *   gadgets TITLE        (D122) a window's frame gadgets (RM_GADGETS), each "ztgallery: gadget TITLE NAME X Y W H"
 *                        on the screen, then "ztgallery: frame TITLE X Y W H"
 *   gadclick TITLE NAME [N]  (D122) N clicks (1) in the middle of that gadget
 *   front TITLE          (D122) any program's window to the front (RM_FRONT, as a click on it)
 *   timerun PROG [ARG..] (audit 2026-12-24) PROG started and timed: "ztgallery: timerun PROG: PID, window after A ms,
 *                        drawn after B ms; pixels P, pushed Q" (A: a window more is shown; B: the last drawing before
 *                        0.8 s without any)
 *   cpu SECS [TAG]       the idle process's share of SECS seconds and each process's ticks in them, this program
 *                        asleep meanwhile: "ztgallery: cpu TAG: busy B% of T ticks; ran: NAME N ..."
 *   imgflood N           N pictures of one pixel asked of the server: "ztgallery: imgflood N: M made", then freed
 *   clip [TAG]           the clipboard: "ztgallery: clip TAG: R type 'T' len L 'TEXT'" (R < 0: none)
 *   clipset WORD...      the clipboard set to the words (CLIP_TEXT)
 *   quit */
#include "libz.h"
#include "zt.h"
#include "../../kernel/hwinfo.h"
#include "../../kernel/cardproto.h"
#include "testfb.h"
typedef unsigned char u8;
typedef unsigned short u16;

static void say(const char *fmt, ...)
{
    char b[240];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    sys_write(1, b, (u32)n);
}

/* the pretend card (dpytest -fb's) */
static struct hwfb *fbrec;
static void fb_sync(void) { if (fbrec == &testfb_rec) testfb_sync(); }   /* (the card's address once it is ours) */
static int fb_make(const char *spec)
{
    char *e;
    u32 w = (u32)strtol(spec, &e, 10), h = *e == 'x' ? (u32)strtol(e + 1, &e, 10) : 0,
        b = *e == 'x' ? (u32)strtol(e + 1, &e, 10) : 0;
    int pc = b == 2 && *e == 'p';       /* D70 stage 7: 2p R5G6B5PC (the Picasso II's order); 1 the 8-bit fallback */
    if (pc)
        e++;
    if (*e || w < 320 || w > 2048 || h < 200 || h > 2048 || b < 1 || b > 4 ||
        testfb_make(w, h, b, b == 1 ? 1 : b == 2 ? (pc ? 4 : 10) : b == 3 ? 2 : 6) < 0) {
        dprintf(2, "ztgallery: -fb %s: WxHxB, B 1-4 or 2p (root's, on a machine whose boot left its hardware table)\n",
                spec);
        return -1;
    }
    fbrec = &testfb_rec;
    return 0;
}

/* ---- the desktop: the theme's wallpaper (a gradient, a tile) or its colour ---- */
static int desk = -1, flat_desk, tile_id, tile_w, tile_h, grad_id;
static void desk_tile(void)
{
    if (tile_id > 0)
        dpy_image_free(tile_id);
    if (grad_id > 0)
        dpy_image_free(grad_id);
    tile_id = grad_id = 0;
    if (zt_th.wallkind == 1) {          /* the gradient as zenith draws it (desk.c): a picture one pixel wide, stretched */
        int H = dpy_h, n = zt_th.nwall >= 2 && zt_th.nwall <= 4 ? zt_th.nwall : 2;
        unsigned *g = malloc((unsigned)H * 4);
        for (int y = 0; g && y < H; y++) {
            int sg = 0;
            while (sg + 1 < n - 1 && y > (sg + 1) * (H - 1) / (n - 1))
                sg++;
            int p0 = sg * (H - 1) / (n - 1), p1 = (sg + 1) * (H - 1) / (n - 1), d = p1 - p0 > 0 ? p1 - p0 : 1;
            unsigned a = zt_th.wall[sg], b = zt_th.wall[sg + 1], c = 0xFF000000u;
            if (p1 == p0) {
                g[y] = a | 0xFF000000u;
                continue;
            }
            for (int k = 0; k < 24; k += 8) {
                int ca = (int)(a >> k & 255), cb = (int)(b >> k & 255);
                c |= (unsigned)((ca * (p1 - y) + cb * (y - p0) + d / 2) / d) << k;
            }
            g[y] = c;
        }
        grad_id = g ? dpy_image_argb(1, H, g) : 0;
        free(g);
        if (grad_id < 0)
            grad_id = 0;
    }
    if (zt_th.wallkind != 2)
        return;
    char path[180];
    snprintf(path, sizeof path, "%s/%s", zt_th.dir, zt_th.walltile);
    tile_id = zt_tile_upload(path, &tile_w, &tile_h);
}
static void desk_draw(int x0, int y0, int x1, int y1)  /* the part x0..x1, y0..y1 */
{
    if (desk < 0)
        return;
    int H = dpy_h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > dpy_w) x1 = dpy_w;
    if (y1 > H) y1 = H;
    if (x0 >= x1 || y0 >= y1)
        return;
    if (flat_desk || !zt_th.wallkind || (zt_th.wallkind == 2 && tile_id <= 0))
        zt_fill(desk, x0, y0, x1 - x0, y1 - y0, zt_th.col[ZC_DESKTOP]);
    else if (zt_th.wallkind == 1 && grad_id) {
        dpy_clip(desk, x0, y0, x1 - x0, y1 - y0);
        dpy_nine(desk, grad_id, 0, 0, 0, 0, 0, 0, dpy_w, H, 255);
        dpy_clip(desk, 0, 0, 0, 0);
    } else if (zt_th.wallkind == 1) {   /* a line a colour, each gun from the top's to the bottom's */
        unsigned a = zt_th.wall[0], b = zt_th.wall[1];
        for (int y = y0; y < y1; y++) {
            unsigned c = 0;
            for (int k = 0; k < 24; k += 8) {
                int ca = (int)(a >> k & 255), cb = (int)(b >> k & 255);
                c |= (unsigned)((ca * (H - 1 - y) + cb * y + (H - 1) / 2) / (H - 1)) << k;
            }
            zt_fill(desk, x0, y, x1 - x0, 1, c);
        }
    } else {
        dpy_clip(desk, x0, y0, x1 - x0, y1 - y0);
        for (int y = y0 / tile_h * tile_h; y < y1; y += tile_h)
            for (int x = x0 / tile_w * tile_w; x < x1; x += tile_w)
                dpy_rimage(desk, tile_id, 0, 0, tile_w, tile_h, x, y, 255);
        dpy_clip(desk, 0, 0, 0, 0);
    }
    dpy_flush();
}
static void desk_all(void) { desk_draw(0, 0, dpy_w, dpy_h); }

/* ---- the window manager ---- */
#define NW 16
static struct { int id; char title[DPY_TITLE]; int x, y; } mw[NW];
static int nmw, wfocus;
static int mw_find(int id)
{
    for (int i = 0; i < nmw; i++)
        if (mw[i].id == id)
            return i;
    return -1;
}
static int mw_title(const char *t)
{
    for (int i = 0; i < nmw; i++)
        if (!strcmp(mw[i].title, t))
            return i;
    return -1;
}
/* D122: another program's window too, by DPY_REMOTE (the test runs as root) */
static int rwins(struct dpyrwin *rw, int cap)
{
    int port = sys_port_find(DPY_PORTNAME);
    struct umsg m;
    memset(&m, 0, sizeof m);
    m.type = DPY_REMOTE;
    m.a[0] = RM_WINS; m.a[1] = (u32)rw; m.a[2] = (u32)cap;
    return port >= 0 ? sys_call(port, &m) : -1;
}
static int rcall3(u32 op, u32 a1, u32 a2, u32 a3)
{
    int port = sys_port_find(DPY_PORTNAME);
    struct umsg m;
    memset(&m, 0, sizeof m);
    m.type = DPY_REMOTE;
    m.a[0] = op; m.a[1] = a1; m.a[2] = a2; m.a[3] = a3;
    return port >= 0 ? sys_call(port, &m) : -1;
}
static struct dpyrwin rwbuf[32];
static const struct dpyrwin *rwin(const char *title)   /* a shown window whose title starts with title (or whose
                                                         * program is so named) */
{
    int k = rwins(rwbuf, 32);
    for (int i = 0; i < k && i < 32; i++)
        if ((rwbuf[i].state & WST_SHOWN) && (!strncmp(rwbuf[i].title, title, strlen(title)) ||
                                             !strcmp(rwbuf[i].name, title)))     /* (its title, or its program's name) */
            return &rwbuf[i];
    return 0;
}
static int gadget_find(const char *title, const char *name, int *x, int *y, int *w, int *h, int say_all)
{
    const struct dpyrwin *r = rwin(title);
    static char b[1024];
    if (!r)
        return 0;
    int n = rcall3(RM_GADGETS, r->id, (u32)b, sizeof b - 1), found = 0;
    b[n > 0 ? n : 0] = 0;
    for (char *l = b, *e; *l; l = e) {  /* "KIND\tX\tY\tW\tH\t-\tID\tNAME\t" */
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        char *f[8];
        int c = 0;
        for (char *q = l; c < 8;) {
            f[c++] = q;
            q = strchr(q, '\t');
            if (!q) break;
            *q++ = 0;
        }
        if (c < 8)
            continue;
        int gx = r->fx + atoi(f[1]), gy = r->fy + atoi(f[2]), gw = atoi(f[3]), gh = atoi(f[4]);
        if (say_all)
            say("ztgallery: gadget %s %s %d %d %d %d\n", title, f[7], gx, gy, gw, gh);
        if (name && !strcmp(f[7], name)) {
            *x = gx; *y = gy; *w = gw; *h = gh;
            found = 1;
        }
    }
    if (say_all)
        say("ztgallery: frame %s %d %d %d %d\n", title, r->fx, r->fy, r->fw, r->fh);
    return found;
}
static void command(char *line);
static void focus(int id)
{
    dpy_call(DPY_WM_STACK, (unsigned)id, 0, 0, 0);
    dpy_call(DPY_WM_FOCUS, (unsigned)id, 0, 0, 0);
    wfocus = id;
}
static int place_x = 24, place_y = 24, smode, themed;
static unsigned arm_t;
/* a window of this program's own: the server shows it without asking the manager (EV_WM_NEW is for other
 * programs' windows), so it is placed, listed and focused here */
static struct zt_win *manage(struct zt_win *z)
{
    if (!z || nmw >= NW)
        return z;
    mw[nmw].id = z->id;
    snprintf(mw[nmw].title, DPY_TITLE, "%s", z->title);
    if (smode) {                        /* (the session places it) */
        nmw++;
        return z;
    }
    mw[nmw].x = place_x;
    mw[nmw].y = place_y;
    dpy_call(DPY_WM_PLACE, (unsigned)z->id, (unsigned)(place_x << 16 | place_y), (unsigned)(z->w << 16 | z->h), 0);
    place_x += 32;
    place_y += 24;
    nmw++;
    focus(z->id);
    return z;
}
static int wm_event(struct dpyev *e)
{
    switch (e->type) {
    case EV_WM_NEW: {
        if ((e->arg & 0xFF) == WK_DESKTOP) {
            dpy_call(DPY_WM_SHOW, e->win, 0, 0, 0);
            return 1;
        }
        struct dpyinfo in;
        if (nmw < NW && dpy_info(e->win, &in) == 0) {
            mw[nmw].id = e->win;
            memcpy(mw[nmw].title, in.title, DPY_TITLE);
            mw[nmw].x = place_x;
            mw[nmw].y = place_y;
            dpy_call(DPY_WM_PLACE, e->win, (unsigned)(place_x << 16 | place_y), (unsigned)(in.w << 16 | in.h), 0);
            place_x += 32;
            place_y += 24;
            nmw++;
        }
        dpy_call(DPY_WM_SHOW, e->win, 0, 0, 0);
        focus(e->win);
        return 1;
    }
    case EV_WM_CLICK:
        if (e->win != (unsigned)desk && e->win != (unsigned)wfocus)
            focus(e->win);
        return 1;
    case EV_WM_FRAME:
        if (e->win != (unsigned)wfocus)
            focus(e->win);
        if (e->code == FP_TITLE && (e->qual & 1) == 0)
            dpy_call(DPY_WM_DRAG, e->win, DRAG_MOVE, 0, 0);
        else if (e->code == FP_SIZE)
            dpy_call(DPY_WM_DRAG, e->win, DRAG_RESIZE, 0, 0);
        else if (e->code == FP_CLOSE)
            dpy_call(DPY_WM_CLOSE, e->win, 0, 0, 0);
        else if (e->code == FP_MIN)
            dpy_call(DPY_WM_STACK, e->win, 1, 0, 0);
        return 1;
    case EV_WM_GONE: {
        int i = mw_find(e->win);
        if (i >= 0)
            mw[i] = mw[--nmw];
        return 1;
    }
    case EV_WM_DRAGEND: case EV_WM_TITLE: case EV_WM_KEY: case EV_WM_SIZE: case EV_WM_MENU:
        if (e->type == EV_WM_SIZE)
            dpy_call(DPY_WM_PLACE, e->win, (unsigned)(e->x << 16 | (u16)e->y), (unsigned)(e->w << 16 | e->h), 0);
        return 1;
    case EV_EXPOSE: case EV_SCREEN:
        if (e->type == EV_SCREEN)
            return 0;                   /* (the kit reads the theme again; the desktop after it: theme_hook) */
        if (e->win == (unsigned)desk) {
            desk_draw(e->x, e->y, e->x + e->w, e->y + e->h);
            return 1;
        }
        return 0;
    }
    return 0;
}
static struct zt_w *rd[3];
static const char *const tnames[3] = { "daylight", "heritage", "undercity" };
static void theme_hook(void)
{
    themed = 1;
    desk_tile();                        /* (drawn at the exposes that follow DPYS_THEME) */
    for (int i = 0; i < 3; i++)         /* the Settings window's choice follows the theme in use */
        if (rd[i] && !strcmp(zt_th.name, tnames[i]))
            zt_set(rd[i], 1);
}

/* ---- the gallery's windows ---- */
static const char *const files[] = {
    "Documents", "Music", "Pictures", "Projects", "Downloads", "Amiga", "readme.txt", "zenith.png",
    "sunset.jpg", "cracktro.mod", "notes.md", "startup.sh", "kernel.zx", "backup.tar", "fonts", "themes",
    "letter.txt", "budget.csv", "demo.lha", "map.iff", "track01.wav", "invoice.pdf", "todo.txt", "logo.svg",
    "archive.zip", "config", "boot.log", "game.adf", "photo.png", "song.mod",
};
static const char *file_item(struct zt_w *w, int i) { (void)w; return i < 30 ? files[i] : 0; }
static char name_buf[64] = "Ada Lovelace", search_buf[64] = "";
static struct zt_w *prog, *vol;
static void vol_moved(struct zt_w *w) { zt_set(prog, w->value); }
static int pending_theme = -1;
static void theme_pick(struct zt_w *w)
{
    for (int i = 0; i < 3; i++)
        if (w == rd[i])
            pending_theme = i;
}
static void quit_all(struct zt_win *w) { (void)w; zt_quit(); }

/* (D109) the programs "session" and "run" started, each the leader of its own process group (sudo's child is in it) */
static int kids[16], nkids;
static void kid_add(int pid)
{
    if (pid <= 0) return;
    sys_setpgid(pid, pid);
    if (nkids < 16) kids[nkids++] = pid;
}
/* the programs that have ended are waited for before every command: a child nobody waits for stays a zombie, and a
 * zombie keeps all of its memory until then (kernel/proc.c frees a process's memory when it is reaped). Without this
 * player-test's session held six ended zenith-players' 290-360 KB each and the last one found no 64 KB for its buffer
 * on the 8 MB machine (2026-12-20) */
static void kids_reap(void)
{
    for (int i = 0; i < nkids; )
        if (sys_waitnb(kids[i]) != -2)  /* (ended and now freed, or not ours any more) */
            kids[i] = kids[--nkids];
        else
            i++;
    while (sys_waitnb(-1) >= 0)         /* (a child past the list's 16) */
        ;
}
static void kids_end(void)
{
    int pg[16], n = nkids, left = 0;
    for (int i = 0; i < n; i++)
        sys_killsig(-(pg[i] = kids[i]), SIGTERM);
    /* two seconds for what the programs started themselves; up to 15 while one of them is still ending: zenith asks
     * its windows to close first (leave.c), and on a loaded PC's emulator that took more than two */
    for (u32 t0 = sys_ticks(); sys_ticks() - t0 < 200 || (nkids && sys_ticks() - t0 < 1500); ) {
        zt_step(5);
        kids_reap();
    }
    for (int i = 0; i < n; i++)
        if (sys_killsig(-pg[i], SIGKILL) == 0)
            left++;
    say("ztgallery: endall %d programs, %d needed SIGKILL\n", n, left);
    nkids = 0;
}
static void pressed(struct zt_w *w) { say("ztgallery: pressed %s\n", w->text); }
static void menu_pick(struct zt_win *w, int menu, int item)
{
    say("ztgallery: menu %s %d %d\n", w->title, menu, item);
}
static void gallery(void)
{
    /* Controls: buttons, check boxes, radio buttons, a text field, a slider, a progress bar */
    struct zt_w *root = zt_vbox(), *row = zt_hbox();
    zt_add(row, zt_button("Cancel", 0));
    zt_add(row, zt_button("Disabled", 0))->flags |= ZWF_OFF;
    zt_add(row, zt_space());
    zt_add(row, zt_button("Save", pressed))->flags |= ZWF_DEFAULT;
    row->flags |= ZWF_FILL;
    struct zt_w *g = zt_add(root, zt_group());
    zt_add(g, zt_label("Name"));
    zt_add(g, zt_field(name_buf, sizeof name_buf, 0));
    zt_add(g, zt_check("Show hidden files", 1, 0));
    zt_add(g, zt_check("Smooth scrolling", 0, 0));
    struct zt_w *r = zt_add(g, zt_hbox());
    zt_add(r, zt_radio("Small", 1, 0, 0));
    zt_add(r, zt_radio("Medium", 1, 1, 0));
    zt_add(r, zt_radio("Large", 1, 0, 0));
    struct zt_w *v = zt_add(g, zt_hbox());
    v->flags |= ZWF_FILL;
    zt_add(v, zt_label("Volume"));
    vol = zt_add(v, zt_slider(0, 100, 65, vol_moved));
    vol->flags |= ZWF_GROW;
    prog = zt_add(g, zt_progress(65, 100));
    zt_add(root, row);
    struct zt_win *w = manage(smode ? zt_window_at("Controls", root, 36, 236, 0, 0) : zt_window("Controls", root, 0, 0));
    if (w) {
        w->close = quit_all;
        w->menu = menu_pick;
        zt_menu(w, "Project\tOpen\tSave\tQuit\nEdit\tCut\tCopy\tPaste");
    }
    /* Files: a list with its scroll bar, a search field */
    root = zt_vbox();
    zt_add(root, zt_field(search_buf, sizeof search_buf, 0));
    struct zt_w *l = zt_add(root, zt_list(30, file_item, 0));
    l->value = 3;
    l->sh = (short)(8 * zt_th.row + 2);
    struct zt_w *st = zt_add(root, zt_label("30 items, 4.2 MB free"));
    st->flags |= ZWF_DIM | ZWF_SMALL;
    manage(smode ? zt_window_at("Files", root, 24, 48, 260, 0) : zt_window("Files", root, 260, 0));
    /* Settings: tabs; the Look page switches the theme live */
    root = zt_vbox();
    struct zt_w *tabs = zt_add(root, zt_tabs(0)), *p1 = zt_vbox(), *p2 = zt_vbox(), *p3 = zt_vbox();
    zt_add(p1, zt_head("Theme"));
    struct zt_w *tr = zt_add(p1, zt_hbox());
    char cur[24];
    zt_settings(cur);
    static const char *const tt[3] = { "Daylight", "Heritage", "Undercity" };
    for (int i = 0; i < 3; i++)
        rd[i] = zt_add(tr, zt_radio(tt[i], 2, !strcmp(cur, tnames[i]), theme_pick));
    zt_add(p1, zt_sep());
    zt_add(p1, zt_check("Soft shadows", 1, 0));
    zt_add(p1, zt_check("Smooth text", 1, 0));
    zt_add(p2, zt_label("Body text, 14 lines"));
    zt_add(p2, zt_label("Small text for captions"))->flags |= ZWF_SMALL | ZWF_DIM;
    zt_add(p3, zt_head("Zenith"));
    zt_add(p3, zt_label("A desktop for graphics cards"));
    zt_tab(tabs, "Look", p1);
    zt_tab(tabs, "Text", p2);
    zt_tab(tabs, "About", p3);
    manage(smode ? zt_window_at("Settings", root, 452, 316, 300, 0) : zt_window("Settings", root, 300, 0));
}
/* Places: every icon of the theme in a grid (D70 stage 8) */
static const char *const icon_label[ZI_N] = {
    "Home", "Folder", "Open folder", "Work", "Floppy", "CD", "RAM disk", "Network", "Trash",
    "File", "Notes.txt", "Photo.png", "Sample.wav", "Song.mod", "Backup.lha", "Program", "Startup.sh", "Font",
    "Package", "Config", "Letter.doc",
    "Terminal", "Files", "Settings", "Screen", "Mouse", "Editor", "Viewer", "Player", "Search", "Zenith", "About",
    "Calculator", "Monitor", "Screenshots", "Software", "Help", "Markdown", "Archives", "PDF", "Calendar",  /* D73 */
    "Mail",                                                                                            /* D77 */
};
static const char *icon_item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < ZI_N ? icon_label[i] : 0; }
static const char *icon_name(struct zt_w *w, int i) { (void)w; return i >= 0 && i < ZI_N ? zt_iconname[i] : 0; }
static void icons_win(void)
{
    struct zt_w *root = zt_vbox();
    struct zt_w *g = zt_add(root, zt_grid(ZI_N, icon_item, icon_name, 0));
    g->value = 1;
    g->sw = (short)(4 * zt_px(22) + 2);
    g->sh = (short)(3 * (zt_th.unit * 5 + zt_iconpx(32) + zt_font[ZF_SMALL].height) + 2);
    struct zt_w *st = zt_add(root, zt_label("32 icons, drawn for this theme"));
    st->flags |= ZWF_DIM | ZWF_SMALL;
    manage(smode ? zt_window_at("Places", root, 404, 52, 0, 0) : zt_window("Places", root, 0, 0));
}
/* D72 (docs/d72-zenith-kit.md 4): the kit's table, segments, inline bar, canvas and a secret field, the command
 * "kit" (only tools/zt-test.sh's part kit: the gallery's own windows stay as they are) */
static const struct zt_col kcols[3] = { { "Name", 0, 0 }, { "Size", 16, ZTC_RIGHT }, { "Kind", 20, ZTC_NOSORT } };
static const char *const kname[6] = { "Notes.txt", "Photo.png", "Song.mod", "Backup.lha", "Startup.sh", "Zenix.pdf" };
static const char *const ksize[6] = { "2 KB", "48 KB", "312 KB", "1.2 MB", "1 KB", "88 KB" };
static const char *const kkind[6] = { "text", "picture", "module", "archive", "script", "document" };
static int korder[6] = { 0, 1, 2, 3, 4, 5 }, ksort[6] = { 2, 48, 312, 1200, 1, 88 };
static struct zt_w *ktab, *kbar, *kseg;
static const char *kcell(struct zt_w *w, int r, int c)
{
    (void)w;
    int i = korder[r % 6];              /* (kitrows: the six again and again) */
    return c == 0 ? kname[i] : c == 1 ? ksize[i] : kkind[i];
}
static void ksort_fn(struct zt_w *w, int col, int desc)
{
    (void)w;
    for (int a = 0; a < 6; a++)
        for (int b = a + 1; b < 6; b++) {
            int x = korder[a], y = korder[b];
            int cmp = col == 1 ? ksort[x] - ksort[y] : strcmp(kname[x], kname[y]);
            if (desc ? cmp < 0 : cmp > 0) { korder[a] = y; korder[b] = x; }
        }
    say("ztgallery: sorted by %d%s: %s first\n", col, desc ? " reversed" : "", kname[korder[0]]);
}
static void kpaint(struct zt_w *w, int x, int y, int ww, int hh)
{
    (void)x; (void)y; (void)ww; (void)hh;
    int id = w->win->id;
    for (int i = 0; i < 8; i++)          /* eight bars from the accent to the text colour */
        zt_fill(id, w->x + i * w->w / 8, w->y + w->h - (i + 1) * w->h / 9, w->w / 8 - 2, (i + 1) * w->h / 9,
                (zt_th.col[ZC_ACCENT] & 0xFEFEFE) / 2 + (i * 0x101010));
}
static int kinput(struct zt_w *w, const struct dpyev *e)
{
    (void)w;
    if (e->type == EV_BUTTON && !(e->code & 0x80))
        say("ztgallery: canvas pressed at %d %d\n", e->x - w->x, e->y - w->y);
    return e->type == EV_BUTTON;
}
static const char *const kbtn[2] = { "Undo", "Open" };
static void kbar_fn(struct zt_w *w) { say("ztgallery: bar button %d\n", w->value); }
static void kseg_fn(struct zt_w *w) { say("ztgallery: segment %d\n", w->value); }
static void ktable_fn(struct zt_w *w) { say("ztgallery: table row %d (%s)\n", w->value, kname[korder[w->value % 6]]); }
static char kpw[32] = "secret";
/* D108 step 7: a row of seven buttons in a window too narrow for them: the kit puts the last ones in a More menu */
static struct zt_w *mrow;
static void more_fn(struct zt_w *w) { say("ztgallery: more button %s\n", w->text); }
static void more_win(void)
{
    static const char *const lab[7] = { "Back", "Folders", "Write", "Reply", "Forward", "Delete", "Check" };
    struct zt_w *root = zt_vbox();
    mrow = zt_add(root, zt_hbox());
    for (int i = 0; i < 7; i++)
        zt_add(mrow, zt_button(lab[i], more_fn));
    zt_add(root, zt_label("A row wider than its window"));
    struct zt_win *z = zt_window_at("Buttons", root, 40, 300, 1, 1);
    if (z)                              /* (narrower than the row wants: the window's inside 300 wide) */
        dpy_resize(z->id, 300, z->h);
}
static void more_say(void)
{
    char sh[160] = "", ov[160] = "";
    struct zt_w *more = 0;
    for (struct zt_w *k = mrow->child; k; k = k->next) {
        if (k->xflags & ZWX_KIT) { more = k; continue; }
        char *d = k->xflags & ZWX_OVER ? ov : sh;
        snprintf(d + strlen(d), 160 - strlen(d), " %s", k->text);
    }
    say("ztgallery: more row %d wide, shown%s, more %s, over%s\n", mrow->w, sh,
        more && !(more->xflags & ZWX_OVER) ? "yes" : "no", ov);
}
static void kit_win(void)
{
    static const char *const views[3] = { "Day", "Week", "Month" };
    struct zt_w *root = zt_vbox();
    kseg = zt_add(root, zt_segment(views, 3, 1, kseg_fn));
    kbar = zt_add(root, zt_infobar());
    ktab = zt_add(root, zt_table(kcols, 3, 6, kcell, ktable_fn));
    ktab->sh = (short)(zt_th.row * 5 + 2);
    ktab->sort = ksort_fn;
    struct zt_w *row = zt_add(root, zt_hbox());
    zt_add(row, zt_canvas(zt_px(24), zt_px(10), kpaint, kinput));
    struct zt_w *f = zt_add(row, zt_field(kpw, sizeof kpw, 0));
    zt_secret(f, 1);
    zt_add(root, zt_label("Italic for the dim notes"))->flags |= ZWF_DIM;
    manage(smode ? zt_window_at("Kit", root, 40, 40, 360, 0) : zt_window("Kit", root, 360, 0));
    zt_info(kbar, ZTI_WARN, "3 files moved to the trash", kbtn, 2, kbar_fn);
}
static struct zt_w *cbtn[2];
static void check_scene(void)           /* two windows without titles, each an empty button; the second in front */
{
    for (int i = 0; i < 2; i++) {
        struct zt_w *root = zt_vbox();
        cbtn[i] = zt_add(root, zt_button("", 0));
        cbtn[i]->sw = (short)(30 * zt_th.unit);
        manage(zt_window("", root, 240, 96));
    }
}

/* ---- the script ---- */
static void mouse_raw(int dx, int dy, int b)
{
    u8 r[3] = { (u8)dx, (u8)dy, (u8)b };
    sys_coninput(0, CONI_MOUSE, r, 3);
}
static int btn;
static void moveto(int x, int y)
{
    struct dpymouse m;
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    dpy_call(DPY_MOUSE, (unsigned)&m, DPYMO_GET, 0, 0);
    m.speed = 100;
    m.mult = 100;
    m.thresh = 127;
    dpy_call(DPY_MOUSE, (unsigned)&m, DPYMO_SET, 0, 0);
    for (int k = 0; k < 64; k++) {
        memset(&m, 0, sizeof m);
        m.size = sizeof m;
        dpy_call(DPY_MOUSE, (unsigned)&m, DPYMO_GET, 0, 0);
        int dx = x - m.x, dy = y - m.y;
        if (!dx && !dy)
            break;
        mouse_raw(dx > 100 ? 100 : dx < -100 ? -100 : dx, dy > 100 ? 100 : dy < -100 ? -100 : dy, btn);
        zt_step(3);
    }
}
/* every window (the focused one last: the front), the check scene's buttons, the pointer, the theme */
static void winfo(void)
{
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < nmw; i++) {
            struct dpyinfo in;
            if (dpy_info(mw[i].id, &in) == 0 && (smode ? (in.state & WST_FOCUS) != 0 : mw[i].id == wfocus) == k &&
                (in.state & WST_SHOWN))
                say("ztgallery: win \"%s\" frame %d %d inside %d %d %d %d active %d\n", in.title, in.x, in.y, in.ix,
                    in.iy, in.w, in.h, k);
        }
    for (int i = 0; i < 2; i++) {
        struct zt_w *b = cbtn[i];
        struct dpyinfo in;
        if (b && b->win && dpy_info(b->win->id, &in) == 0)
            say("ztgallery: btn %d %d %d %d hot %d down %d focus %d\n", in.ix + b->x, in.iy + b->y, b->w, b->h, b->hot,
                b->down, b->win->focus == b && b->win->active);
    }
    struct dpymouse m;
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    dpy_call(DPY_MOUSE, (unsigned)&m, DPYMO_GET, 0, 0);
    say("ztgallery: pointer %d %d theme %s\n", m.x, m.y, zt_th.name);
}
/* D70 stage 7 (tools/card-test.sh zenith): no pretend card: the emulated Picasso II's desktop picture, read from its
 * memory board (Village Tronic 2167/11) at half the card's memory (card/cirrus.c's layout), its size and bits from
 * DPY_CARD; a test's way only (it knows the driver's layout), without full memory protection */
static struct hwfb realfb;
static struct hwfb *card_pic(void)
{
    const struct hwinfo *hw = (const struct hwinfo *)HWINFO_ADDR;
    struct ucard u;
    struct dpycard dc;
    memset(&u, 0, sizeof u);
    u.size = sizeof u;
    memset(&dc, 0, sizeof dc);
    dc.size = sizeof dc;
    if (hw->magic != HWINFO_MAGIC || sys3(89, CON_CARD, (u32)&u, CARD_INFO) < 0 ||
        dpy_call(DPY_CARD, (unsigned)&dc, DPYC_GET, 0, 0) < 0 || (dc.bits != 8 && dc.bits != 16))
        return 0;
    for (u32 i = 0; i < hw->nboards && i < HW_MAXBOARDS; i++)
        if (hw->board[i].manufacturer == 2167 && hw->board[i].product == 11 && hw->board[i].addr) {
            realfb.base = hw->board[i].addr + u.vram / 2;
            realfb.width = dc.w;
            realfb.height = dc.h;
            realfb.bpp = (u8)(dc.bits / 8);
            realfb.bpr = (u32)dc.w * realfb.bpp;
            return &realfb;
        }
    return 0;
}
static void settle(void);
/* D78 12.5: the server done with all asked so far (its pass's show after the last request too: a second round) */
static void drawn(void)
{
    struct { u32 v[17]; } st;
    dpy_flush();
    dpy_call(DPY_STAT, (unsigned)&st, 0, 0, 0);
    dpy_call(DPY_STAT, (unsigned)&st, 0, 0, 0);
}
static u32 pc_seed = 78;
static u32 pc_rnd(void) { pc_seed = pc_seed * 1103515245u + 12345u; return pc_seed >> 8; }
static void pixcheck(void)
{
    enum { PW = 96, PH = 64 };
    static u8 src[PW * PH];
    static unsigned pal[256], pal2[256];
    fb_sync();
    if (!fbrec || !fbrec->base || fbrec->bpp != 4) {
        say("ztgallery: pixcheck: no 32-bit pretend card\n");
        return;
    }
    int id = dpy_window(WK_NORMAL, "pixcheck", 240, 120, 260, 180, 0);
    if (id <= 0) {
        say("ztgallery: pixcheck: no window (%d)\n", id);
        return;
    }
    dpy_fill(id, 0, 0, 260, 180, 0);
    for (int i = 0; i < 256; i++) {
        pal[i] = pc_rnd() & 0xFFFFFF;
        pal2[i] = pc_rnd() & 0xFFFFFF;
    }
    for (int i = 0; i < PW * PH; i++)
        src[i] = (u8)pc_rnd();
    settle();
    u32 steps = 0, px = 0, bad = 0;
    for (int step = 0; step < 9; step++) {
        const unsigned *p = step >= 5 ? pal2 : pal;
        int sc = step >= 7 ? 2 : 1, x0 = 10, y0 = 10, cover = 0;
        if (step == 1 || step == 3 || step == 6 || step == 8)  /* some 4 x 4 blocks and lone bytes changed */
            for (int k = 0; k < 12; k++) {
                int bx = (int)(pc_rnd() % (PW / 4)) * 4, by = (int)(pc_rnd() % (PH / 4)) * 4;
                for (int y = 0; y < 4; y++)
                    for (int x = 0; x < 4; x++)
                        src[(by + y) * PW + bx + x] = (u8)pc_rnd();
                src[pc_rnd() % (PW * PH)] ^= 0x55;
            }
        struct dpyinfo in;
        dpy_info(id, &in);
        if (step == 2) {                /* a window over half of it while it changes; then gone */
            cover = dpy_window(WK_OVERLAY, "cover", in.ix + x0 + 30, in.iy + y0 + 20, 120, 80, 0);
            dpy_fill(cover, 0, 0, 120, 80, 3);
            drawn();
            src[5 * PW + 40] ^= 0xFF;
            src[40 * PW + 60] ^= 0xFF;
        }
        if (step == 4) {                /* drawn over by the program itself: the next picture puts it right */
            dpy_rfill(id, x0 + 20, y0 + 8, 30, 30, 0xFF00FF00u);
            dpy_flush();
        }
        if (step == 5)
            moveto(in.ix + x0 + 40, in.iy + y0 + 30);     /* (the pointer over it: no straight path there) */
        dpy_pixels(id, src, PW, PW, PH, p, x0, y0, sc);
        drawn();
        if (cover > 0) {
            dpy_destroy(cover);
            settle();
            dpy_pixels(id, src, PW, PW, PH, p, x0, y0, sc);     /* (as a player answers the expose) */
            drawn();
        }
        if (step == 5) {
            moveto(dpy_w - 40, dpy_h - 40);
            settle();
            drawn();
        }
        dpy_info(id, &in);
        for (int y = 0; y < PH * sc; y++)
            for (int x = 0; x < PW * sc; x++) {
                int X = in.ix + x0 + x, Y = in.iy + y0 + y;
                if (X < 0 || Y < 0 || X >= (int)fbrec->width || Y >= (int)fbrec->height)
                    continue;
                u32 v = *(const u32 *)(const void *)((const u8 *)fbrec->base + (u32)Y * fbrec->bpr + (u32)X * 4);
                px++;
                if ((v & 0xFFFFFF) != (p[src[(y / sc) * PW + x / sc]] & 0xFFFFFF) && !bad++)
                    say("ztgallery: pixcheck step %d: the first wrong pixel at %d,%d: %06x for %06x\n", step, x, y,
                        v & 0xFFFFFF, p[src[(y / sc) * PW + x / sc]] & 0xFFFFFF);
            }
        steps++;
    }
    dpy_destroy(id);
    settle();
    say("ztgallery: pixcheck %u steps, %u pixels, %u wrong\n", steps, px, bad);
}
/* D113: a 40-byte DPY_PIXELS request of PIXF_ARGB32 (D137: or a card format; PIXF_LUT8 through px_pal) */
static const u32 *px_pal;
static int px32(int id, const u32 *src, int bpr, int w, int h, int x, int y, int dw, int dh, int cx, int cy, int cw,
                int ch, int size, int format)
{
    struct dpypixels q;
    memset(&q, 0, sizeof q);
    q.size = (unsigned short)size;
    q.format = (unsigned char)format;
    q.scale = 1;
    q.data = (u32)src;
    q.pal = format == PIXF_LUT8 ? (u32)px_pal : 0;
    q.bpr = (unsigned short)bpr;
    q.w = (unsigned short)w, q.h = (unsigned short)h;
    q.dx = (short)x, q.dy = (short)y;
    q.dw = (unsigned short)dw, q.dh = (unsigned short)dh;
    q.cx = (short)cx, q.cy = (short)cy, q.cw = (unsigned short)cw, q.ch = (unsigned short)ch;
    dpy_flush();
    return dpy_call(DPY_PIXELS, (unsigned)id, (unsigned)&q, 0, 0);
}
static u32 g_over(u32 s, u32 d)         /* deep.c's over(): premultiplied s over d, rounded as dp_mul */
{
    u32 a = s >> 24, r = 0;
    if (a == 255)
        return s & 0xFFFFFF;
    for (int k = 0; k < 24; k += 8) {
        u32 t = ((d >> k) & 255) * (255 - a) + 128;
        r |= (((s >> k) & 255) + ((t + (t >> 8)) >> 8)) << k;
    }
    return r & 0xFFFFFF;
}
static void pix32check(void)
{
    enum { PW = 64, PH = 48, DW = 150, DH = 101, X0 = 10, Y0 = 10 };
    fb_sync();
    if (!fbrec || !fbrec->base || fbrec->bpp != 4) {
        say("ztgallery: pix32check: no 32-bit pretend card\n");
        return;
    }
    u32 *src = malloc(PW * PH * 8 + 1024), *before = malloc(DW * DH * 4);     /* (the heap's: the gallery's own image
                                                                         * stays small for the programs it runs) */
    if (!src || !before) {
        free(src);
        free(before);
        say("ztgallery: pix32check: no memory\n");
        return;
    }
    struct dpycaps cp;
    int id = dpy_caps(&cp) < 0 || !(cp.flags & DPYCAP_PIXELS32) || !(cp.flags & DPYCAP_PIXFMT) ? -1 :
             dpy_window(WK_NORMAL, "pix32check", 240, 120, 260, 180, 0);
    if (id <= 0) {
        say("ztgallery: pix32check: no DPYCAP_PIXELS32 or no window (%d)\n", id);
        free(src);
        free(before);
        return;
    }
    dpy_fill(id, 0, 0, 260, 180, 0);
    settle();
    u32 steps = 0, px = 0, bad = 0, refused = 0;
    u32 *pic = src + PW * PH, *pal = pic + PW * PH;     /* (D137: the picture as sent, the palette; src: its colours) */
    for (int i = 0; i < 256; i++)
        pal[i] = pc_rnd();
    px_pal = pal;
    for (int step = 0; step < 6; step++) {
        for (int i = 0; i < PW * PH; i++)
            src[i] = 0xFF000000u | (pc_rnd() & 0xFFFFFF);
        for (int i = 0; i < PW * PH && step > 2; i++) {
            u32 v = pc_rnd();
            if (step == 3)
                pic[i] = v, src[i] = 0xFF000000u | v;
            else if (step == 4) {
                u32 r = v >> 11 & 31, g = v >> 5 & 63, b = v & 31;
                ((unsigned short *)(void *)pic)[i] = (unsigned short)v;
                src[i] = 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
            } else
                ((u8 *)pic)[i] = (u8)v, src[i] = 0xFF000000u | pal[v & 255];
        }
        int dw = step == 4 ? PW * 2 : DW, dh = step == 4 ? PH * 2 : DH;
        if (step == 2)                  /* every third row half see-through (premultiplied: each gun at most 0x80) */
            for (int y = 0; y < PH; y += 3)
                for (int x = 0; x < PW; x++)
                    src[y * PW + x] = 0x80000000u | (pc_rnd() & 0x7F7F7F);
        struct dpyinfo in;
        dpy_info(id, &in);
        for (int y = 0; y < DH; y++)        /* (what is under it: the model's background) */
            for (int x = 0; x < DW; x++) {
                int X = in.ix + X0 + x, Y = in.iy + Y0 + y;
                before[y * DW + x] = *(const u32 *)(const void *)((const u8 *)fbrec->base + (u32)Y * fbrec->bpr +
                                                                  (u32)X * 4) & 0xFFFFFF;
            }
        int part = step == 1 || step == 5, cx = part ? 40 : 0, cy = part ? 30 : 0, cw = part ? 61 : 0, ch = part ? 40 : 0;
        int r = step < 3 ? px32(id, src, PW * 4, PW, PH, X0, Y0, dw, dh, cx, cy, cw, ch, DPYPIXELS_D111, PIXF_ARGB32) :
                px32(id, pic, PW * (step == 3 ? 4 : step == 4 ? 2 : 1), PW, PH, X0, Y0, dw, dh, cx, cy, cw, ch,
                     DPYPIXELS_D111, step == 3 ? PIXF_RGB32 : step == 4 ? PIXF_RGB16 : PIXF_LUT8);
        drawn();
        if (r) {
            say("ztgallery: pix32check step %d: refused (%d)\n", step, r);
            bad++;
            continue;
        }
        for (int y = 0; y < DH; y++)
            for (int x = 0; x < DW; x++) {
                int X = in.ix + X0 + x, Y = in.iy + Y0 + y;
                if (X < 0 || Y < 0 || X >= (int)fbrec->width || Y >= (int)fbrec->height)
                    continue;
                u32 v = *(const u32 *)(const void *)((const u8 *)fbrec->base + (u32)Y * fbrec->bpr + (u32)X * 4) &
                        0xFFFFFF;
                int in_clip = x < dw && y < dh && (!cw || (X0 + x >= cx && X0 + x < cx + cw && Y0 + y >= cy && Y0 + y < cy + ch));
                u32 want = in_clip ? g_over(src[(y * PH / dh) * PW + x * PW / dw], before[y * DW + x])
                                   : before[y * DW + x];
                px++;
                if (v != want && !bad++)
                    say("ztgallery: pix32check step %d: the first wrong pixel at %d,%d: %06x for %06x\n", step, x,
                        y, v, want);
            }
        steps++;
    }
    /* refused (D137: a palette that is not the program's, 16-bit pixels at an odd place, a format after the last): the 28-byte form, a picture not 4-aligned, rows shorter than the picture, memory not the program's, a
     * clip at a negative place, an 8-bit picture with a drawn size */
    static const u8 pal8[4];
    px_pal = (const u32 *)16;
    int r[9] = {
        px32(id, src, PW * 4, PW, PH, 0, 0, 0, 0, 0, 0, 0, 0, DPYPIXELS_FIRST, PIXF_ARGB32),
        px32(id, (const u32 *)(const void *)((const u8 *)src + 2), PW * 4, PW, PH - 1, 0, 0, 0, 0, 0, 0, 0, 0,
             DPYPIXELS_D111, PIXF_ARGB32),
        px32(id, src, PW * 2, PW, PH, 0, 0, 0, 0, 0, 0, 0, 0, DPYPIXELS_D111, PIXF_ARGB32),
        px32(id, (const u32 *)16, PW * 4, PW, PH, 0, 0, 0, 0, 0, 0, 0, 0, DPYPIXELS_D111, PIXF_ARGB32),
        px32(id, src, PW * 4, PW, PH, 0, 0, 0, 0, -1, 0, 10, 10, DPYPIXELS_D111, PIXF_ARGB32),
        px32(id, (const u32 *)(const void *)pal8, 4, 4, 1, 0, 0, 8, 2, 0, 0, 0, 0, DPYPIXELS_D111, PIXF_PAL8),
        px32(id, src, PW, PW, PH, 0, 0, 0, 0, 0, 0, 0, 0, DPYPIXELS_D111, PIXF_LUT8),
        px32(id, (const u32 *)(const void *)((const u8 *)src + 1), PW * 2, PW, PH, 0, 0, 0, 0, 0, 0, 0, 0,
             DPYPIXELS_D111, PIXF_RGB16),
        px32(id, src, PW * 4, PW, PH, 0, 0, 0, 0, 0, 0, 0, 0, DPYPIXELS_D111, PIXF_LUT8 + 1),
    };
    for (int i = 0; i < 9; i++)
        if (r[i] == -EINVAL || r[i] == -EFAULT)
            refused++;
        else
            say("ztgallery: pix32check: bad request %d answered %d\n", i, r[i]);
    dpy_destroy(id);
    settle();
    free(src);
    free(before);
    say("ztgallery: pix32check %u steps, %u pixels, %u wrong, %u of 9 refused\n", steps, px, bad, refused);
}
/* D113: the screen's pixels as 0x00RRGGBB through RM_PIXELS (root's): at most 16,384 a call */
static int rm_read(int x, int y, int w, int h, u32 *o)
{
    int port = sys_port_find(DPY_PORTNAME);
    struct dpyrpix p = { sizeof p, 0, (short)x, (short)y, (unsigned short)w, (unsigned short)h, (u32)o,
                         (u32)w * (u32)h * 4 };
    struct umsg m;
    memset(&m, 0, sizeof m);
    m.type = DPY_REMOTE;
    m.a[0] = RM_PIXELS;
    m.a[1] = (u32)&p;
    dpy_flush();
    return port < 0 ? port : sys_call(port, &m);
}
static void pixplanar(void)
{
    enum { PW = 64, PH = 48, DW = 150, DH = 101 };
    u8 *m = malloc(PW * PH + (PW * PH + 256 + 2 * DW * DH) * 4);   /* (the heap's, as pix32check's) */
    if (!m) {
        say("ztgallery: pixplanar: no memory\n");
        return;
    }
    u32 *src32 = (u32 *)(void *)m, *pal = src32 + PW * PH, *scrn = pal + 256, *before = scrn + DW * DH;
    u8 *src8 = (u8 *)(before + DW * DH);
    unsigned short pens[16];
    int depth = dpy_palette(pens, 16);  /* (-> the screen's depth) */
    int id = dpy_window(WK_NORMAL, "pixplanar", 60, 30, 340, 200, 0);
    if (id <= 0 || depth <= 0) {
        say("ztgallery: pixplanar: no window (%d) or pens (%d)\n", id, depth);
        free(m);
        return;
    }
    struct dpyinfo in;
    int npen = depth >= 4 ? 16 : 1 << depth;
    for (int i = 0; i < 256; i++) {     /* (every colour exactly a pen's: the nearest is that pen's colour) */
        u16 v = pens[i % npen];
        pal[i] = (u32)((v >> 8 & 15) * 17) << 16 | (u32)((v >> 4 & 15) * 17) << 8 | (u32)((v & 15) * 17);
    }
    dpy_fill(id, 0, 0, 340, 200, 0);
    settle();
    u32 steps = 0, px = 0, bad = 0;
    for (int step = 0; step < 3; step++) {
        for (int i = 0; i < PW * PH; i++) {
            src8[i] = (u8)pc_rnd();
            src32[i] = 0xFF000000u | pal[pc_rnd() & 255];
        }
        int X0 = 10, Y0 = 10, dw = step ? DW : PW * 2, dh = step ? DH : PH * 2;
        int cx = step == 2 ? 40 : 0, cy = step == 2 ? 30 : 0, cw = step == 2 ? 60 : 0, ch = step == 2 ? 40 : 0;
        dpy_info(id, &in);
        if (rm_read(in.ix + X0, in.iy + Y0, dw, dh, before) < 0) {
            say("ztgallery: pixplanar: RM_PIXELS refused\n");
            bad++;
            break;
        }
        int r = step == 0 ? dpy_pixels(id, src8, PW, PW, PH, pal, X0, Y0, 2)
                          : px32(id, src32, PW * 4, PW, PH, X0, Y0, DW, DH, cx, cy, cw, ch, DPYPIXELS_D111, PIXF_ARGB32);
        drawn();
        if (r || rm_read(in.ix + X0, in.iy + Y0, dw, dh, scrn) < 0) {
            say("ztgallery: pixplanar step %d: refused (%d)\n", step, r);
            bad++;
            continue;
        }
        for (int y = 0; y < dh; y++)
            for (int x = 0; x < dw; x++) {
                int in_clip = !cw || (X0 + x >= cx && X0 + x < cx + cw && Y0 + y >= cy && Y0 + y < cy + ch);
                u32 want = !in_clip ? before[y * dw + x]
                         : step == 0 ? pal[src8[(y / 2) * PW + x / 2]]
                         : src32[(y * PH / dh) * PW + x * PW / dw] & 0xFFFFFF;
                u32 v = scrn[y * dw + x] & 0xFFFFFF;
                px++;
                if (v != want && !bad++)
                    say("ztgallery: pixplanar step %d: the first wrong pixel at %d,%d: %06x for %06x\n", step, x, y,
                        v, want);
            }
        steps++;
    }
    dpy_destroy(id);
    settle();
    free(m);
    say("ztgallery: pixplanar %u steps, %u pixels, %u wrong\n", steps, px, bad);
}
/* D114: the time of DPY_PIXELS frames on the chipset's screen (a canvas's 320 x 256, 32-bit, drawn 1:1, then
 * stretched to 400 x 300): N frames each, the time a frame from the first request to the server's answer after the
 * last ("ztgallery: pixtime WxH N frames, U us a frame") */
static u32 us_of(u32 t);
static void pixtime(int n)
{
    enum { PW = 320, PH = 256 };
    u32 *src = malloc(PW * PH * 4);
    int id = dpy_window(WK_NORMAL, "pixtime", 4, 4, 410, 310, 0);
    if (!src || id <= 0) {
        say("ztgallery: pixtime: no memory or window (%d)\n", id);
        free(src);
        return;
    }
    for (int i = 0; i < PW * PH; i++)
        src[i] = 0xFF000000u | (pc_rnd() & 0xFFFFFF);
    dpy_fill(id, 0, 0, 410, 310, 0);
    settle();
    for (int k = 0; k < 2; k++) {
        int dw = k ? 400 : PW, dh = k ? 300 : PH;
        px32(id, src, PW * 4, PW, PH, 0, 0, dw, dh, 0, 0, 0, 0, DPYPIXELS_D111, PIXF_ARGB32);
        drawn();
        u32 t0 = sys_hrtime();
        for (int i = 0; i < n; i++) {
            src[i] ^= 0xFFFFFF;         /* (a frame differs from the last) */
            px32(id, src, PW * 4, PW, PH, 0, 0, dw, dh, 0, 0, 0, 0, DPYPIXELS_D111, PIXF_ARGB32);
        }
        drawn();
        u32 us = us_of(sys_hrtime() - t0);
        say("ztgallery: pixtime %dx%d %d frames, %u us a frame\n", dw, dh, n, us / (u32)(n > 0 ? n : 1));
    }
    dpy_destroy(id);
    settle();
    free(src);
}
/* D112 11.16: the card left alone for half a second (the server's show done, drawn(), and nothing changed since), at
 * most about 5 s: a dump right after a theme change read the screen's first rows while they were still being pushed */
static u32 card_sum(void)
{
    fb_sync();
    if (!fbrec || !fbrec->base)
        return 0;
    const u32 *q = (const u32 *)fbrec->base;
    u32 n = (u32)fbrec->bpr * fbrec->height / 4, s = 0;
    for (u32 i = 0; i < n; i += 7)      /* (every 7th word: enough to see a change, cheap on a 68020) */
        s = s * 31 + q[i];
    return s;
}
static void steady(void)
{
    drawn();
    u32 was = card_sum();
    for (int k = 0; k < 10; k++) {
        u32 t = sys_ticks() + 50;
        while ((int)(sys_ticks() - t) < 0)
            zt_step(5);
        drawn();
        u32 now = card_sum();
        if (now == was)
            return;
        was = now;
    }
}
static void dump(const char *path)
{
    fb_sync();
    struct hwfb *was = fbrec;
    if ((!fbrec || !fbrec->base) && !(fbrec = card_pic())) {
        fbrec = was;
        say("ztgallery: dump: no pretend card\n");
        return;
    }
    int fd = sys_open(path, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        say("ztgallery: dump %s: %s\n", path, zwhy("cannot be written"));
        return;
    }
    u32 row = (u32)fbrec->width * fbrec->bpp;
    u8 *buf = malloc(row);
    int r = buf ? 0 : -ENOMEM;
    for (u32 y = 0; y < fbrec->height && r >= 0; y++) {
        memcpy(buf, (const u8 *)fbrec->base + y * fbrec->bpr, row);
        if ((r = sys_write(fd, buf, row)) >= 0 && r != (int)row)
            r = -ENOSPC;
    }
    free(buf);
    sys_close(fd);
    sys_sync();
    say("ztgallery: dump %s %ux%ux%u %s\n", path, fbrec->width, fbrec->height, fbrec->bpp, r >= 0 ? "ok" : "failed");
    fbrec = was;
}
static void settle(void)
{
    for (int i = 0; i < 4; i++)
        zt_step(2);
}
static int theme_set(const char *name)
{
    int r = zt_settings_set(name);
    struct zt_theme t;
    if (r >= 0)
        r = zt_theme_read(&t, name, 0);
    if (r >= 0)
        r = zt_theme_publish(&t);
    settle();
    char miss[200];                     /* the parts the kit did not find, by name (zt-test compares two themes') */
    int n = zt_theme_find(&zt_th), k = snprintf(miss, sizeof miss, "ztgallery: missing %s:", name);
    for (int i = 0; i < ZP_N; i++)
        if (!zt_th.part[i].id && k < (int)sizeof miss - 24)
            k += snprintf(miss + k, sizeof miss - (u32)k, " %s", zt_partname[i]);
    say("ztgallery: theme %s %d (%s, %d parts found) centre %d gadgets %d %d %d\n", name, r, zt_th.title,
        n, t.centre, t.gadx[0], t.gadx[1], t.gadx[2]);
    say("%s\n", miss);
    return r;
}
static u32 us_of(u32 t) { return t / 709u * 1000u + t % 709u * 1000u / 709u; }
static void stat_say(const char *what, int n, u32 t)
{
    u32 st[17];
    memset(st, 0, sizeof st);
    dpy_call(DPY_STAT, (unsigned)st, 1 | 8, 0, 0);     /* (D70 29: bit 3, the pixels pushed onto the card) */
    u32 us = us_of(t);
    say("ztgallery: bench %s: %d in %u us, %u us each (an emulator's figure); pixels %u, glyphs %u, batches %u, "
        "paints %u, pushed %u in %u\n", what, n, us, us / (u32)(n ? n : 1), st[1], st[2], st[3], st[4], st[15], st[16]);
#ifdef ZT_PROFILE
    zt_prof();
#endif
}
static void bench(const char *what, int n)
{
    u32 st[6];
    dpy_call(DPY_STAT, (unsigned)st, 1, 0, 0);     /* (counted from 0) */
    int i = mw_title("Files");
    u32 t0 = sys_hrtime();
    if (!strcmp(what, "bench-move") && i >= 0) {
        for (int k = 0; k < n; k++) {
            mw[i].x += k & 1 ? -8 : 8;
            struct dpyinfo in;
            dpy_info(mw[i].id, &in);
            dpy_call(DPY_WM_PLACE, mw[i].id, (unsigned)(mw[i].x << 16 | (u16)mw[i].y), (unsigned)(in.w << 16 | in.h), 0);
            zt_step(0);
        }
    } else if (!strcmp(what, "bench-raise")) {
        for (int k = 0; k < n && nmw; k++) {
            focus(mw[k % nmw].id);
            zt_step(0);
        }
    } else if (!strcmp(what, "bench-redraw")) {
        for (int k = 0; k < n; k++) {
            zt_redraw_all();
            zt_step(0);
        }
    } else if (!strcmp(what, "bench-theme")) {
        theme_set(n % 3 == 0 ? "heritage" : n % 3 == 1 ? "undercity" : "daylight");
        n = 1;
    }
    dpy_call(DPY_STAT, (unsigned)st, 0, 0, 0);     /* (a round trip: the server has drawn all) */
    stat_say(what, n, sys_hrtime() - t0);
}
static void mem(int all)
{
    u32 m[4];
    struct uproc pr;
    sys_meminfo(m);
    for (u32 i = 0; i < 128; i++)
        if (sys_procinfo(i, &pr) >= 0 && pr.pid &&
            (all || !strncmp(pr.name, "ztgallery", 9) || !strncmp(pr.name, "displayd", 8)))
            say("ztgallery: mem %s %u KB (code shared %u KB)\n", pr.name, pr.mem >> 10, pr.shared >> 10);
    say("ztgallery: mem fast RAM free %u KB\n", m[1] >> 10);
}
static char *script;
static u32 scriptlen;
static int frame_x, frame_y;            /* (D79) where a program's window was asked to be (its -at X Y) */
static int session_pid;                 /* (D112: "session"'s, for hupsession) */
static void command(char *line)
{
    char *w[14], *p = line;
    int n = 0;
    kids_reap();
    while (*p && n < 14) {
        while (*p == ' ') p++;
        if (!*p) break;
        w[n++] = p;
        if (*p == '"') {                /* a quoted title */
            w[n - 1] = ++p;
            while (*p && *p != '"') p++;
        } else
            while (*p && *p != ' ') p++;
        if (*p) *p++ = 0;
    }
    if (!n || w[0][0] == '#')
        return;
    if (!strcmp(w[0], "theme") && n >= 2) theme_set(w[1]);
    else if (!strcmp(w[0], "gallery")) { gallery(); settle(); say("ztgallery: gallery\n"); }
    else if (!strcmp(w[0], "kit")) { kit_win(); settle(); say("ztgallery: kit\n"); }
    else if (!strcmp(w[0], "more")) { more_win(); settle(); more_say(); }     /* D108 step 7 */
    else if (!strcmp(w[0], "moreinfo") && mrow) more_say();
    else if ((!strcmp(w[0], "moreclick") || !strcmp(w[0], "morepick")) && mrow && mrow->win) {
        /* moreclick: a click on the More button; morepick: on the first item of its menu (under it, at its right) */
        struct zt_w *more = 0;
        for (struct zt_w *k = mrow->child; k; k = k->next)
            if (k->xflags & ZWX_KIT) more = k;
        struct dpyinfo in;
        if (more && dpy_info(mrow->win->id, &in) == 0) {
            int x = in.ix + more->x + more->w / 2, y = in.iy + more->y + more->h / 2;
            if (w[0][4] == 'p')
                x = in.ix + more->x + more->w - zt_lk.margin - zt_th.pad - 6,     /* (the menu's card: its margin and pad) */
                y = in.iy + more->y + more->h + 2 + zt_lk.margin + zt_th.pad + zt_th.control / 2;
            moveto(x, y); settle();
            mouse_raw(0, 0, 1); settle();
            mouse_raw(0, 0, 0); settle();
            say("ztgallery: %s at %d %d\n", w[0], x, y);
        }
    }
    else if (!strcmp(w[0], "kitinfo") && n >= 2) {     /* the kit's widgets' places and values */
        short cw[3];
        zt_table_widths(ktab, cw);
        say("ztgallery: kit table %d %d %d %d value %d sort %d %d widths %d %d %d seg %d %d %d %d bar %d %d %d %d %s\n",
            ktab->x, ktab->y, ktab->w, ktab->h, ktab->value, ktab->sortcol, ktab->desc, cw[0], cw[1], cw[2], kseg->x,
            kseg->y, kseg->w, kseg->h, kbar->x, kbar->y, kbar->w, (kbar->flags & ZWF_HIDE) ? 0 : kbar->h, w[1]);
    }
    else if (!strcmp(w[0], "kitrows") && n >= 2 && ktab) { zt_setcount(ktab, atoi(w[1])); settle(); }
    else if (!strcmp(w[0], "kitfield"))           /* (2026-12-22) the secret field's text */
        say("ztgallery: kitfield '%s'\n", kpw);
    else if (!strcmp(w[0], "kitclick") && n >= 2 && ktab && ktab->win) {
        /* a click on a kit widget's part: head0 head1 (a header), edge0 (column 0's right line, dragged by the
         * second word's pixels), row2 (a row), page (the scroll bar under its thumb), seg0 (a piece), btn0 (the bar's button), canvas; dbl: a double click */
        struct dpyinfo in;
        dpy_info(ktab->win->id, &in);
        short cw[3];
        zt_table_widths(ktab, cw);
        int x = in.ix, y = in.iy, ok = 1, dx = n >= 3 ? atoi(w[2]) : 0, hy = ktab->y + 1 + zt_th.row / 2;
        if (!strcmp(w[1], "head0")) x += ktab->x + 1 + cw[0] / 2, y += hy;
        else if (!strcmp(w[1], "head1")) x += ktab->x + 1 + cw[0] + cw[1] / 2, y += hy;
        else if (!strcmp(w[1], "edge0")) x += ktab->x + 1 + cw[0] - 1, y += hy;
        else if (!strncmp(w[1], "row", 3)) x += ktab->x + cw[0] / 2, y += ktab->y + 1 + zt_th.row + atoi(w[1] + 3) * zt_th.row + zt_th.row / 2;
        else if (!strcmp(w[1], "page") && ktab->count > (ktab->h - 2) / zt_th.row - 1)     /* the scroll bar's track, under the thumb */
            x += ktab->x + ktab->w - 1 - zt_th.scrollbar / 2, y += ktab->y + ktab->h - 3;
        else if (!strcmp(w[1], "seg0")) x += kseg->x + zt_th.unit * 3, y += kseg->y + kseg->h / 2;
        else if (!strcmp(w[1], "btn0")) x += kbar->x + kbar->w - zt_th.unit * 4 - zt_px(16) - zt_th.gap - zt_px(8), y += kbar->y + kbar->h / 2;
        else if (!strcmp(w[1], "canvas")) {
            struct zt_w *c = ktab->next->child;
            x += c->x + 5, y += c->y + 7;
        } else if (!strcmp(w[1], "field")) {    /* (2026-12-22) the secret field */
            struct zt_w *c = ktab->next->child->next;
            x += c->x + c->w / 2, y += c->y + c->h / 2;
        } else ok = 0;
        if (ok) {
            moveto(x, y);
            settle();
            mouse_raw(0, 0, 1); settle();
            if (dx) { moveto(x + dx, y); settle(); }
            mouse_raw(0, 0, 0); settle();
            if (n >= 3 && !strcmp(w[2], "dbl")) { mouse_raw(0, 0, 1); settle(); mouse_raw(0, 0, 0); settle(); }
        }
        say("ztgallery: kitclick %s %s\n", w[1], ok ? "done" : "unknown");
        if (!strcmp(w[1], "page")) say("ztgallery: table top %d value %d\n", ktab->top, ktab->value);
    }
    else if (!strcmp(w[0], "pixcheck")) pixcheck();
    else if (!strcmp(w[0], "pix32check")) pix32check();
    else if (!strcmp(w[0], "pixplanar")) pixplanar();
    else if (!strcmp(w[0], "pixtime")) pixtime(n >= 2 ? atoi(w[1]) : 10);
    else if (!strcmp(w[0], "overlay")) {      /* D72 5: a frameless window over everything, given the keys */
        int id = dpy_window(WK_OVERLAY, "pick", 100, 120, 200, 80, 0), id2 = dpy_window(WK_OVERLAY, "two", 0, 0, 10, 10, 0);
        dpy_fill(id, 0, 0, 200, 80, 1);
        dpy_flush();
        settle();
        static struct dpyrwin rw[2];
        int port = sys_port_find(DPY_PORTNAME), k = -1;
        struct umsg m;
        memset(&m, 0, sizeof m);
        m.type = DPY_REMOTE;
        m.a[0] = RM_WINS; m.a[1] = (u32)rw; m.a[2] = 2;
        if (port >= 0 && sys_call(port, &m) > 0)
            k = rw[0].id == (unsigned)id ? rw[0].kind : -2;
        say("ztgallery: overlay %d front kind %d focus %d frame %d %d %d %d second %d\n", id > 0, k,
            k >= 0 && (rw[0].state & WST_FOCUS) != 0, rw[0].fx, rw[0].fy, rw[0].fw, rw[0].fh, id2);
        dpy_destroy(id);
        if (id2 > 0) dpy_destroy(id2);
        settle();
    }
    else if (!strcmp(w[0], "sessionuid") && n >= 2) {  /* D72 5: DPY_SESSION (as dlogin does at a login) */
        say("ztgallery: sessionuid %s: %d\n", w[1], dpy_call(DPY_SESSION, (u32)atoi(w[1]), 0, 0, 0));
        settle();
    }
    else if (!strcmp(w[0], "kitbar") && n >= 2) {      /* the bar shown again for TICKS, or hidden (0) */
        int t = atoi(w[1]);
        zt_info(kbar, ZTI_INFO, t ? "Saved" : 0, 0, 0, kbar_fn);
        if (t) zt_info_timeout(kbar, t);
        settle();
        say("ztgallery: kitbar %d\n", t);
    }
    else if (!strcmp(w[0], "look")) {   /* D112: the look in use, as the kit derived it */
        say("ztgallery: look unit %d control %d row %d pad %d gap %d margin %d bar %d status %d scrollbar %d fonts",
            zt_th.unit, zt_th.control, zt_th.row, zt_th.pad, zt_th.gap, zt_lk.margin, zt_lk.bar, zt_lk.status,
            zt_th.scrollbar);
        for (int i = 0; i < ZF_N; i++)
            say(" %s/%d", zt_th.font[i].name, zt_th.font[i].size);
        say(" sum %08x colours text %06x window %06x accent %06x accent-text %06x %s\n", zt_lk.sum, zt_th.col[ZC_TEXT],
            zt_th.col[ZC_WINDOW], zt_th.col[ZC_ACCENT], zt_th.col[ZC_ACCENT_TEXT], n >= 2 ? w[1] : "");
    }
    else if ((!strcmp(w[0], "setline") || !strcmp(w[0], "etcline")) && n >= 3) {
        char line[160], key[64];        /* D112: a settings line, the user's (its key's lines replaced) or the system's */
        int k = 0, r;
        line[0] = 0;
        for (int i = 1; i < n && k < (int)sizeof line - 1; i++)
            k += snprintf(line + k, sizeof line - (u32)k, "%s%s", i > 1 ? " " : "", w[i]);
        snprintf(key, sizeof key, w[1][0] == '@' ? "%s %s" : "%s", w[1], w[2]);
        if (w[0][0] == 's') {
            const char *kp = key, *lp = line;
            r = zt_settings_lines(&kp, 1, &lp, 1);
        } else {
            int fd = sys_open("/etc/zenith", O_WRONLY | O_CREAT | O_APPEND);
            r = fd < 0 ? fd : sys_write(fd, line, (u32)strlen(line));
            if (fd >= 0) {
                sys_write(fd, "\n", 1);
                sys_close(fd);
            }
        }
        say("ztgallery: %s %s: %d\n", w[0], line, r < 0 ? r : 0);
    }
    else if (!strcmp(w[0], "hupsession")) {   /* D112: the session reads its settings again (as zenith-settings asks) */
        int r = session_pid > 0 ? sys_killsig(session_pid, SIGHUP) : -ESRCH;
        settle();
        say("ztgallery: hupsession %d\n", r);
    }
    else if (!strcmp(w[0], "reload")) { zt_reload(); settle(); say("ztgallery: reloaded\n"); }
    else if (!strcmp(w[0], "lookbg")) {        /* D112 step 7: the background pictures: how laid, named, their sizes */
        int iw = dpy_image_find("zt/bg-window"), ig = dpy_image_find("zt/bg-group");
        say("ztgallery: lookbg %d %d %d %d %d %d %d named %d %d sizes %dx%d %dx%d panel %06x %s\n", zt_lk.bg[0], zt_lk.bg[1],
            zt_lk.bg[2], zt_lk.bg[3], zt_lk.bg[4], zt_lk.bg[5], zt_lk.bg[6], iw > 0, ig > 0, zt_lk.bgsz[0][0], zt_lk.bgsz[0][1],
            zt_lk.bgsz[1][0], zt_lk.bgsz[1][1], zt_th.col[ZC_PANEL], n >= 2 ? w[1] : "");
    }
    else if (!strcmp(w[0], "lookstyle")) {     /* D112 step 5: the frames' styles, after the windows were drawn */
        say("ztgallery: lookstyle %d %d %d %d %d scrollbar %d gap %d margin %d button-picture %d field-picture %d %s stripes %d more %d %d %d\n",
            zt_lk.style[0], zt_lk.style[1], zt_lk.style[2], zt_lk.style[3], zt_lk.style[4], zt_th.scrollbar, zt_th.gap,
            zt_lk.margin, zt_th.part[ZP_BUTTON].id != 0, zt_th.part[ZP_FIELD].id != 0, n >= 2 ? w[1] : "", zt_lk.stripes,
            zt_lk.style[5], zt_lk.style[6], zt_lk.style[7]);
    }
    else if (!strcmp(w[0], "icons")) {
        icons_win();
        settle();
        int k = 0;
        for (int i = 0; i < ZI_N; i++)
            k += zt_icon(zt_iconname[i], 16) > 0 && zt_icon(zt_iconname[i], 32) > 0;
        say("ztgallery: icons %d of %d found\n", k, ZI_N);
    }
    else if (!strcmp(w[0], "check")) { check_scene(); settle(); say("ztgallery: check\n"); }
    else if (!strcmp(w[0], "flat") && n >= 2) { flat_desk = atoi(w[1]); desk_all(); settle(); }
    else if (!strcmp(w[0], "moveto") && n >= 3) { moveto(atoi(w[1]), atoi(w[2])); settle(); }
    else if (!strcmp(w[0], "left") && n >= 2) { btn = atoi(w[1]) ? 1 : 0; mouse_raw(0, 0, btn); settle(); }
    else if (!strcmp(w[0], "sleep") && n >= 2) {    /* TICKS of events (a slow emulated machine's session) */
        u32 t0 = sys_ticks();
        while (sys_ticks() - t0 < (u32)atoi(w[1]))
            zt_step(5);
    } else if (!strcmp(w[0], "shown") && n >= 2) {  /* until N of this program's windows are shown (at most 60 s) */
        int k = 0;
        for (u32 t0 = sys_ticks(); sys_ticks() - t0 < 6000; zt_step(5)) {
            k = 0;
            for (int i = 0; i < nmw; i++) {
                struct dpyinfo in;
                k += dpy_info(mw[i].id, &in) == 0 && (in.state & WST_SHOWN);
            }
            if (k >= atoi(w[1]))
                break;
        }
        settle();
        say("ztgallery: shown %d\n", k);
    } else if (!strcmp(w[0], "arm")) {   /* a theme switch is coming: "await" waits for it */
        themed = 0;
        arm_t = sys_hrtime();
    } else if (!strcmp(w[0], "await")) {
        for (u32 t0 = sys_ticks(); !themed && sys_ticks() - t0 < 12000; )
            zt_step(5);
        settle();
        u32 st[6];
        dpy_call(DPY_STAT, (unsigned)st, 0, 0, 0);     /* (a round trip: the server has drawn all) */
        say("ztgallery: await %s %s in %u ms (an emulator's figure)\n", themed ? "themed" : "no theme came", zt_th.name,
            us_of(sys_hrtime() - arm_t) / 1000u);
    } else if (!strcmp(w[0], "right") && n >= 2) { btn = atoi(w[1]) ? 2 : 0; mouse_raw(0, 0, btn); settle(); }
    else if (!strcmp(w[0], "session") && smode) {
        sys_setfg(0);                   /* the console is nobody's, as init and dlogin leave it: this session's programs
                                         * may use it whatever their group (kid_add's), as ZINE's hand-over asks */
        char *av[] = { "/bin/zenith", "-v", 0 };
        int pid = sys_spawn("/bin/zenith", av, 0);
        kid_add(pid);
        session_pid = pid;
        themed = 0;
        /* (at most 120 s: a theme's first decode takes a while on a 14 MHz 68020) */
        for (u32 t0 = sys_ticks(); pid > 0 && !themed && sys_ticks() - t0 < 12000; )
            zt_step(5);
        settle();
        say("ztgallery: session %d %s\n", pid, themed ? "themed" : "no theme came");
    } else if (!strcmp(w[0], "key") && n >= 2) {
        u8 q = n >= 3 && strtol(w[2], 0, 0) ? (u8)strtol(w[2], 0, 0) : 0x60;
        u8 k[4] = { q, (u8)strtol(w[1], 0, 0), (u8)(strtol(w[1], 0, 0) | 0x80), (u8)(q | 0x80) };
        if (n >= 3) sys_coninput(0, CONI_RAW, k, 4);
        else sys_coninput(0, CONI_RAW, k + 1, 2);
        settle();
    } else if (!strcmp(w[0], "wheel") && n >= 2) {
        int d = atoi(w[1]);
        u8 k = d < 0 ? 0x7A : 0x7B;
        for (int i = d < 0 ? -d : d; i > 0; i--) sys_coninput(0, CONI_RAW, &k, 1);
        settle();
        if (ktab) say("ztgallery: wheel %d: table top %d value %d\n", d, ktab->top, ktab->value);
    } else if (!strcmp(w[0], "raw") && n >= 2) {   /* (D70 stage 13) raw key codes as tools/keycodes.py gives them */
        u8 k[9];
        int m = 0;
        for (int i = 1; i < n && m < 9; i++)
            k[m++] = (u8)strtol(w[i], 0, 16);
        sys_coninput(0, CONI_RAW, k, (u32)m);
        settle();
    } else if ((!strcmp(w[0], "place") && n >= 4) || ((!strcmp(w[0], "raise") || !strcmp(w[0], "focus")) && n >= 2)) {
        int i = mw_title(w[1]);
        if (i < 0) { say("ztgallery: no window %s\n", w[1]); return; }
        if (w[0][0] == 'p') {
            struct dpyinfo in;
            dpy_info(mw[i].id, &in);
            mw[i].x = atoi(w[2]);
            mw[i].y = atoi(w[3]);
            dpy_call(DPY_WM_PLACE, mw[i].id, (unsigned)(mw[i].x << 16 | (u16)mw[i].y), (unsigned)(in.w << 16 | in.h), 0);
        } else
            focus(mw[i].id);
        settle();
    } else if (!strcmp(w[0], "info")) winfo();
    else if (!strcmp(w[0], "order")) {         /* D122 */
        int k = rwins(rwbuf, 32), o = 0;
        static char b[600];
        b[0] = 0;
        for (int i = 0; i < k && i < 32; i++)
            if ((rwbuf[i].state & WST_SHOWN) && rwbuf[i].kind == WK_NORMAL && o < (int)sizeof b - 48)
                o += snprintf(b + o, sizeof b - (u32)o, "%s%.40s", o ? "|" : "", rwbuf[i].title);
        say("ztgallery: order %s\n", b);
        for (int i = 0; i < k && i < 32; i++)  /* (every window: id, kind, state, its program, its title) */
            say("ztgallery: rwin %d kind %d state %x %s \"%.40s\"\n", rwbuf[i].id, rwbuf[i].kind, rwbuf[i].state,
                rwbuf[i].name, rwbuf[i].title);
    } else if (!strcmp(w[0], "gadgets") && n >= 2) {
        int x, y, ww, hh;
        if (!rwin(w[1])) say("ztgallery: no window %s\n", w[1]);
        else gadget_find(w[1], 0, &x, &y, &ww, &hh, 1);
    } else if (!strcmp(w[0], "gadclick") && n >= 3) {
        int x, y, ww, hh;
        if (!gadget_find(w[1], w[2], &x, &y, &ww, &hh, 0)) { say("ztgallery: no gadget %s %s\n", w[1], w[2]); return; }
        char l[48];
        snprintf(l, sizeof l, "click %d %d %d", x + ww / 2, y + hh / 2, n >= 4 ? atoi(w[3]) : 1);
        say("ztgallery: gadclick %s %s at %d %d\n", w[1], w[2], x + ww / 2, y + hh / 2);
        command(l);
    } else if (!strcmp(w[0], "front") && n >= 2) {
        const struct dpyrwin *r = rwin(w[1]);
        if (!r) { say("ztgallery: no window %s\n", w[1]); return; }
        rcall3(RM_FRONT, r->id, 0, 0);
        settle();
    }
    else if (!strcmp(w[0], "hover") && cbtn[1]) {   /* the pointer onto the front window's button */
        struct dpyinfo in;
        dpy_info(cbtn[1]->win->id, &in);
        moveto(in.ix + cbtn[1]->x + cbtn[1]->w / 2, in.iy + cbtn[1]->y + cbtn[1]->h / 2);
        settle();
    } else if (!strcmp(w[0], "away")) { moveto(dpy_w - 40, dpy_h - 40); settle(); } else if (!strcmp(w[0], "wait") && n >= 2) zt_step(atoi(w[1]));
    else if (!strcmp(w[0], "dump") && n >= 2) { settle(); winfo(); steady(); dump(w[1]); }  /* (steady: the screen
                                         * done changing before the card is read: a dump read the card while the
                                         * server still pushed a theme change's rows onto it, D112 11.16) */
    else if (!strcmp(w[0], "serve") && n >= 3 && strlen(w[1]) < 100) {
        char f[128];
        struct ustat st;
        for (u32 t0 = sys_ticks(); sys_ticks() - t0 < (u32)atoi(w[2]) * 100; zt_step(5)) {
            snprintf(f, sizeof f, "%s/done", w[1]);
            if (sys_stat(f, &st) == 0)
                break;
            snprintf(f, sizeof f, "%s/dump", w[1]);
            if (sys_stat(f, &st) == 0) {
                sys_unlink(f);
                settle();
                snprintf(f, sizeof f, "%s/card.raw", w[1]);
                dump(f);
                snprintf(f, sizeof f, "%s/dumped", w[1]);
                int fd = sys_open(f, O_WRONLY | O_CREAT | O_TRUNC);
                if (fd >= 0)
                    sys_close(fd);
            }
        }
        say("ztgallery: served\n");
    }
    else if (!strncmp(w[0], "bench-", 6) && n >= 2) bench(w[0], atoi(w[1]));
    else if (!strcmp(w[0], "mem")) mem(n >= 2 && !strcmp(w[1], "all"));
    else if (!strcmp(w[0], "stat")) stat_say(n >= 2 ? w[1] : "stat", 0, 0);   /* the server's counts since the last
                                                                             * (with ZT_PROFILE: its profile, on serial) */
    else if (!strcmp(w[0], "redraw")) { zt_redraw_all(); settle(); }
    else if (!strcmp(w[0], "menus") && n >= 2) {  /* a window's menus as the panel would get them, and a pick (menu 1
                                                 * item 2, or "menus TITLE M ITEM"); check marks said as - and * */
        int i = mw_title(w[1]);
        char b[600];
        int r = i < 0 ? -ENOENT : dpy_call(DPY_WM_MENUGET, mw[i].id, (unsigned)b, sizeof b - 1, 0);
        if (r >= 0) {
            b[r] = 0;
            for (char *p2 = b; *p2; p2++)
                if (*p2 == '\t') *p2 = '|'; else if (*p2 == '\n') *p2 = '/';
                else if (*p2 == 2 || *p2 == 3) *p2 = *p2 == 3 ? '*' : '-';
            say("ztgallery: menus %s: %s\n", w[1], b);
            dpy_call(DPY_WM_MENUPICK, mw[i].id, n >= 4 ? (unsigned)atoi(w[2]) : 1, n >= 4 ? (unsigned)atoi(w[3]) : 2, 0);
        } else
            say("ztgallery: menus %s: %d\n", w[1], r);
        settle();
    }
    else if (!strcmp(w[0], "run") && n >= 2) {     /* D70 stage 9: a program started (at most 12 arguments) */
        char *av[14];
        for (int k = 1; k <= 13; k++)
            av[k - 1] = k < n ? w[k] : 0;
        av[13] = 0;
        int pid = sys_spawn(w[1], av, 0);
        kid_add(pid);
        say("ztgallery: run %s: %d\n", w[1], pid);
        settle();
    } else if (!strcmp(w[0], "timerun") && n >= 2) {   /* (audit 2026-12-24, desktop-18) a program started and timed */
        char *av[14];
        for (int k = 1; k <= 13; k++)
            av[k - 1] = k < n ? w[k] : 0;
        av[13] = 0;
        int before = 0, k = rwins(rwbuf, 32);
        for (int i = 0; i < k && i < 32; i++)
            before += (rwbuf[i].state & WST_SHOWN) && rwbuf[i].kind == WK_NORMAL;
        u32 st[17];
        memset(st, 0, sizeof st);
        dpy_call(DPY_STAT, (unsigned)st, 1 | 8, 0, 0);     /* (counted from here) */
        u32 t0 = sys_hrtime(), ta = 0, tb = 0, pix = 0, still = 0;
        int pid = sys_spawn(w[1], av, 0);
        kid_add(pid);
        while (pid > 0 && (u32)(sys_hrtime() - t0) < 60u * 709379u) {
            sys_sleep(2);
            if (!ta) {
                int now = 0;
                k = rwins(rwbuf, 32);
                for (int i = 0; i < k && i < 32; i++)
                    now += (rwbuf[i].state & WST_SHOWN) && rwbuf[i].kind == WK_NORMAL;
                if (now > before)
                    ta = tb = sys_hrtime();
                continue;
            }
            dpy_call(DPY_STAT, (unsigned)st, 8, 0, 0);
            if (st[1] != pix) {
                pix = st[1];
                tb = sys_hrtime();
                still = 0;
            } else if (++still >= 40)   /* nothing drawn for 0.8 s: it is shown */
                break;
        }
        say("ztgallery: timerun %s: %d, window after %u ms, drawn after %u ms; pixels %u, pushed %u (an emulator's figures)\n",
            w[1], pid, ta ? (ta - t0) / 709u : 0, tb ? (tb - t0) / 709u : 0, st[1], st[15]);
        settle();
    } else if (!strcmp(w[0], "cpu") && n >= 2) {       /* (desktop-16) how busy the machine is while nothing happens:
                                                         * the idle process's share of SECS seconds (this program
                                                         * asleep meanwhile), and each process's ticks in them */
        static struct { u32 pid, cpu; } was[64];
        struct uproc u;
        for (u32 i = 0; i < 64; i++) {
            was[i].pid = 0;
            if (sys_procinfo(i, &u) >= 0 && (u.state || !i)) { was[i].pid = u.pid + 1; was[i].cpu = u.cpu; }
        }
        u32 t0 = sys_ticks();
        sys_sleep(atoi(w[1]) * 100);
        u32 dt = sys_ticks() - t0, idle = 0;
        char b[400];
        int o = 0;
        for (u32 i = 0; i < 64; i++) {
            if (sys_procinfo(i, &u) < 0 || !was[i].pid || was[i].pid != u.pid + 1)
                continue;
            u32 d = u.cpu - was[i].cpu;
            if (!i) idle = d;
            else if (d && o < (int)sizeof b - 40)
                o += snprintf(b + o, sizeof b - (u32)o, " %s %u", u.name, d);
        }
        b[o] = 0;
        say("ztgallery: cpu %s: busy %u%% of %u ticks; ran:%s (an emulator's figures)\n", n >= 3 ? w[2] : "", dt ? 100 - idle * 100 / dt : 0, dt, b);
    } else if (!strcmp(w[0], "imgflood") && n >= 2) {  /* (audit 2026-12-24, desktop-11) N pictures of one pixel asked
                                                         * of the server, as a leaking program would: how many it gave */
        static int ids[512];
        int want = atoi(w[1]), got = 0;
        unsigned px = 0xFF336699u;
        for (int k = 0; k < want && k < 512; k++) {
            int id = dpy_image_argb(1, 1, &px);
            if (id <= 0) break;
            ids[got++] = id;
        }
        say("ztgallery: imgflood %d: %d made\n", want, got);
        for (int k = 0; k < got; k++)
            dpy_image_free(ids[k]);
    } else if (!strcmp(w[0], "clip")) {                /* (audit 2026-12-24) the clipboard as a program gets it */
        char type[16] = "", b[200];
        unsigned len = 0;
        int r = dpy_clip_get(type, b, sizeof b - 1, &len);
        b[r > 0 ? r : 0] = 0;
        for (char *q = b; *q; q++)
            if ((u8)*q < 32) *q = ' ';
        say("ztgallery: clip %s: %d type '%s' len %u '%s'\n", n >= 2 ? w[1] : "", r, r >= 0 ? type : "", len, b);
    } else if (!strcmp(w[0], "clipset") && n >= 2) {   /* ... and set: the rest of the line, words joined by a space */
        char b[200];
        int o = 0;
        for (int k = 1; k < n && o < (int)sizeof b - 2; k++)
            o += snprintf(b + o, sizeof b - (u32)o, "%s%s", k > 1 ? " " : "", w[k]);
        say("ztgallery: clipset: %d\n", dpy_clip_set(CLIP_TEXT, b, (unsigned)o));
    } else if (!strcmp(w[0], "frameat") && n >= 3) { frame_x = atoi(w[1]); frame_y = atoi(w[2]); }
    else if (!strcmp(w[0], "waitwin") && n >= 3) {     /* until a shown window's title starts with TITLE (!TITLE: until
                                                         * none's does), its program named so counts too; at most SECS */
        int gone = w[2][0] == '!', ok;
        u32 t0 = sys_ticks();
        while (!(ok = (rwin(w[2] + gone) != 0) != gone) && sys_ticks() - t0 < (u32)atoi(w[1]) * 100)
            zt_step(20);
        settle();
        say("ztgallery: waitwin %s: %s after %u ms\n", w[2], ok ? "yes" : "not in time", (unsigned)(sys_ticks() - t0) * 10u);
    }
    else if (!strcmp(w[0], "waitfile") && n >= 4) {    /* until PATH has BYTES bytes, at most SECS: another program's
                                                         * copy waited for, however slow the line is */
        struct ustat st;
        u32 t0 = sys_ticks(), want = (u32)atoi(w[3]);
        int ok;
        while (!(ok = sys_stat(w[2], &st) == 0 && st.size >= want) && sys_ticks() - t0 < (u32)atoi(w[1]) * 100)
            zt_step(200);
        say("ztgallery: waitfile %s: %s after %u ms\n", w[2], ok ? "there" : "not in time", (unsigned)(sys_ticks() - t0) * 10u);
    }
    else if (!strcmp(w[0], "waitpixel") && n >= 5) {   /* until the screen's pixel X, Y is RRGGBB (within TOL a
                                                         * channel, 8), at most SECS: another program's drawing waited
                                                         * for (the pretend card's memory read) */
        u32 x = (u32)atoi(w[2]), y = (u32)atoi(w[3]), want = (u32)strtoul(w[4], 0, 16), got = 0;
        u32 start = sys_ticks();                /* (D120: how long it took, for the browser's start figures) */
        int tol = n >= 6 ? atoi(w[5]) : 8, ok = 0;
        struct hwfb *was = fbrec;
        fb_sync();
        if ((fbrec && fbrec->base) || (fbrec = card_pic())) {
            for (u32 t0 = sys_ticks(); !ok && sys_ticks() - t0 < (u32)atoi(w[1]) * 100; ) {
                if (x < fbrec->width && y < fbrec->height && fbrec->bpp == 4) {
                    const u8 *p = (const u8 *)fbrec->base + y * fbrec->bpr + x * 4;
                    got = (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
                    ok = 1;
                    for (int c = 0; c < 3; c++) {
                        int d = (int)(got >> (16 - 8 * c) & 255) - (int)(want >> (16 - 8 * c) & 255);
                        if (d < -tol || d > tol) ok = 0;
                    }
                }
                if (!ok)
                    zt_step(20);
            }
        }
        fbrec = was;
        say("ztgallery: waitpixel %u %u %06x: %s (%06x) after %u ms\n", x, y, want, ok ? "shown" : "not in time", got,
            (unsigned)(sys_ticks() - start) * 10u);
    }
    else if ((!strcmp(w[0], "clickin") && n >= 3) || (!strcmp(w[0], "dragin") && n >= 5) ||
             (!strcmp(w[0], "movein") && n >= 3)) {
        /* D79: click or drag at places inside the focused window (its inside's corner added): a program's widgets;
         * movein: the pointer moved there only (a hover) */
        int ox = frame_x + zt_th.frame[0], oy = frame_y + zt_th.frame[1];    /* (another client's window: only the
                                         * window manager may ask where it is, so the frame's place is given: "frameat") */
        for (int i = 0; i < nmw; i++) {
            struct dpyinfo in;
            if (dpy_info(mw[i].id, &in) == 0 && (in.state & WST_FOCUS) && (in.state & WST_SHOWN)) { ox = in.ix; oy = in.iy; }
        }
        {   /* D112: the focused window's inside as the server has it (RM_WINS: the session's title bars follow the look,
             * so the frame's numbers this program read can differ from the frame it got) */
            static struct dpyrwin rw[24];
            int port = sys_port_find(DPY_PORTNAME), k;
            struct umsg m;
            memset(&m, 0, sizeof m);
            m.type = DPY_REMOTE;
            m.a[0] = RM_WINS; m.a[1] = (u32)rw; m.a[2] = 24;
            k = port >= 0 ? sys_call(port, &m) : -1;
            for (int i = 0; i < k && i < 24; i++)
                if ((rw[i].state & WST_FOCUS) && (rw[i].state & WST_SHOWN) && rw[i].kind != WK_BAR) {
                    ox = rw[i].ix;
                    oy = rw[i].iy;
                    break;
                }
        }
        char b[4][12], *nw[6];
        nw[0] = w[0][0] == 'c' ? "click" : w[0][0] == 'm' ? "moveto" : "drag";
        if (w[0][0] == 'm') n = 3;
        for (int k = 1; k < n && k < 5; k++) {
            snprintf(b[k - 1], sizeof b[k - 1], "%d", atoi(w[k]) + (k == 3 && nw[0][0] == 'c' ? 0 : (k & 1) ? ox : oy));
            nw[k] = b[k - 1];
        }
        say("ztgallery: %s inside %d %d\n", nw[0], ox, oy);
        char line2[80];
        snprintf(line2, sizeof line2, "%s %s %s %s %s", nw[0], nw[1], nw[2], n > 3 ? nw[3] : "", n > 4 ? nw[4] : "");
        command(line2);
    } else if (!strcmp(w[0], "click") && n >= 3) {  /* a left click at x, y (n: twice, a double click) */
        moveto(atoi(w[1]), atoi(w[2]));
        settle();
        for (int k = 0; k < (n >= 4 ? atoi(w[3]) : 1); k++) {
            mouse_raw(0, 0, btn = 1);
            settle();
            mouse_raw(0, 0, btn = 0);
            settle();
        }
        settle();
    } else if (!strcmp(w[0], "drag") && n >= 5) {   /* the left button pressed at x1, y1, moved in steps to x2, y2 */
        int x1 = atoi(w[1]), y1 = atoi(w[2]), x2 = atoi(w[3]), y2 = atoi(w[4]);
        moveto(x1, y1);
        settle();
        mouse_raw(0, 0, btn = 1);       /* (moveto keeps the button held: btn) */
        settle();
        for (int k = 1; k <= 8; k++) {
            moveto(x1 + (x2 - x1) * k / 8, y1 + (y2 - y1) * k / 8);
            for (int t = 0; t < 10; t++)
                zt_step(2);
        }
        settle();
        for (int t = 0; t < 20; t++)
            zt_step(2);
        mouse_raw(0, 0, btn = 0);
        settle();
    }
    else if (!strcmp(w[0], "endall")) kids_end();
    else if (!strcmp(w[0], "quit")) zt_quit();
    else say("ztgallery: what is %s?\n", w[0]);
}

static const char USAGE[] = "usage: ztgallery [-fb WxHxB] [-s] [SCRIPT]\n";
/* D72 5 (-remote): DPY_REMOTE asked as whoever runs it: RM_INFO, RM_PIXELS (8 x 2), RM_WINS, and RM_POINTER (a
 * root-only op), each one's answer said */
static int remote_check(void)
{
    int port = sys_port_find(DPY_PORTNAME);
    struct umsg m;
    static u32 px[16];
    static struct dpyrwin rw[4];
    struct dpyrinfo in;
    memset(&in, 0, sizeof in);
    in.size = sizeof in;
    struct dpyrpix p = { sizeof p, 0, 0, 0, 8, 2, (u32)px, sizeof px };
    u32 ops[4][4] = { { RM_INFO, (u32)&in, 0, 0 }, { RM_PIXELS, (u32)&p, 0, 0 }, { RM_WINS, (u32)rw, 4, 0 },
                      { RM_POINTER, 10, 10, 0 } };
    int r[4];
    for (int i = 0; i < 4; i++) {
        memset(&m, 0, sizeof m);
        m.type = DPY_REMOTE;
        memcpy(m.a, ops[i], sizeof m.a);
        r[i] = port < 0 ? port : sys_call(port, &m);
    }
    say("ztgallery: remote uid %d info %d pixels %d wins %d pointer %d\n", sys_getuid(), r[0], r[1], r[2], r[3]);
    return 0;
}
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc == 2 && !strcmp(argv[1], "-remote"))
        return remote_check();
    int a = 1;
    if (argc > a + 1 && !strcmp(argv[a], "-fb")) {
        if (fb_make(argv[a + 1]) < 0)
            return 2;
        a += 2;
    }
    if (a < argc && !strcmp(argv[a], "-s")) {
        smode = 1;
        a++;
    }
    if (a < argc - 1)
        zusage(USAGE);
    if (a == argc - 1 && !(script = zslurp(argv[a], 64u << 10, &scriptlen))) {
        dprintf(2, "ztgallery: %s: %s\n", argv[a], zwhy("cannot be read"));
        return 1;
    }
    int r = zt_open("ztgallery");
    say("ztgallery: open %d screen %dx%d caps %u\n", r, dpy_w, dpy_h, zt_caps.flags);
    if (r < 0)
        return 1;
    zt_theme_hook = theme_hook;
    if (!smode) {
        if (dpy_call(DPY_WM_HELLO, 0, 0, 0, 0) < 0) {
            say("ztgallery: another window manager runs\n");
            return 1;
        }
        zt_event_hook = wm_event;
        zt_lost_hook = desk_all;
        desk = dpy_window(WK_DESKTOP, "desktop", 0, 0, dpy_w, dpy_h, 0);
    }
    char cur[24];
    zt_settings(cur);
    if (!script && !smode)
        theme_set(cur);
    settle();
    if (!script)
        gallery();
    for (u32 i = 0; script && i < scriptlen && zt_step(1) > 0;) {
        char line[200];
        u32 k = 0;
        while (i < scriptlen && script[i] != '\n') {
            if (k < sizeof line - 1) line[k++] = script[i];
            i++;
        }
        i++;
        line[k] = 0;
        command(line);
        if (pending_theme >= 0) {
            theme_set(tnames[pending_theme]);
            pending_theme = -1;
        }
    }
    while (zt_step(script ? 1 : -1) > 0)
        if (pending_theme >= 0) {
            theme_set(tnames[pending_theme]);
            pending_theme = -1;
        }
    say("ztgallery: end\n");
    zt_end();
    return 0;
}
