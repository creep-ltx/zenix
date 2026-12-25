/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's saved logins (DESIGN D110, docs/d110-web-options.md 6): a page's login form noticed when the user sends
 * it (Zenix patch 0036 calls zweb_form_sent after the form's submit event, saying whether the browser sends it or a
 * script cancelled it to post the fields itself: both are seen), the bar's question "Save the password for USER at SITE?" (Save, Never for this site, Not now),
 * the keyring's entries `web-form` (https pages) and `web-form-http` (http pages), user the form's user name, host
 * "HOST:PORT"; and the next visit filled in: by itself on an https page with one saved login (the setting
 * logins-fill auto), else the bar offers it. The values go in as typed: the field's text and its DOM value, then the
 * input and change events a page's script listens to. No password is ever logged or written to a file of the
 * browser; the buffer that held one is wiped. The sites never asked about: ~/.config/zenith-web/logins-never. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "zt.h"
#include "zkr.h"

#include "utils/errors.h"
#include "utils/nsurl.h"
#include "utils/corestrings.h"
#include "netsurf/browser_window.h"
#include "netsurf/content.h"
#include "content/hlcache.h"
#include "desktop/textarea.h"
#include "html/private.h"
#include "html/form_internal.h"
#include <dom/dom.h>
#include "zweb.h"

#define SVC_S "web-form"
#define SVC_P "web-form-http"
#define HOSTMAX 63                      /* the keyring's host and user (krstore.h KR_HOSTMAX, KR_USERMAX) */

static void wipe(void *p, size_t n)
{
    volatile unsigned char *v = p;
    while (n--) *v++ = 0;
}

/* "HOST:PORT" of an http(s) address and whether it is https -> 0, -EINVAL (another scheme), -E2BIG (too long) */
static int site_of(nsurl *u, char *host, size_t room, int *https)
{
    lwc_string *h = nsurl_get_component(u, NSURL_HOST), *p = nsurl_get_component(u, NSURL_PORT),
               *s = nsurl_get_component(u, NSURL_SCHEME);
    int r = 0;
    *https = s && lwc_string_length(s) == 5 && !strncasecmp(lwc_string_data(s), "https", 5);
    if (!s || !h || (!*https && !(lwc_string_length(s) == 4 && !strncasecmp(lwc_string_data(s), "http", 4))))
        r = -EINVAL;
    else if (snprintf(host, room, "%.*s:%s", (int)lwc_string_length(h), lwc_string_data(h),
                      p ? lwc_string_data(p) : *https ? "443" : "80") >= (int)room || strlen(host) > HOSTMAX)
        r = -E2BIG;
    if (h) lwc_string_unref(h);
    if (p) lwc_string_unref(p);
    if (s) lwc_string_unref(s);
    return r;
}

/* a control's value as the page has it (its DOM value) into buf -> its length, -1 none */
static int value_of(struct form_control *c, char *buf, size_t room)
{
    dom_string *v = NULL;
    if (!c->node || dom_html_input_element_get_value((dom_html_input_element *)c->node, &v) != DOM_NO_ERR || !v)
        return -1;
    size_t n = dom_string_byte_length(v);
    int r = n < room ? (int)n : -1;
    if (r >= 0) {
        memcpy(buf, dom_string_data(v), n);
        buf[n] = 0;
    }
    dom_string_unref(v);
    return r;
}

static bool autocomplete_user(struct form_control *c)
{
    dom_string *n = NULL, *v = NULL;
    bool yes = false;
    if (c->node && dom_string_create((const uint8_t *)"autocomplete", 12, &n) == DOM_NO_ERR) {
        if (dom_element_get_attribute(c->node, n, &v) == DOM_NO_ERR && v) {
            yes = dom_string_byte_length(v) == 8 && !strncasecmp(dom_string_data(v), "username", 8);
            dom_string_unref(v);
        }
        dom_string_unref(n);
    }
    return yes;
}

/* the login rule (Firefox's): exactly one password field; the user field the one marked autocomplete="username", else
 * the last text field before the password -> 1 found, 0 no login form, -1 a form of several password fields */
