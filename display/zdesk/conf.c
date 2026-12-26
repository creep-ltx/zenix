/* SPDX-License-Identifier: GPL-2.0-only */
/* zdesk's settings (docs/man/zdesk.txt "FILES"): the theme /etc/zdesk/themes/NAME.theme (NAME from -theme, else the
 * file theme, else flat), the keys, the bar, the Zenix menu and the desktop's icons; for each, the user's
 * ~/.config/zdesk/NAME wins over /etc/zdesk/NAME. A bad line is said on standard error with its file and number and
 * skipped; a missing file leaves the theme's or the built-in default. */
#include "zdesk.h"
#include "../keys.h"

struct theme th;
struct item menu_items[NITEM], icons[NITEM];
int nmenu_items, nicons;
struct block blocks[NBLOCK];
int nblocks;

int pen_shown(int p) { p &= 15; return depth >= 4 ? p : depth == 3 ? th.map8[p] : th.map4[p]; }
static int light(int p) { int c = th.st.palette[th.four[p]]; return 3 * (c >> 8 & 15) + 6 * (c >> 4 & 15) + (c & 15); }
int pen_over(int p, int bg)
{
    int q = pen_shown(p), best = 0;
    if (depth != 2 || q != bg) return q;
    for (int i = 1; i < 4; i++)         /* 4 colours, and both became one: the one that stands out most */
        if ((light(i) - light(bg)) * (light(i) - light(bg)) > (light(best) - light(bg)) * (light(best) - light(bg))) best = i;
    return best;
}
int pen(int role)
{
    static const u8 on[R_N] = {         /* what a role stands on, + 1 */
        [R_BARLINE] = R_BAR + 1, [R_BARFG] = R_BAR + 1, [R_LOGO] = R_BAR + 1, [R_BARDIM] = R_BAR + 1, [R_CLOCK] = R_BAR + 1, [R_BARCURBG] = R_BAR + 1,
        [R_BARCUR] = R_BARCURBG + 1, [R_ICONFG] = R_DESK + 1, [R_WINFG] = R_WINBG + 1, [R_BTNFG] = R_BTN + 1, [R_MENUFG] = R_MENUBG + 1,
        [R_SELBG] = R_MENUBG + 1, [R_SELFG] = R_SELBG + 1 };
    int p = th.role[role], b = on[role] - 1;
    if (p == 255) return 255;
    if (b < 0 || depth != 2 || th.role[b] == 255 || th.role[b] == p) return pen_shown(p);
    return pen_over(p, b == R_BARCURBG || b == R_SELBG ? pen(b) : pen_shown(th.role[b]));        /* (two deep at most) */
}
/* four colours stand for all: each other one is the nearest of them */
static void map4(void)
{
    for (int i = 0; i < 16; i++) {
        int c = th.st.palette[i], best = 0, bd = 1 << 30;
        for (int k = 0; k < 4; k++) {
            int q = th.st.palette[th.four[k]], r = (c >> 8 & 15) - (q >> 8 & 15), g = (c >> 4 & 15) - (q >> 4 & 15), b = (c & 15) - (q & 15);
            int d = 3 * r * r + 4 * g * g + 2 * b * b;
            if (d < bd) { bd = d; best = k; }
        }
        th.map4[i] = (u8)best;
    }
}
void pens_palette(struct dpystyle *st)
{
    if (depth >= 4) return;
    for (int i = 0; i < 16; i++)
        st->palette[i] = depth == 2 ? th.st.palette[th.four[i < 4 ? i : th.map4[i]]] : th.st.palette[i < 8 ? i : th.map8[i]];
}

const char *conf_file(const char *name, char *buf)
{
    const char *h = getenv("HOME");
    struct ustat st;
    if (h && strlen(h) + strlen(name) + 16 < ZPATH_MAX) {
        strcpy(buf, h);
        strcat(buf, "/.config/zdesk/");
        strcat(buf, name);
        if (sys_stat(buf, &st) == 0)
            return buf;
    }
    strcpy(buf, "/etc/zdesk/");
    strcat(buf, name);
    return buf;
}

