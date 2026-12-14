/* SPDX-License-Identifier: GPL-2.0-only */
/* The desktop's global keys (DESIGN D38 step 5; D70 stage 6): one reader of the keys file for zdesk and Zenith's
 * session, so a user's keys carry over (docs/man/zdesk.txt "KEYS"). A line: KEYS ACTION [ARGUMENTS], KEYS in the one
 * keys format's names (<A-Return>, <S-A-Left>) or the older "lamiga+shift+left". */
#include "libz.h"
#include "wmkeys.h"
#include "../keys.h"
typedef unsigned char u8;
typedef unsigned short u16;

struct key keys[NKEY];
int nkeys;
static const char *kprog = "zdesk";

/* ---- keys: "lamiga+shift+left resize -8 0" ---- */
static const struct { const char *n; u8 c; } keynames[] = {
    { "return", 0x44 }, { "enter", 0x43 }, { "tab", 0x42 }, { "space", 0x40 }, { "esc", 0x45 }, { "del", 0x46 },
    { "backspace", 0x41 }, { "help", 0x5F }, { "up", 0x4C }, { "down", 0x4D }, { "right", 0x4E }, { "left", 0x4F },
    { "1", 0x01 }, { "2", 0x02 }, { "3", 0x03 }, { "4", 0x04 }, { "5", 0x05 }, { "6", 0x06 }, { "7", 0x07 },
    { "8", 0x08 }, { "9", 0x09 }, { "0", 0x0A }, { "q", 0x10 }, { "w", 0x11 }, { "e", 0x12 }, { "r", 0x13 },
    { "t", 0x14 }, { "y", 0x15 }, { "u", 0x16 }, { "i", 0x17 }, { "o", 0x18 }, { "p", 0x19 }, { "a", 0x20 },
    { "s", 0x21 }, { "d", 0x22 }, { "f", 0x23 }, { "g", 0x24 }, { "h", 0x25 }, { "j", 0x26 }, { "k", 0x27 },
    { "l", 0x28 }, { "z", 0x31 }, { "x", 0x32 }, { "c", 0x33 }, { "v", 0x34 }, { "b", 0x35 }, { "n", 0x36 },
    { "m", 0x37 },
};
static const struct { const char *n; u8 a; } actions[] = {
    { "terminal", A_TERMINAL }, { "run", A_RUN }, { "close", A_CLOSE }, { "minimise", A_MIN }, { "next", A_NEXT },
    { "menu", A_MENU }, { "move", A_MOVE }, { "resize", A_RESIZE }, { "workspace", A_WORKSPACE },
    { "sendto", A_SENDTO }, { "logout", A_LOGOUT }, { "about", A_ABOUT }, { "zoom", A_ZOOM },
    { "launcher", A_LAUNCH },
};
static void add_key(u8 code, u16 mask, u16 qual, u8 action, short a, short b, char *cmd)
{
    if (nkeys >= NKEY) {
        dprintf(2, "%s: more than %d keys: the rest are not used\n", kprog, NKEY);
        return;
    }
    keys[nkeys++] = (struct key){ code, mask, qual, action, a, b, cmd };
}
static int key_line(char **w, int n)
{
    if (n < 2)
        return -1;
    u16 mask = GQ_LSHIFT | GQ_RSHIFT | GQ_CTRL | GQ_LALT | GQ_RALT | GQ_LAMIGA | GQ_RAMIGA, qual = 0;
    int shift = 0, code = -1;
    if (w[0][0] == '<') {               /* the one keys format's names (display/keys.h keys_mods): <A-Return>, <S-A-Left> */
        char base[16];
        const char *p = w[0];
        int m = keys_mods(&p, base);
        if (m < 0 || *p)
            return -1;
        qual = (m & KMOD_AMIGA ? GQ_LAMIGA : 0) | (m & KMOD_RAMIGA ? GQ_RAMIGA : 0) | (m & KMOD_CTRL ? GQ_CTRL : 0) |
               (m & KMOD_ALT ? GQ_LALT : 0);
        shift = (m & KMOD_SHIFT) != 0;
        for (char *c = base; *c; c++)
            *c = (char)tolower((unsigned char)*c);
        if (!strcmp(base, "bs")) strcpy(base, "backspace");
        for (u32 i = 0; i < sizeof keynames / sizeof keynames[0]; i++)
            if (!strcmp(base, keynames[i].n)) code = keynames[i].c;
        if (code < 0) return -1;
    }
    for (char *s = w[0]; *s && w[0][0] != '<';) {
        char *e = strchr(s, '+');
        if (e) *e = 0;
        if (!strcmp(s, "lamiga") || !strcmp(s, "amiga")) qual |= GQ_LAMIGA;
        else if (!strcmp(s, "ramiga")) qual |= GQ_RAMIGA;
        else if (!strcmp(s, "ctrl")) qual |= GQ_CTRL;
        else if (!strcmp(s, "alt")) qual |= GQ_LALT;
        else if (!strcmp(s, "shift")) shift = 1;
        else {
            for (u32 i = 0; i < sizeof keynames / sizeof keynames[0]; i++)
                if (!strcmp(s, keynames[i].n)) code = keynames[i].c;
            if (code < 0) return -1;
        }
        if (!e) break;
        s = e + 1;
    }
    int act = 0;
    for (u32 i = 0; i < sizeof actions / sizeof actions[0]; i++)
        if (!strcmp(w[1], actions[i].n)) act = actions[i].a;
    if (act == A_LAUNCH && strcmp(kprog, "zenith"))
        act = 0;                        /* (Zenith's launcher: zdesk has none, and says such a line is not used) */
    if (code < 0 || !act || (code >= 0x50 && code <= 0x59))
        return -1;                      /* Amiga+F1..F10 are the kernel's (the consoles) */
    if (code == 0x36 && qual == GQ_LAMIGA && !shift)
        return -1;                      /* Left Amiga+N is the display server's: the desktop or a screen in front (D55) */
    short a = n > 2 ? (short)atoi(w[2]) : 0, b = n > 3 ? (short)atoi(w[3]) : 0;
    char *cmd = 0;
    if (act == A_RUN) {
        if (n < 3) return -1;
        char l[160] = "";
        for (int i = 2; i < n && strlen(l) + strlen(w[i]) + 2 < sizeof l; i++) {
            if (i > 2) strcat(l, " ");
            strcat(l, w[i]);
        }
        if (!(cmd = strdup(l)))
            return -1;
    }
    if (shift) {                        /* either shift: one grab for each */
        add_key((u8)code, mask, qual | GQ_LSHIFT, (u8)act, a, b, cmd);
        add_key((u8)code, mask, qual | GQ_RSHIFT, (u8)act, a, b, cmd);
    } else
        add_key((u8)code, mask, qual, (u8)act, a, b, cmd);
    return 0;
}

/* a line's words (up to a # comment) -> how many (zdesk's settings files too) */
int conf_words(char *l, char **w, int max)
{
    int n = 0;
    while (*l && n < max) {
        while (*l == ' ' || *l == '\t') *l++ = 0;
        if (!*l || *l == '#') break;
        w[n++] = l;
        while (*l && *l != ' ' && *l != '\t') l++;
    }
    return n;
}
/* the file's lines added to keys[] (a bad one said on standard error and skipped) -> 0, or -1 when it cannot be read */
int wmkeys_load(const char *path, const char *prog)
{
    kprog = prog;
    char *b = zslurp(path, 16384, 0), *p = b;
    if (!b) {
        if (zerrno == EFBIG)
            dprintf(2, "%s: %s: longer than 16 KB: not read\n", prog, path);
        return -1;
    }
    for (int ln = 1; *p; ln++) {
        char *l = p, *e = strchr(p, '\n');
        if (e) { *e = 0; p = e + 1; } else p += strlen(p);
        char *w[8];
        int n = conf_words(l, w, 8);
        if (n && key_line(w, n) < 0)
            dprintf(2, "%s: %s line %d: %s: not used\n", prog, path, ln, w[0]);
    }
    free(b);
    return 0;
}