static int login_fields(struct form *f, struct form_control **user, struct form_control **pw)
{
    struct form_control *last_text = 0, *marked = 0;
    *user = *pw = 0;
    int npw = 0;
    for (struct form_control *c = f->controls; c; c = c->next) {
        if (c->type == GADGET_PASSWORD) {
            if (!npw++) { *pw = c; *user = last_text; }
        } else if (c->type == GADGET_TEXTBOX) {
            if (autocomplete_user(c)) marked = c;
            if (!npw) last_text = c;
        }
    }
    if (npw > 1) return -1;
    if (marked) *user = marked;
    return npw == 1;
}

/* ---- the never list ---- */
static int never_path(char *p, int room) { return zset_path("logins-never", p, room, 1); }
static bool never(const char *host)
{
    char p[300], line[100];
    if (never_path(p, sizeof p) < 0) return false;
    FILE *f = fopen(p, "r");
    bool found = false;
    while (f && !found && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        found = !strcmp(line, host);
    }
    if (f) fclose(f);
    return found;
}
static void never_add(const char *host)
{
    char p[300];
    if (never_path(p, sizeof p) < 0 || never(host)) return;
    int fd = open(p, O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd < 0) {
        zweb_info(ZTI_ERROR, 0, 0, 0, "The site could not be kept as never asked: %s", strerror(errno));
        return;
    }
    dprintf(fd, "%s\n", host);
    close(fd);
}

/* ---- asking ---- */
static struct {
    struct browser_window *bw;
    char host[HOSTMAX + 1], user[HOSTMAX + 1], pw[ZKR_PWMAX + 1];
    int https, update, pages;
} Q;                                    /* the login being asked about (host "": none) */
static bool said_locked;

static void forget(void)
{
    wipe(&Q, sizeof Q);
}

static void answered(struct zt_w *w)
{
    if (!Q.host[0])
        return;
    const char *svc = Q.https ? SVC_S : SVC_P;
    if (w->value == 0) {                /* Save, Update */
        int r = zkr_put(svc, Q.user, Q.host, Q.pw);
        zweb_log("login form at %s: %s", Q.host, r < 0 ? zkr_why(r) : "saved");
        if (r < 0)
            zweb_info(ZTI_WARN, 0, 0, 0, "The keyring did not keep the password: %s%s", zkr_why(r),
                      r == -E2BIG ? " (remove some in Options, Logins)" : "");
    } else if (w->value == 1 && !Q.update) {
        never_add(Q.host);
        zweb_log("login form at %s: never", Q.host);
    } else
        zweb_log("login form at %s: not now", Q.host);
    forget();
}

/* called by Zenix patch 0036 when the user sends a form: native, the browser sends it; else a script took it over */
void zweb_form_sent(struct form *f, struct nsurl *page, struct browser_window *bw, bool native)
{
    struct form_control *cu, *cp;
    char host[96], user[HOSTMAX + 2];
    int https, k = login_fields(f, &cu, &cp);
    if (k <= 0 || !page || !zweb_set.logins_save)
        return;
    if (site_of(page, host, sizeof host, &https) < 0)
        return;
    forget();
    if (value_of(cp, Q.pw, sizeof Q.pw) <= 0) {     /* (empty, or past the keyring's 127 bytes) */
        if (value_of(cp, user, 2) != 0)             /* (not empty: too long) */
            zweb_log("login form at %s: the password is too long for the keyring", host);
        forget();
        return;
    }
    user[0] = 0;
    if (cu && value_of(cu, user, sizeof user) < 0) {
        zweb_log("login form at %s: the user name is too long for the keyring", host);
        forget();
        return;
    }
    nsurl *act = 0;
    int ahttps = https;
    char ahost[96];
    if (f->action && nsurl_create(f->action, &act) == NSERROR_OK) {
        if (site_of(act, ahost, sizeof ahost, &ahttps) < 0) ahttps = https;
        nsurl_unref(act);
    }
    if (native && f->method == method_GET) {   /* the password would be in the address (and so in the history) */
        zweb_log("login form at %s: sent with GET, not saved", host);
        zstore_hide_next(f->action);
        zweb_info(ZTI_WARN, 0, 0, 0, "This site sends the password in the address: it is not saved");
        forget();
        return;
    }
    if (native && https && !ahttps) {   /* (a script's own post: where it goes is not known here) */
        zweb_log("login form at %s: sent to an http address, not saved", host);
        zweb_info(ZTI_WARN, 0, 0, 0, "This secure page sends the password unencrypted (http): it is not saved");
        forget();
        return;
    }
    if (never(host)) {
        zweb_log("login form at %s: never asked (the list)", host);
        forget();
        return;
    }
    int st = zkr_state(-1);
    if (st != KRS_OPEN) {
        zweb_log("login form at %s: the keyring is %s", host, st == KRS_STALE ? "stale" : "locked");
        if (!said_locked)
            zweb_info(ZTI_INFO, 0, 0, 0, st == KRS_STALE ? "Passwords can't be saved: open the keyring in Settings, "
                      "Passwords first" : "Passwords can't be saved: the keyring is locked (log in with a password)");
        said_locked = true;
        forget();
        return;
    }
    const char *svc = https ? SVC_S : SVC_P;
    char old[ZKR_PWMAX + 1];
    int r = zkr_get(svc, user, host, old, sizeof old);
    int same = r > 0 && !strcmp(old, Q.pw);
    wipe(old, sizeof old);
    if (same) {
        zweb_log("login form at %s: the saved password", host);
        forget();
        return;
    }
    snprintf(Q.host, sizeof Q.host, "%s", host);
    snprintf(Q.user, sizeof Q.user, "%s", user);
    Q.https = https;
    Q.update = r > 0;
    Q.bw = bw;
    char site[96];
    snprintf(site, sizeof site, "%s", host);
    char *colon = strrchr(site, ':');
    if (colon && (!strcmp(colon, https ? ":443" : ":80"))) *colon = 0;
    static const char *const ask[] = { "Save", "Never for this site", "Not now" };
    static const char *const upd[] = { "Update", "Not now" };
    if (Q.update)
        zweb_info(ZTI_INFO, upd, 2, answered, "Update the saved password for %s at %s?", user[0] ? user : "the login", site);
    else
        zweb_info(https ? ZTI_INFO : ZTI_WARN, ask, 3, answered, "Save the password for %s at %s?%s",
                  user[0] ? user : "the login", site, https ? "" : " (This page is not secure.)");
    zweb_log("login form at %s: %s asked", host, Q.update ? "update" : "save");
}