/* the whole file into memory (zslurp, libz: at most 16 KB; a longer one is refused, never cut), or 0 */
static char *slurp(const char *path)
{
    char *b = zslurp(path, 16384, 0);
    if (!b && zerrno == EFBIG)
        dprintf(2, "zdesk: %s: longer than 16 KB: not read\n", path);
    return b;
}
static char *next_line(char **p)
{
    char *s = *p;
    if (!*s)
        return 0;
    char *e = strchr(s, '\n');
    if (e) { *e = 0; *p = e + 1; } else *p = s + strlen(s);
    return s;
}
static void bad(const char *f, int ln, const char *what)
{
    dprintf(2, "zdesk: %s line %d: %s: not used\n", f, ln, what);
}
static char *dup_rest(const char *s)   /* the rest of a line after "=", trimmed */
{
    while (*s == ' ' || *s == '\t') s++;
    char *d = strdup(s);
    return d;
}

/* ---- the theme ---- */
static const char *const rolenames[R_N] = { "desk", "bar", "barline", "barfg", "logo", "barcur", "barcurbg", "bardim",
    "clock", "iconfg", "labelbg", "ik", "if", "ia", "iw", "id", "winbg", "winfg", "btn", "btnfg", "menubg", "menufg",
    "selbg", "selfg" };
