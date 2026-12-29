/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-settings: Zenith's settings (DESIGN D70 stage 12, docs/d70-zenith.md 28.4; docs/man/zenith-settings.txt).
 * One window: a sidebar of panes with a search box, the chosen pane's settings at the right. A change takes effect at
 * once and is kept (a pane's Undo puts back what it had when the window opened); each setting is written into the
 * file the system's own tools use, never a file of this program's:
 *   Appearance  ~/.config/zenith/settings (theme, accent, wallpaper, font-ui, font-mono, scale, shadows, drag); the
 *               session reads it again on SIGHUP and every program draws again (DPYS_THEME)
 *   Display     the card's sizes through screenprefs (-l, desktop-card; root's -s saves /etc/screen), with a revert
 *   Keyboard    the keymap and the key repeat through /bin/keymap (CON_KEYMAP; root's /etc/keymap)
 *   Mouse       ~/.config/zdesk/mouse (root: /etc/zdesk/mouse), mouseprefs' file, applied at once (DPY_MOUSE)
 *   Date & time the panel's clock (D73: the date, 12/24 hours, seconds, week numbers, the week's first day, the time
 *               zone and (D121) daylight saving: ~/.config/zenith/settings; root's also /etc/clock, the machine's), the
 *               system clock (root: SYS_settime, hwclock -w), the battery clock's local time or UTC (/etc/clock), the
 *               time servers (/etc/sntp: servers, sync, every, write-battery-clock), sntp
 *   Sound, Network, Users: what the system has (read; root may name the machine)
 *   Passwords   (D75) the keyring's saved passwords: service, user, host (never a password), Remove; a keyring made
 *               with an older password opened with it, or a new one started (user/zkr.c, /sbin/keyringd)
 *   Startup     the session's "start" lines
 *   About       the machine: processor, memory, graphics, Zenix's version
 * Keys from ~/.config/zenith-settings/keys (-K prints them); typed letters search. Cold code: -Os. */
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"
#include "../mousefile.h"
#include "../../user/cfgfile.h"
#include "../../kernel/keymapproto.h"
#include "../imgload.h"
#include "../zenith/zclock.h"
#include "../../user/zkr.h"
#include "../../net/sntp/sntp.h"

typedef unsigned char u8;
typedef unsigned short u16;

static int verbose, win = -1, W, H, quit;

/* ================================================================ small helpers */
static unsigned C(int role) { return zt_th.col[role]; }
static unsigned mixc(unsigned a, unsigned b, int k)     /* a over b at k/256 */
{
    unsigned o = 0;
    for (int s = 0; s < 24; s += 8)
        o |= ((((a >> s & 255) * (unsigned)k + (b >> s & 255) * (256u - (unsigned)k)) >> 8) & 255) << s;
    return o;
}
static int U(void) { return zt_th.unit; }
static int fh(int f) { return zt_font[f].height; }
static int text_y(int f, int y, int h)                  /* the text's top for its cap height centred in h */
{
    int cap = (zt_font[f].baseline * 3 + 2) / 4;
    return y + (h + cap) / 2 - zt_font[f].baseline;
}
static void text(int f, int x, int y, unsigned fg, int bg, const char *s)
{
    zt_text(win, f, x, y, fg, bg, s, (int)strlen(s));
}
static int fit(int f, const char *s, int room)          /* bytes of s (whole characters) that fit in room */
{
    int n = (int)strlen(s);
    while (n > 0 && zt_textw(f, s, n) > room) {
        n--;
        while (n > 0 && ((u8)s[n] & 0xC0) == 0x80) n--;
    }
    return n;
}
static void text_fit(int f, int x, int y, int room, unsigned fg, int bg, const char *s)
{
    int n = fit(f, s, room), len = (int)strlen(s);
    if (n < len && room > zt_textw(f, "..", 2)) {  /* (D122: cut with "..", never hard: a wide bitmap face) */
        n = fit(f, s, room - zt_textw(f, "..", 2));
        zt_text(win, f, x, y, fg, bg, s, n);
        zt_text(win, f, x + zt_textw(f, s, n), y, fg, bg, "..", 2);
        return;
    }
    zt_text(win, f, x, y, fg, bg, s, n);
}
static int ci_has(const char *hay, const char *needle)  /* case-insensitive substring */
{
    for (; *hay; hay++) {
        int i = 0;
        while (needle[i] && hay[i] && tolower((u8)hay[i]) == tolower((u8)needle[i])) i++;
        if (!needle[i])
            return 1;
    }
    return !*needle;
}
static int root(void) { return sys_getuid() == 0; }
static int iabs(int v) { return v < 0 ? -v : v; }
static int prefix_ci(const char *s, const char *p)      /* s starts with p, case aside */
{
    for (; *p; s++, p++)
        if (tolower((u8)*s) != tolower((u8)*p))
            return 0;
    return 1;
}
static char *word(char *p, char *out, int cap)          /* the next word of p into out -> after it (0: none) */
{
    while (*p == ' ' || *p == '\t') p++;
    if (!*p)
        return 0;
    int n = 0;
    while (*p && *p != ' ' && *p != '\t' && *p != '\r') {
        if (n < cap - 1) out[n++] = *p;
        p++;
    }
    out[n] = 0;
    return p;
}
static int nums(const char *s, int *v, int n, char sep)  /* n numbers joined by sep ("800x600x16", "2026-12-14") */
{
    for (int i = 0; i < n; i++) {
        if (*s < '0' || *s > '9')
            return 0;
        v[i] = 0;
        while (*s >= '0' && *s <= '9')
            v[i] = v[i] * 10 + (*s++ - '0');
        if (i < n - 1 && *s++ != sep)
            return 0;
    }
    return 1;
}
/* a program's standard output (and errors) into buf (cap bytes, 0-ended) -> its exit status (sys_wait's), -errno */
static int run_out(char *const *av, char *buf, int cap)
{
    int p[2], n = 0;
    if (buf)
        buf[0] = 0;
    if (sys_pipe(p) < 0)
        return -EMFILE;
    int nul = sys_open("/dev/null", O_RDONLY);  /* (not the session's console: screenprefs takes a console on its
                                         * standard input for its text face and then leaves the desktop alone) */
    int io[3] = { nul, p[1], p[1] };
    int pid = sys_spawn(av[0], av, io);
    sys_close(p[1]);
    if (nul >= 0)
        sys_close(nul);
    if (pid < 0) {
        sys_close(p[0]);
        return pid;
    }
    char junk[256];
    for (;;) {
        int r = buf && n < cap - 1 ? sys_read(p[0], buf + n, (u32)(cap - 1 - n)) : sys_read(p[0], junk, sizeof junk);
        if (r <= 0)
            break;
        if (buf && n < cap - 1)
            n += r;
    }
    if (buf)
        buf[n] = 0;
    sys_close(p[0]);
    return sys_wait(pid);               /* (its exit status itself, as sh's $?) */
}
static int dirty = 3;                   /* (below: everything drawn again: 1 the sidebar, 2 the content) */
static struct zt_dmg dmg;               /* (D70 29) the parts to draw again: what changed, an expose's rectangles */
static void draw(void);
static char msg[120];                   /* the status line (the last action's outcome) */
static u32 msg_t;
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_t = sys_ticks();
    if (verbose)
        dprintf(1, "zenith-settings: %s\n", msg);
}

/* ================================================================ the panes and their rows */
enum { P_APPEAR, P_DISPLAY, P_KEYBOARD, P_MOUSE, P_TIME, P_SOUND, P_NETWORK, P_USERS, P_PASSWORDS, P_STARTUP, P_ABOUT,
       NP };
static const struct { const char *name, *icon, *words, *sub; } panes[NP] = {
    { "Appearance", "picture", "theme accent colour color wallpaper background picture font size text scale shadow "
      "drag outline look dark light", "The desktop's look: theme, colours, wallpaper, fonts" },
    { "Display", "screen", "screen mode size resolution depth bits card monitor", "The graphics card's picture" },
    { "Keyboard", "terminal", "keymap layout language repeat delay rate keys", "The keymap and the key repeat" },
    { "Mouse", "mouse", "pointer speed acceleration buttons left hand double click", "Speed, buttons, double-click" },
    { "Date & time", "info", "clock date time zone sntp ntp network time server sync week calendar hours seconds panel daylight saving summer dst battery rtc", "The clock, daylight saving, the time servers" },
    { "Sound", "sound", "audio volume beep speaker", "Paula's sound" },
    { "Network", "network", "ethernet ip address name host dns interface wifi", "The machine's name and its network" },
    { "Users", "home", "account password user group login", "Who uses this Amiga" },
    { "Passwords", "config", "keyring saved remembered password secret network share sudo sftp mail irc",
      "Passwords you chose to remember" },
    { "Startup", "program", "autostart login programs start session daemons services boot menu mouse button amigaos", "Programs started for you" },
    { "About", "zenith", "version processor cpu fpu mmu memory ram card graphics system", "This Amiga and Zenix" },
};
enum { RK_HEAD, RK_TEXT, RK_INFO, RK_CHOICE, RK_SPIN, RK_TOGGLE, RK_SLIDER, RK_SWATCH, RK_FIELD, RK_BUTTON, RK_THEMES,
       RK_SAMPLE, RK_TEST, RK_CLOCK, RK_BIG };
enum { I_NONE, I_THEME, I_ACCENT, I_WALLKIND, I_WALLCOL, I_WALLPATH, I_WALLFIT, I_UIFONT, I_UISIZE, I_MONOFONT,
       I_MONOSIZE, I_SAMPLE, I_SCALE, I_SHADOWS, I_DRAG, I_MODE, I_MODEAPPLY, I_KEYMAP, I_RDELAY, I_RRATE, I_KTRY,
       I_MSPEED, I_MACC, I_MBUTTONS, I_MDCLICK, I_MTEST, I_DATE, I_TIME, I_SETCLOCK, I_SNTP, I_SNTPNOW, I_BEEP,
       I_HOSTNAME, I_PASSWD, I_STARTADD, I_STARTDEL, I_UNDO, I_CLOCK,
       I_TZ, I_CDATE, I_CORDER, I_CHOURS, I_CSECS, I_CWEEK, I_WSTART,     /* (D73: the clock's) */
       I_KRDEL, I_KROLD, I_KRNEW,                                         /* (D75: the keyring's) */
       I_LOOK,                                                            /* (D112: zenith-look) */
       I_DST, I_RTCKEEP, I_SYNC, I_EVERY, I_WRTC,                         /* (D121: the time's) */
       I_BOOTCONF };
struct row {
    u8 kind, id, pane, idx;             /* idx: I_STARTDEL's entry */
    short y, h;                         /* placed in the pane's scrolled content */
    char label[48];
    char text[112];                     /* RK_TEXT, RK_INFO's value, RK_BUTTON's caption */
};
#define NROW 72
static struct row rows[NROW];
static int nrows, pane, focus = -1, top;     /* the rows shown; the focused one (-1 none); the content's scroll */
static int area;                        /* 0 the search box, 1 the panes, 2 the rows */
static char query[40];
static int hot_row = -1, hot_pane = -1;

/* ================================================================ the settings' state */
static struct zt_prefs P, P0;           /* now, and when the window opened (Undo) */
#define NTHEME 24                      /* (the built-in themes, and the user's; panel.c's too) */
static struct { char name[24], title[24]; unsigned col[6]; } th[NTHEME];   /* desktop, window, title, accent, text, panel */
static int nth;
static const unsigned accents[9] = { ZT_THEMES, 0x2F6FDB, 0x1FB8A6, 0x2E9E5B, 0xE8892A, 0xD2453C, 0xD6409F, 0x7E57C2,
                                     0x5B6672 };