/* ---- filling in ---- */
static struct {
    struct browser_window *bw;
    char host[HOSTMAX + 1], user[2][HOSTMAX + 1], svc[2][16];
    char page[96];                      /* the site it was offered at, and how */
    int https, n;
} F;                                    /* the fill the bar offers */

/* the form's fields given the values as typed */
static void put_value(struct form_control *c, const char *v)
{
    if (c->type != GADGET_TEXTBOX && c->type != GADGET_PASSWORD)
        return;
    char *copy = strdup(v);
    if (!copy)
        return;
    if (c->data.text.ta)
        textarea_set_text(c->data.text.ta, v);
    form_gadget_update_value(c, copy);  /* (it keeps copy) */
    if (c->node) {                      /* (a page's script reads the fields at these: React's controlled fields; D120:
                                         * in every build now: zlogin.o was built once without ZWEB_JS, so the browser
                                         * with JavaScript never fired them on the Amiga, only the PC's test did) */
        fire_generic_dom_event(corestring_dom_input, c->node, true, false);
        fire_generic_dom_event(corestring_dom_change, c->node, true, false);
    }
}

static struct form *login_form(struct browser_window *bw, struct form_control **cu, struct form_control **cp)
{
    struct hlcache_handle *h = browser_window_get_content(bw);
    if (!h || content_get_type(h) != CONTENT_HTML)
        return 0;
    html_content *html = (html_content *)hlcache_handle_get_content(h);
    for (struct form *f = html ? html->forms : 0; f; f = f->prev)
        if (login_fields(f, cu, cp) == 1)
            return f;
    return 0;
}

static int fill(struct browser_window *bw, const char *svc, const char *user, const char *host)
{
    struct form_control *cu, *cp;
    if (!login_form(bw, &cu, &cp))
        return -ENOENT;
    char pw[ZKR_PWMAX + 1];
    int r = zkr_get(svc, user, host, pw, sizeof pw);
    if (r <= 0)
        return r < 0 ? r : -ENOENT;
    if (cu) put_value(cu, user);
    put_value(cp, pw);
    wipe(pw, sizeof pw);
    zweb_log("login form at %s: filled", host);
    return 0;
}

