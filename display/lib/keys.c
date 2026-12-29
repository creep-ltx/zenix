/* SPDX-License-Identifier: GPL-2.0-only */
/* Configurable keys for the desktop's programs (display/keys.h): the parser files had (DESIGN D48 4), shared with show
 * (D50). */
#include "libz.h"
#include "../keys.h"

typedef unsigned char u8;
typedef unsigned short u16;

static const struct { const char *n; u16 k; } knames[] = {
    { "Up", KM_UP }, { "Down", KM_DOWN }, { "Left", KM_LEFT }, { "Right", KM_RIGHT },
    { "S-Up", KM_SUP }, { "S-Down", KM_SDOWN }, { "S-Left", KM_SLEFT }, { "S-Right", KM_SRIGHT },
    { "C-Up", KM_CUP }, { "C-Down", KM_CDOWN }, { "C-Left", KM_CLEFT }, { "C-Right", KM_CRIGHT },
    { "Return", 13 }, { "Esc", 27 }, { "Tab", 9 }, { "Space", ' ' }, { "Del", 127 }, { "BS", 8 }, { "Help", KM_HELP },
    { "M-Up", KM_MUP }, { "M-Down", KM_MUP + 1 }, { "M-Left", KM_MUP + 2 }, { "M-Right", KM_MUP + 3 },
    { "C-S-Up", KM_CSUP }, { "C-S-Down", KM_CSUP + 1 }, { "C-S-Left", KM_CSUP + 2 }, { "C-S-Right", KM_CSUP + 3 },
    { "S-Tab", KM_STAB }, { "C-Tab", KM_CTAB }, { "C-h", KM_CH },
};

/* one key from s (a character or a <Name>) -> its code, s moved past it; 0: not a key */
static int key_parse(const char **sp)
{
    const char *s = *sp;
    if (*s == '<' && s[1] && s[1] != ' ') {
        const char *e = strchr(s, '>');
        if (e && e > s + 1) {
            int n = (int)(e - s - 1);
            *sp = e + 1;
            for (u32 i = 0; i < sizeof knames / sizeof knames[0]; i++)
                if ((int)strlen(knames[i].n) == n && !strncmp(knames[i].n, s + 1, (u32)n))
                    return knames[i].k;
            if (n == 3 && s[1] == 'C' && s[2] == '-' && isalpha((u8)s[3]))
                return s[3] & 0x1F;
            if (n == 3 && s[1] == 'M' && s[2] == '-' && isalpha((u8)s[3]))     /* (D112) Alt and a letter */
                return KM_MA + ((s[3] | 0x20) - 'a');
            if ((n == 2 || n == 3) && s[1] == 'F' && atoi(s + 2) >= 1 && atoi(s + 2) <= 10)
                return KM_F1 + atoi(s + 2) - 1;
            if ((n == 4 || n == 5) && s[1] == 'S' && s[2] == '-' && s[3] == 'F' && atoi(s + 4) >= 1 && atoi(s + 4) <= 10)
                return KM_SF1 + atoi(s + 4) - 1;
            return 0;
        }
    }
    u8 c = (u8)*s;
    if (c <= ' ')
        return 0;
    if (c < 0x80) {
        *sp = s + 1;
        return c;
    }
    int cp = 0, n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;      /* a Latin-1 letter in UTF-8 (å, ö) */
    cp = c & (0x3F >> n);
    for (int i = 1; i <= n; i++) {
        if (((u8)s[i] & 0xC0) != 0x80) return 0;
        cp = cp << 6 | ((u8)s[i] & 0x3F);
    }
    *sp = s + n + 1;
    return cp < 300 && cp > 127 ? cp : 0;
}
int keys_mods(const char **sp, char *base)
{
    const char *s = *sp, *e;
    int mods = 0;
    if (*s != '<' || !(e = strchr(s, '>')) || e == s + 1)
        return -1;
    for (s++;;) {
        int m = !strncmp(s, "S-", 2) ? KMOD_SHIFT : !strncmp(s, "C-", 2) ? KMOD_CTRL : !strncmp(s, "A-", 2) ? KMOD_AMIGA
              : !strncmp(s, "M-", 2) ? KMOD_ALT : !strncmp(s, "RA-", 3) ? KMOD_RAMIGA : 0;
        if (!m || s + (m == KMOD_RAMIGA ? 3 : 2) >= e)
            break;
        mods |= m;
        s += m == KMOD_RAMIGA ? 3 : 2;
    }
    if (e - s >= 16)
        return -1;
    memcpy(base, s, (u32)(e - s));
    base[e - s] = 0;
    *sp = e + 1;
    return mods;
}
/* the raw key (the Amiga keyboard's code, the US layout's place) of a base name as keys_mods gives it ("t", "up",
 * "f1", "return"; any case; "bs" is "backspace") -> the code, -1 none. One table for the desktop's global keys
 * (zdesk/wmkeys.c) and Zenith's terminal (D70 stage 11) */