static int hex12(const char *s) { return (int)strtoul(s, 0, 16) & 0xFFF; }
static int theme_load(const char *name)
{
    char path[ZPATH_MAX];
    if (strlen(name) > 15 || strchr(name, '/'))
        return -1;
    strcpy(path, "/etc/zdesk/themes/");
    strcat(path, name);
    strcat(path, ".theme");
    char *b = slurp(path), *p = b, *l;
    if (!b) {
        dprintf(2, "zdesk: the theme %s: %s\n", path, zwhy("not there"));
        return -1;
    }
    strcpy(th.name, name);
    int ln = 0, g = -1, row = 0;
    while ((l = next_line(&p))) {
        ln++;
        if (l[0] == '|' && g >= 0) {    /* a gadget's picture, a row of pens: . none, 0-9 a-f */
            if (row < 12) {
                strncpy(th.gad[g][row], l + 1, 15);
                if ((int)strlen(l + 1) > th.gadw[g]) th.gadw[g] = (u8)(strlen(l + 1) > 15 ? 15 : strlen(l + 1));
                th.gadh[g] = (u8)++row;
            }
            continue;
        }
        g = -1;
        char *w[20];
        int n = conf_words(l, w, 20);
        if (!n)
            continue;
        if (!strcmp(w[0], "palette") && n == 17) {
            for (int i = 0; i < 16; i++) th.st.palette[i] = (u16)hex12(w[i + 1]);
        } else if (!strcmp(w[0], "map8") && n == 17) {
            for (int i = 0; i < 16; i++) th.map8[i] = (u8)(atoi(w[i + 1]) & 7);
        } else if (!strcmp(w[0], "four") && n == 5) {
            for (int i = 0; i < 4; i++) th.four[i] = (u8)(atoi(w[i + 1]) & 15);
        } else if (!strcmp(w[0], "frame") && n == 9) {
            th.st.left = (u8)atoi(w[1]); th.st.right = (u8)atoi(w[2]); th.st.top = (u8)atoi(w[3]);
            th.st.bottom = (u8)atoi(w[4]); th.st.title = (u8)atoi(w[5]); th.st.bevel = (u8)atoi(w[6]);
            th.st.shadow = (u8)atoi(w[7]); th.st.centre = (u8)atoi(w[8]);
        } else if (!strcmp(w[0], "pens") && n == 11) {
            th.st.border[0] = (u8)atoi(w[1]); th.st.border[1] = (u8)atoi(w[2]);
            th.st.bar[0] = (u8)atoi(w[3]); th.st.bar[1] = (u8)atoi(w[4]);
            th.st.text[0] = (u8)atoi(w[5]); th.st.text[1] = (u8)atoi(w[6]);
            th.st.light = (u8)atoi(w[7]); th.st.dark = (u8)atoi(w[8]); th.st.shadowc = (u8)atoi(w[9]);
            th.st.stripes = (u8)atoi(w[10]);
        } else if (!strcmp(w[0], "role") && n == 3) {
            int k = -1;
            for (int i = 0; i < R_N; i++) if (!strcmp(w[1], rolenames[i])) k = i;
            if (k < 0) bad(path, ln, w[1]);
            else th.role[k] = (u8)(!strcmp(w[2], "none") ? 255 : atoi(w[2]) & 15);
        } else if (!strcmp(w[0], "gadget") && n == 4) {
            int k = !strcmp(w[1], "close") ? 0 : !strcmp(w[1], "min") ? 1 : !strcmp(w[1], "zoom") ? 2 : -1;
            int off = atoi(w[3]);
            if (k < 0 || off < 0 || off > 120) { bad(path, ln, "gadget"); continue; }
            th.st.gadx[k] = (u8)(!strcmp(w[2], "right") ? 128 + off : off ? off : 1);
            g = k; row = 0; th.gadw[k] = th.gadh[k] = 0;
        } else if (!strcmp(w[0], "menus") && n == 2) {
            th.menus = (u8)(!strcmp(w[1], "click") ? M_CLICK : !strcmp(w[1], "hold") ? M_HOLD : M_CLICK | M_HOLD);
        } else if (!strcmp(w[0], "drag") && n == 2) {
            th.drag = !strcmp(w[1], "outline") ? DRAG_OUTLINE : !strcmp(w[1], "whole") ? 0 : -1;
        } else if (!strcmp(w[0], "bar") && n >= 2) {
            int z = !strcmp(w[1], "left") ? 0 : !strcmp(w[1], "middle") ? 1 : !strcmp(w[1], "right") ? 2 : -1;
            if (z < 0) { bad(path, ln, "bar"); continue; }
            th.bar[z][0] = 0;
            for (int i = 2; i < n; i++) {
                if (strlen(th.bar[z]) + strlen(w[i]) + 2 >= sizeof th.bar[z]) break;
                if (i > 2) strcat(th.bar[z], " ");
                strcat(th.bar[z], w[i]);
            }
        } else
            bad(path, ln, w[0]);
    }
    free(b);
    return 0;
}

/* "LABEL = COMMAND" (the menu), "ART LABEL = COMMAND" (the icons) */
static void item_file_max(const char *name, struct item *it, int *n, int art, int max)
{
    char path[ZPATH_MAX];
    conf_file(name, path);
    char *b = slurp(path), *p = b, *l;
    if (!b)
        return;
    int ln = 0;
    while ((l = next_line(&p)) && *n < max) {
        ln++;
        while (*l == ' ') l++;
        if (!*l || *l == '#')
            continue;
        char *eq = strstr(l, " = ");
        if (!eq) { bad(path, ln, "no \" = \""); continue; }
        *eq = 0;
        struct item *t = &it[*n];
        memset(t, 0, sizeof *t);
        if (art) {
            char *sp = strchr(l, ' ');
            if (!sp || sp - l >= 8) { bad(path, ln, "no picture"); continue; }
            *sp = 0;
            strcpy(t->art, l);
            l = sp + 1;
        }
        t->label = strdup(l);
        t->cmd = dup_rest(eq + 3);
        if (!t->label || !t->cmd) {
            free(t->label);
            free(t->cmd);
            dprintf(2, "zdesk: %s: out of memory\n", path);
            break;
        }
        (*n)++;
    }
    if (l && *n >= max)
        dprintf(2, "zdesk: %s: more than %d entries: the rest are not used\n", path, max);
    free(b);
}
static void item_file(const char *name, struct item *it, int *n, int art) { item_file_max(name, it, n, art, NITEM); }

