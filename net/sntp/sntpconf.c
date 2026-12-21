/* SPDX-License-Identifier: GPL-2.0-only */
/* /etc/sntp's parser (DESIGN D21 8.3, D121: docs/d121-time.md 3.3), apart from the packets so init links it alone
 * (the periodic sync): see sntp.h. No system calls, no allocation. */
#include <string.h>
#include "sntp.h"

enum { W_SYNC, W_EVERY, W_WRTC };
static const char *const words[3] = { "sync", "every", "write-battery-clock" };
static int word(const char *s, size_t n)       /* the word's W_*, -1 not one */
{
    for (int i = 0; i < 3; i++)
        if (strlen(words[i]) == n && !memcmp(s, words[i], n))
            return i;
    return -1;
}
static int val_is(const char *s, size_t n, const char *v)
{
    return strlen(v) == n && !memcmp(s, v, n);
}

static int sp(int c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

static int host_ok(const char *s, size_t n)
{
    size_t i;

    if (n == 0 || n > SNTP_HOSTMAX)
        return 0;
    for (i = 0; i < n; i++)
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') ||
              s[i] == '.' || s[i] == '-'))
            return 0;
    return 1;
}

int sntp_conf_parse(struct sntp_conf *c, const char *t, size_t n, sntp_warn warn, void *u)
{
    size_t i = 0;
    int line = 0;

    memset(c, 0, sizeof *c);
    c->sync = 1;
    c->every = SNTP_EVERY;
    while (i < n) {
        size_t s = i, e, w, we, h, he;

        while (i < n && t[i] != '\n')
            i++;
        e = i++;
        line++;
        for (w = s; w < e && t[w] && t[w] != '#'; w++)  /* a comment or a NUL ends the line's meaning */
            ;
        e = w;
        for (w = s; w < e && sp(t[w]); w++)
            ;
        if (w == e)
            continue;
        for (we = w; we < e && !sp(t[we]); we++)
            ;
        for (h = we; h < e && sp(t[h]); h++)
            ;
        for (he = h; he < e && !sp(t[he]); he++)
            ;
        if (we - w != 6 || memcmp(t + w, "server", 6)) {
            int k = word(t + w, we - w), v = -1;
            if (k == W_SYNC)
                v = val_is(t + h, he - h, "on") ? 1 : val_is(t + h, he - h, "off") ? 0 : -1;
            else if (k == W_WRTC)
                v = val_is(t + h, he - h, "yes") ? 1 : val_is(t + h, he - h, "no") ? 0 : -1;
            else if (k == W_EVERY && he > h && he - h <= 3) {
                size_t x;
                for (v = 0, x = h; x < he && v >= 0; x++)
                    v = t[x] >= '0' && t[x] <= '9' ? v * 10 + (t[x] - '0') : -1;
                if (v > SNTP_EVERYMAX)
                    v = -1;
            }
            if (k < 0) {
                if (warn)
                    warn(u, line, "unknown word, line ignored");
            } else if (v < 0) {
                if (warn)
                    warn(u, line, k == W_EVERY ? "not a number of hours (0-168), line ignored" :
                                  "not a value it takes, line ignored");
            } else if (k == W_SYNC)
                c->sync = v;
            else if (k == W_WRTC)
                c->wrtc = v;
            else
                c->every = v;
            continue;
        }
        if (!host_ok(t + h, he - h)) {
            if (warn)
                warn(u, line, "no host name, or a bad one, line ignored");
            continue;
        }
        {
            size_t x;

            for (x = he; x < e && sp(t[x]); x++)
                ;
            if (x < e && warn)
                warn(u, line, "words after the host name ignored");
        }
        if (c->n == SNTP_SERVERS) {
            if (warn)
                warn(u, line, "more than four servers, line ignored");
            continue;
        }
        memcpy(c->host[c->n], t + h, he - h);
        c->host[c->n][he - h] = 0;
        c->n++;
    }
    return c->n;
}

