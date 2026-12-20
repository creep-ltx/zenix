/* SPDX-License-Identifier: GPL-2.0-only */
/* The browsers' inline SVG (docs/d82-browser.md section 16; zenith-web-js's first, both since D111): an <svg> element in a page (droppoint.se's Lucide icons,
 * which its script makes) is drawn as an image. NetSurf 3.11 makes no boxes for SVG's elements; Zenix patch 0006 gives
 * the front end a hook for elements its table does not know, and this file takes <svg> there: the element and its
 * children written out as text (an attribute "currentColor" as the element's CSS colour, which libsvgtiny does not
 * know), as a data:image/svg+xml address, fetched as the element's object like an <img>. NetSurf's SVG handler
 * (content/handlers/image/svg.c, libsvgtiny read with libdom's HTML parser: patch 0006) draws it through the plotter's
 * path (zplot.c). The same handler draws SVG pictures (<img src="logo.svg">). */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dom/dom.h>
#include <libcss/libcss.h>
#include "utils/errors.h"
#include "utils/nsurl.h"
#include "netsurf/content_type.h"
#include "html/box.h"
#include "html/private.h"
#include "html/object.h"
#include "html/box_special.h"
#include "css/utils.h"
#include "image/svg.h"
#include "zweb.h"

#define SVGMAX (256u << 10)             /* an inline SVG's text at most (a bigger one is left empty) */

struct out {
    char *b;
    size_t n, cap;
    bool bad;
};

static void put(struct out *o, const char *s, size_t n)
{
    if (o->bad)
        return;
    if (o->n + n + 1 > o->cap) {
        size_t c = o->cap ? o->cap * 2 : 1024;
        while (c < o->n + n + 1)
            c *= 2;
        char *b = c > SVGMAX ? 0 : realloc(o->b, c);
        if (!b) {
            o->bad = true;
            return;
        }
        o->b = b;
        o->cap = c;
    }
    memcpy(o->b + o->n, s, n);
    o->n += n;
    o->b[o->n] = 0;
}

static void puts_(struct out *o, const char *s) { put(o, s, strlen(s)); }

static void put_esc(struct out *o, const char *s, size_t n, bool attr)
{
    size_t from = 0;
    for (size_t i = 0; i < n; i++) {
        const char *e = s[i] == '&' ? "&amp;" : s[i] == '<' ? "&lt;" : s[i] == '>' ? "&gt;" :
                        attr && s[i] == '"' ? "&quot;" : 0;
        if (e) {
            put(o, s + from, i - from);
            puts_(o, e);
            from = i + 1;
        }
    }
    put(o, s + from, n - from);
}

/* the element n and everything in it, as text */
/* (D114) an attribute's value var(--name[, fallback]): the page's root value of --name (zcssvar.c), else the fallback;
 * NULL when it is no var() or neither is there */
