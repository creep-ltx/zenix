// SPDX-License-Identifier: GPL-2.0-only
#include "pw.h"
#include "zkr.h"
static const char USAGE[] = "usage: passwd [user]\n";
/* passwd [user]: change a password (set-user-id root). Users change their own after giving the old one; root
 * changes anyone's. An empty new password removes the password. A user's own change also locks their keyring with the new
 * password (DESIGN D75, docs/d75-keyring.md 4), as that user (root given up first); a change made by root leaves the
 * keyring locked with the old one, which its owner opens with `keyring unlock`. */
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc > 1 && argv[1][0] == '-') zbadopt(argv[1], USAGE);
    u32 me = (u32)sys_getuid();
    struct pw p;
    const char *who = argc > 1 ? argv[1] : 0;
    if (who ? pw_byname(who, &p) : pw_byuid(me, &p)) { dprintf(2, "passwd: no such user\n"); return 1; }
    if (me != 0 && p.uid != me) { dprintf(2, "passwd: only root can change other users' passwords\n"); return 1; }
    char old[100] = "", n1[100], n2[100];
    if (me != 0 && p.hash[0]) {
        if (read_secret("Current password: ", old, sizeof old) || !pw_check(old, p.hash)) { sys_sleep(100); dprintf(2, "passwd: wrong password\n"); return 1; }
    }
    if (read_secret("New password: ", n1, sizeof n1) || read_secret("Again: ", n2, sizeof n2)) return 1;
    if (strcmp(n1, n2)) { dprintf(2, "passwd: the two did not match\n"); return 1; }
    char hash[100];
    pw_new_hash(n1, hash);
    if (pw_set_hash_at("passwd", "/etc/passwd", p.name, hash)) return 1;     /* a new file, then renamed over (pw_replace) */
    dprintf(1, "passwd: password for %s %s\n", p.name, hash[0] ? "changed" : "removed");
    int had = old[0] != 0;
    if (me != 0 && had && sys_setuid(me) == 0) {        /* as the user: their own file, their own keyring */
        setenv("HOME", p.home, 1);
        int r = n1[0] ? zkr_change(old, n1) : -EINVAL;
        if (r == 0)
            dprintf(1, "passwd: your keyring is locked with the new password\n");
        else if (r != -ENOENT)
            dprintf(1, "passwd: your keyring stays locked with the old password (%s): keyring unlock opens it\n",
                    n1[0] ? zkr_why(r) : "a keyring needs a password");
    } else if (me == 0 && (setenv("HOME", p.home, 1), zkr_exists()))
        dprintf(1, "passwd: a keyring of %s stays locked with the old password: keyring unlock opens it\n", p.name);
    memset(old, 0, sizeof old); memset(n1, 0, sizeof n1); memset(n2, 0, sizeof n2);
    return 0;
}
