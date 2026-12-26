/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's HTTP logins (docs/d82-browser.md section 12): NetSurf's misc.login, asked in the window's login bar
 * (the user name, the password, "Remember the password", Log in, Cancel). NetSurf loads its own login page
 * (about:query/auth) for the flow, but the page is not drawn while the bar is up (zauth_active): one form, the bar's;
 * Cancel goes back to the page before. A remembered password lives in the keyring (user/zkr.c; service "web", the user name, the host as
 * "HOST:PORT"), never in a file of the browser. At a login request the keyring is asked first, once per host in a
 * run: a wrong saved password then asks the user. The fetcher sends what NetSurf's urldb holds as Basic auth. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "zt.h"
#include "keys.h"
#include "zkr.h"

#include "utils/errors.h"
#include "utils/nsurl.h"
#include "netsurf/browser_window.h"
#include "desktop/browser_history.h"
#include "zweb.h"

#define TRIEDMAX 16

static struct zt_w *lbar, *label, *f_user, *f_pw, *c_keep;
static char textbuf[200], user[128], pw[ZKR_PWMAX + 1];
static struct {
    nsurl *url;
    char *realm;
    char host[96];
    nserror (*cb)(nsurl *, const char *, const char *, const char *, void *);
    void *cbpw;
} P;                                    /* the login being asked (url 0: none) */
static char tried[TRIEDMAX][96];        /* the last hosts whose keyring entry was used this run */
static unsigned ntried;

/* the keyring's password goes to a host by itself once; the 17th host takes the oldest one's place (nothing was
 * remembered then: a password the server refused was sent again at every answer, for ever) */
static int was_tried(const char *host)
{
    for (int i = 0; i < TRIEDMAX; i++)
        if (!strcmp(tried[i], host))
            return 1;
    return 0;
}
static void tried_add(const char *host)
{
    snprintf(tried[ntried++ % TRIEDMAX], sizeof tried[0], "%s", host);
}

static void wipe(void *p, size_t n)
{
    volatile unsigned char *v = p;
    while (n--) *v++ = 0;
}

static void hostkey(nsurl *url, char *out, size_t room)
{
    lwc_string *h = nsurl_get_component(url, NSURL_HOST), *p = nsurl_get_component(url, NSURL_PORT),
               *s = nsurl_get_component(url, NSURL_SCHEME);
    bool https = s && lwc_string_length(s) == 5 && !strncasecmp(lwc_string_data(s), "https", 5);
    snprintf(out, room, "%.*s:%s", h ? (int)lwc_string_length(h) : 0, h ? lwc_string_data(h) : "",
             p ? lwc_string_data(p) : https ? "443" : "80");
    if (h) lwc_string_unref(h);
    if (p) lwc_string_unref(p);
    if (s) lwc_string_unref(s);
}

static void show(int on)
{
    int hid = (lbar->flags & ZWF_HIDE) != 0;
    if (on == !hid)
        return;
    lbar->flags = (unsigned char)(on ? lbar->flags & ~ZWF_HIDE : lbar->flags | ZWF_HIDE);
    struct zt_win *z = lbar->win;
    if (!on && z && (z->focus == f_user || z->focus == f_pw || z->focus == c_keep))
        z->focus = zweb_page_widget();  /* (a hidden field must not keep the keys) */
    zt_relayout(z);
}

static void forget(void)
{
    if (P.url) nsurl_unref(P.url);
    free(P.realm);
    memset(&P, 0, sizeof P);
    wipe(pw, sizeof pw);
    f_pw->len = f_pw->cur = 0;
}

static void focus(struct zt_w *w)
{
    struct zt_win *z = w->win;
    struct zt_w *o = z->focus;
    z->focus = w;
    if (o) zt_draw(o);
    zt_draw(w);
}

static void on_login(struct zt_w *w)
{
    (void)w;
    if (!P.url)
        return;
    nsurl *url = nsurl_ref(P.url);
    char realm[128], host[96];
    snprintf(realm, sizeof realm, "%s", P.realm ? P.realm : "");
    snprintf(host, sizeof host, "%s", P.host);
    nserror (*cb)(nsurl *, const char *, const char *, const char *, void *) = P.cb;
    void *cbpw = P.cbpw;
    int keep = c_keep->value;
    if (keep && user[0] && pw[0]) {
        int r = zkr_put("web", user, host, pw);
        zweb_log("keyring: the password for %s %s", host, r < 0 ? zkr_why(r) : "saved");   /* (D110: no user said) */
        if (r < 0)
            zweb_info(ZTI_WARN, 0, 0, 0, "The keyring did not keep the password: %s", zkr_why(r));
    }
    zweb_log("login %s", host);
    char *pcopy = strdup(pw);
    forget();
    show(0);
    zweb_redraw();
    if (pcopy) {
        cb(url, realm, user, pcopy, cbpw);
        wipe(pcopy, strlen(pcopy));
        free(pcopy);
    }
    nsurl_unref(url);
}