static const char *svg_var(const char *v, size_t n)
{
    static char nm[64], fb[64];
    if (n < 8 || strncasecmp(v, "var(--", 6) || v[n - 1] != ')')
        return 0;
    size_t i = 4, k = 0;
    while (i < n - 1 && v[i] != ',' && v[i] != ')' && v[i] != ' ' && k < sizeof nm - 1)
        nm[k++] = v[i++];
    nm[k] = 0;
    const char *r = zcssvar_get(nm);
    for (int k = 0; r && k < 8 && !strncasecmp(r, "var(--", 6); k++) {     /* (a variable naming another) */
        static char in[64];
        size_t j = 4, m = 0;
        while (r[j] && r[j] != ',' && r[j] != ')' && r[j] != ' ' && m < sizeof in - 1)
            in[m++] = r[j++];
        in[m] = 0;
        r = zcssvar_get(in);
    }
    if (r)
        return r;
    while (i < n - 1 && (v[i] == ' ' || v[i] == ','))
        i++;
    if (i >= n - 1 || n - 1 - i >= sizeof fb)
        return 0;
    memcpy(fb, v + i, n - 1 - i);
    fb[n - 1 - i] = 0;
    return fb;
}
static const char *svg_fill;            /* (D114) the <svg>'s CSS fill, written on it first (NULL: none) */
static void write_node(struct out *o, dom_node *n, const char *colour, int depth)
{
    dom_node_type t;
    if (o->bad || depth > 64 || dom_node_get_node_type(n, &t) != DOM_NO_ERR)
        return;
    if (t == DOM_TEXT_NODE || t == DOM_CDATA_SECTION_NODE) {
        dom_string *v = NULL;
        if (dom_node_get_node_value(n, &v) == DOM_NO_ERR && v) {
            put_esc(o, dom_string_data(v), dom_string_byte_length(v), false);
            dom_string_unref(v);
        }
        return;
    }
    if (t != DOM_ELEMENT_NODE)
        return;
    dom_string *name = NULL;
    if (dom_node_get_node_name(n, &name) != DOM_NO_ERR || !name)
        return;
    puts_(o, "<");
    put(o, dom_string_data(name), dom_string_byte_length(name));
    if (!depth && svg_fill) {           /* (D114: a class's fill, Tailwind's fill-*, on an <svg> without a fill
                                         * attribute: its paths inherit it) */
        puts_(o, " fill=\"");
        if (!strcasecmp(svg_fill, "currentColor"))
            puts_(o, colour);
        else
            put_esc(o, svg_fill, strlen(svg_fill), true);
        puts_(o, "\"");
    }
    dom_namednodemap *attrs = NULL;
    uint32_t na = 0;
    if (dom_node_get_attributes(n, &attrs) == DOM_NO_ERR && attrs && dom_namednodemap_get_length(attrs, &na) == DOM_NO_ERR)
        for (uint32_t i = 0; i < na; i++) {
            dom_attr *a = NULL;
            dom_string *an = NULL, *av = NULL;
            if (dom_namednodemap_item(attrs, i, (dom_node **)(void *)&a) != DOM_NO_ERR || !a)
                continue;
            if (dom_attr_get_name(a, &an) == DOM_NO_ERR && an && dom_attr_get_value(a, &av) == DOM_NO_ERR && av) {
                puts_(o, " ");
                put(o, dom_string_data(an), dom_string_byte_length(an));
                puts_(o, "=\"");
                const char *vs = dom_string_data(av), *vr;
                size_t vl = dom_string_byte_length(av);
                if (vl == 12 && !strncasecmp(vs, "currentColor", 12))
                    puts_(o, colour);
                else if ((vr = svg_var(vs, vl)) != NULL)  /* (D114) fill="var(--x)": the page's variable */
                    put_esc(o, vr, strlen(vr), true);
                else
                    put_esc(o, dom_string_data(av), dom_string_byte_length(av), true);
                puts_(o, "\"");
            }
            if (an) dom_string_unref(an);
            if (av) dom_string_unref(av);
            dom_node_unref(a);
        }
    if (attrs)
        dom_namednodemap_unref(attrs);
    puts_(o, ">");
    dom_node *c = NULL, *next;
    if (dom_node_get_first_child(n, &c) == DOM_NO_ERR)
        while (c && !o->bad) {
            write_node(o, c, colour, depth + 1);
            next = NULL;
            dom_node_get_next_sibling(c, &next);
            dom_node_unref(c);
            c = next;
        }
    if (c)
        dom_node_unref(c);
    puts_(o, "</");
    put(o, dom_string_data(name), dom_string_byte_length(name));
    puts_(o, ">");
    dom_string_unref(name);
}

static char *base64(const char *s, size_t n, size_t pre, const char *prefix)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char *b = malloc(pre + (n + 2) / 3 * 4 + 1), *p;
    if (!b)
        return 0;
    memcpy(b, prefix, pre);
    p = b + pre;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned char)s[i] << 16 | (i + 1 < n ? (unsigned char)s[i + 1] << 8 : 0) |
                     (i + 2 < n ? (unsigned char)s[i + 2] : 0);
        *p++ = t[v >> 18 & 63];
        *p++ = t[v >> 12 & 63];
        *p++ = i + 1 < n ? t[v >> 6 & 63] : '=';
        *p++ = i + 2 < n ? t[v & 63] : '=';
    }
    *p = 0;
    return b;
}

