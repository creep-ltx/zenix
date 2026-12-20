// SPDX-License-Identifier: GPL-2.0-only
/* keyring: the saved passwords of the text console (DESIGN D75, docs/d75-keyring.md 5; docs/man/keyring.txt), the
 * same as zenith-settings' Passwords page. Never prints a password. */
#include "libz.h"
#include "zpw.h"
#include "zkr.h"

static const char USAGE[] = "usage: keyring [-u USER]\n"
                            "       keyring list\n"
                            "       keyring add SERVICE USER HOST\n"
                            "       keyring remove SERVICE USER HOST\n"
                            "       keyring unlock | reset\n";
#define ME "keyring"

static const char *state_text(int s)
{
    return s == KRS_OPEN ? "open" : s == KRS_STALE ? "locked: it was made with an older password (keyring unlock)" :
           "locked";
}
static int fail(const char *what, int e)
{
    dprintf(2, ME ": %s: %s\n", what, zkr_why(e));
    return 1;
}
static int uid_of(const char *name)     /* /etc/passwd's line of NAME -> its uid, -1 */
{
    char *f = zslurp("/etc/passwd", 65536, 0);
    int uid = -1;
    u32 n = (u32)strlen(name);
    for (char *l = f, *e; l && *l && uid < 0; l = e) {
        if ((e = strchr(l, '\n'))) *e++ = 0;
        else e = l + strlen(l);
        char *c = strchr(l, ':');
        if (c && (u32)(c - l) == n && !strncmp(l, name, n) && (c = strchr(c + 1, ':')))
            uid = atoi(c + 1);
    }
    free(f);
    return uid;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1;
    if (a < argc && !strcmp(argv[a], "--")) a++;
    else if (a < argc && !strcmp(argv[a], "-u")) {      /* the state of another user's keyring (root) */
        if (a + 2 != argc) zusage(USAGE);
        int uid = uid_of(argv[a + 1]);
        if (uid < 0) { dprintf(2, ME ": %s: no such user\n", argv[a + 1]); return 1; }
        int s = zkr_state(uid);
        if (s < 0) return fail(argv[a + 1], s);
        dprintf(1, "%s's keyring: %s\n", argv[a + 1], state_text(s));
        return 0;
    } else if (a < argc && argv[a][0] == '-')
        zbadopt(argv[a], USAGE);
    const char *cmd = a < argc ? argv[a++] : "";
    int n = argc - a;
    if (!*cmd) {
        int s = zkr_state(-1);
        if (s < 0) return fail("the keyring", s);
        dprintf(1, "keyring: %s%s\n", state_text(s), s == KRS_LOCKED && !zkr_exists() ? " (nothing saved)" : "");
        return 0;
    }
    if (!strcmp(cmd, "list") && !n) {
        char *b = malloc(ZKR_LISTMAX);
        if (!b) return fail("list", -ENOMEM);
        int r = zkr_list(b, ZKR_LISTMAX);
        if (r < 0) return fail("list", r);
        dprintf(1, "%s", b);            /* SERVICE TAB USER TAB HOST lines */
        free(b);
        return 0;
    }
    if (!strcmp(cmd, "add") && n == 3) {
        char pw[ZKR_PWMAX + 2], again[ZKR_PWMAX + 2];
        if (read_secret("Password to save: ", pw, sizeof pw) || read_secret("Again: ", again, sizeof again)) return 1;
        int same = !strcmp(pw, again);
        memset(again, 0, sizeof again);
        if (!same) { memset(pw, 0, sizeof pw); dprintf(2, ME ": the two did not match\n"); return 1; }
        int r = zkr_put(argv[a], argv[a + 1], argv[a + 2], pw);
        memset(pw, 0, sizeof pw);
        if (r < 0) return fail("add", r);
        dprintf(1, "keyring: saved %s for %s@%s\n", argv[a], argv[a + 1], argv[a + 2]);
        return 0;
    }
    if (!strcmp(cmd, "remove") && n == 3) {
        int r = zkr_del(argv[a], argv[a + 1], argv[a + 2]);
        if (r < 0) return fail("remove", r);
        dprintf(1, "keyring: removed %s for %s@%s\n", argv[a], argv[a + 1], argv[a + 2]);
        return 0;
    }
    if (!strcmp(cmd, "unlock") && !n) {
        if (zkr_state(-1) != KRS_STALE) { dprintf(2, ME ": unlock: only a keyring made with an older password needs it\n"); return 1; }
        char pw[258];
        if (read_secret("The old password: ", pw, sizeof pw)) return 1;
        int r = zkr_repair(KRR_OLD, pw);
        memset(pw, 0, sizeof pw);
        if (r < 0) return fail("unlock", r == -EACCES ? -EACCES : r);
        dprintf(1, "keyring: open, and locked with your login password from now on\n");
        return 0;
    }
    if (!strcmp(cmd, "reset") && !n) {
        if (zkr_state(-1) != KRS_STALE) { dprintf(2, ME ": reset: only a keyring made with an older password needs it\n"); return 1; }
        int r = zkr_repair(KRR_NEW, "");
        if (r < 0) return fail("reset", r);
        dprintf(1, "keyring: a new, empty keyring (the old one is kept beside it as store.old.N)\n");
        return 0;
    }
    zusage(USAGE);
}