static const struct { const char *n; u8 c; } rawnames[] = {
    { "return", 0x44 }, { "enter", 0x43 }, { "tab", 0x42 }, { "space", 0x40 }, { "esc", 0x45 }, { "del", 0x46 },
    { "backspace", 0x41 }, { "help", 0x5F }, { "up", 0x4C }, { "down", 0x4D }, { "right", 0x4E }, { "left", 0x4F },
    { "1", 0x01 }, { "2", 0x02 }, { "3", 0x03 }, { "4", 0x04 }, { "5", 0x05 }, { "6", 0x06 }, { "7", 0x07 },
    { "8", 0x08 }, { "9", 0x09 }, { "0", 0x0A }, { "q", 0x10 }, { "w", 0x11 }, { "e", 0x12 }, { "r", 0x13 },
    { "t", 0x14 }, { "y", 0x15 }, { "u", 0x16 }, { "i", 0x17 }, { "o", 0x18 }, { "p", 0x19 }, { "a", 0x20 },
    { "s", 0x21 }, { "d", 0x22 }, { "f", 0x23 }, { "g", 0x24 }, { "h", 0x25 }, { "j", 0x26 }, { "k", 0x27 },
    { "l", 0x28 }, { "z", 0x31 }, { "x", 0x32 }, { "c", 0x33 }, { "v", 0x34 }, { "b", 0x35 }, { "n", 0x36 },
    { "m", 0x37 }, { "f1", 0x50 }, { "f2", 0x51 }, { "f3", 0x52 }, { "f4", 0x53 }, { "f5", 0x54 }, { "f6", 0x55 },
    { "f7", 0x56 }, { "f8", 0x57 }, { "f9", 0x58 }, { "f10", 0x59 }, { "-", 0x0B }, { "=", 0x0C }, { ",", 0x38 },
    { ".", 0x39 },
};
int keys_raw(const char *base)
{
    char b[16];
    int i = 0;
    for (; base[i] && i < 15; i++)
        b[i] = (char)tolower((unsigned char)base[i]);
    b[i] = 0;
    if (!strcmp(b, "bs"))
        strcpy(b, "backspace");
    for (u32 k = 0; k < sizeof rawnames / sizeof rawnames[0]; k++)
        if (!strcmp(b, rawnames[k].n))
            return rawnames[k].c;
    return -1;
}
void keys_name(int k, char *o)
{
    for (u32 i = 0; i < sizeof knames / sizeof knames[0]; i++)
        if (knames[i].k == k) { snprintf(o, 12, "<%s>", knames[i].n); return; }
    if (k >= KM_F1 && k < KM_F1 + 10) { snprintf(o, 12, "<F%d>", k - KM_F1 + 1); return; }
    if (k >= KM_SF1 && k < KM_SF1 + 10) { snprintf(o, 12, "<S-F%d>", k - KM_SF1 + 1); return; }
    if (k >= KM_MA && k < KM_MA + 26) { snprintf(o, 12, "<M-%c>", 'a' + k - KM_MA); return; }
    if (k < 32) { snprintf(o, 12, "<C-%c>", k | 0x60); return; }
    if (k < 128) { o[0] = (char)k; o[1] = 0; return; }
    o[0] = (char)(0xC0 | k >> 6);       /* 128 .. 299: two bytes of UTF-8 */
    o[1] = (char)(0x80 | (k & 0x3F));
    o[2] = 0;
}
static void bad(struct keyset *ks, int line, const char *why)
{
    if (!ks->bad[0])
        snprintf(ks->bad, sizeof ks->bad, "keys: line %d: %s", line, why);
}
void keys_text(struct keyset *ks, const char *t, int file)
{
    int line = 0, other = 0;
    while (*t) {
        const char *e = strchr(t, '\n');
        int n = e ? (int)(e - t) : (int)strlen(t);
        char l[96];
        line++;
        const char *f = t;
        while (f < t + n && (*f == ' ' || *f == '\t'))
            f++;
        if (n >= (int)sizeof l) {
            if (file && *f != ';' && *f != '#') bad(ks, line, "too long");
            t += n + (e ? 1 : 0);
            continue;
        }
        memcpy(l, t, (u32)n);
        l[n] = 0;
        t += n + (e ? 1 : 0);
        char *s = l;
        while (*s == ' ' || *s == '\t') s++;
        if (!*s || *s == ';' || *s == '#' || *s == '\r')
            continue;
        if (*s == '[') {
            other = strncmp(s, "[main]", 6) != 0;      /* Ahiru's [view] and others: not these keys */
            continue;
        }
        if (other)
            continue;
        const char *p = s;
        int k1 = key_parse(&p), k2 = 0;
        if (k1 && *p && *p != ' ' && *p != '\t')
            k2 = key_parse(&p);
        if (!k1 || (*p && *p != ' ' && *p != '\t')) {
            if (file) bad(ks, line, "not a key");
            continue;
        }
        while (*p == ' ' || *p == '\t') p++;
        char an[24];
        int k = 0;
        while (p[k] && p[k] != ' ' && p[k] != '\t' && p[k] != '\r' && k < 23) { an[k] = p[k]; k++; }
        an[k] = 0;
        p += k;
        while (*p == ' ' || *p == '\t') p++;
        int a = -1;
        for (int i = 0; i < ks->nact; i++)
            if (!strcmp(an, ks->names[i])) a = i;
        if (a < 0) {
            if (file) { char w[48]; snprintf(w, sizeof w, "unknown action %s", an); bad(ks, line, w); }
            continue;
        }
        int slot = ks->n;
        for (int i = 0; i < ks->n; i++)
            if (ks->b[i].k1 == k1 && ks->b[i].k2 == k2) slot = i;
        if (slot == ks->max) {
            if (file) bad(ks, line, "too many keys");
            continue;
        }
        if (slot == ks->n) ks->n++;
        struct kbind *b = &ks->b[slot];
        b->k1 = (u16)k1;
        b->k2 = (u16)k2;
        b->act = (u8)a;
        if (strlen(p) >= sizeof b->arg && file)
            bad(ks, line, "its argument is too long (26 bytes at most)");
        snprintf(b->arg, sizeof b->arg, "%s", p);
        char *r = strchr(b->arg, '\r');
        if (r) *r = 0;
    }
}
int keys_load(struct keyset *ks, const char *def, unsigned deflen, const char *prog)
{
    int wrote = 0;
    keys_text(ks, def, 0);
    const char *h = getenv("HOME");
    if (!h || !*h || strlen(h) > 200 || strlen(prog) > 20)
        return 0;
    char path[ZPATH_MAX];
    snprintf(path, sizeof path, "%s/.config/%s/keys", h, prog);
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0) {                       /* none: written with every built-in key (Ahiru's way) */
        snprintf(path, sizeof path, "%s/.config", h);
        sys_mkdir(path);
        strcat(path, "/");
        strcat(path, prog);
        sys_mkdir(path);
        strcat(path, "/keys");
        fd = sys_open(path, O_WRONLY | O_CREAT | O_TRUNC);
        if (fd >= 0) {
            wrote = sys_write(fd, def, deflen) == (int)deflen;
            sys_close(fd);
        }
        return wrote;
    }
    struct ustat st;
    char *t = 0;
    if (sys_fstat(fd, &st) == 0 && st.size < 16384 && (t = malloc(st.size + 1))) {
        int n = sys_read(fd, t, st.size);
        t[n > 0 ? n : 0] = 0;
        keys_text(ks, t, 1);
    } else
        snprintf(ks->bad, sizeof ks->bad, "keys: %s is too big (16 KB at most)", path);
    free(t);
    sys_close(fd);
    for (int i = 0; i < ks->n; i++)     /* a key that also starts a prefix is never reached */
        if (ks->b[i].act && !ks->b[i].k2)
            for (int j = 0; j < ks->n; j++)
                if (ks->b[j].act && ks->b[j].k2 && ks->b[j].k1 == ks->b[i].k1) {
                    char kn[12];
                    keys_name(ks->b[i].k1, kn);
                    if (!ks->bad[0]) snprintf(ks->bad, sizeof ks->bad, "keys: %s starts a prefix: its own key is not reached", kn);
                }
    return 0;
}
int keys_prefix(const struct keyset *ks, int k)
{
    for (int i = 0; i < ks->n; i++)
        if (ks->b[i].act && ks->b[i].k1 == k && ks->b[i].k2)
            return 1;
    return 0;
}
const struct kbind *keys_find(const struct keyset *ks, int k1, int k2)
{
    for (int i = 0; i < ks->n; i++)
        if (ks->b[i].act && ks->b[i].k1 == k1 && ks->b[i].k2 == k2)
            return &ks->b[i];
    return 0;
}
int keys_code(const struct dpyev *e)
{
    int c = e->code, sh = e->qual & (GQ_LSHIFT | GQ_RSHIFT), ct = e->qual & GQ_CTRL;
    if (c >= 0x4C && c <= 0x4F) {
        static const u16 arrows[4] = { KM_UP, KM_DOWN, KM_RIGHT, KM_LEFT };
        int a = arrows[c - 0x4C];
        if (sh && ct) return KM_CSUP + a - KM_UP;      /* (D70 29) */
        if (!sh && !ct && (e->qual & (GQ_LALT | GQ_RALT))) return KM_MUP + a - KM_UP;
        return a + (sh ? KM_SUP - KM_UP : ct ? KM_CUP - KM_UP : 0);
    }
    if (c >= 0x50 && c <= 0x59) return (sh ? KM_SF1 : KM_F1) + c - 0x50;
    if ((e->qual & (GQ_LALT | GQ_RALT)) && !ct) {     /* (D112) Alt and a letter: the letter's key, whatever the keymap
                                         * makes of Alt (the raw keys of the letters: their places on every Amiga) */
        static const char row[] = "qwertyuiop\0\0\0\0\0\0asdfghjkl\0\0\0\0\0\0\0\0zxcvbnm";
        if (c >= 0x10 && c < 0x10 + (int)sizeof row - 1 && row[c - 0x10]) return KM_MA + row[c - 0x10] - 'a';
    }
    if (c == 0x42 && sh) return KM_STAB;
    if (c == 0x42 && ct) return KM_CTAB;
    switch (c) {
    case 0x5F: return KM_HELP;
    case 0x44: case 0x43: return 13;
    case 0x45: return 27;
    case 0x42: return 9;
    case 0x40: return ' ';
    case 0x46: return 127;
    case 0x41: return 8;
    }
    u8 b = (u8)e->ch[0];
    if (!b) return 0;
    if (ct && (b == 'h' || b == 'H' || b == 8)) return KM_CH;    /* (D70 29: Ctrl-H is not Backspace; the keymap
                                                                 * may give Ctrl-H as 8: Backspace itself is 0x41 above) */
    if (ct && isalpha(b)) return b & 0x1F;
    if (b < 0x80) return b;
    if (b >= 0xC2 && b < 0xE0 && ((u8)e->ch[1] & 0xC0) == 0x80) {
        int cp = (b & 0x1F) << 6 | ((u8)e->ch[1] & 0x3F);
        return cp < 300 ? cp : 0;
    }
    return 0;
}

