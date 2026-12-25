/* SPDX-License-Identifier: GPL-2.0-only */
/* zdesk's desktop (D38 7 step 5): the window at the back with the icons of /etc/zdesk/icons (a double click starts
 * the command), and the About window. */
#include "zdesk.h"

/* 24 x 12 icons (the pixels are tall: 24 wide looks square): k outline, f face, a accent, w light, d dark */
static const struct { const char *name; const char *rows[12]; } arts[] = {
    { "term", { "kkkkkkkkkkkkkkkkkkkkkkkk", "kddddddddddddddddddddddk", "kdadddddddddddddddddddk.",
                "kddaddddddddddddddddddk.", "kdadddwwwwddddddddddddk.", "kddddddddddddddddddddddk",
                "kddddddddddddddddddddddk", "kkkkkkkkkkkkkkkkkkkkkkkk", ".........kkkkkk.........",
                "......kkkffffffkkk......", ".....kffffffffffffk.....", ".....kkkkkkkkkkkkkk....." } },
    { "folder", { "..kkkkkkkk..............", ".kaaaaaaaak.............", "kkkkkkkkkkkkkkkkkkkkkkk.",
                  "kwwwwwwwwwwwwwwwwwwwwwak", "kwaaaaaaaaaaaaaaaaaaaaak", "kaaaaaaaaaaaaaaaaaaaaaak",
                  "kaaaaaaaaaaaaaaaaaaaaaak", "kaaaaaaaaaaaaaaaaaaaaaak", "kaaaaaaaaaaaaaaaaaaaaaak",
                  "kaaaaaaaaaaaaaaaaaaaaaak", "kaaaaaaaaaaaaaaaaaaaaaak", "kkkkkkkkkkkkkkkkkkkkkkkk" } },
    { "gear", { "..........kkkk..........", "....kkk..kffffk..kkk....", "...kfffkkffffffkkfffk...",
                "....kffffffffffffffk....", "..kkfffffkkkkkkfffffkk..", "kkffffffk......kffffffkk",
                "kkffffffk......kffffffkk", "..kkfffffkkkkkkfffffkk..", "....kffffffffffffffk....",
                "...kfffkkffffffkkfffk...", "....kkk..kffffk..kkk....", "..........kkkk.........." } },
    { "disk", { "kkkkkkkkkkkkkkkkkkkkkkk.", "kffffkwwwwwwwwwwwwkffffk", "kffffkwwwwwwwwwwwwkffffk",
                "kffffkwwwwwwwwwwwwkffffk", "kffffkkkkkkkkkkkkkkffffk", "kffffffffffffffffffffffk",
                "kfffkkkkkkkkkkkkkkkkfffk", "kfffkddddddaaddddddkfffk", "kfffkddddddaaddddddkfffk",
                "kfffkddddddddddddddkfffk", "kfffkddddddddddddddkfffk", "kkkkkkkkkkkkkkkkkkkkkkkk" } },
};
#define NART (sizeof arts / sizeof arts[0])
static int art_img[NART];
static int last_icon = -1, sel_icon = -1;

/* planar rows of 2 words (24 pixels in 32), plane after plane, then the mask */
void icon_image(u8 *planes, const char *const *rows, int nrows, const u8 *pens, int dep)
{
    memset(planes, 0, (u32)(4 * nrows * (dep + 1)));
    for (int y = 0; y < nrows; y++)
        for (int x = 0; rows[y][x] && x < 32; x++) {
            const char *k = strchr("kfawd", rows[y][x]);
            if (!k)
                continue;
            int p = pens[k - "kfawd"];
            u8 m = (u8)(0x80 >> (x & 7));
            for (int pl = 0; pl < dep; pl++)
                if (p >> pl & 1)
                    planes[(pl * nrows + y) * 4 + (x >> 3)] |= m;
            planes[(dep * nrows + y) * 4 + (x >> 3)] |= m;
        }
}

/* icons 40 lines apart; a font taller than 16 lines spreads them (the label under the picture fits) */
static int icon_y(int i) { return bar_h + 16 + (fh > 16 ? fh + 24 : 40) * i; }

/* an icon's label (lx - 2 .. lx + its width + 2, iy + 15 .. iy + 17 + fh): every pixel once - the selection's (or
 * the label's) background around the text, the text in it */