/* the Amiga menu (D57 15.2): ~/.config/zdesk/amiga, the menu file's format, written by zine install; read again when
 * the Zenix menu opens and the file changed (its inode, time or size: zine install renames a new file over it) */
struct item amiga_items[NAMIGA];
int namiga;
char amiga_sub[NAMIGA * 64 + 1];        /* the "Amiga" item's sub-items, as a program's menu text has them (MNU_SUB) */
void amiga_load(void)
{
    static u32 ino, mtime, size, looked;
    char path[ZPATH_MAX];
    struct ustat st;
    /* (looked at most every 5 s: the file's stat took 9 ms of every opening of the Zenix menu on a stock A1200, D125;
     * an install still shows within seconds) */
    if (looked && (u32)(sys_ticks() - looked) < 500)
        return;
    looked = sys_ticks() | 1;
    if (sys_stat(conf_file("amiga", path), &st) < 0)
        st.ino = st.mtime = st.size = 0;
    if (st.ino == ino && st.mtime == mtime && st.size == size)
        return;
    ino = st.ino, mtime = st.mtime, size = st.size;
    for (int i = 0; i < namiga; i++) {
        free(amiga_items[i].label);
        free(amiga_items[i].cmd);
    }
    namiga = 0;
    item_file_max("amiga", amiga_items, &namiga, 0, NAMIGA);
    {                                   /* /etc/bootmenu (zinstall writes it): "menu", and "amigaos" where it is offered */
        char *bm = zslurp("/etc/bootmenu", 256, 0);
        bm_menu = bm && strstr(bm, "menu") != 0;
        bm_amigaos = bm_menu && strstr(bm, "amigaos") != 0;
        free(bm);
    }
    u32 k = 0;
    for (int i = 0; i < namiga; i++) {
        u32 l = strlen(amiga_items[i].label);
        if (l > 60)
            l = 60;
        amiga_sub[k++] = MNU_SUB;
        for (u32 j = 0; j < l; j++)     /* (a label's own control bytes would end it: made spaces) */
            amiga_sub[k++] = (u8)amiga_items[i].label[j] < 32 ? ' ' : amiga_items[i].label[j];
    }
    amiga_sub[k] = 0;
}


