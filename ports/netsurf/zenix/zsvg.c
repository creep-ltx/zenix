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
static float vp_w = 100, vp_h = 100;    /* (D117) the outer <svg>'s user space (its viewBox's size, or width/height) */
static void write_node(struct out *o, dom_node *n, const char *colour, int depth);

/* (D117) an attribute's value as text (n's), or 0 (free it) */
static char *attr_text(dom_node *n, const char *name)
{
    dom_string *an = NULL, *av = NULL;
    char *r = 0;
    if (dom_string_create((const uint8_t *)name, strlen(name), &an) == DOM_NO_ERR &&
        dom_element_get_attribute((dom_element *)n, an, &av) == DOM_NO_ERR && av) {
        r = strndup(dom_string_data(av), dom_string_byte_length(av));
        dom_string_unref(av);
    }
    if (an) dom_string_unref(an);
    return r;
}
static bool four(const char *v, float f[4])
{
    return v && (sscanf(v, "%f %f %f %f", &f[0], &f[1], &f[2], &f[3]) == 4 ||
                 sscanf(v, "%f,%f,%f,%f", &f[0], &f[1], &f[2], &f[3]) == 4) && f[2] > 0 && f[3] > 0;
}
static float length(const char *v, float whole, float dflt)
{
    float x;
    if (!v || sscanf(v, "%f", &x) != 1) return dflt;
    return strchr(v, '%') ? whole * x / 100 : x;
}
/* (D117) <use href="#id">: libsvgtiny draws no <use> and no <symbol>, so a sprite's icons (a news site's logo and
 * every icon: <use href="#icon-search"/>) were empty. The element it names is written in its place: a <symbol>'s
 * children in a group that maps its viewBox onto the use's box (x, y, width and height, 100% by default; scaled
 * evenly and centred, as preserveAspectRatio's default), anything else moved by x, y; the use's own presentation
 * attributes (fill, stroke...) on the group, which its contents inherit */