static bool svg_box(dom_node *n, html_content *content, struct box *box, bool *convert_children)
{
    dom_string *name = NULL;
    bool svg = dom_node_get_node_name(n, &name) == DOM_NO_ERR && name && dom_string_byte_length(name) == 3 &&
               !strncasecmp(dom_string_data(name), "svg", 3);
    if (name)
        dom_string_unref(name);
    if (!svg)
        return true;
    *convert_children = false;          /* (its children are the picture's, not the page's) */
    if (box->style && ns_computed_display(box->style, false) == CSS_DISPLAY_NONE)
        return true;
    css_color cc = 0;
    if (box->style)
        css_computed_color(box->style, &cc);
    char colour[8];
    snprintf(colour, sizeof colour, "#%06x", (unsigned)(cc & 0xffffff));
    struct out o = { 0 };
    lwc_string *fl = box->style ? css_computed_zx(box->style, CSS_ZX_FILL) : NULL;
    svg_fill = fl ? lwc_string_data(fl) : NULL;
    if (svg_fill) {                     /* (its own fill attribute kept: an inherited fill must not beat it) */
        dom_string *fa = NULL, *fv = NULL;
        if (dom_string_create((const uint8_t *)"fill", 4, &fa) == DOM_NO_ERR &&
            dom_element_get_attribute(n, fa, &fv) == DOM_NO_ERR && fv)
            svg_fill = NULL;
        if (fv) dom_string_unref(fv);
        if (fa) dom_string_unref(fa);
    }
    write_node(&o, n, colour, 0);
    svg_fill = NULL;
    if (o.bad || !o.b) {
        free(o.b);
        zweb_log("svg: an inline <svg> too big (over %u KB) or out of memory: left empty", SVGMAX >> 10);
        return true;
    }
    static const char pre[] = "data:image/svg+xml;base64,";
    char *u = base64(o.b, o.n, sizeof pre - 1, pre);
    free(o.b);
    nsurl *url = NULL;
    bool ok = true;
    if (u && nsurl_create(u, &url) == NSERROR_OK) {
        box->flags |= IS_REPLACED;
        ok = html_fetch_object(content, url, box, CONTENT_IMAGE, false);
        nsurl_unref(url);
    }
    free(u);
    return ok;
}

#ifdef ZWEB_SVGPART
/* zenith-web's SVG pictures load on demand (docs/d94-render.md section 21): NetSurf's SVG handler and libsvgtiny are a
 * part of their own, /lib/zenith-web/svg (tools/mkpart.py's ZPT1), read the first time a page has an SVG picture or an
 * inline <svg>. Until then a stand-in handler is registered for the SVG types; its create loads the part, which gives
 * the real handler (zsvgpart.c), registers it in the stand-in's place and creates the content through it, so every
 * later call of that content goes to the part directly. The part names the program's functions and data by their
 * place in a table the program holds (zsvgimp.c, generated from the part's list of names); a part made for another
 * list is refused. A part that is missing or damaged is said once (-v and the bar), and SVG pictures stay empty. */
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#define ZENIX_LIBC 1
#include "usys.h"
#include "content/content_protected.h"
#include "content/content_factory.h"
#include "zt.h"

#define SVGPART "/lib/zenith-web/svg"
#define PARTMAX (512u << 10)            /* a part file at most (today's is about 40 KB) */
extern const unsigned long zsvgimp_n, zsvgimp_hash;
extern char *const zsvgimp_tab[];
static const content_handler *svg_real;
static int svg_failed;                  /* (said once) */
static const char *const svg_types[] = { "image/svg", "image/svg+xml" };

static unsigned long be32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3];
}

