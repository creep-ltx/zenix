/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's page slimming (DESIGN D85, docs/d85-browser-memory.md section 4): once a page without JavaScript is
 * built, what NetSurf never reads again is let go. Only pages without scripts (D120: a page that runs scripts,
 * zjsmod.c's rule, keeps the whole DOM, its scripts read it). Built into zenith-web and into the PC's test front end
 * (tools/host/browser-host.c), which checks and measures it.
 *  - libcss's selection data on every element (node data: the element's partial styles and its bloom filter, and the
 *    user-data entry that holds it): it only speeds up selecting the styles of the elements after it, and a page
 *    without scripts is not selected again (were it, libcss makes the data again: a missing entry is "none yet").
 *  - the attributes, classes and text of the elements nothing reads after the build (libdom's dom_element_zslim,
 *    patch slim-libdom: no mutation events). Kept, read in NetSurf 3.11: forms (form.c reads their controls' DOM at
 *    submission: the whole <form>, and every control outside one), lists (layout.c: ol start/reversed, li value),
 *    image maps, objects and frames, canvas, the head (style sheets, base, meta), style/script/noscript/template.
 *    Redraw, links, titles, targets, ids, pictures, find, selection and copying read the boxes, which have their own
 *    copies (box->text, href, target, title, id).
 *  - (DESIGN D87, docs/d87-browser-memory.md) while the boxes are made: an element's own text and the text before it,
 *    and the elements left without a box (box_construct.c dissolves the inlines that draw nothing: set here); the
 *    parser's allocation hints, so that what dies early comes from slabs of its own (zpool.c's zones). */
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>
#include <dom/dom.h>
#include <libcss/libcss.h>

#include "utils/errors.h"
#include "utils/corestrings.h"
#include "netsurf/content.h"
#include "content/hlcache.h"
#include "html/html_save.h"
#include "html/box.h"
#include "html/box_construct.h"
#include "html/private.h"
#include "zslim.h"

struct html_content;
void dom_element_zslim(dom_element *ele, bool attrs, bool text);       /* (libdom, patch slim-libdom) */
void dom_node_zslim_drop(dom_node *node);                               /* (libdom, patch slim-libdom, D87) */

/* libcss's handler for the node data needs a handler of the version it knows (it reads nothing else for a delete) */
static css_select_handler slim_handler = { .handler_version = CSS_SELECT_HANDLER_VERSION_1 };

enum { KEEP_ALL = 1, KEEP_ATTRS = 2 };
static int keep(dom_node *n)
{
    dom_html_element_type t;
    if (dom_html_element_get_tag_type((dom_html_element *)n, &t) != DOM_NO_ERR)
        return KEEP_ALL;
    switch (t) {
    case DOM_HTML_ELEMENT_TYPE_HEAD: case DOM_HTML_ELEMENT_TYPE_FORM: case DOM_HTML_ELEMENT_TYPE_SELECT:
    case DOM_HTML_ELEMENT_TYPE_TEXTAREA: case DOM_HTML_ELEMENT_TYPE_DATALIST: case DOM_HTML_ELEMENT_TYPE_SCRIPT:
    case DOM_HTML_ELEMENT_TYPE_STYLE: case DOM_HTML_ELEMENT_TYPE_NOSCRIPT: case DOM_HTML_ELEMENT_TYPE_MAP:
    case DOM_HTML_ELEMENT_TYPE_OBJECT: case DOM_HTML_ELEMENT_TYPE_EMBED: case DOM_HTML_ELEMENT_TYPE_IFRAME:
    case DOM_HTML_ELEMENT_TYPE_FRAMESET: case DOM_HTML_ELEMENT_TYPE_FRAME: case DOM_HTML_ELEMENT_TYPE_CANVAS:
    case DOM_HTML_ELEMENT_TYPE_TEMPLATE: case DOM_HTML_ELEMENT_TYPE__UNKNOWN:
        return KEEP_ALL;
    case DOM_HTML_ELEMENT_TYPE_HTML: case DOM_HTML_ELEMENT_TYPE_BODY: case DOM_HTML_ELEMENT_TYPE_INPUT:
    case DOM_HTML_ELEMENT_TYPE_BUTTON: case DOM_HTML_ELEMENT_TYPE_OPTION: case DOM_HTML_ELEMENT_TYPE_OPTGROUP:
    case DOM_HTML_ELEMENT_TYPE_LABEL: case DOM_HTML_ELEMENT_TYPE_FIELDSET: case DOM_HTML_ELEMENT_TYPE_LEGEND:
    case DOM_HTML_ELEMENT_TYPE_OUTPUT: case DOM_HTML_ELEMENT_TYPE_OL: case DOM_HTML_ELEMENT_TYPE_UL:
    case DOM_HTML_ELEMENT_TYPE_LI: case DOM_HTML_ELEMENT_TYPE_AREA: case DOM_HTML_ELEMENT_TYPE_PARAM:
        return KEEP_ATTRS;
    default:
        return 0;
    }
}

