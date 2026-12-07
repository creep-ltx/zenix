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

void zp_make(const char *prefix)
{
    static const char *const sub[] = { "", "/SYS", "/SYS/C", "/SYS/S", "/SYS/L", "/SYS/Libs", "/SYS/Devs", "/SYS/Fonts",
                                       "/SYS/Prefs", "/SYS/Envarc", "/SYS/Envarc/Sys", "/SYS/Locale", "/SYS/Locale/Catalogs", "/ENV",
                                       "/Work" };
    char p[ZP_MAX];
    for (unsigned i = 0; i < sizeof sub / sizeof sub[0]; i++)
        if ((unsigned)snprintf(p, sizeof p, "%s%s", prefix, sub[i]) < sizeof p)
            sys_mkdir(p);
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