static void label_draw(int i)
{
    const char *l = icons[i].label;
    int n = (int)strlen(l), w = tw(l, n), lx = 40 - w / 2, iy = icon_y(i);
    int bg = i == sel_icon ? pen(R_SELBG) : pen(R_LABELBG) == 255 ? pen(R_DESK) : pen(R_LABELBG);
    dpy_fill(desk_id, lx - 2, iy + 15, w + 4, 1, bg);
    dpy_fill(desk_id, lx - 2, iy + 16, 2, fh, bg);
    dpy_fill(desk_id, lx + w, iy + 16, 2, fh, bg);
    dpy_fill(desk_id, lx - 2, iy + 16 + fh, w + 4, 1, bg);
    utext(desk_id, lx, iy + 16, i == sel_icon ? pen(R_SELFG) : pen(R_ICONFG), bg, 0, l, n);
}

void desk_draw(int x, int y, int w, int h)
{
    dpy_clip(desk_id, x, y, w, h);
    dpy_fill(desk_id, 0, 0, dpy_w, dpy_h, pen(R_DESK));
    for (int i = 0; i < nicons; i++) {
        int a = -1;
        for (u32 k = 0; k < NART; k++)
            if (!strcmp(icons[i].art, arts[k].name)) a = (int)k;
        int iy = icon_y(i), cx = 40;
        if (a >= 0 && art_img[a] > 0)
            dpy_image(desk_id, art_img[a], 0, 0, 24, 12, cx - 12, iy);
        label_draw(i);
    }
    dpy_clip(desk_id, 0, 0, 0, 0);
    dpy_flush();
}

void desk_init(void)
{
    u8 pens[5] = { (u8)pen(R_IK), (u8)pen(R_IF), (u8)pen(R_IA), (u8)pen(R_IW), (u8)pen(R_ID) };
    static u8 buf[4 * 12 * 5];
    for (u32 k = 0; k < NART; k++) {
        icon_image(buf, arts[k].rows, 12, pens, depth);
        art_img[k] = dpy_image_new(24, 12, depth, IMG_MASK, buf);
    }
    desk_id = dpy_window(WK_DESKTOP, "", 0, 0, dpy_w, dpy_h, 0);
}

/* a click on an icon selects it, a double click (D61: displayd's, the mouse setting's time) starts it */
void desk_event(const struct dpyev *e)
{
    if (e->type == EV_EXPOSE) {
        desk_draw(e->x, e->y, e->w, e->h);
        return;
    }
    if (e->type != EV_BUTTON || e->code != 1)
        return;
    int hitn = -1;
    for (int i = 0; i < nicons; i++)
        if (e->x >= 8 && e->x < 72 && e->y >= icon_y(i) && e->y < icon_y(i) + 18 + fh)
            hitn = i;
    if (hitn >= 0 && hitn == last_icon && e->arg == 2) {
        run(icons[hitn].cmd);
        last_icon = -1;
    } else
        last_icon = hitn;
    if (sel_icon != hitn) {             /* the two labels that change, nothing else */
        int old = sel_icon;
        sel_icon = hitn;
        if (old >= 0) label_draw(old);
        if (hitn >= 0) label_draw(hitn);
        dpy_flush();
    }
}

/* ---- a notice (D57 18): a program's error lines and OK, one at a time (a new one replaces it) ---- */
#define NLINES 6
static int nt_id, nt_w, nt_n;
static char nt_title[40], nt_line[NLINES][72];
/* (2026-12-24, desktop-05) a question: a second button left of the first, alt its label, alt_fn(1) when it is
 * pressed, alt_fn(0) when the notice goes any other way (its first button, Esc, the close gadget) */
