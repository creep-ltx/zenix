// SPDX-License-Identifier: GPL-2.0-only
/* user/zkr.c's file part on the PC (DESIGN D75; tools/host/keyring-test.sh), over POSIX (zkr-host.h), in a scratch
 * HOME: no store is "none" and nothing else is; a store that is not the user's own regular file (a folder, a
 * symbolic link, another owner) is refused; an error reading it is an error; a reset keeps the old store as the first
 * free store.old.N and never replaces one, and a rename that fails stops it; a dead writer's lock is taken over; the
 * new store is written through store.new.PID. usage: zkr-test DIR (an empty scratch folder) */
#include "zkr-host.h"
#include <sys/time.h>

static int fails, passes;
static void check(int ok, const char *what)
{
    if (ok) passes++;
    else { fails++; printf("FAIL %s\n", what); }
}
static char home[512], dir[600], store[700];
static void put(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (f) { fputs(text, f); fclose(f); }
}
static int exists(const char *leaf)
{
    char p[800];
    struct stat st;
    snprintf(p, sizeof p, "%s/%s", dir, leaf);
    return lstat(p, &st) == 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    snprintf(home, sizeof home, "%s", argv[1]);
    setenv("HOME", home, 1);
    snprintf(dir, sizeof dir, "%s/.local/share/keyring", home);
    snprintf(store, sizeof store, "%s/store", dir);
    u32 n;
    int e, me = (int)geteuid();
    unsigned char *b;

    /* 1: only "no such file" is none */
    b = zkr_store_read(0, me, &n, &e);
    check(b && n == 0 && e == 0, "no store (ENOENT): none, an empty answer");
    free(b);
    char bad[600];
    snprintf(bad, sizeof bad, "%s/afile", home);
    put(bad, "x");
    b = zkr_store_read(bad, me, &n, &e);
    check(!b && e == -ENOTDIR, "a lookup error other than ENOENT (a file in the path) is that error, not none");
    free(b);

    /* the store written: the folders made (0700), through store.new.PID, nothing left beside it */
    const unsigned char data[] = "ZKR1-made-up-store-bytes";
    check(zkr_store_write(data, sizeof data) == 0, "a store written");
    struct stat st;
    check(stat(dir, &st) == 0 && (st.st_mode & 0777) == 0700, "its folder made with mode 0700");
    check(stat(store, &st) == 0 && (st.st_mode & 0777) == 0600 && st.st_size == sizeof data, "the store: 0600, whole");
    char tmp[800];
    snprintf(tmp, sizeof tmp, "store.new.%d", (int)getpid());
    check(!exists(tmp), "no store.new.PID left after the rename");
    snprintf(tmp, sizeof tmp, "%s/store.new.99999", dir);
    put(tmp, "another writer's");
    check(zkr_store_write(data, sizeof data) == 0 && exists("store.new.99999"),
          "another process's store.new.PID is left alone");
    b = zkr_store_read(0, me, &n, &e);
    check(b && n == sizeof data && !memcmp(b, data, n), "the store read back whole");
    free(b);

    /* 5: only the user's own regular file */
    b = zkr_store_read(0, me + 1, &n, &e);
    check(!b && e == -EPERM, "a store owned by someone else: refused (EPERM)");
    free(b);
    rename(store, bad);
    symlink(bad, store);
    b = zkr_store_read(0, me, &n, &e);
    check(!b && e == -EPERM, "a store that is a symbolic link: refused (EPERM), not followed");
    free(b);
    unlink(store);
    mkdir(store, 0700);
    b = zkr_store_read(0, me, &n, &e);
    check(!b && e == -EPERM, "a store that is a folder: refused (EPERM)");
    free(b);
    rmdir(store);
    mkfifo(store, 0600);
    b = zkr_store_read(0, me, &n, &e);
    check(!b && e == -EPERM, "a store that is a FIFO: refused before it is opened (no wait)");
    free(b);
    unlink(store);
    rename(bad, store);
    if (me != 0) {                      /* (root reads anything: this case only as a user) */
        chmod(store, 0);
        b = zkr_store_read(0, me, &n, &e);
        check(!b && e == -EACCES, "a store that cannot be opened: that error, not none");
        free(b);
        chmod(store, 0600);
    }

    /* 2: a reset keeps the old store, never over one */
    char old[ZPATH_MAX], p1[800];
    snprintf(p1, sizeof p1, "%s/store.old.1", dir);
    put(p1, "the first old store");
    check(zkr_keep_old(old, sizeof old) == 0 && !exists("store") && exists("store.old.2") &&
          strstr(old, "store.old.2"), "reset: the store kept as store.old.2 (store.old.1 was there)");
    FILE *f = fopen(p1, "r");
    char t[64] = "";
    if (f) { fgets(t, sizeof t, f); fclose(f); }
    check(!strcmp(t, "the first old store"), "store.old.1 untouched");
    put(store, "a store");
    if (me != 0) {
        chmod(dir, 0500);               /* the rename cannot happen: said, and the store stays */
        int r = zkr_keep_old(old, sizeof old);
        chmod(dir, 0700);
        check(r < 0 && exists("store") && !exists("store.old.3"), "reset: a rename that fails stops it (the store stays)");
    }

    /* (D110) a version 1 store kept as store.v1 at its first version 2 write, never over one */
    check(zkr_keep_v1((const unsigned char *)"version one", 11) == 0 && exists("store.v1"), "store.v1 kept");
    check(zkr_keep_v1((const unsigned char *)"another", 7) == 0, "a second keep: no error");
    {
        char v1[800], t1[64] = "";
        snprintf(v1, sizeof v1, "%s/store.v1", dir);
        FILE *g = fopen(v1, "r");
        if (g) { fgets(t1, sizeof t1, g); fclose(g); }
        struct stat sv;
        check(!strcmp(t1, "version one") && stat(v1, &sv) == 0 && (sv.st_mode & 0777) == 0600,
              "store.v1 never replaced, mode 600");
    }

    /* the change lock: taken, a dead writer's (older than 60 s) taken over */
    check(zkr_lock_take() == 0 && exists("store.lock"), "the change lock taken");
    zkr_lock_drop();
    check(!exists("store.lock"), "and dropped");
    char lk[800];
    snprintf(lk, sizeof lk, "%s/store.lock", dir);
    put(lk, "");
    struct timeval tv[2] = { { time(0) - 120, 0 }, { time(0) - 120, 0 } };
    utimes(lk, tv);
    check(zkr_lock_take() == 0, "a lock 2 minutes old (a writer that died) taken over");
    zkr_lock_drop();

    printf("zkr-test: %d checks passed, %d failed\n", passes, fails);
    return fails != 0;
}