static void fill_answer(struct zt_w *w)
{
    char now[96];
    int https;
    if (F.bw && w->value >= 0 && w->value < F.n) {
        /* (audit desktop2-06: another site's page may be there since the question, with a login form of its own) */
        if (site_of(browser_window_access_url(F.bw), now, sizeof now, &https) < 0 || https != F.https || strcmp(now, F.page)) {
            zweb_log("login form at %s: not filled, the page is another site's", F.page);
            memset(&F, 0, sizeof F);
            return;
        }
        int r = fill(F.bw, F.svc[w->value], F.user[w->value], F.host);
        if (r < 0) zweb_info(ZTI_WARN, 0, 0, 0, "The login could not be filled in: %s", zkr_why(r));
    }
    memset(&F, 0, sizeof F);
}

/* a page shown in bw has loaded (top: the tab shown) */
void zlogin_page_done(struct browser_window *bw, struct nsurl *url)
{
    if (Q.host[0] && Q.bw == bw && ++Q.pages > 2)
        forget();                       /* (the question goes two pages after the login) */
    struct form_control *cu, *cp;
    char host[96], tmp[2];
    int https;
    if (F.n && F.bw == bw) {            /* (the offer was the last page's) */
        memset(&F, 0, sizeof F);
        zweb_info_off(fill_answer);
    }
    if (!url || site_of(url, host, sizeof host, &https) < 0 || !login_form(bw, &cu, &cp))
        return;
    if (value_of(cp, tmp, sizeof tmp) != 0)     /* (the page has a password in it already) */
        return;
    if (zkr_state(-1) != KRS_OPEN)
        return;
    char *l = malloc(ZKR_LISTMAX);
    if (!l)
        return;
    int n = zkr_list(l, ZKR_LISTMAX), total = 0, from_https = 0;
    memset(&F, 0, sizeof F);
    for (char *p = l, *e; n > 0 && *p; p = e + 1) {
        if (!(e = strchr(p, '\n'))) break;
        *e = 0;
        char *u = strchr(p, '\t'), *h = u ? strchr(u + 1, '\t') : 0;
        if (!u || !h) continue;
        *u++ = 0;
        *h++ = 0;
        /* an https page takes its own logins and the site's http ones (moved to https); an http page only its own */
        size_t hl = strcspn(host, ":");
        if (strcmp(h, host) && !(https && !strcmp(p, SVC_P) && strcspn(h, ":") == hl && !strncmp(h, host, hl)))
            continue;
        if (strcmp(p, SVC_S) && strcmp(p, SVC_P)) continue;
        if (!https && strcmp(p, SVC_P)) continue;
        if (F.n < 2) {
            snprintf(F.user[F.n], sizeof F.user[0], "%s", u);
            snprintf(F.svc[F.n], sizeof F.svc[0], "%s", p);
            snprintf(F.host, sizeof F.host, "%s", h);
            from_https += !strcmp(p, SVC_S);
            F.n++;
        }
        total++;
    }
    wipe(l, ZKR_LISTMAX);
    free(l);
    if (!total)
        return;
    F.bw = bw;
    F.https = https;
    snprintf(F.page, sizeof F.page, "%s", host);
    if (zweb_set.logins_fill_auto && https && total == 1 && from_https == 1) {
        int r = fill(bw, F.svc[0], F.user[0], F.host);
        if (r < 0) zweb_log("login form at %s: not filled: %s", host, zkr_why(r));
        memset(&F, 0, sizeof F);
        return;
    }
    char site[96];                      /* (said without the scheme's own port) */
    snprintf(site, sizeof site, "%s", host);
    char *colon = strrchr(site, ':');
    if (colon && !strcmp(colon, https ? ":443" : ":80")) *colon = 0;
    static const char *b[3];
    b[0] = F.user[0][0] ? F.user[0] : "Fill in";
    b[1] = F.n > 1 ? (F.user[1][0] ? F.user[1] : "Fill in") : "Not now";
    b[2] = "Not now";
    if (total > 2)
        zweb_info(ZTI_INFO, b, 3, fill_answer, "Fill in a saved login for %s? (%d saved: Options, Logins lists them)", site, total);
    else
        zweb_info(ZTI_INFO, b, F.n > 1 ? 3 : 2, fill_answer, "Fill in the saved login for %s?", site);
    zweb_log("login form at %s: %d saved, offered", host, total);
}

void zlogin_drop(struct browser_window *bw)    /* a tab closed */
{
    if (Q.bw == bw) forget();
    if (F.bw == bw) {
        memset(&F, 0, sizeof F);
        zweb_info_off(fill_answer);
    }
}
