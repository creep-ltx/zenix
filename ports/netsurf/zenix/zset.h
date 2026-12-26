/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's settings (DESIGN D110, docs/d110-web-options.md 3; docs/man/zenith-web.txt FILES): the file
 * ~/.config/zenith-web/settings, `setting value` lines with # comments, read by both browsers and changed one line at
 * a time by them (the JavaScript tick) and by zenith-web-options. One table of the settings, their ranges and their
 * defaults (zset.c); no NetSurf in here, so the options program and the PC's test (tools/host/zset-test.c) build it. */
#ifndef ZSET_H
#define ZSET_H

#define ZSET_STRMAX 200                 /* a text setting's bytes at most (an address, a folder) */
#define ZSET_FILEMAX 8192               /* the file read at most */

struct zset {
    int javascript;                     /* yes: zenith-web hands its start to zenith-web-js */
    int script_time, script_memory;     /* seconds 1-600; KB 64-65536, 0 auto (D109: a quarter of the fast RAM free) */
    char home[ZSET_STRMAX];             /* the home page */
    char search[ZSET_STRMAX];           /* the search address, %s the words */
    int https_first;                    /* a typed address without its scheme tried with https:// */
    char downloads[ZSET_STRMAX];        /* the downloads folder ("~/..." is the home's) */
    int download_ask;                   /* each download asks where to save it */
    char language[64];                  /* Accept-Language */
    int popups;                         /* window.open may open a tab */
    int referer;                        /* the page before is sent */
    int cookies_session;                /* cookies kept only until the browser closes */
    int font_size, font_min;            /* points: 8-24; 0 (none) or 7-12 */
    char font_sans[24], font_serif[24], font_mono[24];      /* TrueType names (/usr/share/fonts/truetype/NAME.ttf) */
    int zoom;                           /* per cent: 100, 150, 200 */
    int pictures, animations, adverts_block;
    int cache_kb;                       /* NetSurf's memory cache, KB 256-4096 */
    int page_max;                       /* (audit desktop2-05) one page, picture or script at most, KB 256-1048576;
                                         * 0 auto (a quarter of the fast RAM free at the start, 2-32 MB) */
    int logins_save, logins_fill_auto;  /* saved logins (section 6): asked; filled by themselves on https */
    int script_source;                  /* (D116) every function's source kept for toString() (else at most 256 bytes) */
    /* (D119, docs/d119-remote-render.md section 7) external rendering */
    int render;                         /* ZR_NATIVE, ZR_SITES (the sites in render-sites), ZR_EVERY */
    int render_pick;                    /* 0 the quickest server, 1 the first that answers in the list's order */
    int render_colours;                 /* a rectangle's colours at most, 2-256; 0 auto */
    int render_dither, render_zoom;     /* photos dithered; the page's zoom on the server, per cent 30-300 */
    int render_rate;                    /* pictures a second at most while a page moves, 0-25 (0: only after input) */
    int render_typing;                  /* 0 fields typed on the Amiga and sent whole, 1 every key sent to the page */
    /* (D124, docs/d124-remote-full.md section 11) */
    int render_sound;                   /* 0 off, 1 8-bit, 2 IMA ADPCM */
    int render_volume;                  /* sndd's volume for it, 0-64 */
    int render_scale;                   /* the picture at 1/scale of the view, 1-4 */
    int render_encrypt;                 /* 0 auto (by this Amiga's speed), 1 off, 2 private, 3 all */
};
enum { ZR_NATIVE, ZR_SITES, ZR_EVERY };

void zset_defaults(struct zset *s);
/* the file's text parsed into s (over what it holds) -> the lines refused (a value out of range: the setting keeps
 * what it had), 0 none */
int zset_parse(struct zset *s, const char *text);
/* ~/.config/zenith-web/settings read into s (the defaults first) -> 0, 1 no file (the defaults), or -errno; *bad the
 * lines refused when bad is given */
int zset_read(struct zset *s, int *bad);
/* one setting written: its line replaced (or added at the end), every other line kept; the value checked first
 * -> 0, -EINVAL (no such setting or a bad value), -errno */
int zset_set(const char *key, const char *value);
/* the same on a text: old (0: none) with key's line replaced into out (room) -> its length, -EINVAL, -E2BIG */
int zset_edit(const char *old, const char *key, const char *value, char *out, int room);
/* s's value of key as the file writes it -> 0, -EINVAL */
int zset_value(const struct zset *s, const char *key, char *out, int room);
/* a path in ~/.config/zenith-web/ (the folders made when mk) -> 0, -errno */
int zset_path(const char *leaf, char *out, int room, int mk);
/* the downloads folder with ~ made the home -> 0, -errno */
int zset_downloads(const struct zset *s, char *out, int room);
/* the address for the words typed (search's %s replaced, the words encoded) -> 0, -E2BIG */
int zset_search_url(const struct zset *s, const char *words, char *out, int room);
/* (D119, docs/d119-remote-render.md section 7) the render servers: ~/.config/zenith-web/render-servers, `NAME
 * HOST[:PORT] TOKEN` a line (# comments; mode 600: the tokens) */
#define ZSRV_MAX 16
#define ZSRV_PORT 8119
struct zsrv { char name[32], host[96], token[96]; int port; };
/* the list read into s (at most ZSRV_MAX) -> how many, -errno; *open 1 when others may read the file */
int zset_servers(struct zsrv *s, int max, int *open);
/* the list written (mode 600, through a new file) -> 0, -errno */
int zset_servers_write(const struct zsrv *s, int n);
/* the host of an address (http://www.example.com:8080/x -> www.example.com) into out -> its length, 0 none */
int zset_host(const char *url, char *out, int room);
/* the address's host is in ~/.config/zenith-web/render-sites (a line `example.com` covers every name under it) */
int zset_site_listed(const char *url);
/* the address's host added to (on) or removed from (off: also the lines that cover it) the list -> 0, -errno */
int zset_site_set(const char *url, int on);
/* (D120, docs/d120-js-module.md 4) scripts per site, ~/.config/zenith-web/script-sites (`HOST yes|no` lines, a line
 * covering every name under it, the longest wins): the rule for an address -> 1 yes, 0 no, -1 no line; */
int zset_script_site(const char *url);
/* the address's host's own line written (v 1 yes, 0 no) or removed (v -1; lines of the names above it stay) -> 0,
 * -errno; and the list read (at most max lines) -> how many, -errno */
int zset_script_site_set(const char *url, int v);
int zset_script_sites(char (*hosts)[100], int *vals, int max);

/* the number of settings and the name of the i-th (for -v and the tests) */
int zset_count(void);
const char *zset_name(int i);

#endif