/* a key from a terminal (DESIGN D59: one reader for irc and mail): a character (a byte of UTF-8 text: 0x10000 + the
 * byte), the code of a sequence (xterm's and Zenix's console's: arrows with Shift and Ctrl, F1-F10, Home and End as
 * <C-a> and <C-e>, Del as <C-d>, PageUp and PageDown as <S-Up> and <S-Down>, Help), 27 for a lone Esc, 0 for a
 * sequence not known, -1 at the end of the input */
static int tgetb(int fd, int ms)
{
    unsigned char c;
    struct pollfd pf = { fd, POLLIN, 0 };
    if (poll(&pf, 1, ms) <= 0 || sys_read(fd, &c, 1) != 1) return -1;
    return c;
}
int keys_tty(int fd)
{
    unsigned char c;
    if (sys_read(fd, &c, 1) != 1) return -1;
    if (c == 10) return 13;
    if (c >= 0x80) return 0x10000 | c;
    if (c != 27) return c;
    int s1 = tgetb(fd, 30), ch = 0, num = 0, mod = 0, semi = 0;
    if (s1 < 0) return 27;
    if (s1 == 'O') { ch = tgetb(fd, 30); return ch >= 'P' && ch <= 'S' ? KM_F1 + ch - 'P' : ch == 'A' ? KM_UP :
                     ch == 'B' ? KM_DOWN : ch == 'C' ? KM_RIGHT : ch == 'D' ? KM_LEFT : ch == 'H' ? 1 : ch == 'F' ? 5 : 0; }
    if (s1 != '[') return 0;
    if ((ch = tgetb(fd, 30)) == '<') {  /* the mouse, as xterm reports it: ESC [ < button ; x ; y M (or m) */
        while ((ch = tgetb(fd, 30)) >= 0 && ((ch >= '0' && ch <= '9') || ch == ';')) {
            if (ch == ';') semi = 1;
            else if (!semi) num = num * 10 + ch - '0';
        }
        return ch != 'M' ? 0 : num == 64 ? KM_WUP : num == 65 ? KM_WDOWN : 0;
    }
    for (; (ch >= '0' && ch <= '9') || ch == ';'; ch = tgetb(fd, 30)) {
        if (ch == ';') semi = 1;
        else if (semi) mod = mod * 10 + ch - '0';
        else num = num * 10 + ch - '0';
    }
    if (ch >= 'A' && ch <= 'D') {       /* xterm's modified arrows: ESC [ 1 ; m A (2 Shift, 5 Ctrl) */
        int b = mod == 2 ? KM_SUP : mod >= 5 ? KM_CUP : KM_UP;
        static const unsigned char o[4] = { 0, 1, 3, 2 };   /* A up, B down, C right, D left */
        return b + o[ch - 'A'];
    }
    switch (ch) {
    case 'H': return 1;                 /* Home */
    case 'F': return 5;                 /* End */
    case 'Z': return 0;                 /* Shift-Tab */
    case 'P': case 'Q': case 'R': case 'S': return KM_F1 + ch - 'P';
    case '~':
        if (num == 1 || num == 7) return 1;
        if (num == 4 || num == 8) return 5;
        if (num == 3) return 4;         /* Del: as Ctrl-D */
        if (num == 5) return KM_SUP;
        if (num == 6) return KM_SDOWN;
        if (num == 2) return KM_HELP;   /* Help (Insert) */
        return num >= 11 && num <= 15 ? KM_F1 + num - 11 : num >= 17 && num <= 21 ? KM_F1 + num - 12 : 0;
    }
    return 0;
}
