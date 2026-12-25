// SPDX-License-Identifier: GPL-2.0-only
/* zenith-web's settings file on the PC (DESIGN D110, docs/d110-web-options.md 10; ports/netsurf/zenix/zset.c built
 * natively): every default inside its own range, every setting's edges, a bad value keeping what was there, unknown
 * lines and comments kept through a change, one line changed at a time, the search address encoded, the downloads
 * folder's ~. usage: zset-test DIR (an empty scratch folder, used as HOME) */
#include "zkr-host.h"
#include <stdio.h>
#include "../../ports/netsurf/zenix/zset.h"

static int fails, passes;
static void check(int ok, const char *what)
{
    if (ok) passes++;
    else { fails++; printf("FAIL %s\n", what); }
}
static char *readf(const char *p)
{
    static char b[16384];
    FILE *f = fopen(p, "r");
    size_t n = f ? fread(b, 1, sizeof b - 1, f) : 0;
    if (f) fclose(f);
    b[n] = 0;
    return b;
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    setenv("HOME", argv[1], 1);
    struct zset s, d;
    char out[16384], v[256], p[512];
    zset_defaults(&d);
    /* every default goes through the parser: a default out of its range would leave the field 0 */
    check(d.script_time == 10 && d.script_memory == 0 && d.font_size == 12 && d.font_min == 0 && d.zoom == 100 &&
          d.cache_kb == 1024, "the numbers' defaults");
    check(!d.javascript && d.https_first && !d.download_ask && d.popups && d.referer && !d.cookies_session &&
          d.pictures && d.animations && !d.adverts_block && d.logins_save && d.logins_fill_auto, "the yes/no defaults");
    check(d.render == ZR_NATIVE && d.render_pick == 0 && d.render_colours == 0 && d.render_dither && d.render_zoom == 100 &&
          d.render_rate == 25 && d.render_typing == 0 && d.render_sound == 1 && d.render_volume == 64 &&
          d.render_scale == 1 && d.render_encrypt == 0, "(D119, D124) the rendering defaults");
    {
        struct zset t = d;
        char v[16];
        check(zset_parse(&t, "render every\nrender-typing page") == 0 && t.render == ZR_EVERY && t.render_typing == 1 &&
              zset_value(&t, "render", v, sizeof v) == 0 && !strcmp(v, "every"), "(D119) a three-word setting read and written");
    }
    check(!strcmp(d.home, "about:welcome") && !strcmp(d.font_mono, "go-mono") && !strcmp(d.downloads, "~/Downloads") &&
          !strcmp(d.language, "en") && strstr(d.search, "%s"), "the texts' defaults");
    for (int i = 0; i < zset_count(); i++) {
        check(zset_value(&d, zset_name(i), v, sizeof v) == 0 && v[0], "every setting has a value");
        struct zset t = d;
        check(zset_parse(&t, "") == 0 && !memcmp(&t, &d, sizeof t), "an empty file changes nothing");
    }
    /* no file: the defaults, 1 */
    int bad = -1;
    check(zset_read(&s, &bad) == 1 && !memcmp(&s, &d, sizeof s) && bad == 0, "no file: the defaults");
    /* edges */
    struct { const char *line; int good; } L[] = {
        { "script-time 1", 1 }, { "script-time 600", 1 }, { "script-time 0", 0 }, { "script-time 601", 0 },
        { "script-memory 64", 1 }, { "script-memory 65536", 1 }, { "script-memory 65537", 0 },
        { "script-memory auto", 1 }, { "script-memory 63", 0 }, { "font-size 8", 1 }, { "font-size 24", 1 },
        { "font-size 7", 0 }, { "font-size 25", 0 }, { "font-min-size 0", 1 }, { "font-min-size 6", 0 },
        { "font-min-size 7", 1 }, { "font-min-size 12", 1 }, { "font-min-size 13", 0 }, { "zoom 150", 1 },
        { "zoom 125", 0 }, { "zoom 50", 0 }, { "zoom 250", 0 }, { "page-max auto", 1 }, { "page-max 256", 1 }, { "page-max 1048576", 1 },
        { "page-max 255", 0 }, { "page-max 1048577", 0 }, { "cache 256", 1 }, { "cache 4097", 0 },
        { "cache -5", 0 }, { "cache 12x", 0 }, { "javascript yes", 1 }, { "javascript maybe", 0 },
        { "cookies session", 1 }, { "cookies none", 0 }, { "adverts block", 1 }, { "logins-fill ask", 1 }, { "script-source yes", 1 }, { "script-source all", 0 },
        { "home https://example.org/", 1 }, { "home ", 0 }, { "home two words", 0 },
        { "search https://e.example/?q=%s", 1 }, { "search https://e.example/?q=", 0 },
        { "search https://e.example/?q=%s&x=%s", 0 }, { "search ftp://e.example/%s", 0 },
        { "downloads /tmp/dl", 1 }, { "downloads ~/Down loads", 1 }, { "downloads relative", 0 },
        { "font-sans dejavu-sans", 1 }, { "font-sans ../../etc/passwd", 0 }, { "font-sans DejaVuSans", 1 }, { "font-sans a.b", 0 },
        { "language sv, en;q=0.5", 1 }, { "language sv\x01", 0 },
        /* (D119) */
        { "render every", 1 }, { "render sites", 1 }, { "render remote", 0 }, { "render-pick order", 1 },
        { "render-pick slowest", 0 }, { "render-colours 16", 1 }, { "render-colours 1", 0 }, { "render-colours 257", 0 },
        { "render-dither no", 1 }, { "render-zoom 50", 1 }, { "render-zoom 29", 0 }, { "render-zoom 301", 0 },
        { "render-rate 0", 1 }, { "render-rate 26", 0 }, { "render-typing page", 1 }, { "render-typing both", 0 },
    };
    for (unsigned i = 0; i < sizeof L / sizeof L[0]; i++) {
        struct zset t = d;
        int b = zset_parse(&t, L[i].line);
        snprintf(p, sizeof p, "\"%s\" %s", L[i].line, L[i].good ? "taken" : "refused");
        check(L[i].good ? b == 0 && (memcmp(&t, &d, sizeof t) || strstr(L[i].line, " 0") || strstr(L[i].line, " auto")) : b == 1 && !memcmp(&t, &d, sizeof t), p);
    }
    /* a whole file: comments, blank lines, spaces, CR, an unknown setting, a repeated one (the last wins) */
    s = d;
    check(zset_parse(&s, "# a comment\n\n  font-size   14  \r\nnew-setting 3\nzoom 200\nzoom 150\njavascript yes") == 0 &&
          s.font_size == 14 && s.zoom == 150 && s.javascript, "a file parsed (spaces, CR, an unknown line skipped)");
    /* zset_edit: one line replaced, every other kept; added when missing; a duplicate dropped */
    const char *old = "# mine\njavascript no\nnew-setting 3\nscript-time 20\njavascript no\n";
    int n = zset_edit(old, "javascript", "yes", out, sizeof out);
    check(n > 0 && !strcmp(out, "# mine\njavascript yes\nnew-setting 3\nscript-time 20\n"),
          "edit: the line replaced in place, the comment and the unknown line kept, its duplicate dropped");
    n = zset_edit(old, "font-size", "16", out, sizeof out);
    check(n > 0 && strstr(out, "script-time 20\njavascript no\nfont-size 16\n"), "edit: a missing line added at the end");
    check(zset_edit(old, "font-size", "99", out, sizeof out) == -EINVAL && zset_edit(old, "nothing", "1", out, sizeof out) == -EINVAL,
          "edit: a bad value or setting refused");
    check(zset_edit(old, "font-size", "16", out, 20) == -E2BIG, "edit: too little room said");
    n = zset_edit("javascript no", "javascript", "yes", out, sizeof out);
    check(n > 0 && !strcmp(out, "javascript yes\n"), "edit: a last line without its newline");
    /* zset_set on the disk, then read back */
    check(zset_set("font-size", "16") == 0 && zset_set("javascript", "yes") == 0 && zset_set("font-size", "18") == 0,
          "three settings written");
    zset_path("settings", p, sizeof p, 0);
    char *t = readf(p);
    check(strstr(t, "font-size 18\n") && strstr(t, "javascript yes\n") && !strstr(t, "font-size 16"),
          "the file holds each once, the newest value");
    check(zset_read(&s, &bad) == 0 && s.font_size == 18 && s.javascript && bad == 0, "read back");
    FILE *f = fopen(p, "a");
    fputs("zoom 125\nmy-own thing\n", f);
    fclose(f);
    check(zset_read(&s, &bad) == 0 && bad == 1 && s.zoom == 100, "a bad line counted, its default kept");
    check(zset_set("zoom", "200") == 0 && strstr(readf(p), "my-own thing\n") && strstr(readf(p), "zoom 200\n"),
          "a change keeps a line it does not know");
    check(zset_set("zoom", "33") == -EINVAL, "zset_set refuses a bad value");
    check(zset_set("script-memory", "8192") == 0 && strstr(readf(p), "script-memory 8192\n") &&
          zset_read(&s, &bad) == 0 && s.script_memory == 0 && zset_value(&s, "script-memory", v, sizeof v) == 0 &&
          !strcmp(v, "auto"), "script-memory 8192 (older builds' default) is auto (D109)");
    snprintf(v, sizeof v, "%s.new~", p);
    check(access(v, F_OK) != 0, "nothing left beside the file");
    /* too big a file: refused, never cut */
    f = fopen(p, "w");
    for (int i = 0; i < 900; i++) fputs("# padding\n", f);
    fclose(f);
    check(zset_set("zoom", "150") == -EFBIG && zset_read(&s, 0) == -EFBIG, "a file past 8 KB refused, not cut");
    /* the search address and the downloads folder */
    s = d;
    check(zset_search_url(&s, "amiga 1200 & co/ö", out, sizeof out) == 0 &&
          !strcmp(out, "https://html.duckduckgo.com/html/?q=amiga+1200+%26+co%2F%C3%B6"), "the words encoded");
    check(zset_search_url(&s, "abc", out, 40) == -E2BIG, "a search address too long said");
    check(zset_downloads(&s, out, sizeof out) == 0 && !strcmp(out + strlen(argv[1]), "/Downloads") &&
          !strncmp(out, argv[1], strlen(argv[1])), "~/Downloads in the home");
    /* (D119) the render servers and the sites */
    {
        struct zsrv v[ZSRV_MAX], w[3];
        int open = 0;
        check(zset_servers(v, ZSRV_MAX, &open) == 0, "(D119) no server list: none");
        memset(w, 0, sizeof w);
        strcpy(w[0].name, "pc"); strcpy(w[0].host, "192.0.2.5"); strcpy(w[0].token, "abc"); w[0].port = ZSRV_PORT;
        strcpy(w[1].name, "nas"); strcpy(w[1].host, "nas.example"); strcpy(w[1].token, "x-y"); w[1].port = 9000;
        check(zset_servers_write(w, 2) == 0 && zset_servers(v, ZSRV_MAX, &open) == 2 && !open &&
              !strcmp(v[0].host, "192.0.2.5") && v[0].port == ZSRV_PORT && v[1].port == 9000 &&
              !strcmp(v[1].token, "x-y") && !strcmp(v[1].name, "nas"), "(D119) the server list written and read (mode 600)");
        snprintf(p, sizeof p, "%s/.config/zenith-web/render-servers", argv[1]);
        f = fopen(p, "w");
        fputs("# mine\nlone\nbad host-only\nok [::1]:8200 t # a comment\n", f);
        fclose(f);
        chmod(p, 0644);
        check(zset_servers(v, ZSRV_MAX, &open) == 1 && open && !strcmp(v[0].host, "[::1]") && v[0].port == 8200 &&
              !strcmp(v[0].token, "t"), "(D119) short lines skipped, a comment after, a readable file said");
        check(zset_host("https://user@WWW.Example.com:8080/a?b", out, sizeof out) == 15 && !strcmp(out, "www.example.com"),
              "(D119) a host from an address");
        check(!zset_site_listed("https://www.example.com/"), "(D119) no site list: not listed");
        check(zset_site_set("https://example.com/x", 1) == 0 && zset_site_listed("https://www.example.com/") &&
              zset_site_listed("http://example.com") && !zset_site_listed("https://badexample.com/"),
              "(D119) a site listed covers the names under it, not others");
        check(zset_site_set("https://news.example.com/", 1) == 0 && zset_site_set("https://other.org/", 1) == 0 &&
              zset_site_set("https://other.org/", 1) == 0, "(D119) more sites, one twice");
        snprintf(p, sizeof p, "%s/.config/zenith-web/render-sites", argv[1]);
        const char *t = readf(p);
        check(t && strstr(t, "example.com\n") && strstr(t, "other.org\n") && !strstr(strstr(t, "other.org\n") + 1, "other.org"),
              "(D119) the list's file");
        check(zset_site_set("https://a.news.example.com/", 0) == 0 && !zset_site_listed("https://www.example.com/") &&
              zset_site_listed("https://other.org/"), "(D119) removing a site removes the lines that cover it");
        /* (D120) scripts per site: script-sites, HOST yes|no, the longest covering host wins */
        check(zset_script_site("https://www.example.com/") == -1, "(D120) no script-sites: no rule");
        check(zset_script_site_set("https://example.com/", 1) == 0 && zset_script_site("https://www.example.com/a") == 1 &&
              zset_script_site("http://example.com") == 1 && zset_script_site("https://badexample.com/") == -1,
              "(D120) a site's yes covers the names under it, not others");
        check(zset_script_site_set("https://ads.example.com/", 0) == 0 && zset_script_site("https://x.ads.example.com/") == 0 &&
              zset_script_site("https://www.example.com/") == 1, "(D120) a longer name's no wins under it");
        check(zset_script_site_set("https://ADS.example.com:8080/", 1) == 0 && zset_script_site("https://ads.example.com/") == 1,
              "(D120) the host's own line replaced (case and port aside)");
        snprintf(p, sizeof p, "%s/.config/zenith-web/script-sites", argv[1]);
        t = readf(p);
        check(t && strstr(t, "example.com yes\n") && strstr(t, "ads.example.com yes\n") && !strstr(t, " no\n") &&
              t[0] == '#', "(D120) the file: a comment, one line a host");
        char hs[8][100];
        int vs[8];
        check(zset_script_sites(hs, vs, 8) == 2 && !strcmp(hs[0], "example.com") && vs[0] == 1, "(D120) the list read");
        check(zset_script_site_set("https://ads.example.com/", -1) == 0 && zset_script_site("https://ads.example.com/") == 1 &&
              zset_script_sites(hs, vs, 8) == 1, "(D120) a line removed: the name above it rules again");
        check(zset_script_site_set("https://", 1) == -EINVAL && zset_script_site_set("https://a.b/", 2) == -EINVAL,
              "(D120) no host, a wrong value refused");
    }
    printf("zset-test: %d checks passed, %d failed\n", passes, fails);
    return fails != 0;
}