/* read, check and relocate the part; 0 or why not */
static const char *part_load(void)
{
    int fd = open(SVGPART, O_RDONLY);
    if (fd < 0)
        return "cannot be read";
    struct stat st;
    unsigned char *f = 0;
    const char *why = 0;
    if (fstat(fd, &st) < 0 || st.st_size < 32 || (unsigned long)st.st_size > PARTMAX)
        why = "is not a part (its size)";
    else if (!(f = malloc((size_t)st.st_size)))
        why = "does not fit in memory";
    else if (read(fd, f, (size_t)st.st_size) != st.st_size)
        why = "cannot be read";
    close(fd);
    unsigned long len = (unsigned long)st.st_size;
    unsigned long image = 0, mem = 0, entry = 0, nown = 0, nimp = 0;
    if (!why) {
        image = be32(f + 4), mem = be32(f + 8), entry = be32(f + 12), nown = be32(f + 16), nimp = be32(f + 20);
        if (memcmp(f, "ZPT1", 4))
            why = "is not a part";
        else if (be32(f + 24) != zsvgimp_n || be32(f + 28) != zsvgimp_hash)
            why = "was made for another build of zenith-web";
        else if (image < 4 || image > len - 32 || mem < image || mem > PARTMAX || entry >= image || (entry & 1) ||
                 nown > (len - 32 - image) / 4 || nimp > (len - 32 - image - 4 * nown) / 8)
            why = "is damaged (its header)";
    }
    unsigned char *b = why ? 0 : malloc(mem);
    if (!why && !b)
        why = "does not fit in memory";
    if (!why) {
        memcpy(b, f + 32, image);
        memset(b + image, 0, mem - image);
        const unsigned char *r = f + 32 + image;
        for (unsigned long i = 0; i < nown && !why; i++, r += 4) {
            unsigned long o = be32(r);
            if (o > image - 4 || (o & 1))
                why = "is damaged (a relocation)";
            else
                *(unsigned long *)(b + o) += (unsigned long)b;
        }
        for (unsigned long i = 0; i < nimp && !why; i++, r += 8) {
            unsigned long o = be32(r), k = be32(r + 4);
            if (o > image - 4 || (o & 1) || k >= zsvgimp_n)
                why = "is damaged (a relocation)";
            else
                *(unsigned long *)(b + o) += (unsigned long)zsvgimp_tab[k];
        }
    }
    free(f);
    if (why) {
        free(b);
        return why;
    }
    sys3(103, 2, 0, 0);                 /* guest(GUEST_CACHE): the code just written, no stale lines or translations */
    const content_handler *(*start)(void) = (const content_handler *(*)(void))(void *)(b + entry);
    svg_real = start();
    if (!svg_real || !svg_real->create)
        return "gave no handler";       /* (its memory stays: code that ran may have kept pointers into it) */
    zweb_log("svg: the SVG part %s loaded at %p (%lu bytes: code at +%lu)", SVGPART, (void *)b, mem, entry);
    for (unsigned i = 0; i < sizeof svg_types / sizeof *svg_types; i++)
        content_factory_register_handler(svg_types[i], svg_real);
    return 0;
}

static nserror svg_stand_in(const content_handler *h, lwc_string *imime_type, const struct http_parameter *params,
                            struct llcache_handle *llcache, const char *fallback_charset, bool quirks,
                            struct content **c)
{
    (void)h;
    if (!svg_real) {
        if (svg_failed)
            return NSERROR_NOT_IMPLEMENTED;
        const char *why = part_load();
        if (why) {
            svg_failed = 1;
            zweb_log("svg: %s %s: SVG pictures are not shown", SVGPART, why);
            zweb_info(ZTI_WARN, 0, 0, 0, "SVG pictures are not shown: %s %s", SVGPART, why);
            return NSERROR_NOT_IMPLEMENTED;
        }
    }
    return svg_real->create(svg_real, imime_type, params, llcache, fallback_charset, quirks, c);
}

static content_type svg_stand_in_type(void) { return CONTENT_IMAGE; }

static const content_handler svg_stand_in_handler = {
    .create = svg_stand_in,
    .type = svg_stand_in_type,
    .no_share = true,
};

static nserror svg_handler_init(void)
{
    nserror e = NSERROR_OK;
    for (unsigned i = 0; i < sizeof svg_types / sizeof *svg_types && e == NSERROR_OK; i++)
        e = content_factory_register_handler(svg_types[i], &svg_stand_in_handler);
    return e;
}
#else
#define svg_handler_init svg_init
#endif

/* at the start of either browser: NetSurf's SVG handler (zenith-web: its stand-in) and the hook */
nserror zsvg_init(void)
{
    zcssvar_init();                     /* (the CSS custom properties too: zcssvar.c, D90; zenith-web's since D111) */
    html_inline_svg_box = svg_box;
    return svg_handler_init();
}