static unsigned long slim_node(dom_node *n, bool *descend)
{
    void *old = NULL;
    unsigned long r = 0;
    if (dom_node_set_user_data(n, corestring_dom___ns_key_libcss_node_data, NULL, NULL, &old) == DOM_NO_ERR && old) {
        css_libcss_node_data_handler(&slim_handler, CSS_NODE_DELETED, NULL, n, NULL, old);
        r = 1;
    }
    int k = keep(n);
    *descend = !(k & KEEP_ALL);
    if (!(k & KEEP_ALL))
        dom_element_zslim((dom_element *)n, !(k & KEEP_ATTRS), true);
    return r;
}

/* n has an inline's box (or a line break's): NetSurf asks it whether it has children after the hook, and makes its
 * end box only if it has (the D85 trap: links lost their underline), so its children stay until its parent is done */
static bool inline_box(dom_node *n)
{
    struct box *b = box_for_node(n);
    return b && (b->type == BOX_INLINE || b->type == BOX_BR);
}

/* (DESIGN D87) element c, its subtree converted: an element without a box (an inline box_construct.c dissolved, or one
 * not shown) with nothing left under it goes out of the tree; an inline's children (which waited, see inline_box) and
 * a box-less element's are looked at first. Not the elements code may still hold or look up (the keep() list, and
 * the head's: links, meta, base, title). depth: how far down already (a bound for the 16 KB stack) */
static void drop_tree(dom_node *c, int depth)
{
    dom_node_type t;
    dom_html_element_type tag;
    struct box *b;
    if (dom_node_get_node_type(c, &t) != DOM_NO_ERR || t != DOM_ELEMENT_NODE || keep(c))
        return;
    if (dom_html_element_get_tag_type((dom_html_element *)c, &tag) != DOM_NO_ERR || tag == DOM_HTML_ELEMENT_TYPE_LINK ||
        tag == DOM_HTML_ELEMENT_TYPE_META || tag == DOM_HTML_ELEMENT_TYPE_BASE || tag == DOM_HTML_ELEMENT_TYPE_TITLE)
        return;
    b = box_for_node(c);
    if (depth < 16 && (b == NULL || b->type == BOX_INLINE || b->type == BOX_BR)) {
        dom_node *e = NULL, *nx;
        if (dom_node_get_first_child(c, &e) != DOM_NO_ERR)
            e = NULL;
        while (e) {
            bool descend;
            nx = NULL;
            dom_node_get_next_sibling(e, &nx);
            if (dom_node_get_node_type(e, &t) == DOM_NO_ERR && t == DOM_ELEMENT_NODE) {
                slim_node(e, &descend);
                drop_tree(e, depth + 1);
            }
            dom_node_unref(e);
            e = nx;
        }
    }
    if (b == NULL) {
        bool has = true;
        if (dom_node_has_child_nodes(c, &has) == DOM_NO_ERR && !has)
            dom_node_zslim_drop(c);
    }
}

/* (box_construct.c's hook, patch slim-box) element n's subtree is converted: its children's selection data, and the
 * attributes and text of those nothing reads later go now, not after the whole page (the peak is lower by that). Only
 * outside the subtrees that keep everything (a form...). Selectors still to come read n's ancestors (descendant
 * combinators), its earlier siblings and n itself (sibling combinators): those stay until zslim_page.
 * (D87) Also n's own text (the white space between a table's cells: a big table's rows are done last) unless n is an
 * inline, and its child elements left without a box and without children (drop_tree). */
static void slim_after(dom_node *n, struct html_content *content)
{
    if (content && content->enable_scripting)
        return;                         /* (D120: a page with scripts is kept whole, its scripts read the DOM) */
    bool n_inline = inline_box(n);
    dom_node *a = n, *up, *c, *next;
    dom_node_ref(a);
    for (;;) {                          /* inside a subtree that keeps everything: nothing */
        dom_node_type t;
        if (dom_node_get_node_type(a, &t) != DOM_NO_ERR || t != DOM_ELEMENT_NODE)
            break;
        if (keep(a) & KEEP_ALL) {
            dom_node_unref(a);
            return;
        }
        up = NULL;
        dom_node_get_parent_node(a, &up);
        dom_node_unref(a);
        if (!(a = up))
            return;
    }
    dom_node_unref(a);
    if (dom_node_get_first_child(n, &c) != DOM_NO_ERR)
        return;
    while (c) {
        dom_node_type t;
        next = NULL;
        dom_node_get_next_sibling(c, &next);
        if (dom_node_get_node_type(c, &t) == DOM_NO_ERR && t == DOM_ELEMENT_NODE) {
            bool descend;
            slim_node(c, &descend);
            if (!n_inline)
                drop_tree(c, 0);
        }
        dom_node_unref(c);
        c = next;
    }
    if (!n_inline)                      /* (an inline's own text stays until its parent is done: inline_box) */
        dom_element_zslim((dom_element *)n, false, true);
    /* (D87) the text just before n (the white space between a table's rows: its body is done last); its parent keeps
     * n, so an inline parent still has children (inline_box) */
    dom_node *pv = NULL;
    if (dom_node_get_previous_sibling(n, &pv) != DOM_NO_ERR)
        pv = NULL;
    while (pv) {
        dom_node_type t;
        dom_node *pp = NULL;
        if (dom_node_get_node_type(pv, &t) != DOM_NO_ERR || t != DOM_TEXT_NODE) {
            dom_node_unref(pv);
            break;
        }
        dom_node_get_previous_sibling(pv, &pp);
        dom_node_zslim_drop(pv);
        dom_node_unref(pv);
        pv = pp;
    }
}

