/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest prefix's place and folders (zprefix.h): shared by the guest runtime and the prefix tool. */
#include "../usys.h"
#include "../libz.h"
#include "zprefix.h"

int zp_where(char *out, unsigned max)
{
    const char *pf = getenv("ZINE_PREFIX"), *home = getenv("HOME");
    if (pf && *pf)
        return (unsigned)snprintf(out, max, "%s", pf) < max ? 0 : -ENAMETOOLONG;
    char p[ZP_MAX];
    if (!home || !*home)
        home = "/tmp";
    if ((unsigned)snprintf(p, sizeof p, "%s/.zine", strcmp(home, "/") ? home : "") >= sizeof p)
        return -ENAMETOOLONG;
    sys_mkdir(p);
    return (unsigned)snprintf(out, max, "%s/default", p) < max ? 0 : -ENAMETOOLONG;
}

/* a folder of this user's own for temporary files, mode 700 (T:, RAM:, the install lock): /tmp/zine-UID, or
 * $HOME/.zine/tmp when somebody else made that one first (audit 2026-12-24 ZINE-07). Looked at before its mode is set: a
 * link there to something of the user's would have made that 700. 0, or -1: neither is the user's own */
int zp_tmp(char *out, unsigned max)
{
    unsigned uid = (unsigned)sys_getuid();
    const char *home = getenv("HOME");
    for (int i = 0; i < 2; i++) {
        struct ustat st;
        if (i && !home)
            break;
        if ((unsigned)(i ? snprintf(out, max, "%s/.zine/tmp", home) : snprintf(out, max, "/tmp/zine-%u", uid)) >= max)
            continue;
        sys_mkdir(out);
        if (sys_lstat(out, &st) >= 0 && (st.mode & S_IFMT) == S_IFDIR && st.uid == uid && sys_chmod(out, 0700) >= 0)
            return 0;
    }
    return -1;
}

/* ENVARC:Sys/font.prefs, made once: programs read the user's fonts there, and some have no font at all without it. An IFF
 * PREF file as Prefs/Font writes it (the NDK's prefs/prefhdr.h, prefs/font.h): the icons', the system's and the screens'
 * font, each topaz 8, which is what the runtime's screen has */
static void font_prefs(const char *prefix)
{
    enum { ONE = 8 + 156, ALL = 12 + 14 + 3 * ONE };
    char p[ZP_MAX];
    struct ustat st;
    if ((unsigned)snprintf(p, sizeof p, "%s/SYS/Envarc/Sys/font.prefs", prefix) >= sizeof p || sys_stat(p, &st) == 0)
        return;
    unsigned char b[ALL];
    memset(b, 0, sizeof b);
    memcpy(b, "FORM\0\0\0\0PREFPRHD\0\0\0\6", 20);
    b[6] = (ALL - 8) >> 8, b[7] = (ALL - 8) & 255;
    for (int i = 0; i < 3; i++) {
        unsigned char *c = b + 26 + i * ONE;
        memcpy(c, "FONT\0\0\0\234", 8);       /* 156 bytes */
        c[8 + 15] = (unsigned char)i;           /* fp_Type */
        c[8 + 16] = 1;                          /* fp_FrontPen */
        c[8 + 25] = 8;                          /* fp_TextAttr.ta_YSize */
        strcpy((char *)c + 8 + 28, "topaz.font");
    }
    int fd = sys_open(p, O_WRONLY | O_CREAT);
    if (fd >= 0) {
        int whole = sys_write(fd, b, sizeof b) == (int)sizeof b;
        sys_close(fd);
        if (!whole)
            sys_unlink(p);
    }
}

void zp_make(const char *prefix)
{
    static const char *const sub[] = { "", "/SYS", "/SYS/C", "/SYS/S", "/SYS/L", "/SYS/Libs", "/SYS/Devs", "/SYS/Fonts",
                                       "/SYS/Prefs", "/SYS/Envarc", "/SYS/Envarc/Sys", "/SYS/Locale", "/SYS/Locale/Catalogs", "/ENV",
                                       "/ENV/Sys", "/Work" };
    char p[ZP_MAX];
    for (unsigned i = 0; i < sizeof sub / sizeof sub[0]; i++)
        if ((unsigned)snprintf(p, sizeof p, "%s%s", prefix, sub[i]) < sizeof p)
            sys_mkdir(p);
    font_prefs(prefix);
    if ((unsigned)snprintf(p, sizeof p, "%s/assigns", prefix) >= sizeof p)
        return;
    struct ustat st;
    if (sys_stat(p, &st) == 0)
        return;
    int fd = sys_open(p, O_WRONLY | O_CREAT);
    if (fd >= 0) {
        static const char t[] = "# guest mode's assigns (zine -g): NAME: FOLDER [FOLDER...] lines\n";
        sys_write(fd, t, sizeof t - 1);
        sys_close(fd);
    }
}