static const unsigned wallcols[8] = { 0x5B7A99, 0x22324A, 0x4A6FA5, 0x1F5F5B, 0x2F5233, 0x4B2E4F, 0x23262B, 0xC9B79C };
#define NFONT 16
static char fonts[NFONT][24], monos[NFONT][24];
static int nfonts, nmonos;
static const u8 usizes[] = { 10, 11, 12, 13, 14, 15, 16, 18, 20 }, msizes[] = { 8, 10, 11, 12, 13, 14, 16, 18, 20 };
static char wpath[128];
/* the display */
#define NMODE 64
static struct { u16 w, h; u8 bits, cur; } modes[NMODE];
static int nmodes, mode_sel, mode_old = -1, revert_at;  /* revert_at: the tick the old size comes back (0: none) */
static int out_w, out_h;                /* the output's own size (the Pi's HDMI; 0 not known) */
static char cardline[80];
/* the keyboard */
#define NKM 16
static char kms[NKM][8], kmtitle[NKM][32];
static int nkms, km_cur, rdelay = 500, rrate = 33;
static char ktry[64];
/* the mouse */
static struct dpymouse ms, ms0;
static int ms_ok;
static const u16 speeds[] = { 25, 33, 50, 67, 75, 100, 125, 150, 200, 250, 300, 400, 600, 800 };
#define NSPEED (int)(sizeof speeds / sizeof speeds[0])
static int dc_state;                    /* the double-click test: 0 waiting, 1 clicked, 2 a double click seen */
static u32 dc_t;
/* date and time */
static char fdate[16], ftime[8], fsntp[128], fhost[32], fadd[96];
/* D75: the keyring's entries as listed (service, user, host; never a password), the old password's field */
#define NKR 256                         /* the keyring's entries at most (version 2, D110) */
static struct krent { char svc[32], user[64], host[64]; } *kr;  /* (NKR of them, taken at the first read: 40 KB) */
static int nkr;
static char fkrold[256];               /* (a password up to 255 bytes, as login's limit allows) */
static void kr_wipe_field(void) { volatile char *v = fkrold; for (u32 i = 0; i < sizeof fkrold; i++) v[i] = 0; }
static void kr_read(void)
{
    nkr = 0;
    if (!kr && !(kr = malloc(NKR * sizeof *kr))) return;
    char *b = malloc(ZKR_LISTMAX);
    if (!b) return;
    if (zkr_list(b, ZKR_LISTMAX) > 0)
        for (char *l = b, *e; *l && nkr < NKR; l = e) {
            if ((e = strchr(l, '\n'))) *e++ = 0;
            else e = l + strlen(l);
            char *t1 = strchr(l, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : 0;
            if (!t2) continue;
            *t1 = *t2 = 0;
            snprintf(kr[nkr].svc, sizeof kr[0].svc, "%s", l);
            snprintf(kr[nkr].user, sizeof kr[0].user, "%s", t1 + 1);
            snprintf(kr[nkr].host, sizeof kr[0].host, "%s", t2 + 1);
            nkr++;
        }
    free(b);
}
static struct zc_cfg CC;                /* D73: the clock's settings (zclock.h), read with the pane */
static struct zc_cfg MC;                /* D121: the machine's (/etc/clock): its zone, daylight saving, battery clock */
static struct sntp_conf SC;             /* D121: /etc/sntp */
static const unsigned char everyh[6] = { 0, 1, 3, 6, 12, 24 };
/* the field being edited (its buffer and room), and its cursor */
static char *ebuf;
static int ecap, ecur, eall;            /* (eall: its whole text chosen by Ctrl-A, as the kit's fields) */
static int qall;                        /* the search box's text chosen by Ctrl-A */

/* ---------------------------------------------------------------- reading what is there */
static void themes_read(void)
{
    char **names;
    nth = 0;
    const char *h = getenv("HOME");
    char dirs[3][120];                  /* (D112 step 8: the user's themes folder first) */
    snprintf(dirs[0], sizeof dirs[0], "%s/.local/share/zenith/themes", h ? h : "/nonexistent");
    snprintf(dirs[1], sizeof dirs[1], "%s/.config/zenith/themes", h ? h : "/nonexistent");
    strcpy(dirs[2], "/usr/share/themes");
    for (int d = 0; d < 3; d++) {
        int n = dir_list(dirs[d], &names);
        for (int i = 0; i < n && nth < NTHEME; i++) {
            int dup = 0;
            for (int k = 0; k < nth; k++)
                dup |= !strcmp(th[k].name, names[i]);
            static struct zt_theme t;
            if (dup || strlen(names[i]) >= 24 || zt_theme_read(&t, names[i], 2) < 0)
                continue;
            strcpy(th[nth].name, names[i]);
            snprintf(th[nth].title, sizeof th[nth].title, "%s", t.title);
            th[nth].col[0] = t.wallkind == 1 ? t.wall[0] : t.col[ZC_DESKTOP];
            th[nth].col[1] = t.col[ZC_WINDOW];
            th[nth].col[2] = t.col[ZC_TITLE_A];
            th[nth].col[3] = t.acc0;
            th[nth].col[4] = t.col[ZC_TEXT];
            th[nth].col[5] = t.col[ZC_TTEXT_A];
            nth++;
        }
        if (n >= 0)
            dir_free(names, n);
    }
}
static void fonts_read(void)
{
    char **names;
    nfonts = nmonos = 0;
    static const char *const dirs[2] = { "/usr/share/fonts/truetype", "/usr/share/fonts/amiga" };
    for (int d = 0; d < 2; d++) {
        int n = dir_list(dirs[d], &names);
        for (int i = 0; i < n; i++) {
            int l = (int)strlen(names[i]);
            const char *ext = d ? ".font" : ".ttf";
            int el = (int)strlen(ext);
            if (l <= el || l - el >= 24 || strcmp(names[i] + l - el, ext))
                continue;
            names[i][l - el] = 0;
            int mono = d || strstr(names[i], "mono") != 0;      /* (an Amiga font may be either: listed in both) */
            if (nfonts < NFONT && (!mono || d))
                strcpy(fonts[nfonts++], names[i]);
            if (nmonos < NFONT && mono)
                strcpy(monos[nmonos++], names[i]);
        }
        if (n >= 0)
            dir_free(names, n);
    }
    if (!nfonts) strcpy(fonts[nfonts++], "go");
    if (!nmonos) strcpy(monos[nmonos++], "go-mono");
}
static void modes_read(void)
{
    static char out[2048];
    char *av[] = { "/bin/screenprefs", "-l", 0 };
    nmodes = 0;
    mode_sel = 0;
    cardline[0] = 0;
    if (run_out(av, out, sizeof out) < 0)
        return;
    for (char *l = out, *e; l && *l; l = e) {       /* "desktop-card 800x600x16 (live) *" */
        if ((e = strchr(l, '\n'))) *e++ = 0;
        int ll = (int)strlen(l), cur = ll > 2 && l[ll - 1] == '*' && l[ll - 2] == ' ';   /* (screenprefs: " *" at the end) */
        char *p = strstr(l, "desktop-card ");
        int v[3];
        if (!p || nmodes >= NMODE || !nums(p + 13, v, 3, 'x'))
            continue;
        modes[nmodes].w = (u16)v[0];
        modes[nmodes].h = (u16)v[1];
        modes[nmodes].bits = (u8)v[2];
        modes[nmodes].cur = (u8)cur;
        if (cur)
            mode_sel = nmodes;
        nmodes++;
    }
    struct dpycard c;
    memset(&c, 0, sizeof c);
    c.size = sizeof c;
    int have = dpy_card(&c, 0) == 0;
    out_w = have ? c.ow : 0;
    out_h = have ? c.oh : 0;
    for (int i = 0; have && i < nmodes; i++) {  /* (in effect is the card's now; screenprefs' * is the saved one) */
        modes[i].cur = modes[i].w == c.w && modes[i].h == c.h && modes[i].bits == c.bits;
        if (modes[i].cur)
            mode_sel = i;
    }
    if (have && (c.flags & DPYCF_PI) && out_w && out_h) {      /* the Pi's HDMI: its whole halves and thirds too (any
                                         * size is the Pi's; a whole factor stays sharp: the HVS stretches by it) */
        int nb = 16;
        for (int i = 0; i < nmodes; i++)
            if (modes[i].w == out_w && modes[i].h == out_h)
                nb = modes[i].bits;
        for (int k = 2; k <= 3; k++) {
            int w = out_w / k, h = out_h / k, dup = 0;
            for (int i = 0; i < nmodes; i++)
                dup |= modes[i].w == w && modes[i].h == h;
            if (dup || w < 320 || h < 256 || nmodes >= NMODE)
                continue;
            modes[nmodes].w = (u16)w;
            modes[nmodes].h = (u16)h;
            modes[nmodes].bits = (u8)nb;
            modes[nmodes].cur = 0;
            nmodes++;
        }
        for (int i = 1; i < nmodes; i++)        /* (by area again, as screenprefs lists them) */
            for (int j = i; j > 0 && (u32)modes[j - 1].w * modes[j - 1].h > (u32)modes[j].w * modes[j].h; j--) {
                u16 tw = modes[j].w, th = modes[j].h;
                u8 tb = modes[j].bits, tc = modes[j].cur;
                modes[j] = modes[j - 1];
                modes[j - 1].w = tw, modes[j - 1].h = th, modes[j - 1].bits = tb, modes[j - 1].cur = tc;
            }
        for (int i = 0; i < nmodes; i++)
            if (modes[i].cur)
                mode_sel = i;
    }
    int known = !have;
    for (int i = 0; i < nmodes; i++)
        known |= modes[i].cur;
    if (!known && c.w && c.h) {         /* the size now is not a listed one: listed too, it is what a revert goes back to */
        int i = nmodes < NMODE ? nmodes++ : NMODE - 1;
        modes[i].w = c.w, modes[i].h = c.h, modes[i].bits = (u8)c.bits, modes[i].cur = 1;
        mode_sel = i;
    }
    if (have)
        snprintf(cardline, sizeof cardline, "%u x %u, %u bits%s", c.w, c.h, c.bits,
                 c.flags & DPYCF_LIVE ? "" : " (its size counts from the next start)");
    else if (zt_caps.size)
        snprintf(cardline, sizeof cardline, "%u x %u, %u bits", zt_caps.w, zt_caps.h, zt_caps.bits);
}
static void keymaps_read(void)
{
    static char out[1024];
    char *av[] = { "/bin/keymap", "-l", 0 };
    nkms = 0;
    if (run_out(av, out, sizeof out) >= 0)
        for (char *l = out, *e; l && *l && nkms < NKM; l = e) {    /* "* sv       Swedish and Finnish" */
            if ((e = strchr(l, '\n'))) *e++ = 0;
            if (strlen(l) < 4)
                continue;
            char nm[16];
            if (!word(l + 2, nm, sizeof nm) || strlen(nm) >= 8)
                continue;
            if (l[0] == '*')
                km_cur = nkms;
            strcpy(kms[nkms], nm);
            const char *t = l + 2 + strlen(nm);
            while (*t == ' ') t++;
            snprintf(kmtitle[nkms], sizeof kmtitle[0], "%s", t);
            nkms++;
        }
    struct ukeymap k;
    memset(&k, 0, sizeof k);
    k.size = sizeof k;
    if (sys_conkeymap(&k, KMAP_GET) == 0) {
        rdelay = k.delay * 10;
        rrate = (100 + k.rate / 2) / k.rate;
    }
}
static char *zones[100];                /* the names /lib/zones offers */
static int nzones;
static int zone_each(void *u, const char *n)
{
    (void)u;
    if (nzones == 100 || !(zones[nzones] = strdup(n))) return 1;
    nzones++;
    return 0;
}
static int tz_row(void)                 /* CC's zone among them, nzones when it is not */
{
    if (!nzones) zc_zone_names(zone_each, 0);
    for (int i = 0; i < nzones; i++)
        if (!strcmp(zones[i], CC.tzname)) return i;
    return nzones;
}
static void time_fields(void)
{
    zc_cfg_saved(&CC);                  /* (D73: the fields are the clock's zone's local time) */
    zc_t l = zc_tolocal(&CC.tz, sys_time());
    long day = zc_day(l), sec = (long)(l - (zc_t)day * 86400);
    int y, mo, d;
    zc_civil(day, &y, &mo, &d);
    snprintf(fdate, sizeof fdate, "%04d-%02d-%02d", y, mo, d);
    snprintf(ftime, sizeof ftime, "%02d:%02d", (int)(sec / 3600), (int)(sec / 60 % 60));
    zc_cfg_default(&MC);                /* (D121: the machine's) */
    zc_cfg_file(&MC, ZC_CLOCKFILE, 0);
    char *f = zslurp("/etc/sntp", 4096, 0);
    sntp_conf_parse(&SC, f ? f : "", f ? strlen(f) : 0, 0, 0);
    free(f);
    fsntp[0] = 0;
    for (int i = 0; i < SC.n; i++)
        snprintf(fsntp + strlen(fsntp), sizeof fsntp - strlen(fsntp), "%s%s", i ? " " : "", SC.host[i]);
    int fd = sys_open("/etc/hostname", O_RDONLY), n = fd < 0 ? 0 : sys_read(fd, fhost, sizeof fhost - 1);
    if (fd >= 0) sys_close(fd);
    fhost[n > 0 ? n : 0] = 0;
    char *nl = strchr(fhost, '\n');
    if (nl) *nl = 0;
}

/* ---------------------------------------------------------------- applying (live, and kept) */
static void session_hup(void)           /* the session reads its settings again (zenith.c's SIGHUP) */
{
    struct uproc pr;
    int n = 0;
    for (u32 i = 0; i < 128; i++)
        if (sys_procinfo(i, &pr) >= 0 && pr.pid && !strcmp(pr.name, "zenith") && sys_killsig((int)pr.pid, SIGHUP) == 0)
            n++;
    if (!n && verbose)
        dprintf(1, "zenith-settings: no session to tell (the settings count from the next one)\n");
}
static void prefs_save(const char *key)
{
    char l[ZT_NSTART + 2][128];
    const char *lines[ZT_NSTART + 2];
    int n = 0;
    if (!strcmp(key, "theme"))
        snprintf(l[n++], 128, "theme %s", P.theme);
    else if (!strcmp(key, "accent")) {
        if (P.accent != ZT_THEMES)
            snprintf(l[n++], 128, "accent #%06X", P.accent);
    } else if (!strcmp(key, "wallpaper")) {
        static const char *const fits[4] = { "fill", "fit", "centre", "tile" };
        if (P.wallkind == 1)
            snprintf(l[n++], 128, "wallpaper colour #%06X", P.wallcol);
        else if (P.wallkind == 2)
            snprintf(l[n++], 128, "wallpaper picture %s %s", P.wallpath, fits[P.wallfit & 3]);
    } else if (!strcmp(key, "font-ui")) {
        if (P.font[0].name[0])
            snprintf(l[n++], 128, "font-ui %s %d", P.font[0].name, P.font[0].size);
    } else if (!strcmp(key, "font-mono")) {
        if (P.font[1].name[0])
            snprintf(l[n++], 128, "font-mono %s %d", P.font[1].name, P.font[1].size);
    } else if (!strcmp(key, "scale"))
        snprintf(l[n++], 128, "scale %s", P.q == 4 ? "2" : P.q == 3 ? "1.5" : P.q == 2 ? "1" : "auto");
    else if (!strcmp(key, "shadows"))
        snprintf(l[n++], 128, "shadows %s", P.shadows ? "yes" : "no");
    else if (!strcmp(key, "drag"))
        snprintf(l[n++], 128, "drag %s", P.drag == 1 ? "outline" : P.drag == 0 ? "whole" : "auto");
    else if (!strcmp(key, "start"))
        for (int i = 0; i < P.nstart; i++)
            snprintf(l[n++], 128, "start %.100s", P.start[i]);
    for (int i = 0; i < n; i++)
        lines[i] = l[i];
    int r = zt_settings_lines(&key, 1, lines, n);
    if (r < 0)
        say("~/.config/zenith/settings: %s", zstrerror(r) ? zstrerror(r) : "cannot be written");
    else if (strcmp(key, "start"))
        session_hup();
}
static void clock_save(int bit)          /* D73: the clock's line of this bit written, the session told */
{
    char l[80];
    const char *key = zc_keys[0], *lines[1] = { l };
    for (int i = 0; i < ZC_NKEYS; i++)
        if (bit == 1 << i)
            key = zc_keys[i];
    zc_cfg_out(&CC, bit, l, sizeof l);
    int r = zt_settings_lines(&key, 1, lines, 1);
    if (r < 0)
        say("~/.config/zenith/settings: %s", zstrerror(r) ? zstrerror(r) : "cannot be written");
    else
        session_hup();
}
/* D121: a line of /etc/clock (root's): the machine's zone and daylight saving follow root's choice, the battery clock */
static void machine_save(int bit)
{
    char l[80];
    const char *key = zc_keys[0], *lines[1] = { l };
    for (int i = 0; i < ZC_NKEYS; i++)
        if (bit == 1 << i)
            key = zc_keys[i];
    if (bit == ZCK_TZ || bit == ZCK_DST) {
        snprintf(MC.tzname, sizeof MC.tzname, "%s", CC.tzname);
        MC.dst = CC.dst;
    }
    zc_cfg_out(&MC, bit, l, sizeof l);
    if (cfg_set(ZC_CLOCKFILE, &key, lines, 1) < 0)
        say("%s: cannot be written", ZC_CLOCKFILE);
}
/* D121: /etc/sntp's lines from SC (the servers, when `servers` is set, from the field) -> 0, -1 (said) */
static int sntp_save(int servers)
{
    char sv[4 * 264], l[3][40];
    const char *keys[4] = { "sync", "every", "write-battery-clock", "server" }, *lines[4] = { l[0], l[1], l[2], sv };
    snprintf(l[0], 40, "sync %s", SC.sync ? "on" : "off");
    snprintf(l[1], 40, "every %d", SC.every);
    snprintf(l[2], 40, "write-battery-clock %s", SC.wrtc ? "yes" : "no");
    sv[0] = 0;
    for (int i = 0; i < SC.n; i++)
        snprintf(sv + strlen(sv), sizeof sv - strlen(sv), "%sserver %s", i ? "\n" : "", SC.host[i]);
    if (cfg_set("/etc/sntp", keys, lines, servers && SC.n ? 4 : 3) < 0) {
        say("/etc/sntp: cannot be written");
        return -1;
    }
    return 0;
}
static void mouse_save(void)
{
    if (!ms_ok)
        return;
    if (dpy_call(DPY_MOUSE, (unsigned)&ms, DPYMO_SET, 0, 0) < 0)
        say("the mouse: refused");
    char path[ZPATH_MAX], l[6][40];
    int a = 0;
    for (int i = 0; i < 4; i++)
        if (ms.thresh == mf_acc_thresh[i] && ms.mult == mf_acc_mult[i])
            a = i;
    snprintf(l[0], 40, "speed %u", ms.speed);
    snprintf(l[1], 40, "acceleration %s", mf_acc_name[a]);
    snprintf(l[2], 40, "threshold %u", ms.thresh);
    snprintf(l[3], 40, "multiplier %u", ms.mult);
    snprintf(l[4], 40, "buttons %s", ms.flags & DPYMF_SWAP ? "swapped" : "normal");
    snprintf(l[5], 40, "doubleclick %u", ms.dclick);
    static const char *const keys[6] = { "speed", "acceleration", "threshold", "multiplier", "buttons", "doubleclick" };
    const char *lines[6] = { l[0], l[1], l[2], l[3], l[4], l[5] };
    if (!dpy_mousepath("mouse", path, !root()) || cfg_set(path, keys, lines, 6) < 0)
        say("the mouse's file: %s", zwhy("cannot be written"));
}
static void keyboard_apply(int map)
{
    char a1[16], a2[16], *av[8];
    int n = 0;
    av[n++] = "/bin/keymap";
    av[n++] = "-s";
    if (map) {
        av[n++] = kms[km_cur];
    } else {
        snprintf(a1, sizeof a1, "%d", rdelay);
        snprintf(a2, sizeof a2, "%d", rrate);
        av[n++] = "repeat";
        av[n++] = a1;
        av[n++] = a2;
    }
    av[n] = 0;
    char out[160];
    int r = run_out(av, out, sizeof out);
    char *nl = strchr(out, '\n');
    if (nl) *nl = 0;
    say("%s", r == 0 ? (map ? "keymap set and saved in /etc/keymap" : "key repeat set and saved in /etc/keymap") :
        out[0] ? out : "keymap could not be run");
}
static int mode_apply(int i, int keep_old)      /* 1: that is the size now */
{
    char sz[24], *av[] = { "/bin/screenprefs", "-W", "-y", "desktop-card", sz, 0 };   /* (-W: the desktop's face) */
    snprintf(sz, sizeof sz, "%ux%ux%u", modes[i].w, modes[i].h, modes[i].bits);
    char out[160];
    int r = run_out(av, out, sizeof out);
    if (r != 0) {
        char *nl = strchr(out, '\n');
        if (nl) *nl = 0;
        say("%s", out[0] ? out : "the size could not be set");
        return 0;
    }
    for (int k = 0; k < nmodes; k++)    /* (the size now: for the next choice and its revert) */
        modes[k].cur = k == i;
    if (keep_old) {
        revert_at = (int)sys_ticks() + 1500;    /* (15 s: a monitor that cannot show it stays dark meanwhile) */
        say("The new size. Keep it? Back to the old one in 15 seconds");
    }
    return 1;
}
static void mode_keep(int keep)
{
    if (!revert_at)
        return;
    revert_at = 0;
    if (!keep) {                        /* (never saved: nobody said it can be seen) */
        if (mode_old < 0)
            say("The size before is not known: pick one");
        else if (mode_apply(mode_old, 0)) {
            mode_sel = mode_old;
            say("The size before is back");
        }
    } else if (root()) {                /* kept: saved for the next start (root: /etc/screen) */
        char sz[24], *av[] = { "/bin/screenprefs", "-W", "-s", "-y", "desktop-card", sz, 0 };
        snprintf(sz, sizeof sz, "%ux%ux%u", modes[mode_sel].w, modes[mode_sel].h, modes[mode_sel].bits);
        run_out(av, 0, 0);
        say("Kept, and saved in /etc/screen");
    } else
        say("Kept until you log out (only root saves the card's size)");
    mode_old = -1;
}

/* ---------------------------------------------------------------- the rows of a pane */
static struct row *add(int kind, int id, const char *label, const char *txt)
{
    if (nrows >= NROW)
        return &rows[NROW - 1];
    struct row *r = &rows[nrows++];
    memset(r, 0, sizeof *r);
    r->kind = (u8)kind;
    r->id = (u8)id;
    r->pane = (u8)pane;
    snprintf(r->label, sizeof r->label, "%s", label ? label : "");
    snprintf(r->text, sizeof r->text, "%s", txt ? txt : "");
    return r;
}
static void amount(char o[16], u32 kb)          /* memory in words a person reads: KB up to 10 MB, MB up to 1 GB, then GB */
{
    if (kb >= 1u << 20) snprintf(o, 16, "%u.%u GB", kb >> 20, (kb >> 10 & 1023) * 10 >> 10);
    else snprintf(o, 16, kb >= 10240 ? "%u MB" : "%u KB", kb >= 10240 ? kb >> 10 : kb);
}
static void build_pane(int p)
{
    char b[112];
    int save = pane;
    pane = p;
    switch (p) {
    case P_APPEAR:
        add(RK_HEAD, 0, "Theme", 0);
        add(RK_THEMES, I_THEME, "Theme", 0);
        add(RK_SWATCH, I_ACCENT, "Accent colour", 0);
        add(RK_HEAD, 0, "Wallpaper", 0);
        add(RK_CHOICE, I_WALLKIND, "Wallpaper", 0);
        if (P.wallkind == 1)
            add(RK_SWATCH, I_WALLCOL, "Colour", 0);
        if (P.wallkind == 2) {
            add(RK_FIELD, I_WALLPATH, "Picture", 0);
            add(RK_CHOICE, I_WALLFIT, "Placement", 0);
        }
        add(RK_HEAD, 0, "Text", 0);
        add(RK_SPIN, I_UIFONT, "Font", 0);
        add(RK_SPIN, I_UISIZE, "Size", 0);
        add(RK_SPIN, I_MONOFONT, "Terminal font", 0);
        add(RK_SPIN, I_MONOSIZE, "Terminal size", 0);
        add(RK_SAMPLE, I_SAMPLE, "", 0);
        add(RK_HEAD, 0, "Windows", 0);
        add(RK_CHOICE, I_SCALE, "Interface scale", 0);
        add(RK_TOGGLE, I_SHADOWS, "Soft shadows", 0);
        add(RK_CHOICE, I_DRAG, "Moving windows", 0);
        add(RK_BUTTON, I_LOOK, "", "More look settings");
        add(RK_BUTTON, I_UNDO, "", "Undo this pane's changes");
        break;
    case P_DISPLAY:
        add(RK_INFO, 0, "Screen", cardline[0] ? cardline : "the chipset's (Zenith needs a graphics card)");
        add(RK_HEAD, 0, "Size", 0);
        if (nmodes) {
            add(RK_SPIN, I_MODE, "Size and colours", 0);
            add(RK_BUTTON, I_MODEAPPLY, "", revert_at ? "Keep this size" : "Use this size");
            add(RK_TEXT, 0, "", "A new size asks to be kept: without an answer the size before comes back in 15 "
                "seconds.");
            if (out_w)
                add(RK_TEXT, 0, "", "The screen's own size is the sharpest; another is stretched to fill it.");
        } else
            add(RK_TEXT, 0, "", "This card lists no other sizes (screenprefs -l).");
        add(RK_TEXT, 0, "", root() ? "Kept sizes are saved in /etc/screen for the next start." :
            "Only root saves the card's size; yours lasts until you log out.");
        break;
    case P_KEYBOARD:
        add(RK_SPIN, I_KEYMAP, "Keymap", 0);
        add(RK_SLIDER, I_RDELAY, "Repeat delay", 0);
        add(RK_SLIDER, I_RRATE, "Repeat rate", 0);
        add(RK_FIELD, I_KTRY, "Try it", 0);
        add(RK_TEXT, 0, "", root() ? "The keyboard is the machine's: every console and the desktop. Saved in /etc/keymap."
            : "The keyboard is the machine's: only root changes it (keymap -s).");
        break;
    case P_MOUSE:
        add(RK_SLIDER, I_MSPEED, "Speed", 0);
        add(RK_CHOICE, I_MACC, "Acceleration", 0);
        add(RK_CHOICE, I_MBUTTONS, "Buttons", 0);
        add(RK_SLIDER, I_MDCLICK, "Double-click", 0);
        add(RK_TEST, I_MTEST, "", 0);
        add(RK_TEXT, 0, "", root() ? "Saved in /etc/zdesk/mouse (every user without a file of their own)."
            : "Saved in ~/.config/zdesk/mouse, as mouseprefs does.");
        add(RK_BUTTON, I_UNDO, "", "Undo this pane's changes");
        break;
    case P_TIME:
        add(RK_CLOCK, I_CLOCK, "", 0);
        add(RK_SPIN, I_TZ, "Time zone", 0);
        add(RK_CHOICE, I_DST, "Daylight saving", 0);
        if (root())
            add(RK_TEXT, 0, "", "Yours, and the machine's: its battery clock and every user without a zone of their own.");
        else {
            static char mz[112];
            snprintf(mz, sizeof mz, "Yours; the machine's own zone is root's choice: %s.", MC.tzname);
            add(RK_TEXT, 0, "", mz);
        }
        add(RK_HEAD, 0, "The panel's clock", 0);
        add(RK_CHOICE, I_CDATE, "Show the date", 0);
        add(RK_CHOICE, I_CORDER, "Day and month", 0);
        add(RK_CHOICE, I_CHOURS, "Clock", 0);
        add(RK_TOGGLE, I_CSECS, "Seconds", 0);
        add(RK_TOGGLE, I_CWEEK, "Week number", 0);
        add(RK_CHOICE, I_WSTART, "Week starts on", 0);
        add(RK_HEAD, 0, "Set the clock", 0);
        add(RK_FIELD, I_DATE, "Date", 0);
        add(RK_FIELD, I_TIME, "Time", 0);
        add(RK_BUTTON, I_SETCLOCK, "", "Set the clock");
        add(RK_HEAD, 0, "Battery clock", 0);
        add(RK_CHOICE, I_RTCKEEP, "It keeps", 0);
        add(RK_TEXT, 0, "", "Local time is AmigaOS's way: Zenix turns it into UTC at the start (man hwclock).");
        add(RK_HEAD, 0, "Time servers", 0);
        add(RK_TOGGLE, I_SYNC, "Set from the network", 0);
        add(RK_FIELD, I_SNTP, "Servers", 0);
        add(RK_SPIN, I_EVERY, "Every", 0);
        add(RK_TOGGLE, I_WRTC, "Write the battery clock", 0);
        add(RK_BUTTON, I_SNTPNOW, "", "Sync now");
        add(RK_TEXT, 0, "", root() ? "Up to four servers, spaces between: the first that answers sets the clock (man sntp)." :
            "Only root changes the machine's clock and its time servers.");
        break;
    case P_SOUND:
        add(RK_INFO, 0, "Output", "Paula, four 8-bit channels (sndd)");
        add(RK_TEXT, 0, "", "Zenix has no sound settings yet: each program plays at its own volume (play -v, modplay).");
        add(RK_BUTTON, I_BEEP, "", "Play a test sound");
        break;
    case P_NETWORK: {
        add(RK_FIELD, I_HOSTNAME, "Machine's name", 0);
        static char out[1024];
        char *av[] = { "/bin/ifconfig", 0 };
        add(RK_HEAD, 0, "Interfaces", 0);
        int any = 0;
        if (run_out(av, out, sizeof out) >= 0)
            for (char *l = out, *e; l && *l; l = e) {
                if ((e = strchr(l, '\n'))) *e++ = 0;
                if (*l) { add(RK_TEXT, 0, "", l); any = 1; }
            }
        if (!any)
            add(RK_TEXT, 0, "", "No network interface is up.");
        char *f = zslurp("/etc/resolv.conf", 2048, 0);
        int ns = 0;
        for (char *l = f, *e; l && *l; l = e) {
            if ((e = strchr(l, '\n'))) *e++ = 0;
            char a[16], v[64], *q = word(l, a, sizeof a);
            if (q && word(q, v, sizeof v) && !strcmp(a, "nameserver"))
                add(RK_INFO, 0, ns++ ? "" : "Name servers", v);
        }
        free(f);
        add(RK_TEXT, 0, "", "Interfaces are set in /etc/network/interfaces (man ifup).");
        break;
    }
    case P_USERS: {
        struct ustat st;
        (void)st;
        char *f = zslurp("/etc/passwd", 16384, 0);
        int me = (int)sys_getuid();
        add(RK_HEAD, 0, "Accounts", 0);
        for (char *l = f, *e; l && *l; l = e) {
            if ((e = strchr(l, '\n'))) *e++ = 0;
            char *w[7];
            int n = 0;
            for (char *q = l; n < 7; n++) {
                w[n] = q;
                char *c = strchr(q, ':');
                if (!c) { n++; break; }
                *c = 0;
                q = c + 1;
            }
            if (n < 7)
                continue;
            int uid = atoi(w[2]);
            if (uid != 0 && uid < 1000)
                continue;
            snprintf(b, sizeof b, "%s%s, %s", uid == me ? "you: " : "", w[5], w[6]);
            add(RK_INFO, 0, w[0], b);
        }
        free(f);
        add(RK_BUTTON, I_PASSWD, "", "Change your password");
        break;
    }
    case P_PASSWORDS: {                 /* D75 (docs/d75-keyring.md 5) */
        int st = zkr_state(-1);
        add(RK_TEXT, 0, "", "Kept encrypted, opened with your login password when you log in.");
        add(RK_TEXT, 0, "", "A saved password itself is never shown.");
        add(RK_INFO, 0, "Keyring", st == KRS_OPEN ? "open" : st == KRS_STALE ? "locked: made with an older password" :
            st == KRS_LOCKED ? (zkr_exists() ? "locked (log in with your password to open it)" : "empty") :
            "no keyring service");
        if (st == KRS_STALE) {
            add(RK_TEXT, 0, "", "Your login password was changed some other way:");
            add(RK_TEXT, 0, "", "the keyring still needs the old one. Type it to keep");
            add(RK_TEXT, 0, "", "the saved passwords, or start a new, empty keyring.");
            add(RK_FIELD, I_KROLD, "Old password", 0);
            add(RK_BUTTON, I_KRNEW, "", "Start a new keyring");
            break;
        }
        if (st != KRS_OPEN)
            break;
        kr_read();
        add(RK_HEAD, 0, "Saved", 0);
        for (int i = 0; i < nkr; i++) {
            if (nrows >= NROW - 1) {    /* (the page's rows are full: said, the rest in the terminal) */
                snprintf(b, sizeof b, "%d more: keyring list shows them all", nkr - i);
                add(RK_TEXT, 0, "", b);
                break;
            }
            snprintf(b, sizeof b, "%s: %s%s%s", kr[i].svc, kr[i].user, kr[i].user[0] ? "@" : "", kr[i].host);
            struct row *r = add(RK_BUTTON, I_KRDEL, b, "Remove");
            r->idx = (u8)i;             /* (NKR 256: 0-255 fit) */
        }
        if (!nkr)
            add(RK_TEXT, 0, "", "Nothing saved yet: tick \"Remember the password\" when asked.");
        if (verbose)                    /* (the count only: no service, user or host on the output) */
            dprintf(1, "zenith-settings: keyring open, %d saved\n", nkr);
        break;
    }
    case P_STARTUP:
        add(RK_HEAD, 0, "When you log in: programs", 0);
        for (int i = 0; i < P.nstart; i++) {
            struct row *r = add(RK_BUTTON, I_STARTDEL, P.start[i], "Remove");
            r->idx = (u8)i;
        }
        if (!P.nstart)
            add(RK_TEXT, 0, "", "(none)");
        if (P.nstart < ZT_NSTART)
            add(RK_FIELD, I_STARTADD, "Add a command", 0);
        {
            char *f = zslurp("/etc/daemons", 4096, 0);
            int any = 0;
            for (char *l = f, *e; l && *l; l = e) {
                if ((e = strchr(l, '\n'))) *e++ = 0;
                while (*l == ' ') l++;
                if (!*l || *l == '#')
                    continue;
                if (!any++)
                    add(RK_HEAD, 0, "When the Amiga starts: services", 0);
                add(RK_TEXT, 0, "", l);
            }
            free(f);
            if (!any) {
                add(RK_HEAD, 0, "When the Amiga starts: services", 0);
                add(RK_TEXT, 0, "", "(none)");
            }
        }
        add(RK_HEAD, 0, "AmigaOS or Zenix", 0);
        add(RK_TEXT, 0, "", "What starts by itself, and what a mouse button held at power-on starts.");
        add(RK_BUTTON, I_BOOTCONF, "", "Boot menu...");
        break;
    case P_ABOUT: {
        struct uupdate u;
        memset(&u, 0, sizeof u);
        add(RK_BIG, 0, "Zenix", sys_update(UPD_INFO, (u32)&u, sizeof u) == 0 ? (u.kver[15] = 0, u.kver) : "");
        u32 zi[8];
        memset(zi, 0, sizeof zi);
        sys_machine(zi, 8);
        u32 at = zi[UZI_ATTN];
        const char *cpu = at & UZA_68060 ? "68060" : at & UZA_68040 ? "68040" : at & UZA_68030 ? "68030" : at & UZA_68020 ? "68020" : "68000";
        snprintf(b, sizeof b, "%s%s", cpu, zi[UZI_MACHINE] & UZI_EMU68 ? " (Emu68 on a PiStorm)" : "");
        add(RK_INFO, 0, "Processor", b);
        add(RK_INFO, 0, "Maths", at & UZA_FPU40 ? "the 68040/060's own FPU" : at & UZA_68882 ? "68882" : at & UZA_68881 ? "68881" :
            "none (in software)");
        u32 mi[5];
        int prot = sys_meminfo5(mi) == 0 ? (int)mi[4] : 0;
        add(RK_INFO, 0, "Protection", prot == 2 ? "full (the MMU guards every program)" : prot == 1 ?
            "the MMU guards the kernel" : "none (no MMU used)");
        char mc[16], mf[16], mr[16];
        amount(mc, zi[UZI_CHIP] >> 10);
        amount(mf, zi[UZI_FAST] >> 10);
        amount(mr, (zi[UZI_CHIPFREE] >> 10) + (zi[UZI_FASTFREE] >> 10));
        snprintf(b, sizeof b, "%s chip, %s fast (%s free)", mc, mf, mr);
        add(RK_INFO, 0, "Memory", b);
        snprintf(b, sizeof b, "%s, Zenith's display server", cardline[0] ? cardline : "the chipset");
        add(RK_INFO, 0, "Graphics", b);
        snprintf(b, sizeof b, "%s", zt_th.title);
        add(RK_INFO, 0, "Theme", b);
        add(RK_TEXT, 0, "", "Zenix is free software (GPL-2.0-only). Zenith's art and fonts: see /usr/share/licenses.");
        break;
    }
    }
    pane = save;
}
static int focusable(const struct row *r) { return r->kind >= RK_CHOICE && r->kind <= RK_TEST && r->kind != RK_SAMPLE; }
static void layout(void);
static void rebuild(void)
{
    int keep_id = focus >= 0 && focus < nrows ? rows[focus].id : -1;
    nrows = 0;
    if (query[0]) {                     /* the search: the rows of every pane whose words match, under its name */
        for (int p = 0; p < NP; p++) {
            int n0 = nrows, pm = ci_has(panes[p].name, query) || ci_has(panes[p].words, query);
            build_pane(p);
            int k = n0;
            for (int i = n0; i < nrows; i++)    /* (a heading or text matches only with its pane) */
                if (pm ? rows[i].kind != RK_HEAD : (focusable(&rows[i]) || rows[i].kind == RK_INFO || rows[i].kind == RK_THEMES) &&
                         (ci_has(rows[i].label, query) || ci_has(rows[i].text, query)))
                    rows[k++] = rows[i];
            nrows = k;
            if (k > n0 && nrows < NROW) {       /* the pane's name above its rows */
                memmove(&rows[n0 + 1], &rows[n0], (u32)(nrows - n0) * sizeof rows[0]);
                if (nrows < NROW) nrows++;
                memset(&rows[n0], 0, sizeof rows[0]);
                rows[n0].kind = RK_HEAD;
                rows[n0].pane = (u8)p;
                snprintf(rows[n0].label, sizeof rows[n0].label, "%s", panes[p].name);
            }
        }
        if (!nrows)
            add(RK_TEXT, 0, "", "Nothing matches.");
    } else
        build_pane(pane);
    focus = -1;
    for (int i = 0; i < nrows && keep_id > 0; i++)
        if (rows[i].id == keep_id && focusable(&rows[i])) {
            focus = i;
            break;
        }
    layout();
}

/* ---------------------------------------------------------------- values of the controls */
static int getv(int id);
static int nvals(int id)
{
    switch (id) {
    case I_THEME: return nth;
    case I_ACCENT: return 9;
    case I_WALLKIND: return 3;
    case I_WALLCOL: return 8;
    case I_WALLFIT: return 4;
    case I_UIFONT: return nfonts + 1;
    case I_UISIZE: return (int)sizeof usizes;
    case I_MONOFONT: return nmonos + 1;
    case I_MONOSIZE: return (int)sizeof msizes;
    case I_SCALE: return 4;
    case I_DRAG: return 3;
    case I_MODE: return nmodes;
    case I_KEYMAP: return nkms;
    case I_RDELAY: return 21;           /* 200 .. 1200 ms in 50s */
    case I_RRATE: return 19;            /* 5 .. 50 a second in 2.5s */
    case I_MSPEED: return NSPEED;
    case I_MACC: return 4;
    case I_MBUTTONS: return 2;
    case I_MDCLICK: return 20;          /* 0.15 .. 1.1 s */
    case I_SHADOWS: return 2;
    case I_TZ: { int r = tz_row(); return nzones + (r == nzones); }  /* (a zone of the user's own, not in the list: kept) */
    case I_CDATE: return 3;
    case I_CORDER: case I_CHOURS: case I_CSECS: case I_CWEEK: return 2;
    case I_WSTART: return 3;
    case I_DST: return 3;
    case I_RTCKEEP: case I_SYNC: case I_WRTC: return 2;
    case I_EVERY: return 6;
    }
    return 0;
}
static int getv(int id)
{
    switch (id) {
    case I_THEME:
        for (int i = 0; i < nth; i++) if (!strcmp(th[i].name, P.theme)) return i;
        return -1;
    case I_ACCENT:
        for (int i = 0; i < 9; i++) if (accents[i] == P.accent) return i;
        return -1;
    case I_WALLKIND: return P.wallkind;
    case I_WALLCOL:
        for (int i = 0; i < 8; i++) if (wallcols[i] == P.wallcol) return i;
        return -1;
    case I_WALLFIT: return P.wallfit;
    case I_UIFONT:
        for (int i = 0; i < nfonts; i++) if (!strcmp(fonts[i], P.font[0].name)) return i + 1;
        return 0;
    case I_UISIZE: case I_MONOSIZE: {
        const u8 *z = id == I_UISIZE ? usizes : msizes;
        int s = P.font[id == I_MONOSIZE].size ? P.font[id == I_MONOSIZE].size : 14, best = 0;
        for (int i = 0; i < (int)sizeof usizes; i++) if (iabs(z[i] - s) < iabs(z[best] - s)) best = i;
        return best;
    }
    case I_MONOFONT:
        for (int i = 0; i < nmonos; i++) if (!strcmp(monos[i], P.font[1].name)) return i + 1;
        return 0;
    case I_SCALE: return P.q ? P.q - 1 : 0;
    case I_DRAG: return P.drag == 2 ? 0 : P.drag == 1 ? 1 : 2;
    case I_SHADOWS: return P.shadows;
    case I_MODE: return mode_sel;
    case I_KEYMAP: return km_cur;
    case I_RDELAY: return (rdelay - 200 + 25) / 50 < 0 ? 0 : (rdelay - 200 + 25) / 50 > 20 ? 20 : (rdelay - 200 + 25) / 50;
    case I_RRATE: { int v = (rrate * 2 - 10 + 2) / 5; return v < 0 ? 0 : v > 18 ? 18 : v; }
    case I_MSPEED: {
        int best = 0;
        for (int i = 0; i < NSPEED; i++) if (iabs(speeds[i] - ms.speed) < iabs(speeds[best] - ms.speed)) best = i;
        return best;
    }
    case I_MACC:
        for (int i = 0; i < 4; i++) if (ms.thresh == mf_acc_thresh[i] && ms.mult == mf_acc_mult[i]) return i;
        return 1;
    case I_MBUTTONS: return ms.flags & DPYMF_SWAP ? 1 : 0;
    case I_MDCLICK: { int v = (ms.dclick - 15 + 2) / 5; return v < 0 ? 0 : v > 19 ? 19 : v; }
    case I_TZ:
        return tz_row();
    case I_CDATE: return CC.date;
    case I_CORDER: return CC.md;
    case I_CHOURS: return CC.h12;
    case I_CSECS: return CC.secs;
    case I_CWEEK: return CC.week;
    case I_WSTART: return CC.wstart == 1 ? 0 : CC.wstart == 0 ? 1 : 2;
    case I_DST: return CC.dst;
    case I_RTCKEEP: return MC.rtcutc;
    case I_SYNC: return SC.sync;
    case I_WRTC: return SC.wrtc;
    case I_EVERY: {
        int best = 0;
        for (int i = 0; i < 6; i++) if (iabs(everyh[i] - SC.every) < iabs(everyh[best] - SC.every)) best = i;
        return best;
    }
    }
    return 0;
}
static const char *vname(int id, int i, char *b)
{
    static const char *const wk[3] = { "Theme's", "Colour", "Picture" }, *const wf[4] = { "Fill", "Fit", "Centre", "Tile" },
                             *const sc[4] = { "Auto", "1x", "1.5x", "2x" }, *const dr[3] = { "Automatic", "Outline", "Whole" },
                             *const ac[4] = { "None", "Low", "Medium", "High" }, *const bt[2] = { "Right hand", "Left hand" };
    switch (id) {
    case I_WALLKIND: return wk[i];
    case I_WALLFIT: return wf[i];
    case I_SCALE:
        if (!i) {                       /* (automatic: what it gives on this screen) */
            int q = zt_autoscale(dpy_w);
            snprintf(b, 16, "Auto %s", q == 4 ? "2x" : q == 3 ? "1.5x" : "1x");
            return b;
        }
        return sc[i];
    case I_DRAG: return dr[i];
    case I_MACC: return ac[i];
    case I_MBUTTONS: return bt[i];
    case I_UIFONT: return i ? fonts[i - 1] : "Theme's";
    case I_MONOFONT: return i ? monos[i - 1] : "Theme's";
    case I_UISIZE: snprintf(b, 16, "%d", usizes[i]); return b;
    case I_MONOSIZE: snprintf(b, 16, "%d", msizes[i]); return b;
    case I_MODE: {                      /* the output's own size the sharpest; a whole part of it sharp too */
        int nat = modes[i].w == out_w && modes[i].h == out_h, whole = !nat && out_w && out_w % modes[i].w == 0 &&
                  out_h % modes[i].h == 0 && out_w / modes[i].w == out_h / modes[i].h;
        snprintf(b, 48, "%u x %u, %u bits%s%s", modes[i].w, modes[i].h, modes[i].bits,
                 nat ? ", sharpest" : whole ? ", sharp" : out_w ? ", stretched" : "", modes[i].cur ? " (now)" : "");
        return b;
    }
    case I_KEYMAP: snprintf(b, 48, "%s (%s)", kmtitle[i], kms[i]); return b;
    case I_RDELAY: snprintf(b, 16, "%d ms", 200 + 50 * i); return b;
    case I_RRATE: snprintf(b, 16, "%d.%d/s", (10 + 5 * i) / 2, (10 + 5 * i) % 2 * 5); return b;
    case I_MSPEED: snprintf(b, 16, "%u %%", speeds[i]); return b;
    case I_MDCLICK: snprintf(b, 16, "%d.%02d s", (15 + 5 * i) / 100, (15 + 5 * i) % 100); return b;
    case I_TZ: return i < nzones ? zones[i] : CC.tzname;
    case I_CDATE: { static const char *const cd[3] = { "Off", "Short", "Long" }; return cd[i]; }
    case I_CORDER: return i ? "Dec 15" : "15 Dec";
    case I_CHOURS: return i ? "12-hour" : "24-hour";
    case I_WSTART: { static const char *const ws[3] = { "Monday", "Sunday", "Saturday" }; return ws[i]; }
    case I_DST: { static const char *const ds[3] = { "Automatic", "Always on", "Off" }; return ds[i]; }
    case I_RTCKEEP: return i ? "UTC" : "Local time";
    case I_EVERY:
        if (!i) return "Only at the start";
        snprintf(b, 16, "%d hour%s", everyh[i], everyh[i] > 1 ? "s" : "");
        return b;
    }
    return "";
}
static int editable(int id)             /* root's alone: the machine's settings */
{
    if (id == I_KEYMAP || id == I_RDELAY || id == I_RRATE || id == I_DATE || id == I_TIME || id == I_SETCLOCK ||
        id == I_SNTP || id == I_SNTPNOW || id == I_HOSTNAME || id == I_RTCKEEP || id == I_SYNC || id == I_EVERY ||
        id == I_WRTC)
        return root();
    return 1;
}
static void setv(int id, int v)
{
    int n = nvals(id);
    if (!editable(id)) {
        say("Only root changes this");
        return;
    }
    if (n <= 0)
        return;
    v = v < 0 ? 0 : v >= n ? n - 1 : v;
    if (verbose) {
        char b[48];
        dprintf(1, "zenith-settings: set %d to %d (%s)\n", id, v, id == I_THEME ? th[v].name : vname(id, v, b));
    }
    switch (id) {
    case I_THEME:
        if (strcmp(P.theme, th[v].name)) {
            strcpy(P.theme, th[v].name);
            prefs_save("theme");
            zt_prefs_read(&P);          /* (D123: the fonts, accent and wallpaper of the new theme: its own lines) */
            snprintf(wpath, sizeof wpath, "%s", P.wallpath);
            say("Theme %s", th[v].title);
        }
        break;
    case I_ACCENT: P.accent = accents[v]; prefs_save("accent"); break;
    case I_WALLKIND:
        P.wallkind = v;
        if (v == 1 && getv(I_WALLCOL) < 0) P.wallcol = wallcols[0];
        if (v == 2 && !P.wallpath[0]) {         /* (a picture: wait for its name) */
            rebuild();
            return;
        }
        prefs_save("wallpaper");
        rebuild();
        break;
    case I_WALLCOL: P.wallcol = wallcols[v]; prefs_save("wallpaper"); break;
    case I_WALLFIT: P.wallfit = v; if (P.wallpath[0]) prefs_save("wallpaper"); break;
    case I_UIFONT:
        if (!v) P.font[0].name[0] = 0;
        else { strcpy(P.font[0].name, fonts[v - 1]); if (!P.font[0].size) P.font[0].size = 14; }
        prefs_save("font-ui");
        break;
    case I_UISIZE:
        if (!P.font[0].name[0]) strcpy(P.font[0].name, zt_th.font[ZF_UI].name);
        P.font[0].size = usizes[v];
        prefs_save("font-ui");
        break;
    case I_MONOFONT:
        if (!v) P.font[1].name[0] = 0;
        else { strcpy(P.font[1].name, monos[v - 1]); if (!P.font[1].size) P.font[1].size = 14; }
        prefs_save("font-mono");
        break;
    case I_MONOSIZE:
        if (!P.font[1].name[0]) strcpy(P.font[1].name, zt_th.tfont.name);
        P.font[1].size = msizes[v];
        prefs_save("font-mono");
        break;
    case I_SCALE: P.q = v ? v + 1 : 0; prefs_save("scale"); break;
    case I_DRAG: P.drag = v == 0 ? 2 : v == 1 ? 1 : 0; prefs_save("drag"); break;
    case I_SHADOWS: P.shadows = v; prefs_save("shadows"); break;
    case I_MODE: mode_sel = v; break;
    case I_KEYMAP: km_cur = v; keyboard_apply(1); break;
    case I_RDELAY: rdelay = 200 + 50 * v; keyboard_apply(0); break;
    case I_RRATE: rrate = (10 + 5 * v + 1) / 2; keyboard_apply(0); break;
    case I_MSPEED: ms.speed = speeds[v]; mouse_save(); break;
    case I_MACC: ms.thresh = mf_acc_thresh[v]; ms.mult = mf_acc_mult[v]; mouse_save(); break;
    case I_MBUTTONS: ms.flags = (u8)(v ? ms.flags | DPYMF_SWAP : ms.flags & ~DPYMF_SWAP); mouse_save(); break;
    case I_MDCLICK: ms.dclick = (u16)(15 + 5 * v); mouse_save(); break;
    case I_TZ:
        if (v < nzones) {
            zc_cfg_line(&CC, "time-zone", zones[v]);
            clock_save(ZCK_TZ);
            if (root())
                machine_save(ZCK_TZ);   /* (D121: root's zone is the machine's) */
            time_fields();
        }
        break;
    case I_CDATE: CC.date = (u8)v; clock_save(ZCK_DATE); break;
    case I_CORDER: CC.md = (u8)v; clock_save(ZCK_ORDER); break;
    case I_CHOURS: CC.h12 = (u8)v; clock_save(ZCK_HOURS); break;
    case I_CSECS: CC.secs = (u8)v; clock_save(ZCK_SECS); break;
    case I_CWEEK: CC.week = (u8)v; clock_save(ZCK_WEEK); break;
    case I_WSTART: CC.wstart = (u8)(v == 0 ? 1 : v == 1 ? 0 : 6); clock_save(ZCK_WSTART); break;
    case I_DST: {
        static const char *const dn[3] = { "auto", "on", "off" };
        zc_cfg_line(&CC, "daylight-saving", dn[v]);
        clock_save(ZCK_DST);
        if (root())
            machine_save(ZCK_DST);
        time_fields();
        break;
    }
    case I_RTCKEEP:
        MC.rtcutc = (u8)v;
        machine_save(ZCK_RTC);
        say(v ? "The battery clock keeps UTC" : "The battery clock keeps local time (%s)", MC.tzname);
        break;
    case I_SYNC:
        SC.sync = v;
        if (v && !SC.n) {               /* (none named: the pool's general name, D121 3.3) */
            strcpy(SC.host[0], "pool.ntp.org");
            SC.n = 1;
        }
        if (sntp_save(1) == 0)
            say(v ? "The clock is set from the network at the start and every %d hours" : "Not from the network",
                SC.every);
        time_fields();
        break;
    case I_EVERY: SC.every = everyh[v]; sntp_save(0); break;
    case I_WRTC: SC.wrtc = v; sntp_save(0); break;
    }
}
static void undo(void)
{
    if (pane == P_APPEAR) {
        static struct zt_prefs old;     /* (the programs at the start are Startup's, not this page's) */
        old = P0;
        memcpy(old.start, P.start, sizeof old.start);
        old.nstart = P.nstart;
        P = old;
        snprintf(wpath, sizeof wpath, "%s", P.wallpath);
        static const char *const k[8] = { "theme", "accent", "wallpaper", "font-ui", "font-mono", "scale", "shadows",
                                          "drag" };
        for (int i = 0; i < 8; i++)
            prefs_save(k[i]);
        say("Appearance as it was");
    } else if (pane == P_MOUSE) {
        ms = ms0;
        mouse_save();
        say("The mouse as it was");
    }
    rebuild();
}
/* a field's buffer and room for a row (0: not a field) */
static char *field_of(int id, int *cap)
{
    switch (id) {
    case I_WALLPATH: *cap = sizeof wpath; return wpath;
    case I_KTRY: *cap = sizeof ktry; return ktry;
    case I_DATE: *cap = sizeof fdate; return fdate;
    case I_TIME: *cap = sizeof ftime; return ftime;
    case I_SNTP: *cap = sizeof fsntp; return fsntp;
    case I_HOSTNAME: *cap = sizeof fhost; return fhost;
    case I_STARTADD: *cap = sizeof fadd; return fadd;
    case I_KROLD: *cap = sizeof fkrold; return fkrold;
    }
    *cap = 0;
    return 0;
}
static void field_warn(void *u, int line, const char *what) { (void)line; (void)what; ++*(int *)u; }
static void field_done(int id)          /* Return in a field */
{
    switch (id) {
    case I_WALLPATH:
        if (wpath[0] != '/') { say("A picture's path starts with /"); return; }
        if (strchr(wpath, ' ') || strchr(wpath, '\t') || strlen(wpath) > 100) {
            say("A picture's path: at most 100 bytes, no spaces");
            return;
        }
        if (!imgl_kind(wpath)) { say("%s: not a picture Zenith reads", wpath); return; }
        snprintf(P.wallpath, sizeof P.wallpath, "%s", wpath);
        P.wallkind = 2;
        prefs_save("wallpaper");
        say("Wallpaper %s", wpath);
        break;
    case I_STARTADD:
        if (!fadd[0] || P.nstart >= ZT_NSTART) return;
        snprintf(P.start[P.nstart++], sizeof P.start[0], "%s", fadd);
        prefs_save("start");
        say("Added: %s (starts at your next login)", fadd);
        fadd[0] = 0;
        rebuild();
        break;
    case I_HOSTNAME: {
        if (!root()) { say("Only root names the machine"); return; }
        char t[40];
        snprintf(t, sizeof t, "%s\n", fhost);
        if (cfg_write("/etc/hostname", t) < 0)
            say("/etc/hostname: cannot be written");
        else
            say("The machine is called %s", fhost);
        break;
    }
    case I_SNTP: {
        if (!root()) { say("Only root changes the time servers"); return; }
        char t[4 * 264];                /* (the field's names as /etc/sntp lines, read back by sntp's own parser) */
        int n = 0, bad = 0;
        t[0] = 0;
        for (char *p = fsntp; *p; ) {
            while (*p == ' ' || *p == ',') p++;
            char *q = p;
            while (*q && *q != ' ' && *q != ',') q++;
            if (q > p) { snprintf(t + strlen(t), sizeof t - strlen(t), "server %.*s\n", (int)(q - p), p); n++; }
            p = q;
        }
        struct sntp_conf c;
        if (sntp_conf_parse(&c, t, strlen(t), field_warn, &bad) != n || bad) {
            say(n > SNTP_SERVERS ? "At most four servers" : "Not a server's name: letters, digits, dots and dashes");
            return;
        }
        int keep_sync = SC.sync, keep_every = SC.every, keep_wrtc = SC.wrtc;
        SC = c;
        SC.sync = keep_sync, SC.every = keep_every, SC.wrtc = keep_wrtc;
        if (!SC.n) { say("Name a server (pool.ntp.org)"); return; }
        if (sntp_save(1) == 0)
            say("Time server%s %s", SC.n > 1 ? "s" : "", fsntp);
        break;
    }
    case I_KROLD: {                     /* D75: the keyring opened with the old password, kept from now on */
        if (!fkrold[0]) return;
        say("Opening the keyring...");
        draw();
        int r = zkr_repair(KRR_OLD, fkrold);
        kr_wipe_field();
        say(r == 0 ? "The keyring is open, locked with your login password from now on" :
            r == -EACCES ? "That is not the keyring's old password" : "The keyring: %s", zkr_why(r));
        rebuild();
        break;
    }
    case I_KTRY:                        /* (the test field: said, for the tests and the curious) */
        say("Typed: %s", ktry);
        break;
    case I_DATE: case I_TIME:
        break;
    }
}
static void button(int id, int idx)
{
    switch (id) {
    case I_UNDO: undo(); break;
    case I_MODEAPPLY:
        if (revert_at) { mode_keep(1); rebuild(); break; }
        if (mode_sel == mode_old || (mode_old < 0 && modes[mode_sel].cur)) { say("That is the size now"); break; }
        for (int i = 0; i < nmodes; i++) if (modes[i].cur) mode_old = i;
        mode_apply(mode_sel, 1);
        rebuild();
        break;
    case I_SETCLOCK: {
        if (!root()) { say("Only root sets the clock"); break; }
        int dv[3], tv[2], y, mo, d, h, mi;
        int ok = nums(fdate, dv, 3, '-') && nums(ftime, tv, 2, ':');
        y = dv[0], mo = dv[1], d = dv[2], h = tv[0], mi = tv[1];
        if (!ok || y < 1978 ||
            y > 2105 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) {
            say("Date YYYY-MM-DD and time HH:MM");
            break;
        }
        u32 t = (u32)zc_toutc(&CC.tz, (zc_t)zc_days(y, mo, d) * 86400 + h * 3600 + mi * 60);  /* (D73: the zone's) */
        int r = sys_settime(t);
        if (r < 0)
            say("The clock: %s", zstrerror(r) ? zstrerror(r) : "refused");
        else if (SC.wrtc) {             /* (D121: the battery clock too, as sntp does) */
            char out[120], *av[] = { "/bin/hwclock", "-w", 0 };
            say(run_out(av, out, sizeof out) == 0 ? "The clock and the battery clock are set" :
                "The clock is set; the battery clock could not be written");
        } else
            say("The clock is set");
        break;
    }
    case I_SNTPNOW: {
        if (!root()) { say("Only root sets the clock"); break; }
        char out[120], *av[] = { "/bin/sntp", 0 };
        say("Asking the time servers...");
        draw();                         /* (said before the wait: sntp may take its 10 s) */
        int r = run_out(av, out, sizeof out);
        char *nl = strchr(out, '\n');
        if (nl) *nl = 0;
        say("%s", r == 0 ? "The clock is set from the network" : out[0] ? out : "sntp could not be run");
        time_fields();
        break;
    }
    case I_BEEP: {
        char *av[] = { "/bin/beep", 0 };
        say(sys_spawn(av[0], av, 0) < 0 ? "beep could not be run" : "A test sound");
        break;
    }
    case I_LOOK: {                      /* (D112 4.7: the look's every line, its own program) */
        char *av[] = { "/bin/zenith-look", 0 };
        say(sys_spawn(av[0], av, 0) < 0 ? "zenith-look could not be started" : "Look started");
        break;
    }
    case I_PASSWD: {
        char *av[] = { "/bin/zenith-term", "-e", "/bin/passwd", 0 };
        say(sys_spawn(av[0], av, 0) < 0 ? "zenith-term could not be started" : "passwd runs in a terminal");
        break;
    }
    case I_BOOTCONF: {                  /* (the boot partition is root's: sudo asks for the password, root's own passes) */
        char *av[] = { "/bin/zenith-term", "-t", "Boot menu", "-e", "/bin/sh", "-c",
                       "sudo bootconf -e; echo; printf 'Return closes this window. '; read x", 0 };
        say(sys_spawn(av[0], av, 0) < 0 ? "zenith-term could not be started" : "The boot menu's settings are in a terminal");
        break;
    }
    case I_KRDEL:                       /* D75: an entry removed from the keyring */
        if (idx < nkr) {
            int r = zkr_del(kr[idx].svc, kr[idx].user, kr[idx].host);
            say(r < 0 ? "The keyring: %s" : "Removed the saved password", zkr_why(r));   /* (no names on -v's output) */
            rebuild();
        }
        break;
    case I_KRNEW: {
        int r = zkr_repair(KRR_NEW, "");
        say(r == 0 ? "A new, empty keyring (the old one is kept as store.old.N)" : "The keyring: %s", zkr_why(r));
        rebuild();
        break;
    }
    case I_STARTDEL:
        if (idx < P.nstart) {
            say("Removed: %s", P.start[idx]);
            memmove(P.start[idx], P.start[idx + 1], (u32)(P.nstart - idx - 1) * sizeof P.start[0]);
            P.nstart--;
            prefs_save("start");
            rebuild();
        }
        break;
    }
}

/* ================================================================ layout and drawing */
static int SW, CX, CW, LW, CTW, CTL, SB, SBH;     /* the sidebar's width; the content's x and width; the labels';
                                         * the controls' width; a control's height; the scroll bar; the search's */
static int ch_total;                    /* the content's height */
/* the theme cards' grid: as many in a row as are 22 steps wide or more (at most 30), the rest in rows below ->
 * a card's width; a card with its name is card_h() high */
static int card_w(int *cols)
{
    int u = U(), w = CW - 6 * u - SB, gap = 3 * u, c = (w + gap) / (22 * u + gap);
    c = c < 1 ? 1 : c > nth && nth ? nth : c;
    *cols = c;
    w = (w - (c - 1) * gap) / c;
    return w > 30 * u ? 30 * u : w;
}
static int card_h(void) { return 16 * U() + fh(ZF_SMALL) + 3 * U(); }
static int row_h(const struct row *r)
{
    int u = U();
    switch (r->kind) {
    case RK_HEAD: return fh(ZF_BOLD) + 4 * u;
    case RK_TEXT: return fh(ZF_SMALL) + u;
    case RK_INFO: return fh(ZF_UI) + 2 * u;
    case RK_THEMES: {
        int cols;
        card_w(&cols);
        return card_h() * (nth ? (nth + cols - 1) / cols : 1);
    }
    case RK_SAMPLE: return fh(ZF_UI) + fh(ZF_MONO) + 4 * u;
    case RK_TEST: return 10 * u;
    case RK_CLOCK: return fh(ZF_HEAD) + fh(ZF_UI) + 4 * u;
    case RK_BIG: return fh(ZF_HEAD) + fh(ZF_SMALL) + 4 * u;
    }
    return zt_lk.bar > 0 ? zt_lk.bar : CTL + 2 * u;    /* (D108: a control row the kit's bar) */
}
static int head_h(void) { return query[0] ? 3 * U() : fh(ZF_HEAD) + fh(ZF_SMALL) + 5 * U(); }
static void layout(void)
{
    int u = U();
    CTL = zt_th.control;
    SW = W >= 600 ? 34 * u : W >= 480 ? 30 * u : 26 * u;     /* (D108: 168 -> 136 at 14 lines) */
    int need = 0;                       /* (D122: as wide as the panes' names in this font, at most 2/5 of the window) */
    for (int p = 0; p < NP; p++) {
        int tw = zt_textw(ZF_UI, panes[p].name, (int)strlen(panes[p].name));
        need = tw > need ? tw : need;
    }
    need += 7 * u + zt_iconpx(16) + u;
    if (SW < need) SW = need < W * 2 / 5 ? need : W * 2 / 5;
    CX = SW;
    CW = W - SW;
    SB = zt_th.scrollbar;
    SBH = CTL;
    LW = CW * 2 / 5 < 30 * u ? CW * 2 / 5 : 30 * u;     /* (D108: the label column and the margins 144, 16 -> 120, 12 at 14 lines) */
    int lneed = 0;                      /* (D122: the labels' room in this font, at most half the content) */
    for (int i = 0; i < nrows; i++)
        if (rows[i].kind != RK_HEAD && rows[i].kind != RK_TEXT && rows[i].kind != RK_THEMES) {
            int tw = zt_textw(ZF_UI, rows[i].label, (int)strlen(rows[i].label));
            lneed = tw > lneed ? tw : lneed;
        }
    lneed += 2 * u;
    if (LW < lneed) LW = lneed < CW / 2 ? lneed : CW / 2;
    CTW = CW - LW - 6 * u - SB;
    int y = head_h();
    for (int i = 0; i < nrows; i++) {
        rows[i].y = (short)y;
        rows[i].h = (short)row_h(&rows[i]);
        y += rows[i].h;
    }
    ch_total = y + 2 * u + fh(ZF_SMALL) + 2 * u;
    int room = H - (fh(ZF_SMALL) + 2 * u);
    if (top > ch_total - room) top = ch_total - room;
    if (top < 0) top = 0;
}
static int view_h(void) { return H - (fh(ZF_SMALL) + 2 * U()); }    /* (the status line at the bottom) */
static unsigned side_bg(void) { return mixc(C(ZC_TEXT), C(ZC_WINDOW), zt_th.dark ? 10 : 12); }
static void draw_side(void)
{
    int u = U(), y0 = 2 * u;
    unsigned bg = side_bg();
    zt_fill(win, 0, 0, SW, H, bg);
    zt_fill(win, SW - 1, 0, 1, H, C(ZC_BORDER));
    /* the search box */
    int sx = 2 * u, sw = SW - 4 * u;
    zt_part(win, area == 0 ? ZP_FIELD_F : ZP_FIELD, sx, y0, sw, SBH);
    int ic = zt_icon("search", 16), ip = zt_iconpx(16);
    if (ic > 0)
        zt_icon_draw(win, ic, 16, sx + u + u / 2, y0 + (SBH - ip) / 2);
    int tx = sx + 2 * u + ip;
    if (area != 0)
        qall = 0;
    if (query[0] && qall) {             /* (Ctrl-A in the search box: its text chosen) */
        int qw = zt_textw(ZF_UI, query, (int)strlen(query)), qr = sw - (tx - sx) - u;
        zt_fill(win, tx, y0 + u, qw < qr ? qw : qr, SBH - 2 * u, C(ZC_SELECT));
        text_fit(ZF_UI, tx, text_y(ZF_UI, y0, SBH), sw - (tx - sx) - u, C(ZC_SELECT_TEXT), -1, query);
    } else if (query[0])
        text_fit(ZF_UI, tx, text_y(ZF_UI, y0, SBH), sw - (tx - sx) - u, C(ZC_FIELD_TEXT), -1, query);
    else
        text_fit(ZF_UI, tx, text_y(ZF_UI, y0, SBH), sw - (tx - sx) - u, C(ZC_DIM), -1, "Search");
    if (area == 0) {
        int cx = tx + zt_textw(ZF_UI, query, (int)strlen(query));
        zt_fill(win, cx, y0 + u, 1, SBH - 2 * u, C(ZC_ACCENT));
    }
    /* the panes */
    int ry = y0 + SBH + 2 * u, rh = zt_th.row > fh(ZF_UI) + 2 * u ? zt_th.row : fh(ZF_UI) + 2 * u;
    int avail = (H - ry) / rh, first = 0;
    if (pane >= avail) first = pane - avail + 1;
    for (int p = first; p < NP && ry + rh <= H; p++, ry += rh) {
        int sel = p == pane && !query[0], hov = p == hot_pane;
        unsigned rbg = bg, fg = C(ZC_TEXT);
        if (sel) {
            zt_part(win, area == 1 ? ZP_MENUSEL : ZP_ROWSEL, u, ry, SW - 2 * u, rh);
            fg = area == 1 ? C(ZC_ACCENT_TEXT) : C(ZC_SELECT_TEXT);
            rbg = (unsigned)-1;
        } else if (hov) {
            zt_part(win, ZP_ROWHOV, u, ry, SW - 2 * u, rh);
            rbg = (unsigned)-1;
        }
        int id = zt_icon(panes[p].icon, 16);
        if (id > 0)
            zt_icon_draw(win, id, 16, 3 * u, ry + (rh - ip) / 2);
        text_fit(ZF_UI, 4 * u + ip + u, text_y(ZF_UI, ry, rh), SW - 7 * u - ip, fg, (int)rbg, panes[p].name);
    }
}
/* the controls, each at (x, y) w x h */
static void segs(int id, int x, int y, int w, int h, int foc)
{
    int n = nvals(id), v = getv(id);
    if (n <= 0) return;
    int sw = w / n;
    for (int i = 0; i < n; i++) {
        int sx = x + i * sw, ww = i == n - 1 ? w - i * sw : sw;
        int on = i == v, part = on ? ZP_DEF : ZP_BUTTON;
        zt_part(win, part, sx, y, ww - (i < n - 1 ? 1 : 0), h);
        char b[48];
        const char *s = vname(id, i, b);
        int f = on ? ZF_BOLD : ZF_UI, k = fit(f, s, ww - 2 * U());
        int tw = zt_textw(f, s, k);
        zt_text(win, f, sx + (ww - tw) / 2, text_y(f, y, h), on ? zt_deftext(ZP_DEF) : C(ZC_TEXT), -1, s, k);
    }
    if (foc)
        zt_part(win, ZP_FOCUS, x, y, w, h);
}
static void tri(int x, int cy, int s, int left, unsigned c)   /* a small arrow of s columns, its middle at cy */
{
    for (int i = 0; i < s; i++) {
        int k = left ? i : s - 1 - i;   /* (the tip one pixel tall, the base 2s - 1) */
        zt_fill(win, x + i, cy - k, 1, 2 * k + 1, c);
    }
}
static void spin(int id, int x, int y, int w, int h, int foc, int off)
{
    char b[48];
    int v = getv(id), n = nvals(id);
    zt_part(win, off ? ZP_BUTTON_D : ZP_BUTTON, x, y, w, h);
    const char *s = n > 0 && v >= 0 ? vname(id, v, b) : "";
    int a = h / 4 + 1, u = U();
    text_fit(ZF_UI, x + 3 * u + a, text_y(ZF_UI, y, h), w - 6 * u - 2 * a, off ? C(ZC_DIM) : C(ZC_TEXT), -1, s);
    unsigned ac = off ? C(ZC_BORDER) : C(ZC_DIM);
    tri(x + u + 2, y + h / 2, a, 1, ac);
    tri(x + w - u - 2 - a, y + h / 2, a, 0, ac);
    if (foc)
        zt_part(win, ZP_FOCUS, x, y, w, h);
}
static void slider(int id, int x, int y, int w, int h, int foc, int off)
{
    int n = nvals(id), v = getv(id), u = U(), th = 2 * u, kn = h - 2 * u;
    char b[32];
    const char *s = vname(id, v, b);
    int vw = zt_textw(ZF_SMALL, "0000000 ms", 10) < w / 3 ? zt_textw(ZF_SMALL, "0000000 ms", 10) : w / 3;
    int tw = w - vw - 2 * u, ty = y + (h - th) / 2;
    zt_part(win, ZP_STRACK, x, ty, tw, th);
    int kx = n > 1 ? x + (tw - kn) * v / (n - 1) : x;
    if (kx + kn / 2 > x)
        zt_part(win, ZP_SFILL, x, ty, kx + kn / 2 - x, th);
    zt_part(win, foc ? ZP_KNOB_H : ZP_KNOB, kx, y + u, kn, kn);
    text_fit(ZF_SMALL, x + tw + 2 * u, text_y(ZF_SMALL, y, h), vw, off ? C(ZC_DIM) : C(ZC_TEXT), (int)C(ZC_WINDOW), s);
    if (foc)
        zt_part(win, ZP_FOCUS, x - u / 2, y, tw + u, h);
}
static void swatches(int id, int x, int y, int h, int foc)
{
    int n = nvals(id), v = getv(id), u = U(), s = h - 2 * u, gap = 2 * u;
    for (int i = 0; i < n; i++) {
        int sx = x + i * (s + gap);
        unsigned c = id == I_ACCENT ? (i ? accents[i] : zt_th.acc0) : wallcols[i];
        if (i == v) {                   /* the chosen one: a ring in the text's colour */
            zt_fill(win, sx - 2, y + u - 2, s + 4, s + 4, C(ZC_TEXT));
            zt_fill(win, sx - 1, y + u - 1, s + 2, s + 2, C(ZC_WINDOW));
        }
        zt_fill(win, sx, y + u, s, s, c);
        zt_fill(win, sx, y + u, s, 1, mixc(0xFFFFFF, c, 60));
        if (id == I_ACCENT && i == 0) {         /* the theme's own: a "T" on it */
            const char *t = "T";
            zt_text(win, ZF_BOLD, sx + (s - zt_textw(ZF_BOLD, t, 1)) / 2, text_y(ZF_BOLD, y + u, s),
                    ((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10 > 150 ? 0x101418 : 0xFFFFFF, -1, t, 1);
        }
    }
    if (foc && v >= 0)
        zt_part(win, ZP_FOCUS, x + v * (s + gap) - 2, y + u - 2, s + 4, s + 4);
}
static void theme_cards(int x, int y, int foc)
{
    int u = U(), n = nth, gap = 3 * u, cols, cw = card_w(&cols), chh = 16 * u - u;
    int v = getv(I_THEME);
    for (int i = 0; i < n; i++) {
        int cx = x + i % cols * (cw + gap), cy = y + i / cols * card_h() + u;
        const unsigned *c = th[i].col;
        if (i == v) {
            zt_fill(win, cx - 3, cy - 3, cw + 6, chh + 6, C(ZC_ACCENT));
            zt_fill(win, cx - 1, cy - 1, cw + 2, chh + 2, C(ZC_WINDOW));
        }
        zt_fill(win, cx, cy, cw, chh, c[0]);                    /* the desktop */
        int wx = cx + cw / 6, wy = cy + chh / 5, ww = cw * 2 / 3, wh = chh * 3 / 5;
        zt_fill(win, wx + 2, wy + 2, ww, wh, mixc(0, c[0], 80));    /* its shadow */
        zt_fill(win, wx, wy, ww, wh, c[1]);                     /* a window */
        zt_fill(win, wx, wy, ww, 3 * u, c[2]);                  /* its title */
        zt_fill(win, wx + 2 * u, wy + u, ww / 3, u, c[5]);
        zt_fill(win, wx + 2 * u, wy + 5 * u, ww - 4 * u, u, mixc(c[4], c[1], 90));
        zt_fill(win, wx + 2 * u, wy + 7 * u, ww / 2, u, mixc(c[4], c[1], 90));
        zt_fill(win, wx + ww - 2 * u - ww / 4, wy + wh - 3 * u, ww / 4, 2 * u, c[3]);   /* a default button */
        text_fit(ZF_SMALL, cx + (cw - zt_textw(ZF_SMALL, th[i].title, (int)strlen(th[i].title))) / 2 > cx ?
                 cx + (cw - zt_textw(ZF_SMALL, th[i].title, (int)strlen(th[i].title))) / 2 : cx,
                 cy + chh + u + 1, cw, i == v ? C(ZC_TEXT) : C(ZC_DIM), (int)C(ZC_WINDOW), th[i].title);
    }
    if (foc && v >= 0)
        zt_part(win, ZP_FOCUS, x + v % cols * (cw + gap) - 3, y + v / cols * card_h() + u - 3, cw + 6, chh + 6);
}
static void sample(int x, int y, int w)  /* the fonts in use (the session's republish brings a new choice here) */
{
    int u = U();
    const char *s1 = "The quick brown fox jumps over the lazy dog", *s2 = "$ ls -l /usr/share 0123456789";
    zt_text(win, ZF_UI, x, y + u, C(ZC_TEXT), (int)C(ZC_WINDOW), s1, fit(ZF_UI, s1, w));
    zt_text(win, ZF_MONO, x, y + u + fh(ZF_UI) + u, zt_th.term[7], (int)zt_th.term[0], s2, fit(ZF_MONO, s2, w));
}
static void draw_row(int i)
{
    struct row *r = &rows[i];
    int u = U(), y = r->y - top, x = CX + 3 * u, cx = CX + 3 * u + LW, foc = i == focus && area == 2;
    if (y + r->h <= 0 || y >= view_h())
        return;
    unsigned bg = C(ZC_WINDOW), fg = C(ZC_TEXT);
    int off = (r->kind == RK_SPIN || r->kind == RK_SLIDER || r->kind == RK_FIELD || r->kind == RK_BUTTON) &&
              !editable(r->id);
    zt_fill(win, CX, y, CW - SB, r->h, bg);
    if (i == hot_row && focusable(r) && !foc)
        zt_fill(win, CX + 2 * u, y, CW - SB - 4 * u, r->h, mixc(C(ZC_TEXT), bg, 10));
    int cy = y + u, chh = CTL;
    switch (r->kind) {
    case RK_HEAD:
        text_fit(ZF_BOLD, x, y + 3 * u, CW - 6 * u, query[0] ? C(ZC_ACCENT) : fg, (int)bg, r->label);
        zt_fill(win, x, y + 3 * u + fh(ZF_BOLD) + u / 2, CW - 6 * u - SB, 1, C(ZC_BORDER));
        return;
    case RK_TEXT:
        text_fit(ZF_SMALL, x, y, CW - 6 * u - SB, C(ZC_DIM), (int)bg, r->text);
        return;
    case RK_INFO:
        text_fit(ZF_UI, x, text_y(ZF_UI, y, r->h), LW - 2 * u, C(ZC_DIM), (int)bg, r->label);
        text_fit(ZF_UI, cx, text_y(ZF_UI, y, r->h), CTW, fg, (int)bg, r->text);
        return;
    case RK_BIG:
        text(ZF_HEAD, x, y + u, fg, (int)bg, r->label);
        text_fit(ZF_SMALL, x, y + u + fh(ZF_HEAD) + u, CW - 6 * u, C(ZC_DIM), (int)bg, r->text);
        return;
    case RK_CLOCK: {                    /* (D73: the clock's zone and hours) */
        zc_t now = sys_time(), l = zc_tolocal(&CC.tz, now);
        long day = zc_day(l);
        char b[96];
        int n = zc_time(&CC, (long)(l - (zc_t)day * 86400), 1, b, sizeof b);
        const char *ab = zc_isdst(&CC.tz, now) ? CC.tz.dname : CC.tz.sname;
        if (ab[0] && n < (int)sizeof b - 12)
            snprintf(b + n, sizeof b - (unsigned)n, " %s", ab);
        text(ZF_HEAD, x, y + u, fg, (int)bg, b);
        zc_datestr(&CC, day, 1, b, sizeof b);
        n = (int)strlen(b);
        snprintf(b + n, sizeof b - (unsigned)n, ", week %d", zc_week(day, CC.wstart));
        text(ZF_UI, x, y + u + fh(ZF_HEAD) + u, C(ZC_DIM), (int)bg, b);
        return;
    }
    case RK_THEMES:
        theme_cards(x, y, foc);
        return;
    case RK_SAMPLE:
        sample(cx, y + u, CTW);
        return;
    case RK_TEST: {
        unsigned c = dc_state == 2 ? C(ZC_OK) : dc_state == 1 ? C(ZC_SELECT) : mixc(C(ZC_TEXT), bg, 14);
        zt_fill(win, cx, y + u, CTW, r->h - 2 * u, c);
        const char *s = dc_state == 2 ? "A double click" : dc_state == 1 ? "One click: again, quicker" :
                        "Double-click here to try";
        unsigned tc = dc_state == 2 ? 0xFFFFFF : dc_state == 1 ? C(ZC_SELECT_TEXT) : fg;
        int k = fit(ZF_UI, s, CTW - 2 * u);
        zt_text(win, ZF_UI, cx + (CTW - zt_textw(ZF_UI, s, k)) / 2, text_y(ZF_UI, y + u, r->h - 2 * u), tc, (int)c, s, k);
        if (foc) zt_part(win, ZP_FOCUS, cx, y + u, CTW, r->h - 2 * u);
        return;
    }
    }
    if (r->label[0])                    /* a control: its label left, the control right */
        text_fit(ZF_UI, x, text_y(ZF_UI, cy, chh), LW - 2 * u, off ? C(ZC_DIM) : fg, (int)bg, r->label);
    switch (r->kind) {
    case RK_CHOICE: segs(r->id, cx, cy, CTW, chh, foc); break;
    case RK_SPIN: spin(r->id, cx, cy, CTW, chh, foc, off); break;
    case RK_SLIDER: slider(r->id, cx, cy, CTW, chh, foc, off); break;
    case RK_SWATCH: swatches(r->id, cx, cy, chh, foc); break;
    case RK_TOGGLE: {
        int on = getv(r->id), s = chh - 2 * u;
        zt_part(win, on ? (foc ? ZP_CHECK1_H : ZP_CHECK1) : (foc ? ZP_CHECK0_H : ZP_CHECK0), cx, cy + u, s, s);
        text(ZF_UI, cx + s + 2 * u, text_y(ZF_UI, cy, chh), C(ZC_DIM), (int)bg, on ? "On" : "Off");
        if (foc) zt_part(win, ZP_FOCUS, cx, cy + u, s, s);
        break;
    }
    case RK_FIELD: {
        int cap;
        char *b = field_of(r->id, &cap);
        int ed = ebuf == b && b;
        zt_part(win, off ? ZP_FIELD_D : ed ? ZP_FIELD_F : ZP_FIELD, cx, cy, CTW, chh);
        const char *s = b ? b : "";
        char mask[sizeof fkrold];
        if (r->id == I_KROLD) {         /* (D75) a password: one dot a byte, never the text */
            int ml = (int)strlen(s);
            memset(mask, '*', (u32)ml);
            mask[ml] = 0;
            s = mask;
        }
        int sl = (int)strlen(s), first = 0;
        while (zt_textw(ZF_UI, s + first, (ed ? ecur : sl) - first) > CTW - 4 * u && first < sl) first++;
        int all = ed && eall && sl;     /* (Ctrl-A: the text chosen, drawn as the kit's fields draw it) */
        if (all) {
            int aw = zt_textw(ZF_UI, s + first, sl - first);
            zt_fill(win, cx + 2 * u, cy + u, aw < CTW - 4 * u ? aw : CTW - 4 * u, chh - 2 * u, C(ZC_SELECT));
        }
        text_fit(ZF_UI, cx + 2 * u, text_y(ZF_UI, cy, chh), CTW - 4 * u, off ? C(ZC_DIM) : all ? C(ZC_SELECT_TEXT) :
                 C(ZC_FIELD_TEXT), -1, s + first);
        if (ed)
            zt_fill(win, cx + 2 * u + zt_textw(ZF_UI, s + first, ecur - first), cy + u, 1, chh - 2 * u, C(ZC_ACCENT));
        if (foc && !ed) zt_part(win, ZP_FOCUS, cx, cy, CTW, chh);
        break;
    }
    case RK_BUTTON: {
        int bw = zt_textw(ZF_BOLD, r->text, (int)strlen(r->text)) + 8 * u;
        if (bw > CTW) bw = CTW;
        int def = r->id == I_MODEAPPLY && revert_at;
        zt_part(win, off ? ZP_BUTTON_D : def ? ZP_DEF : ZP_BUTTON, cx, cy, bw, chh);
        int k = fit(ZF_BOLD, r->text, bw - 4 * u);
        zt_text(win, ZF_BOLD, cx + (bw - zt_textw(ZF_BOLD, r->text, k)) / 2, text_y(ZF_BOLD, cy, chh),
                off ? C(ZC_DIM) : def ? zt_deftext(ZP_DEF) : fg, -1, r->text, k);
        if (foc) zt_part(win, ZP_FOCUS, cx, cy, bw, chh);
        break;
    }
    }
}
static short cr[4];                     /* (D70 29) the rectangle being drawn: rows outside it are not sent */
static int bar_drag = -1;               /* the scroll bar's thumb held: the press's place in it */
static int bar_geom(int *ty)            /* the scroll bar's thumb: its place, its length (0: it all shows) */
{
    int vh = view_h(), th, u = U();
    if (ch_total <= vh || vh <= 0) return 0;
    th = vh * vh / ch_total;
    if (th < 2 * u) th = 2 * u;
    *ty = top * (vh - th) / (ch_total - vh);
    return th;
}
static void draw_content(void)
{
    int u = U(), vh = view_h();
    zt_fill(win, CX, cr[1], CW, cr[3] - cr[1], C(ZC_WINDOW));
    if (!query[0] && cr[1] < 3 * u - top + fh(ZF_HEAD) + fh(ZF_SMALL) + u) {   /* the pane's heading */
        int y = 3 * u - top;
        if (y + fh(ZF_HEAD) > 0) {
            text(ZF_HEAD, CX + 3 * u, y, C(ZC_TEXT), (int)C(ZC_WINDOW), panes[pane].name);
            text_fit(ZF_SMALL, CX + 3 * u, y + fh(ZF_HEAD) + u, CW - 6 * u, C(ZC_DIM), (int)C(ZC_WINDOW), panes[pane].sub);
        }
    }
    for (int i = 0; i < nrows; i++)
        if (rows[i].y - top < cr[3] && rows[i].y - top + rows[i].h > cr[1])
            draw_row(i);
    int ty, th = bar_geom(&ty);
    if (th) {                           /* the scroll bar */
        zt_part(win, ZP_TRACK, W - SB, 0, SB, vh);
        zt_part(win, bar_drag >= 0 ? ZP_THUMB_H : ZP_THUMB, W - SB, ty, SB, th);
    }
    /* the status line: the last action, or the keys' hint */
    int sy = vh;
    unsigned sbg = side_bg();
    zt_fill(win, CX, sy, CW, H - sy, sbg);
    zt_fill(win, CX, sy, CW, 1, C(ZC_BORDER));
    const char *s = msg[0] ? msg : revert_at ? "Keep the new size? (Return keeps it, Esc goes back)" :
                    "Arrows move, Left and Right change, type to search, F1 the keys";
    text_fit(ZF_SMALL, CX + 3 * u, sy + u, CW - 6 * u, msg[0] ? C(ZC_TEXT) : C(ZC_DIM), (int)sbg, s);
}
/* ---- D70 29: only what changed drawn again, in one batch. The state each part is drawn from is kept as a number
 * (a hash) after a drawing; before the next, the parts whose number differs are damaged: a key that moves the focus
 * draws two rows, a change one, a hover two; a new pane, a scroll or a search draw the content whole ---- */
static unsigned hstr(unsigned h, const char *t) { while (t && *t) h = h * 31 + (u8)*t++; return h; }
static unsigned row_state(int i)
{
    struct row *r = &rows[i];
    unsigned h = hstr(hstr((unsigned)r->kind * 7u + (unsigned)r->id * 131u + (unsigned)(u16)r->y * 65599u +
                           (unsigned)r->h, r->label), r->text);
    if (r->id)
        h = h * 31u + (unsigned)getv(r->id) * 2654435761u + (unsigned)editable(r->id);
    h = h * 31u + (i == focus && area == 2) + 2u * (i == hot_row) + 4u * (revert_at != 0);
    if (r->kind == RK_FIELD) {
        int cap;
        char *b = field_of(r->id, &cap);
        if (b)
            h = hstr(h, b) * 31u + (ebuf == b ? (unsigned)ecur + 1u : 0u);
    }
    if (r->kind == RK_TEST) h = h * 31u + (unsigned)dc_state;
    if (r->kind == RK_CLOCK) h = h * 31u + sys_time();
    return h;
}
static unsigned side_state(int p)       /* p: a pane's row; NP: the search box */
{
    if (p == NP)
        return hstr(1u + (area == 0), query);
    return (p == pane && !query[0]) + 2u * (p == hot_pane) + 4u * (area == 1 && p == pane);   /* (only the chosen
                                         * pane's row shows whether the list has the keys: D75's zsettings-test) */
}
static unsigned rh_k[NROW], sh_k[NP + 1], st_k;
static int k_n = -1, k_top, k_pane, k_side, k_tot;
static unsigned k_q;
static void side_rows(int *ry, int *rh, int *first)
{
    int u = U();
    *ry = 2 * u + SBH + 2 * u;
    *rh = zt_th.row > fh(ZF_UI) + 2 * u ? zt_th.row : fh(ZF_UI) + 2 * u;
    int avail = (H - *ry) / *rh;
    *first = pane >= avail ? pane - avail + 1 : 0;
}
static void changes(void)
{
    int u = U(), vh = view_h(), ry, rh, first;
    side_rows(&ry, &rh, &first);
    unsigned st = hstr(revert_at ? 7u : 3u, msg);
    if (k_n != nrows || k_top != top || k_pane != pane || k_tot != ch_total || k_q != hstr(0, query))
        dirty |= 2;                     /* (a new pane, a scroll, a search: the content whole) */
    if (k_side != first)
        dirty |= 1;
    if (!(dirty & 2)) {
        for (int i = 0; i < nrows; i++)
            if (row_state(i) != rh_k[i]) {
                int y = rows[i].y - top, h = rows[i].h;
                if (y < 0) h += y, y = 0;
                if (y + h > vh) h = vh - y;
                zt_dmg_add(&dmg, CX, y, CW - SB, h);
            }
        if (st != st_k)
            zt_dmg_add(&dmg, CX, vh, CW, H - vh);
    }
    if (!(dirty & 1)) {
        if (side_state(NP) != sh_k[NP])
            zt_dmg_add(&dmg, 0, 0, SW - 1, ry);
        for (int p = first; p < NP && ry + rh <= H; p++, ry += rh)
            if (side_state(p) != sh_k[p])
                zt_dmg_add(&dmg, 0, ry, SW - 1, rh);
    }
    (void)u;
}
static void keep(void)
{
    int ry, rh, first;
    side_rows(&ry, &rh, &first);
    k_n = nrows, k_top = top, k_pane = pane, k_tot = ch_total, k_side = first, k_q = hstr(0, query);
    for (int i = 0; i < nrows; i++)
        rh_k[i] = row_state(i);
    for (int p = 0; p <= NP; p++)
        sh_k[p] = side_state(p);
    st_k = hstr(revert_at ? 7u : 3u, msg);
}
static void paint(int x, int y, int w, int h)
{
    cr[0] = (short)x, cr[1] = (short)y, cr[2] = (short)(x + w), cr[3] = (short)(y + h);
    if (x < SW)
        draw_side();
    if (x + w > CX)
        draw_content();
}
static void draw(void)
{
    if (win < 0)
        return;
    changes();
    if (dirty & 1) zt_dmg_add(&dmg, 0, 0, SW, H);
    if (dirty & 2) zt_dmg_add(&dmg, CX, 0, CW, H);
    dirty = 0;
    if (!dmg.n)
        return;
    zt_dmg_draw(win, &dmg, paint);
    keep();
    dpy_flush();
}
static void show_focus(void)            /* the focused row scrolled into view */
{
    if (focus < 0 || focus >= nrows)
        return;
    int vh = view_h(), u = U();
    if (rows[focus].y - u < top) top = rows[focus].y - u - (focus == 0 || rows[focus - 1].kind == RK_HEAD ? rows[focus - 1 >= 0 ? focus - 1 : 0].h : 0);
    if (rows[focus].y + rows[focus].h > top + vh) top = rows[focus].y + rows[focus].h - vh;
    if (top < 0) top = 0;
}

/* ================================================================ input */
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_NEXT, A_ACT, A_CANCEL, A_SEARCH, A_PGUP, A_PGDN, A_PREVPANE,
       A_NEXTPANE, A_HELP, A_QUIT, A_UNDO, A_N };
static const char *const actname[A_N] = { "none", "up", "down", "left", "right", "next", "activate", "cancel",
                                          "search", "page-up", "page-down", "previous-pane", "next-pane", "help",
                                          "quit", "undo" };
static const char defaults[] =
    "# zenith-settings' keys (docs/man/zenith-settings.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "# Letters typed without a key of their own search.\n[main]\n"
    "<Up> up\n<Down> down\n<Left> left\n<Right> right\n<Tab> next\n<Return> activate\n<Space> activate\n"
    "<Esc> cancel\n<C-f> search\n<S-Up> page-up\n<S-Down> page-down\n<C-Up> previous-pane\n<C-Down> next-pane\n"
    "<Help> help\n<F1> help\n<C-q> quit\n<C-w> quit\n<C-z> undo\n";
static struct kbind binds[48];
static struct keyset K = { actname, A_N, binds, 0, 48, "" };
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
    zt_add(box, zt_label("Keys of zenith-settings (~/.config/zenith-settings/keys)"));
    struct zt_w *l = zt_add(box, zt_list(n, help_item, 0));
    l->sw = (short)(40 * U());
    l->sh = (short)(10 * zt_th.row);
    helpw = zt_window("zenith-settings keys", box, 0, 0);
    if (helpw) {
        helpw->close = help_close;
        helpw->key = help_key;
    }
}
static void focus_step(int d)
{
    int i = focus;
    for (int k = 0; k < nrows; k++) {
        i = i < 0 ? (d > 0 ? 0 : nrows - 1) : i + d;
        if (i < 0 || i >= nrows)
            break;
        if (focusable(&rows[i])) {
            focus = i;
            show_focus();
            return;
        }
    }
    if (d < 0 && focus >= 0) {          /* above the first: the heading in view */
        top = 0;
    }
}
static void pane_set(int p)
{
    if (p < 0 || p >= NP)
        return;
    if (ebuf) ebuf = 0;
    if (p != P_PASSWORDS) kr_wipe_field();   /* (D75: the old password never outlives its page) */
    pane = p;
    query[0] = 0;
    top = 0;
    focus = -1;
    if (p == P_TIME) time_fields();
    rebuild();
    if (area == 2)                      /* (moving between panes from the settings: the first of the new pane's) */
        focus_step(1);
    if (verbose)
        dprintf(1, "zenith-settings: pane %s, %d rows\n", panes[p].name, nrows);
}
static void search_changed(void)
{
    top = 0;
    focus = -1;
    rebuild();
    for (int i = 0; i < nrows; i++)
        if (focusable(&rows[i])) { focus = i; break; }
    if (verbose)
        dprintf(1, "zenith-settings: search \"%s\": %d rows\n", query, nrows);
}
static void activate(void)
{
    if (focus < 0 || focus >= nrows)
        return;
    struct row *r = &rows[focus];
    int cap;
    char *b;
    switch (r->kind) {
    case RK_TOGGLE: setv(r->id, !getv(r->id)); break;
    case RK_BUTTON: if (editable(r->id)) button(r->id, r->idx); else say("Only root does this"); break;
    case RK_FIELD:
        if (!editable(r->id)) { say("Only root changes this"); break; }
        b = field_of(r->id, &cap);
        if (ebuf == b) {                /* Return in the field: done */
            ebuf = 0;
            field_done(r->id);
        } else if (b) {
            ebuf = b;
            ecap = cap;
            ecur = (int)strlen(b);
            eall = 0;
        }
        break;
    case RK_TEST: break;
    case RK_SPIN: case RK_CHOICE: case RK_SWATCH: case RK_THEMES: case RK_SLIDER:
        setv(r->id, getv(r->id) + 1 < nvals(r->id) ? getv(r->id) + 1 : 0);
        break;
    }
}
static void change(int d)
{
    if (focus < 0 || focus >= nrows)
        return;
    struct row *r = &rows[focus];
    if (r->kind == RK_SPIN || r->kind == RK_CHOICE || r->kind == RK_SWATCH || r->kind == RK_THEMES ||
        r->kind == RK_SLIDER) {
        int v = getv(r->id);
        if (v < 0) v = d > 0 ? -1 : 0;
        if (v + d >= 0 && v + d < nvals(r->id))
            setv(r->id, v + d);
    } else if (r->kind == RK_TOGGLE)
        setv(r->id, d > 0);
}
static void act(int a)
{
    msg[0] = 0;
    switch (a) {
    case A_UP:
        if (area == 1) pane_set(pane > 0 ? pane - 1 : 0);
        else if (area == 2) focus_step(-1);
        break;
    case A_DOWN:
        if (area == 0) { area = query[0] ? 2 : 1; if (area == 2 && focus < 0) focus_step(1); }
        else if (area == 1) pane_set(pane < NP - 1 ? pane + 1 : pane);
        else focus_step(1);
        break;
    case A_LEFT: if (area == 2) change(-1); else if (area == 1 && query[0]) area = 0; break;
    case A_RIGHT:
        if (area == 1) { area = 2; if (focus < 0) focus_step(1); }
        else if (area == 2) change(1);
        break;
    case A_NEXT:
        area = (area + 1) % 3;
        if (area == 1 && query[0]) area = 2;
        if (area == 2 && focus < 0) focus_step(1);
        break;
    case A_ACT:
        if (revert_at) { mode_keep(1); rebuild(); break; }
        if (area == 0) { area = 2; if (focus < 0) focus_step(1); break; }
        if (area == 1) { area = 2; if (focus < 0) focus_step(1); break; }
        activate();
        break;
    case A_CANCEL:
        if (revert_at) { mode_keep(0); rebuild(); break; }
        if (query[0]) { query[0] = 0; area = 1; rebuild(); top = 0; break; }
        quit = 1;                       /* (nothing to cancel: the window closes, as the viewer's; the partner
                                         * 2026-12-14. The key is the keys file's "cancel") */
        break;
    case A_SEARCH: area = 0; break;
    case A_PGUP: top -= view_h() * 3 / 4; if (top < 0) top = 0; break;
    case A_PGDN: top += view_h() * 3 / 4; layout(); break;
    case A_PREVPANE: pane_set(pane > 0 ? pane - 1 : NP - 1); break;
    case A_NEXTPANE: pane_set(pane < NP - 1 ? pane + 1 : 0); break;
    case A_HELP: help(); break;
    case A_QUIT: quit = 1; break;
    case A_UNDO: undo(); break;
    }
}
static int prefix;
/* a key in the field being edited: the kit's field keys (zt.c field_key, 2026-12-23: one system): Ctrl-A chooses the
 * whole text (typing, Backspace or Del replaces it), Ctrl-B/F or the arrows move a character, Shift-Left goes to the
 * start, Shift-Right or Ctrl-E to the end, Ctrl-K cuts to the end, Ctrl-U to the start, Amiga+X empties the field */
static void field_key(const struct dpyev *e, int k)
{
    int l = (int)strlen(ebuf);
    if (e->qual & (GQ_LAMIGA | GQ_RAMIGA)) {
        if (e->ch[0] == 'x' || e->ch[0] == 'X')
            ebuf[0] = 0, ecur = 0, eall = 0;
        return;
    }
    if (k == 1) {
        eall = l > 0;
        ecur = l;
        return;
    }
    if (eall) {                         /* chosen: typing, Backspace or Del replaces it; any other key ends the choice */
        eall = 0;
        if (k == 8 || k == 127 || ((u8)e->ch[0] >= 0x20 && e->ch[0] != 0x7F && k != 13 && k != 10 && k != 27)) {
            ebuf[0] = 0;
            l = ecur = 0;
            if (k == 8 || k == 127)
                return;
        }
    }
    if (k == 13 || k == 10) {
        int id = rows[focus].id;
        ebuf = 0;
        field_done(id);
    } else if (k == 27) {
        ebuf = 0;
    } else if (k == 8) {
        if (ecur > 0) {
            int p = ecur - 1;
            while (p > 0 && ((u8)ebuf[p] & 0xC0) == 0x80) p--;
            memmove(ebuf + p, ebuf + ecur, (u32)(l - ecur + 1));
            ecur = p;
        }
    } else if (k == 127) {
        if (ecur < l) {
            int p = ecur + 1;
            while (p < l && ((u8)ebuf[p] & 0xC0) == 0x80) p++;
            memmove(ebuf + ecur, ebuf + p, (u32)(l - p + 1));
        }
    } else if (k == ZK_LEFT || k == 2) {
        while (ecur > 0 && ((u8)ebuf[--ecur] & 0xC0) == 0x80) ;
    } else if (k == ZK_RIGHT || k == 6) {
        while (ecur < l && ((u8)ebuf[++ecur] & 0xC0) == 0x80) ;
    } else if (k == ZK_SLEFT) {
        ecur = 0;
    } else if (k == ZK_SRIGHT || k == 5) {
        ecur = l;
    } else if (k == 11) {
        ebuf[ecur] = 0;
    } else if (k == 21) {
        memmove(ebuf, ebuf + ecur, (u32)(l - ecur + 1));
        ecur = 0;
    } else {
        int n = 0;
        while (n < 4 && e->ch[n]) n++;
        if (n && (u8)e->ch[0] >= 0x20 && e->ch[0] != 0x7F && l + n < ecap) {
            memmove(ebuf + ecur + n, ebuf + ecur, (u32)(l - ecur + 1));
            memcpy(ebuf + ecur, e->ch, (u32)n);
            ecur += n;
        }
    }
}
static void key(const struct dpyev *e)
{
    if (e->code & 0x80)
        return;
    int k = keys_code(e), d = keys_wheel(e);
    if (d) {                            /* (D135) the page scrolls */
        if (e->x >= SW) { top += d * fh(ZF_UI); layout(); dirty |= 2; }
        return;
    }
    if (!k)
        return;
    if (ebuf && focus >= 0) {           /* a field being edited has the keys it uses */
        if (k == ZK_UP || k == ZK_DOWN || k == 9) {
            ebuf = 0;
        } else {
            field_key(e, k);
            return;
        }
    }
    if (area == 0 && k == 1) {          /* Ctrl-A: the search's text chosen; typing or Backspace replaces it */
        qall = query[0] != 0;
        return;
    }
    if (area == 0 && qall) {
        qall = 0;
        if (k == 8 || k == 127 || (e->ch[0] && (u8)e->ch[0] >= 0x20 && e->ch[0] != 0x7F)) {
            query[0] = 0;
            if (k == 8 || k == 127) {
                search_changed();
                area = 0;
                return;
            }
        }
    }
    if (area == 0 && (k == 8 || k == 127)) {
        int l = (int)strlen(query);
        while (l > 0 && ((u8)query[--l] & 0xC0) == 0x80) ;
        query[l > 0 ? l : 0] = 0;
        search_changed();
        area = 0;
        return;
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
    int typed = e->ch[0] && (u8)e->ch[0] >= 0x21 && e->ch[0] != 0x7F;     /* (a letter: the search, also Space there) */
    if (b && b->act && !(area == 0 && (typed || k == ' '))) {
        act(b->act);
        return;
    }
    int n = 0;
    while (n < 4 && e->ch[n]) n++;
    if (n && (u8)e->ch[0] >= 0x20 && e->ch[0] != 0x7F) {
        int ql = (int)strlen(query);
        if (ql + n < (int)sizeof query) {
            memcpy(query + ql, e->ch, (u32)n);
            query[ql + n] = 0;
            area = 0;
            search_changed();
            area = 0;
        }
    }
}
/* where a click lands: a row and the control's value under x (-1 none) */
static int value_at(const struct row *r, int x, int y)
{
    int u = U(), cx = CX + 3 * u + LW, n = nvals(r->id);
    switch (r->kind) {
    case RK_CHOICE: return x < cx || x >= cx + CTW || n <= 0 ? -1 : (x - cx) * n / CTW;
    case RK_SPIN: return x < cx || x >= cx + CTW ? -1 : x < cx + CTW / 2 ? getv(r->id) - 1 : getv(r->id) + 1;
    case RK_SLIDER: {
        int vw = zt_textw(ZF_SMALL, "0000000 ms", 10) < CTW / 3 ? zt_textw(ZF_SMALL, "0000000 ms", 10) : CTW / 3;
        int tw = CTW - vw - 2 * u;
        if (x < cx - u || x > cx + tw + u || n <= 1) return -1;
        int v = ((x - cx) * (n - 1) + tw / 2) / tw;
        return v < 0 ? 0 : v >= n ? n - 1 : v;
    }
    case RK_SWATCH: {
        int s = CTL - 2 * u, k = (x - cx) / (s + 2 * u);
        return x < cx || k >= n ? -1 : k;
    }
    case RK_THEMES: {
        int gap = 3 * u, cols, cw = card_w(&cols), x0 = CX + 3 * u, c = (x - x0) / (cw + gap);
        int k = (y - r->y) / card_h() * cols + c;   /* (y as the rows') */
        return x < x0 || c >= cols || k < 0 || k >= n ? -1 : k;
    }
    }
    return -1;
}
static void click(const struct dpyev *e)
{
    int x = e->x, y = e->y, down = !(e->code & 0x80);
    if ((e->code & 0x7F) != 1)
        return;
    if (bar_drag >= 0) { bar_drag = -1; dirty |= 2; }
    if (!down)
        return;
    msg[0] = 0;
    if (ebuf) ebuf = 0;
    int u = U();
    if (x < SW) {
        if (y < 2 * u + SBH + u) { area = 0; return; }
        int ry = 2 * u + SBH + 2 * u, rh = zt_th.row > fh(ZF_UI) + 2 * u ? zt_th.row : fh(ZF_UI) + 2 * u;
        int avail = (H - ry) / rh, first = pane >= avail ? pane - avail + 1 : 0;
        int p = y >= ry ? first + (y - ry) / rh : -1;
        if (p >= 0 && p < NP) { area = 1; pane_set(p); }
        return;
    }
    if (y >= view_h())
        return;
    if (x >= W - SB && ch_total > view_h()) {   /* the scroll bar: a page */
        int ty, th = bar_geom(&ty);
        if (y >= ty && y < ty + th) { bar_drag = y - ty; dirty |= 2; }
        else act(y < ty ? A_PGUP : A_PGDN);
        return;
    }
    int cy = y + top;
    for (int i = 0; i < nrows; i++)
        if (cy >= rows[i].y && cy < rows[i].y + rows[i].h) {
            struct row *r = &rows[i];
            if (!focusable(r))
                break;
            area = 2;
            focus = i;
            if (r->kind == RK_TEST) {
                dc_state = e->arg == 2 && dc_state == 1 ? 2 : 1;
                dc_t = sys_ticks();
            } else if (r->kind == RK_TOGGLE || r->kind == RK_BUTTON || r->kind == RK_FIELD)
                activate();
            else {
                int v = value_at(r, x, cy);
                if (v >= 0 && v < nvals(r->id))
                    setv(r->id, v);
            }
            break;
        }
}
static void motion(const struct dpyev *e)
{
    int hp = -1, hr = -1, u = U();
    if (bar_drag >= 0) {                /* the thumb follows the pointer */
        int ty, th = bar_geom(&ty), vh = view_h(), nt = top;
        if (!(e->qual & GQ_LBUTTON)) bar_drag = -1;
        else if (th && vh > th) nt = (e->y - bar_drag) * (ch_total - vh) / (vh - th);
        if (nt > ch_total - vh) nt = ch_total - vh;
        if (nt < 0) nt = 0;
        top = nt;
        dirty |= 2;
        return;
    }
    if (e->x < SW) {
        int ry = 2 * u + SBH + 2 * u, rh = zt_th.row > fh(ZF_UI) + 2 * u ? zt_th.row : fh(ZF_UI) + 2 * u;
        int avail = (H - ry) / rh, first = pane >= avail ? pane - avail + 1 : 0;
        if (e->y >= ry && first + (e->y - ry) / rh < NP)
            hp = first + (e->y - ry) / rh;
    } else if (e->y < view_h())
        for (int i = 0; i < nrows; i++)
            if (e->y + top >= rows[i].y && e->y + top < rows[i].y + rows[i].h && focusable(&rows[i]))
                hr = i;
    if (hp != hot_pane) { hot_pane = hp; }
    if (hr != hot_row) { hot_row = hr; }
}
static int event(struct dpyev *e)
{
    if ((int)e->win != win)
        return 0;                       /* (the keys window: the kit's) */
    switch (e->type) {
    case EV_EXPOSE: zt_dmg_add(&dmg, e->x, e->y, e->w, e->h); break;
    case EV_RESIZE: W = e->w; H = e->h; layout(); dirty = 3; break;
    case EV_KEY: key(e); break;
    case EV_BUTTON: click(e); break;
    case EV_MOTION: motion(e); break;
    case EV_ENTER: if (!e->arg) { hot_pane = hot_row = -1; } break;
    case EV_CLOSE: quit = 1; break;
    case EV_MENU: break;
    }
    return 1;
}
static void theme_changed(void)
{
    if (verbose)
        dprintf(1, "zenith-settings: theme %s, accent #%06X, scale %d, font %s %d\n", zt_th.name, C(ZC_ACCENT), zt_th.q,
                zt_th.font[ZF_UI].name, zt_th.font[ZF_UI].size);
    layout();
    themes_read();
    rebuild();
    dirty = 3;
}

static const char USAGE[] = "usage: zenith-settings [-v] [PANE]\n       zenith-settings -K\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1;
    if (argc == 2 && !strcmp(argv[1], "-K")) {
        dprintf(1, "%s", defaults);
        return 0;
    }
    for (; a < argc && argv[a][0] == '-'; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1)
        zusage(USAGE);
    if (a < argc) {                     /* a pane by (the start of) its name */
        int p = -1;
        for (int i = 0; i < NP && p < 0; i++)
            if (prefix_ci(panes[i].name, argv[a]))
                p = i;
        if (p < 0) {
            dprintf(2, "zenith-settings: %s: no such pane (appearance, display, keyboard, mouse, date, sound, "
                    "network, users, passwords, startup, about)\n", argv[a]);
            return 2;
        }
        pane = p;
    }
    u32 t0 = sys_hrtime();
    int r = zt_open("zenith-settings");
    if (r < 0) {
        dprintf(2, "zenith-settings: the display server: %s\n", zstrerror(r) ? zstrerror(r) : "not reachable");
        return 1;
    }
    if (keys_load(&K, defaults, sizeof defaults - 1, "zenith-settings") && verbose)
        dprintf(1, "zenith-settings: wrote ~/.config/zenith-settings/keys\n");
    if (K.bad[0])
        dprintf(2, "zenith-settings: keys: %s\n", K.bad);
    zt_prefs_read(&P);
    P0 = P;
    snprintf(wpath, sizeof wpath, "%s", P.wallpath);
    themes_read();
    fonts_read();
    modes_read();
    keymaps_read();
    time_fields();
    memset(&ms, 0, sizeof ms);
    ms.size = sizeof ms;
    ms_ok = dpy_call(DPY_MOUSE, (unsigned)&ms, DPYMO_GET, 0, 0) == 0;
    ms0 = ms;
    W = dpy_w >= 800 ? 680 * zt_th.q / 2 : dpy_w - 24;     /* (at the kit's scale: 1020 x 690 at 1.5x) */
    H = dpy_h >= 600 ? 460 * zt_th.q / 2 : dpy_h - (dpy_h < 300 ? 84 : 110);    /* (the panel and the frame above it) */
    if (dpy_w >= 800 && W > dpy_w - 24) W = dpy_w - 24;
    if (dpy_h >= 600 && H > dpy_h - 110) H = dpy_h - 110;
    if (H < 160) H = 160;
    win = dpy_window(WK_NORMAL, "Settings", -1, -1, W, H, WF_MOTION);
    if (win < 0) {
        dprintf(2, "zenith-settings: the window: %s\n", zstrerror(win) ? zstrerror(win) : "refused");
        return 1;
    }
    struct dpyinfo in;
    if (dpy_info(win, &in) == 0) {
        W = in.w;
        H = in.h;
    }
    zt_event_hook = event;
    zt_theme_hook = theme_changed;
    zt_lost_hook = theme_changed;
    area = 1;
    rebuild();
    draw();
    if (verbose && dpy_info(win, &in) == 0)
        dprintf(1, "zenith-settings: window %d at %d,%d inside %dx%d on %dx%d at scale %d/2, pane %s, %d themes, %d "
                "fonts, %d sizes, %d keymaps, shown in %u ms\n", win, in.ix, in.iy, W, H, dpy_w, dpy_h, zt_th.q,
                panes[pane].name, nth, nfonts, nmodes, nkms, (sys_hrtime() - t0) / 709u);
    for (int i = 0; verbose && i < nmodes; i++) {
        char b[48];
        dprintf(1, "zenith-settings: size %s\n", vname(I_MODE, i, b));
    }
    u32 last_sec = sys_time();
    while (!quit) {
        /* (audit 2026-12-24, desktop-16) woken by the clock only while something is due: a size to be kept or put
         * back, the clock's page, the double-click try, a message's end; else asleep until an event */
        if (zt_step(revert_at || pane == P_TIME || dc_state == 1 ? 25 : msg[0] ? 50 : -1) <= 0)
            break;
        if (revert_at && (int)(sys_ticks() - (u32)revert_at) >= 0) {
            mode_keep(0);
            rebuild();
            dirty = 3;
        }
        if (dc_state == 1 && sys_ticks() - dc_t > (u32)ms.dclick * 2) { dc_state = 0; }
        if (pane == P_TIME && !query[0] && sys_time() != last_sec)
            last_sec = sys_time();      /* (the clock's row: its state changed, drawn by itself) */
        if (msg[0] && sys_ticks() - msg_t > 600) { msg[0] = 0; }
        while (sys_waitnb(-1) >= 0)
            ;
        draw();
    }
    if (revert_at)
        mode_keep(0);
    kr_wipe_field();
    zt_end();
    return 0;
}