/* (DESIGN D87) what libdom's parser makes next (its binding's dom_hubbub_alloc_hint): the blocks of what the slimming
 * lets go early come from the pool's zone 1 (zpool.c), so their slabs empty while the boxes are made, not pinned by
 * the blocks that stay (a table cell's element between its dropped <font> and text): text, the attributes of the
 * elements not kept, and the inline elements that box_construct.c usually dissolves. zpool_zone_set: weak, so the
 * PC's test front end links without the pool. */
void zpool_zone_set(int z) __attribute__((weak));
static bool inline_tag(const char *s, size_t n)
{
    static const char *const tags[] = { "a", "b", "i", "u", "s", "q", "em", "tt", "big", "sub", "sup", "var", "dfn",
                                        "kbd", "font", "span", "code", "cite", "samp", "abbr", "mark", "nobr", "small",
                                        "strong", "strike", "acronym", 0 };
    for (int i = 0; tags[i]; i++)
        if (strlen(tags[i]) == n && !strncasecmp(tags[i], s, n))
            return true;
    return false;
}
/* the attributes of element e are let go soon after the page's boxes reach it: an inline's, a table cell's (its row
 * is done right after it); not those of an element whose parent is done long after (a table's rows) or that stay */
static bool attrs_go_soon(dom_node *e)
{
    dom_html_element_type t;
    dom_string *nm = NULL;
    bool r = false;
    if (keep(e) || dom_html_element_get_tag_type((dom_html_element *)e, &t) != DOM_NO_ERR)
        return false;
    if (t == DOM_HTML_ELEMENT_TYPE_TD || t == DOM_HTML_ELEMENT_TYPE_TH || t == DOM_HTML_ELEMENT_TYPE_IMG)
        return true;
    if (dom_node_get_node_name(e, &nm) == DOM_NO_ERR && nm) {
        r = inline_tag(dom_string_data(nm), dom_string_byte_length(nm));
        dom_string_unref(nm);
    }
    return r;
}
static void alloc_hint(int what, const void *p, size_t len)
{
    if (zpool_zone_set)
        zpool_zone_set(what == 2 ? 1 : what == 3 ? attrs_go_soon((dom_node *)p) : what == 1 ? inline_tag(p, len) : 0);
}

void zslim_install(void)
{
    extern void (*dom_hubbub_alloc_hint)(int, const void *, size_t);
    dom_hubbub_alloc_hint = alloc_hint;
    extern void (*box_construct_after_hook)(dom_node *, struct html_content *);
    extern bool box_construct_dissolve_inlines;
    box_construct_after_hook = slim_after;
    box_construct_dissolve_inlines = true;      /* (DESIGN D87: inlines that draw nothing of their own lose their boxes) */
}

/* every element of the document, in document order, without recursion (a deep page has thousands of levels) */
unsigned long zslim_page(struct hlcache_handle *h)
{
    if (!h || content_get_type(h) != CONTENT_HTML)
        return 0;
    html_content *hc = (html_content *)hlcache_handle_get_content(h);
    if (hc && hc->enable_scripting)
        return 0;                       /* (D120: a page with scripts is kept whole) */
    dom_document *doc = html_get_document(h);
    if (!doc)
        return 0;
    dom_node *n = NULL, *next;
    unsigned long done = 0;
    if (dom_document_get_document_element(doc, (dom_element **)(void *)&n) != DOM_NO_ERR || !n)
        return 0;
    while (n) {
        dom_node_type t;
        if (dom_node_get_node_type(n, &t) == DOM_NO_ERR && t == DOM_ELEMENT_NODE) {
            bool descend;
            done += slim_node(n, &descend);
            if (descend && dom_node_get_first_child(n, &next) == DOM_NO_ERR && next) {
                dom_node_unref(n);
                n = next;
                continue;
            }
        }
        /* no child: the next sibling, or the next sibling of the nearest ancestor that has one */
        while (n) {
            if (dom_node_get_next_sibling(n, &next) == DOM_NO_ERR && next) {
                dom_node_unref(n);
                n = next;
                break;
            }
            dom_node *up = NULL;
            dom_node_get_parent_node(n, &up);
            dom_node_unref(n);
            n = up;
            if (n) {
                dom_node_get_node_type(n, &t);
                if (t != DOM_ELEMENT_NODE) {      /* (back at the document) */
                    dom_node_unref(n);
                    n = NULL;
                }
            }
        }
    }
    return done;
}