static const char *nt_ok = "OK", *nt_alt;
static void (*nt_fn)(int);
static int nt_bw(const char *t) { int w = tw(t, (int)strlen(t)) + 16; return w < 48 ? 48 : w; }
static void nt_button(int bx, const char *t)
{
    int fg = pen(R_WINFG), by = nt_n * (fh + 1) + 11, bh = fh + 4, bw = nt_bw(t);
    dpy_fill(nt_id, bx, by, bw, bh, pen(R_BTN));
    dpy_fill(nt_id, bx, by, bw, 1, fg);
    dpy_fill(nt_id, bx, by + bh - 1, bw, 1, fg);
    dpy_fill(nt_id, bx, by, 1, bh, fg);
    dpy_fill(nt_id, bx + bw - 1, by, 1, bh, fg);
    utext(nt_id, bx + (bw - tw(t, (int)strlen(t))) / 2, by + 2, pen(R_BTNFG), pen(R_BTN), 0, t, (int)strlen(t));
}
int notice_id(void) { return nt_id; }
static int nt_h(void) { return nt_n * (fh + 1) + fh + 19; }
static void notice_draw(void)
{
    int bg = pen(R_WINBG), fg = pen(R_WINFG);
    dpy_fill(nt_id, 0, 0, nt_w, nt_h(), bg);
    for (int i = 0; i < nt_n; i++)
        utext(nt_id, 8, 4 + (fh + 1) * i, fg, bg, 0, nt_line[i], (int)strlen(nt_line[i]));
    nt_button(nt_w - 8 - nt_bw(nt_ok), nt_ok);
    if (nt_alt)
        nt_button(nt_w - 16 - nt_bw(nt_ok) - nt_bw(nt_alt), nt_alt);
    dpy_flush();
}
static void notice_text(const char *title, const char *text, int keys);
void notice(const char *title, const char *text)
{
    void (*fn)(int) = nt_fn;
    nt_fn = 0;
    if (fn && nt_id > 0)
        fn(0);                          /* (a question replaced by a notice: answered "no") */
    nt_ok = "OK";
    nt_alt = 0;
    notice_text(title, text, 1);
}
void notice_ask(const char *title, const char *text, const char *ok, const char *alt, void (*fn)(int))
{
    nt_fn = 0;
    nt_ok = ok;
    nt_alt = alt;
    notice_text(title, text, 0);
    if (nt_id > 0)
        nt_fn = fn;
}
void notice_drop(void)                  /* a question taken away unanswered */
{
    nt_fn = 0;
    if (nt_id > 0)
        dpy_destroy(nt_id);
    nt_id = 0;
}
static void notice_text(const char *title, const char *text, int keys)
{
    if (nt_id > 0)
        dpy_destroy(nt_id);
    nt_id = 0;
    snprintf(nt_title, sizeof nt_title, "%s", title);
    int cols = (dpy_w - 48) / 8 < 71 ? (dpy_w - 48) / 8 : 71, longest = 8, k = 0, total = 0, wrapped = 0;
    char cur[72];
    for (const char *p = text; ; p++) { /* every line cut where the window ends; the last NLINES pieces kept (the
                                         * reason is at the end) */
        if (*p && *p != '\n' && k < cols) {
            cur[k++] = (u8)*p < 32 ? ' ' : *p;
            continue;
        }
        if (k || (*p == '\n' && !wrapped)) {     /* (a line exactly the width: no empty piece after it) */
            cur[k] = 0;
            memcpy(nt_line[total % NLINES], cur, (u32)k + 1);
            total++;
            if (k > longest)
                longest = k;
        }
        k = 0;
        wrapped = *p && *p != '\n';
        if (!*p)
            break;
        if (wrapped)
            cur[k++] = (u8)*p < 32 ? ' ' : *p;
    }
    nt_n = total < NLINES ? total : NLINES;
    if (total > NLINES) {               /* the ring in order */
        char tmp[NLINES][72];
        for (int i = 0; i < NLINES; i++)
            memcpy(tmp[i], nt_line[(total + i) % NLINES], 72);
        memcpy(nt_line, tmp, sizeof tmp);
    }
    nt_w = longest * 8 + 16 < 120 ? 120 : longest * 8 + 16;
    int need = nt_bw(nt_ok) + (nt_alt ? nt_bw(nt_alt) + 8 : 0) + 16;
    if (nt_w < need)
        nt_w = need;
    nt_id = dpy_window(WK_NORMAL, nt_title, -1, -1, nt_w, nt_h(), 0);
    if (nt_id < 0)
        nt_id = 0;
    else if (keys)
        own_window(nt_id, nt_title, (dpy_w - nt_w) / 2, (dpy_h - nt_h()) / 2, nt_w, nt_h());
    else                                /* (a question beside the programs' own: at the top right, the keys stay) */
        own_window_quiet(nt_id, nt_title, dpy_w - nt_w - th.st.left - th.st.right - 8, bar_h, nt_w, nt_h());
}
void notice_event(const struct dpyev *e)
{
    int by = nt_n * (fh + 1) + 11, x1 = nt_w - 8 - nt_bw(nt_ok), x0 = nt_alt ? x1 - 8 - nt_bw(nt_alt) : 0;
    int inrow = e->type == EV_BUTTON && e->code == 1 && e->y >= by && e->y < by + fh + 4;
    if (e->type == EV_EXPOSE || e->type == EV_RESIZE)
        notice_draw();
    else if (e->type == EV_CLOSE || (inrow && e->x >= x1 && e->x < nt_w - 8) || (inrow && nt_alt && e->x >= x0 && e->x < x1 - 8) ||
             (e->type == EV_KEY && !(e->code & 0x80) && (e->ch[0] == '\r' || e->code == 0x45))) {
        void (*fn)(int) = nt_fn;
        int alt = inrow && nt_alt && e->x < x1 - 8;
        nt_fn = 0;
        dpy_destroy(nt_id);
        nt_id = 0;
        if (fn)
            fn(alt);
    }
}