static bool write_use(struct out *o, dom_node *n, const char *colour, int depth)
{
    char *href = attr_text(n, "href");
    if (!href) href = attr_text(n, "xlink:href");
    if (!href || href[0] != '#' || !href[1]) {
        free(href);
        return false;
    }
    dom_document *doc = NULL;
    dom_element *t = NULL;
    dom_string *id = NULL;
    bool done = false;
    if (dom_node_get_owner_document(n, &doc) == DOM_NO_ERR && doc &&
        dom_string_create((const uint8_t *)href + 1, strlen(href + 1), &id) == DOM_NO_ERR &&
        dom_document_get_element_by_id(doc, id, &t) == DOM_NO_ERR && t) {
        char *xs = attr_text(n, "x"), *ys = attr_text(n, "y"), *ws = attr_text(n, "width"), *hs = attr_text(n, "height");
        float x = length(xs, vp_w, 0), y = length(ys, vp_h, 0), w = length(ws, vp_w, vp_w), h = length(hs, vp_h, vp_h);
        free(xs); free(ys); free(ws); free(hs);
        dom_string *tn = NULL;
        bool symbol = dom_node_get_node_name(t, &tn) == DOM_NO_ERR && tn &&
                      dom_string_byte_length(tn) == 6 && !strncasecmp(dom_string_data(tn), "symbol", 6);
        if (tn) dom_string_unref(tn);
        char *vbs = symbol ? attr_text((dom_node *)t, "viewBox") : 0;
        float vb[4], a = 1, tx = x, ty = y;
        if (symbol && four(vbs, vb)) {
            a = w / vb[2] < h / vb[3] ? w / vb[2] : h / vb[3];
            tx = x + (w - vb[2] * a) / 2 - vb[0] * a;
            ty = y + (h - vb[3] * a) / 2 - vb[1] * a;
        }
        free(vbs);
        char g[160];
        snprintf(g, sizeof g, "<g transform=\"matrix(%g 0 0 %g %g %g)\"", a, a, tx, ty);
        puts_(o, g);
        static const char *const keep[] = { "fill", "stroke", "stroke-width", "opacity", "fill-opacity",
                                            "stroke-opacity", "fill-rule", "color" };
        for (unsigned i = 0; i < sizeof keep / sizeof *keep; i++) {
            char *v = attr_text(n, keep[i]);
            if (!v) continue;
            puts_(o, " ");
            puts_(o, keep[i]);
            puts_(o, "=\"");
            if (!strcasecmp(v, "currentColor")) puts_(o, colour); else put_esc(o, v, strlen(v), true);
            puts_(o, "\"");
            free(v);
        }
        puts_(o, ">");
        if (symbol) {
            dom_node *c = NULL, *next;
            if (dom_node_get_first_child(t, &c) == DOM_NO_ERR)
                while (c && !o->bad) {
                    write_node(o, c, colour, depth + 1);
                    next = NULL;
                    dom_node_get_next_sibling(c, &next);
                    dom_node_unref(c);
                    c = next;
                }
            if (c) dom_node_unref(c);
        } else
            write_node(o, (dom_node *)t, colour, depth + 1);
        puts_(o, "</g>");
        done = true;
    }
    if (t) dom_node_unref(t);
    if (id) dom_string_unref(id);
    if (doc) dom_node_unref(doc);
    free(href);
    return done;
}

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
    if (depth && dom_string_byte_length(name) == 3 && !strncasecmp(dom_string_data(name), "use", 3) &&
        write_use(o, n, colour, depth)) {   /* (D117) */
        dom_string_unref(name);
        return;
    }
    puts_(o, "<");
    put(o, dom_string_data(name), dom_string_byte_length(name));
    if (!depth) {                       /* (D117) the <svg>'s size: without width and height its picture had none
                                         * (0 x 0, so a logo sized by CSS, width: 100% in a shrinking box, was 0
                                         * wide); as browsers, the default object size, 300 wide, its viewBox's
                                         * shape giving the other side (or one side given, the other from it) */
        char *ws = attr_text(n, "width"), *hs = attr_text(n, "height"), *vbs = attr_text(n, "viewBox");
        float vb[4], w = 0, h = 0;
        bool has_vb = four(vbs, vb);
        if (!ws && !hs) { w = 300; h = has_vb ? 300 * vb[3] / vb[2] : 150; }
        else if (ws && !hs && has_vb && !strchr(ws, '%')) { w = length(ws, 0, 0); h = w * vb[3] / vb[2]; }
        else if (hs && !ws && has_vb && !strchr(hs, '%')) { h = length(hs, 0, 0); w = h * vb[2] / vb[3]; }
        if (w > 0 && h > 0) {
            char b[64];
            if (!ws) { snprintf(b, sizeof b, " width=\"%g\"", w); puts_(o, b); }
            if (!hs) { snprintf(b, sizeof b, " height=\"%g\"", h); puts_(o, b); }
        }
        free(ws); free(hs); free(vbs);
    }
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
    {   /* (D117) the user space a <use> of 100% fills: the viewBox's size, else width and height */
        char *vbs = attr_text(n, "viewBox"), *ws = attr_text(n, "width"), *hs = attr_text(n, "height");
        float vb[4];
        if (four(vbs, vb)) { vp_w = vb[2]; vp_h = vb[3]; }
        else { vp_w = length(ws, 100, 100); vp_h = length(hs, 100, 100); }
        free(vbs); free(ws); free(hs);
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
#include "../../../display/lib/zpart.h"
extern const unsigned long zsvgimp_n, zsvgimp_hash;
extern char *const zsvgimp_tab[];
static const content_handler *svg_real;
static int svg_failed;                  /* (said once) */
static const char *const svg_types[] = { "image/svg", "image/svg+xml" };

/* the part read and started (zpart.c, D116: shared with the symbols font's rasteriser); 0 or why not */
static const char *part_load(void)
{
    static const struct zpart_imports imp = { &zsvgimp_n, &zsvgimp_hash, zsvgimp_tab };
    const char *why;
    const content_handler *(*start)(void) = (const content_handler *(*)(void))zpart_load(SVGPART, &imp, &why);
    if (!start)
        return why;
    zweb_log("svg: the SVG part %s loaded at %p (its entry)", SVGPART, (void *)start);
    svg_real = start();
    if (!svg_real || !svg_real->create)
        return "gave no handler";       /* (its memory stays: code that ran may have kept pointers into it) */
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