static void on_cancel(struct zt_w *w)
{
    (void)w;
    struct browser_window *bw = P.cbpw;
    zweb_log("login cancelled");
    forget();
    show(0);
    if (bw && browser_window_back_available(bw))
        browser_window_history_back(bw, false);
    zweb_redraw();
}

int zauth_active(void) { return P.url && !(lbar->flags & ZWF_HIDE); }

void zauth_build(struct zt_w *box)
{
    lbar = zt_add(box, zt_group());
    lbar->flags |= ZWF_FILL | ZWF_HIDE;
    struct zt_w *top = zt_add(lbar, zt_hbox());   /* (two rows: it fits a window 640 pixels wide) */
    top->flags |= ZWF_FILL;
    label = zt_add(top, zt_label(textbuf));
    label->flags |= ZWF_GROW;
    zt_add(top, zt_button("Log in", on_login))->flags |= ZWF_DEFAULT;
    zt_add(top, zt_button("Cancel", on_cancel));
    struct zt_w *h = zt_add(lbar, zt_hbox());
    zt_add(h, zt_label("Name"));
    f_user = zt_add(h, zt_field(user, sizeof user, 0));
    f_user->sw = (short)zt_px(24);
    zt_add(h, zt_label("Password"));
    f_pw = zt_add(h, zt_field(pw, sizeof pw, on_login));
    f_pw->sw = (short)zt_px(24);
    zt_secret(f_pw, 1);
    c_keep = zt_add(h, zt_check("Remember", 1, 0));
}

int zauth_focused(const struct zt_w *w) { return w && (w == f_user || w == f_pw); }

int zauth_key(const struct dpyev *e)
{
    if (!P.url || e->type != EV_KEY || (e->code & 0x80) || !lbar->win || e->win != lbar->win->id)
        return 0;
    struct zt_w *f = lbar->win->focus;
    if (f != f_user && f != f_pw)
        return 0;
    int k = keys_code(e);
    if (k == 27) { on_cancel(0); return 1; }
    if (k == 13 && f == f_user) { focus(f_pw); return 1; }
    return 0;
}

/* the keyring's entry for host -> 1 found (user and pw filled) */
static int from_keyring(const char *host)
{
    int room = ZKR_LISTMAX, found = 0;
    char *l = malloc((size_t)room);
    if (!l)
        return 0;
    int n = zkr_list(l, room);
    for (char *p = l, *e; n > 0 && *p && !found; p = e + 1) {
        e = strchr(p, '\n');
        if (!e) break;
        *e = 0;
        char *u = strchr(p, '\t'), *h = u ? strchr(u + 1, '\t') : 0;
        if (!u || !h) continue;
        *u++ = 0;
        *h++ = 0;
        if (!strcmp(p, "web") && !strcmp(h, host)) {
            snprintf(user, sizeof user, "%s", u);
            int r = zkr_get("web", user, host, pw, sizeof pw);
            if (r > 0) {
                pw[r < (int)sizeof pw ? r : (int)sizeof pw - 1] = 0;
                found = 1;
            } else
                zweb_log("keyring: %s", zkr_why(r));
        }
    }
    if (n < 0)
        zweb_log("keyring: %s", zkr_why(n));
    free(l);
    return found;
}

static void keyring_login(void *p)
{
    (void)p;
    if (!P.url)
        return;
    c_keep->value = 0;                  /* (already there) */
    on_login(0);
}

nserror zauth_login(nsurl *url, const char *realm, const char *username, const char *password,
                    nserror (*cb)(nsurl *, const char *, const char *, const char *, void *), void *cbpw)
{
    forget();
    P.url = nsurl_ref(url);
    P.realm = strdup(realm ? realm : "");
    P.cb = cb;
    P.cbpw = cbpw;
    hostkey(url, P.host, sizeof P.host);
    snprintf(user, sizeof user, "%s", username ? username : "");
    (void)password;                     /* (a wrong one: asked again, never shown) */
    if (!was_tried(P.host) && from_keyring(P.host)) {
        tried_add(P.host);
        zweb_log("keyring: the password for %s from the keyring", P.host);
        zweb_schedule(0, keyring_login, 0);     /* (after NetSurf's call returns) */
        return NSERROR_OK;
    }
    snprintf(textbuf, sizeof textbuf, "%s asks for a login%s%s%s", P.host, P.realm[0] ? " (\"" : "", P.realm,
             P.realm[0] ? "\")" : "");
    zt_settext(label, textbuf);
    f_user->len = f_user->cur = (unsigned short)strlen(user);
    f_user->top = 0;
    c_keep->value = 1;
    show(1);
    focus(user[0] ? f_pw : f_user);
    zweb_log("login asked: %s", textbuf);
    return NSERROR_OK;
}

void zauth_drop(void *cbpw)
{
    if (P.url && P.cbpw == cbpw) {
        forget();
        show(0);
    }
}