static void bar_file(void)
{
    char path[ZPATH_MAX], *b = slurp(conf_file("bar", path)), *p, *l;
    char zone[3][160];
    for (int z = 0; z < 3; z++) strcpy(zone[z], th.bar[z]);
    if (b) {                            /* the file's zones replace the theme's (a zone it names) */
        int ln = 0, seen[3] = { 0, 0, 0 };
        p = b;
        while ((l = next_line(&p))) {
            ln++;
            while (*l == ' ') l++;
            if (!*l || *l == '#') continue;
            char *sp = strchr(l, ' ');
            if (!sp) { bad(path, ln, l); continue; }
            *sp++ = 0;
            int z = !strcmp(l, "left") ? 0 : !strcmp(l, "middle") ? 1 : !strcmp(l, "right") ? 2 : -1;
            if (z < 0) { bad(path, ln, l); continue; }
            if (!seen[z]++) zone[z][0] = 0;
            if (strlen(zone[z]) + strlen(sp) + 3 < sizeof zone[z]) {
                if (zone[z][0]) strcat(zone[z], " ; ");
                strcat(zone[z], sp);
            }
        }
        free(b);
    }
    /* each zone: modules, a command block being "cmd N COMMAND..." up to a ";" or the line's end */
    for (int z = 0; z < 3; z++) {
        char *s = zone[z], *w[24];
        int n = conf_words(s, w, 24);
        for (int i = 0; i < n && nblocks < NBLOCK; i++) {
            struct block *k = &blocks[nblocks];
            memset(k, 0, sizeof *k);
            k->zone = (u8)z;
            k->fd = -1;
            if (!strcmp(w[i], ";")) continue;
            if (!strcmp(w[i], "zenix")) k->kind = B_ZENIX;
            else if (!strcmp(w[i], "menus")) k->kind = B_MENUS;
            else if (!strcmp(w[i], "windows")) k->kind = B_WINDOWS;
            else if (!strcmp(w[i], "workspaces")) k->kind = B_WORKSPACES;
            else if (!strcmp(w[i], "clock")) { k->kind = B_CLOCK; k->every = 1; }
            else if (!strcmp(w[i], "memory")) { k->kind = B_MEMORY; k->every = 10; }
            else if (!strcmp(w[i], "network")) { k->kind = B_NETWORK; k->every = 10; }
            else if (!strcmp(w[i], "cpu")) { k->kind = B_CPU; k->every = 3600; }
            else if (!strcmp(w[i], "cmd") && i + 2 < n) {
                k->kind = B_CMD;
                int e = atoi(w[i + 1]);
                if (e < 1) {
                    dprintf(2, "zdesk: the bar: a command every %d s: every 1 s, the least\n", e);
                    e = 1;              /* D38 revision 2: never under a second, so a 68020 is not kept busy */
                }
                k->every = (u16)e;
                char l[128] = "";
                i += 2;
                for (; i < n && strcmp(w[i], ";"); i++) {
                    if (strlen(l) + strlen(w[i]) + 2 >= sizeof l) break;
                    if (l[0]) strcat(l, " ");
                    strcat(l, w[i]);
                }
                if (!(k->cmd = strdup(l))) {
                    dprintf(2, "zdesk: the bar: out of memory\n");
                    continue;
                }
            } else {
                dprintf(2, "zdesk: the bar: %s: no such module\n", w[i]);
                continue;
            }
            nblocks++;
        }
        if (nblocks >= NBLOCK)
            dprintf(2, "zdesk: the bar: more than %d modules: the rest are not shown\n", NBLOCK);
    }
}

/* the user's screen file (zdesk(1) FILES; DESIGN D62: ~/.config/screen/screen, else the older ~/.config/zdesk/screen;
 * the system's /etc/screen is displayd's, read when it started): its desktop mode (DPYM_*), depth (0: as it is), its
 * font's name ("" the 8 x 8) and size -> 0, or -1 (no file of the user's, or no desktop line in it). The words of
 * display/lib/screenfile.c, which displayd and screenprefs read with; a line not understood is skipped (the first
 * said), the system's other lines (video, console...) are not zdesk's and pass unsaid */