/* ---- About ---- */
static int ab_id;
int about_id(void) { return ab_id; }
static int ab_h(void) { return 5 * (fh + 1) + fh + 11; }  /* five lines and the button: 64 with the 8 x 8 */
static void about_draw(void)
{
    char l[5][48];
    struct uupdate u;
    if (sys_update(UPD_INFO, (u32)&u, sizeof u) < 0) strcpy(u.kver, "?");
    u.kver[15] = 0;
    sprintf(l[0], "Zenix %s", u.kver);
    u32 mi[4] = { 0, 0, 0, 0 };
    sprintf(l[1], "%s, %s", cpu_name(), depth >= 4 ? "AGA" : "OCS/ECS");
    sys_meminfo(mi);
    sprintf(l[2], "Chip %uK free", mi[0] >> 10);
    sprintf(l[3], "Fast %uK free", mi[1] >> 10);
    u32 up = (u32)sys3(20, 1, 0, 0);
    sprintf(l[4], "Up %u:%02u", up / 3600, up / 60 % 60);
    int bg = pen(R_WINBG), fg = pen(R_WINFG), by = ab_h() - fh - 8, bh = fh + 4;
    dpy_fill(ab_id, 0, 0, 240, ab_h(), bg);
    for (int i = 0; i < 5; i++)
        utext(ab_id, 8, 4 + (fh + 1) * i, fg, bg, i ? 0 : TA_BOLD, l[i], (int)strlen(l[i]));
    dpy_fill(ab_id, 176, by, 48, bh, pen(R_BTN));
    dpy_fill(ab_id, 176, by, 48, 1, fg);
    dpy_fill(ab_id, 176, by + bh - 1, 48, 1, fg);
    dpy_fill(ab_id, 176, by, 1, bh, fg);
    dpy_fill(ab_id, 223, by, 1, bh, fg);
    utext(ab_id, 176 + (48 - tw("OK", 2)) / 2, by + 2, pen(R_BTNFG), pen(R_BTN), 0, "OK", 2);
    dpy_flush();
}
void about(void)
{
    if (ab_id > 0) {
        focus_win(ab_id);
        return;
    }
    ab_id = dpy_window(WK_NORMAL, "About Zenix", -1, -1, 240, ab_h(), 0);
    if (ab_id < 0)
        ab_id = 0;
    else
        own_window(ab_id, "About Zenix", (dpy_w - 240) / 2, (dpy_h - ab_h()) / 2 - 16, 240, ab_h());
}
void about_event(const struct dpyev *e)
{
    if (e->type == EV_EXPOSE || e->type == EV_RESIZE)
        about_draw();
    else if (e->type == EV_CLOSE || (e->type == EV_BUTTON && e->code == 1 && e->x >= 176 && e->x < 224 &&
                                     e->y >= ab_h() - fh - 8 && e->y < ab_h() - 4) ||
             (e->type == EV_KEY && !(e->code & 0x80) && (e->ch[0] == '\r' || e->code == 0x45))) {
        dpy_destroy(ab_id);
        ab_id = 0;
    }
}
