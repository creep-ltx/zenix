// SPDX-License-Identifier: GPL-2.0-only
/* What zenith-web's saved logins (ports/netsurf/zenix/zlogin.c, DESIGN D110) need from the window and the keyring, on
 * the PC for tools/browser-host-test.sh's headless front end with JavaScript: the bar printed ("bar KIND TEXT | BUTTON
 * ...") and answered by a step ("answer N"); a stand-in keyring kept in the file FAKE_KEYRING (outside the run's home:
 * it stands for the keyring's store, so a password found under the home is a leak), its state FAKE_KEYRING_STATE
 * (open, locked, stale). Made-up test values only. */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zt.h"
#include "zkr.h"

static zt_cb bar_fn;
static int bar_n;
void zweb_info(int kind, const char *const *buttons, int nbtn, void (*fn)(struct zt_w *), const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    (void)kind;
    printf("bar ");
    vprintf(fmt, ap);
    va_end(ap);
    for (int i = 0; i < nbtn; i++) printf(" | %s", buttons[i]);
    printf("\n");
    bar_fn = fn;
    bar_n = nbtn;
}
void zweb_info_off(void (*fn)(struct zt_w *))
{
    if (fn && bar_fn == fn) { printf("bar off\n"); bar_fn = 0; }
}
void host_answer(int n)                 /* the step "answer N": button N of the bar pressed */
{
    if (!bar_fn || n < 0 || n >= bar_n) { printf("no question\n"); return; }
    struct zt_w w;
    memset(&w, 0, sizeof w);
    w.value = n;
    zt_cb fn = bar_fn;
    bar_fn = 0;
    fn(&w);
}
void zstore_hide_next(const char *action) { printf("history hides %s?...\n", action ? action : ""); }

/* the stand-in keyring: "service\tuser\thost\tpassword" lines */
#define NE 64
static char E[NE][4][130];
static int ne = -1;
static const char *kpath(void) { return getenv("FAKE_KEYRING"); }
static void kload(void)
{
    if (ne >= 0) return;
    ne = 0;
    FILE *f = kpath() ? fopen(kpath(), "r") : 0;
    char l[600];
    while (f && ne < NE && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\n")] = 0;
        char *p = l;
        for (int k = 0; k < 4; k++) {
            char *t = strchr(p, '\t');
            if (t) *t = 0;
            snprintf(E[ne][k], sizeof E[0][0], "%s", p);
            p = t ? t + 1 : p + strlen(p);
        }
        ne++;
    }
    if (f) fclose(f);
}
static void ksave(void)
{
    FILE *f = kpath() ? fopen(kpath(), "w") : 0;
    for (int i = 0; f && i < ne; i++) fprintf(f, "%s\t%s\t%s\t%s\n", E[i][0], E[i][1], E[i][2], E[i][3]);
    if (f) fclose(f);
}
static int find(const char *s, const char *u, const char *h)
{
    kload();
    for (int i = 0; i < ne; i++)
        if (!strcmp(E[i][0], s) && !strcmp(E[i][1], u) && !strcmp(E[i][2], h)) return i;
    return -1;
}
int zkr_state(int uid)
{
    (void)uid;
    const char *s = getenv("FAKE_KEYRING_STATE");
    return !s || !strcmp(s, "open") ? KRS_OPEN : !strcmp(s, "stale") ? KRS_STALE : KRS_LOCKED;
}
int zkr_get(const char *svc, const char *user, const char *host, char *pw, int room)
{
    if (zkr_state(-1) != KRS_OPEN) return -EACCES;
    int i = find(svc, user, host);
    if (i < 0) return -ENOENT;
    int n = (int)strlen(E[i][3]);
    if (n >= room) return -E2BIG;
    memcpy(pw, E[i][3], (size_t)n + 1);
    return n;
}
int zkr_put(const char *svc, const char *user, const char *host, const char *pw)
{
    if (zkr_state(-1) != KRS_OPEN) return -EACCES;
    int i = find(svc, user, host);
    if (i < 0) { if (ne >= NE) return -E2BIG; i = ne++; }
    snprintf(E[i][0], sizeof E[0][0], "%s", svc);
    snprintf(E[i][1], sizeof E[0][0], "%s", user);
    snprintf(E[i][2], sizeof E[0][0], "%s", host);
    snprintf(E[i][3], sizeof E[0][0], "%s", pw);
    ksave();
    printf("keyring put %s %s %s\n", svc, user, host);
    return 0;
}
int zkr_del(const char *svc, const char *user, const char *host)
{
    int i = find(svc, user, host);
    if (i < 0) return -ENOENT;
    memmove(E[i], E[i + 1], sizeof E[0] * (size_t)(ne - i - 1));
    ne--;
    ksave();
    return 0;
}
int zkr_list(char *out, int room)
{
    if (zkr_state(-1) != KRS_OPEN) return -EACCES;
    kload();
    int o = 0;
    out[0] = 0;
    for (int i = 0; i < ne; i++) {
        int n = snprintf(out + o, (size_t)(room - o), "%s\t%s\t%s\n", E[i][0], E[i][1], E[i][2]);
        if (n >= room - o) return -E2BIG;
        o += n;
    }
    return o;
}
const char *zkr_why(int e) { return e == -EACCES ? "the keyring is locked" : e == -ENOENT ? "not in the keyring" : "failed"; }
void zweb_offer_tab(const char *url) { printf("pop-up held back: %s\n", url); }     /* (zpopup.c, D110) */
/* (zjsstore.c, zstore.c's on Zenix) ~/.config/zenith-web/LEAF */
int zset_path(const char *leaf, char *out, int room, int mk);
int zstore_path(const char *leaf, char *out, int room) { return zset_path(leaf, out, room, 1); }
