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
                if (dom_string_byte_length(av) == 12 && !strncasecmp(dom_string_data(av), "currentColor", 12))
                    puts_(o, colour);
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
    write_node(&o, n, colour, 0);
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

/* at the start of either browser: NetSurf's SVG handler and the hook */
nserror zsvg_init(void)
{
    zcssvar_init();                     /* (the CSS custom properties too: zcssvar.c, D90; zenith-web's since D111) */
    html_inline_svg_box = svg_box;
    return svg_init();
}