static int screen_words(const char *path, char *b, int *mode, int *depth, char *font, int *size, int *scale);
int conf_screen(char *path, int *mode, int *depth, char *font, int *size, int *scale)
{
    const char *h = getenv("HOME");
    *mode = DPYM_HIRES;
    *depth = 0;
    *font = 0;
    *size = -1;                             /* (no font line: displayd's stays) */
    *scale = -1;
    int got = 0;
    for (int k = 0; k < 2 && !got; k++) {     /* the new file, else (no desktop line in it) the older one */
        char *b = 0;
        if (h && strlen(h) + 24 < ZPATH_MAX) {
            strcpy(path, h);
            strcat(path, k ? "/.config/zdesk/screen" : "/.config/screen/screen");
            b = slurp(path);
        }
        if (b)
            got = screen_words(path, b, mode, depth, font, size, scale);
    }
    return got ? 0 : -1;
}
/* D66: "auto|1|1.5|2|3|4" -> 0 or halves, -1 (screenfile.c's words; zdesk reads its own, for its size) */
static int scaleword(const char *w)
{
    if (!strcmp(w, "auto"))
        return 0;
    if (!strcmp(w, "1.5"))
        return 3;
    return w[0] >= '1' && w[0] <= '4' && !w[1] ? 2 * (w[0] - '0') : -1;
}
static int screen_words(const char *path, char *b, int *mode, int *depth, char *font, int *size, int *scale)
{
    static const char *const mn[5] = { "hires", "hires-lace", "", "superhires", "superhires-lace" };
    char *p = b, *l, *w[4];
    int ln = 0, nbad = 0, got = 0;
    while ((l = next_line(&p))) {
        int n = conf_words(l, w, 4), v = n == 3 ? atoi(w[2]) : 0, m = -1, d = n && !strncmp(w[0], "desktop", 7);
        ln++;
        if (n == 2)
            for (int i = 0; i < 5; i++)
                if (i != DPYM_RTG && !strcmp(w[1], mn[i]))
                    m = i;
        if (n == 2 && (!strcmp(w[0], "mode") || !strcmp(w[0], "desktop")) && (m >= 0 || !strcmp(w[1], "auto")))
            *mode = m < 0 ? DPYM_HIRES : m, got = 1;
        else if (n == 2 && !strcmp(w[0], "desktop-depth"))
            *depth = w[1][0] >= '2' && w[1][0] <= '4' ? w[1][0] - '0' : 0, got = 1;
        else if (n == 2 && !strcmp(w[0], "desktop-scale") && scaleword(w[1]) >= 0)
            *scale = scaleword(w[1]), got = 1;         /* (D66) */
        else if (n == 2 && (!strcmp(w[0], "font") || !strcmp(w[0], "desktop-font")))
            *font = 0, *size = 0, got = 1;      /* font builtin */
        else if (n == 3 && (!strcmp(w[0], "font") || !strcmp(w[0], "desktop-font")) && v > 0 &&
                 strlen(w[1]) < DPY_FONTNAME) {
            strcpy(font, strcmp(w[1], "topaz") || v != 8 ? w[1] : "");
            *size = *font ? v : 0;
            got = 1;
        } else if (n && !d && *w[0] != '#' && strcmp(w[0], "video") && strncmp(w[0], "console", 7) &&
                   strcmp(w[0], "rtg") && !nbad++)
            bad(path, ln, w[0]);
    }
    free(b);
    return got;
}

int conf_theme(const char *theme)
{
    char path[ZPATH_MAX], name[16] = "flat";
    if (theme)
        strncpy(name, theme, 15);
    else {
        char *b = slurp(conf_file("theme", path));
        if (b) {
            char *w[2], *p = b, *l = next_line(&p);   /* the first line (a file ends with a newline: not the name's) */
            if (l && conf_words(l, w, 2) >= 1 && strlen(w[0]) < 16)
                strcpy(name, w[0]);
            free(b);
        }
    }
    memset(&th, 0, sizeof th);
    th.st.size = sizeof th.st;
    th.role[R_LABELBG] = 255;
    th.menus = M_CLICK | M_HOLD;
    th.drag = -1;
    for (int i = 0; i < 16; i++) { th.map8[i] = (u8)(i & 7); th.four[i & 3] = (u8)(i & 3); }
    strcpy(th.bar[0], "zenix menus");
    strcpy(th.bar[1], "windows");
    strcpy(th.bar[2], "memory clock");
    if (theme_load(name) < 0 && (!strcmp(name, "flat") || theme_load("flat") < 0))
        return -1;
    map4();
    return 0;
}

int conf_load(const char *theme)
{
    char path[ZPATH_MAX];
    if (conf_theme(theme) < 0)
        return -1;
    /* keys */
    wmkeys_load(conf_file("keys", path), "zdesk");
    item_file("menu", menu_items, &nmenu_items, 0);
    item_file("icons", icons, &nicons, 1);
    bar_file();
    return 0;
}
