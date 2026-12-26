/*
 * Copyright 2005 James Bursa <bursa@users.sourceforge.net>
 * Copyright 2003 Phil Mellor <monkeyson@users.sourceforge.net>
 * Copyright 2005 John M Bell <jmb202@ecs.soton.ac.uk>
 * Copyright 2006 Richard Wilson <info@tinct.net>
 * Copyright 2008 Michael Drake <tlsa@netsurf-browser.org>
 *
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * NetSurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * NetSurf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/**
 * \file
 * Implementation of conversion from DOM tree to box tree.
 */

#include <string.h>
#include <dom/dom.h>

#include "utils/log.h"	/* (Zenix patch 0047) */
#include "utils/errors.h"
#include "utils/nsoption.h"
#include "utils/corestrings.h"
#include "utils/talloc.h"
#include "utils/string.h"
#include "utils/ascii.h"
#include "utils/nsurl.h"
#include "netsurf/misc.h"
#include "css/select.h"
#include "desktop/gui_internal.h"

#include "html/private.h"
#include "html/object.h"
#include "html/box.h"
#include "html/box_manipulate.h"
#include "html/box_construct.h"
#include "html/box_special.h"
#include "html/box_normalise.h"
#include "html/form_internal.h"
#include "netsurf/plot_style.h"
#include "netsurf/css.h"
#include "html/font.h"

/**
 * Context for box tree construction
 */
struct box_construct_ctx {
	html_content *content;		/**< Content we're constructing for */

	dom_node *n;			/**< Current node to process */

	struct box *root_box;		/**< Root box in the tree */

	box_construct_complete_cb cb;	/**< Callback to invoke on completion */

	int *bctx;			/**< talloc context */

	bool synchronous;		/**< Convert without yielding (Zenix patch 0001) */
};

/**
 * Transient properties for construction of current node
 */
struct box_construct_props {
	/** Style from which to inherit, or NULL if none */
	const css_computed_style *parent_style;
	/** Current link target, or NULL if none */
	struct nsurl *href;
	/** Current frame target, or NULL if none */
	const char *target;
	/** Current title attribute, or NULL if none */
	const char *title;
	/** Identity of the current block-level container */
	struct box *containing_block;
	/** Current container for inlines, or NULL if none
	 * \note If non-NULL, will be the last child of containing_block */
	struct box *inline_container;
	/** Whether the current node is the root of the DOM tree */
	bool node_is_root;
};

static const content_type image_types = CONTENT_IMAGE;

/* mapping from CSS display to box type
 * this table must be in sync with libcss' css_display enum */
static const box_type box_map[] = {
	BOX_BLOCK,           /* CSS_DISPLAY_INHERIT */
	BOX_INLINE,          /* CSS_DISPLAY_INLINE */
	BOX_BLOCK,           /* CSS_DISPLAY_BLOCK */
	BOX_BLOCK,           /* CSS_DISPLAY_LIST_ITEM */
	BOX_INLINE,          /* CSS_DISPLAY_RUN_IN */
	BOX_INLINE_BLOCK,    /* CSS_DISPLAY_INLINE_BLOCK */
	BOX_TABLE,           /* CSS_DISPLAY_TABLE */
	BOX_TABLE,           /* CSS_DISPLAY_INLINE_TABLE */
	BOX_TABLE_ROW_GROUP, /* CSS_DISPLAY_TABLE_ROW_GROUP */
	BOX_TABLE_ROW_GROUP, /* CSS_DISPLAY_TABLE_HEADER_GROUP */
	BOX_TABLE_ROW_GROUP, /* CSS_DISPLAY_TABLE_FOOTER_GROUP */
	BOX_TABLE_ROW,       /* CSS_DISPLAY_TABLE_ROW */
	BOX_NONE,            /* CSS_DISPLAY_TABLE_COLUMN_GROUP */
	BOX_NONE,            /* CSS_DISPLAY_TABLE_COLUMN */
	BOX_TABLE_CELL,      /* CSS_DISPLAY_TABLE_CELL */
	BOX_INLINE,          /* CSS_DISPLAY_TABLE_CAPTION */
	BOX_NONE,            /* CSS_DISPLAY_NONE */
	BOX_FLEX,            /* CSS_DISPLAY_FLEX */
	BOX_INLINE_FLEX,     /* CSS_DISPLAY_INLINE_FLEX */
	BOX_BLOCK,           /* CSS_DISPLAY_GRID */
	BOX_INLINE_BLOCK,    /* CSS_DISPLAY_INLINE_GRID */
};


/**
 * determine if a box is the root node
 *
 * \param n node to check
 * \return true if node is root else false.
 */
static inline bool box_is_root(dom_node *n)
{
	dom_node *parent;
	dom_node_type type;
	dom_exception err;

	err = dom_node_get_parent_node(n, &parent);
	if (err != DOM_NO_ERR)
		return false;

	if (parent != NULL) {
		err = dom_node_get_node_type(parent, &type);

		dom_node_unref(parent);

		if (err != DOM_NO_ERR)
			return false;

		if (type != DOM_DOCUMENT_NODE)
			return false;
	}

	return true;
}

/**
 * Extract transient construction properties
 *
 * \param n      Current DOM node to convert
 * \param props  Property object to populate
 */
static void
box_extract_properties(dom_node *n, struct box_construct_props *props)
{
	memset(props, 0, sizeof(*props));

	props->node_is_root = box_is_root(n);

	/* Extract properties from containing DOM node */
	if (props->node_is_root == false) {
		dom_node *current_node = n;
		dom_node *parent_node = NULL;
		struct box *parent_box;
		dom_exception err;

		/* Find ancestor node containing parent box */
		while (true) {
			err = dom_node_get_parent_node(current_node,
					&parent_node);
			if (err != DOM_NO_ERR || parent_node == NULL)
				break;

			parent_box = box_for_node(parent_node);

			if (parent_box != NULL) {
				props->parent_style = parent_box->style;
				props->href = parent_box->href;
				props->target = parent_box->target;
				props->title = parent_box->title;

				dom_node_unref(parent_node);
				break;
			} else {
				if (current_node != n)
					dom_node_unref(current_node);
				current_node = parent_node;
				parent_node = NULL;
			}
		}

		/* Find containing block (may be parent) */
		while (true) {
			struct box *b;

			err = dom_node_get_parent_node(current_node,
					&parent_node);
			if (err != DOM_NO_ERR || parent_node == NULL) {
				if (current_node != n)
					dom_node_unref(current_node);
				break;
			}

			if (current_node != n)
				dom_node_unref(current_node);

			b = box_for_node(parent_node);

			/* Children of nodes that created an inline box
			 * will generate boxes which are attached as
			 * _siblings_ of the box generated for their
			 * parent node. Note, however, that we'll still
			 * use the parent node's styling as the parent
			 * style, above. */
			if (b != NULL && b->type != BOX_INLINE &&
					b->type != BOX_BR) {
				props->containing_block = b;

				dom_node_unref(parent_node);
				break;
			} else {
				current_node = parent_node;
				parent_node = NULL;
			}
		}
	}

	/* Compute current inline container, if any */
	if (props->containing_block != NULL &&
			props->containing_block->last != NULL &&
			props->containing_block->last->type ==
				BOX_INLINE_CONTAINER)
		props->inline_container = props->containing_block->last;
}


/**
 * Get the style for an element.
 *
 * \param  c               content of type CONTENT_HTML that is being processed
 * \param  parent_style    style at this point in xml tree, or NULL for root
 * \param  root_style      root node's style, or NULL for root
 * \param  n               node in xml tree
 * \return  the new style, or NULL on memory exhaustion
 */
static css_select_results *
box_get_style(html_content *c,
	      const css_computed_style *parent_style,
	      const css_computed_style *root_style,
	      dom_node *n)
{
	dom_string *s = NULL;
	css_stylesheet *inline_style = NULL;
	css_select_results *styles;
	nscss_select_ctx ctx;

	/* Firstly, construct inline stylesheet, if any */
	if (nsoption_bool(author_level_css)) {
		dom_exception err;
		err = dom_element_get_attribute(n, corestring_dom_style, &s);
		if (err != DOM_NO_ERR) {
			return NULL;
		}
	}

	if (s != NULL) {
		inline_style = nscss_create_inline_style(
				(const uint8_t *) dom_string_data(s),
				dom_string_byte_length(s),
				c->encoding,
				nsurl_access(c->base_url),
				c->quirks != DOM_DOCUMENT_QUIRKS_MODE_NONE);

		dom_string_unref(s);

		if (inline_style == NULL)
			return NULL;
	}

	/* Populate selection context */
	ctx.ctx = c->select_ctx;
	ctx.quirks = (c->quirks == DOM_DOCUMENT_QUIRKS_MODE_FULL);
	ctx.base_url = c->base_url;
	ctx.universal = c->universal;
	ctx.root_style = root_style;
	ctx.parent_style = parent_style;

	/* Select style for element */
	styles = nscss_get_style(&ctx, n, &c->media, &c->unit_len_ctx,
			inline_style);

	/* No longer need inline style */
	if (inline_style != NULL)
		css_stylesheet_destroy(inline_style);

	return styles;
}


/* (Zenix patch 0026) exported interface documented in box_construct.h */
css_select_results *box_style_of(html_content *c,
		const css_computed_style *parent, dom_node *n)
{
	return box_get_style(c, parent, c->layout ? c->layout->style : NULL, n);
}


/**
 * Construct the box required for a generated element.
 *
 * \param n        XML node of type XML_ELEMENT_NODE
 * \param content  Content of type CONTENT_HTML that is being processed
 * \param box      Box which may have generated content
 * \param style    Complete computed style for pseudo element, or NULL
 *
 * \todo This is currently incomplete. It just does enough to support
 * the clearfix hack. (http://www.positioniseverything.net/easyclearing.html )
 */
/* (Zenix patch 0027) the document's counters (counter-reset and
 * counter-increment in document order; one value a name, scopes not kept)
 * and the depth of open quotes, for generated content */
#define ZGEN_COUNTERS 32
static struct { lwc_string *name; int value; } zgen_cnt[ZGEN_COUNTERS];
static int zgen_ncnt, zgen_quotes;

static int *zgen_counter(lwc_string *name)
{
	int i;
	bool m;
	for (i = 0; i < zgen_ncnt; i++)
		if (lwc_string_caseless_isequal(zgen_cnt[i].name, name, &m) ==
				lwc_error_ok && m)
			return &zgen_cnt[i].value;
	if (zgen_ncnt == ZGEN_COUNTERS)
		return NULL;
	zgen_cnt[zgen_ncnt].name = lwc_string_ref(name);
	zgen_cnt[zgen_ncnt].value = 0;
	return &zgen_cnt[zgen_ncnt++].value;
}

static void zgen_reset(void)
{
	while (zgen_ncnt > 0)
		lwc_string_unref(zgen_cnt[--zgen_ncnt].name);
	zgen_quotes = 0;
}

static void zgen_apply_counters(const css_computed_style *style)
{
	const css_computed_counter *c = NULL;
	int *v;
	if (style == NULL)
		return;
	if (css_computed_counter_reset(style, &c) == CSS_COUNTER_RESET_NAMED)
		for (; c != NULL && c->name != NULL; c++)
			if ((v = zgen_counter(c->name)) != NULL)
				*v = FIXTOINT(c->value);
	c = NULL;
	if (css_computed_counter_increment(style, &c) ==
			CSS_COUNTER_INCREMENT_NAMED)
		for (; c != NULL && c->name != NULL; c++)
			if ((v = zgen_counter(c->name)) != NULL)
				*v += FIXTOINT(c->value);
}

static bool zgen_add(char **t, size_t *n, const char *s, size_t l)
{
	char *u = realloc(*t, *n + l + 1);
	if (u == NULL)
		return false;
	memcpy(u + *n, s, l);
	*n += l;
	u[*n] = 0;
	*t = u;
	return true;
}

/* the text a pseudo element's content makes (NULL: none) */
static char *zgen_text(dom_node *n, const css_computed_style *style)
{
	const css_computed_content_item *c = NULL;
	char *t = NULL, num[16];
	size_t len = 0;
	if (css_computed_content(style, &c) != CSS_CONTENT_SET || c == NULL)
		return NULL;
	if (!zgen_add(&t, &len, "", 0))
		return NULL;
	for (; c->type != CSS_COMPUTED_CONTENT_NONE; c++) {
		switch (c->type) {
		case CSS_COMPUTED_CONTENT_STRING:
			zgen_add(&t, &len, lwc_string_data(c->data.string),
					lwc_string_length(c->data.string));
			break;
		case CSS_COMPUTED_CONTENT_ATTR: {
			dom_string *an = NULL, *av = NULL;
			if (dom_string_create_interned((const uint8_t *)
					lwc_string_data(c->data.attr),
					lwc_string_length(c->data.attr), &an) ==
					DOM_NO_ERR) {
				if (dom_element_get_attribute(n, an, &av) ==
						DOM_NO_ERR && av != NULL) {
					zgen_add(&t, &len, dom_string_data(av),
						dom_string_byte_length(av));
					dom_string_unref(av);
				}
				dom_string_unref(an);
			}
			break;
		}
		case CSS_COMPUTED_CONTENT_COUNTER:
		case CSS_COMPUTED_CONTENT_COUNTERS: {
			int *v = zgen_counter(c->type ==
					CSS_COMPUTED_CONTENT_COUNTER ?
					c->data.counter.name :
					c->data.counters.name);
			snprintf(num, sizeof num, "%d", v ? *v : 0);
			zgen_add(&t, &len, num, strlen(num));
			break;
		}
		case CSS_COMPUTED_CONTENT_OPEN_QUOTE:
		case CSS_COMPUTED_CONTENT_CLOSE_QUOTE: {
			bool open = c->type == CSS_COMPUTED_CONTENT_OPEN_QUOTE;
			lwc_string **q = NULL;
			int pairs = 0, d;
			if (!open && zgen_quotes > 0)
				zgen_quotes--;
			d = zgen_quotes;
			if (css_computed_quotes(style, &q) == CSS_QUOTES_STRING &&
					q != NULL)
				while (q[pairs * 2] != NULL && q[pairs * 2 + 1] != NULL)
					pairs++;
			if (pairs > 0) {
				lwc_string *s = q[2 * (d < pairs ? d : pairs - 1) +
						(open ? 0 : 1)];
				zgen_add(&t, &len, lwc_string_data(s),
						lwc_string_length(s));
			} else {
				/* (Firefox's for English: “ ” then ‘ ’; NetSurf's
				 * default quotes are none, so none is these) */
				zgen_add(&t, &len, d == 0 ?
					(open ? "\xe2\x80\x9c" : "\xe2\x80\x9d") :
					(open ? "\xe2\x80\x98" : "\xe2\x80\x99"), 3);
			}
			if (open)
				zgen_quotes++;
			break;
		}
		case CSS_COMPUTED_CONTENT_NO_OPEN_QUOTE:
			zgen_quotes++;
			break;
		case CSS_COMPUTED_CONTENT_NO_CLOSE_QUOTE:
			if (zgen_quotes > 0)
				zgen_quotes--;
			break;
		default:
			break;
		}
	}
	return t;
}

/* a text box of the pseudo element's text into container (made when NULL,
 * under parent); its trailing space kept as the box's space */
static struct box *zgen_text_box(html_content *content, struct box *parent,
		struct box *container, const css_computed_style *style,
		const char *text)
{
	struct box *tb;
	if (container == NULL) {
		container = box_create(NULL, NULL, false, NULL, NULL, NULL,
				NULL, content->bctx);
		if (container == NULL)
			return NULL;
		container->type = BOX_INLINE_CONTAINER;
		box_add_child(parent, container);
	}
	tb = box_create(NULL, (css_computed_style *) style, false, NULL, NULL,
			NULL, NULL, content->bctx);
	if (tb == NULL)
		return NULL;
	tb->type = BOX_TEXT;
	tb->text = talloc_strdup(content->bctx, text);
	if (tb->text == NULL)
		return NULL;
	tb->length = strlen(tb->text);
	if (tb->length > 1 && tb->text[tb->length - 1] == ' ') {
		tb->space = UNKNOWN_WIDTH;
		tb->length--;
	}
	box_add_child(container, tb);
	return tb;
}

/* an inline pseudo element: an inline box with its text and its end (so
 * its padding, border and background are drawn), or an inline block,
 * into the inline container ic */
static void zgen_inline(html_content *content, struct box *ic,
		const css_computed_style *style, const char *text, bool block)
{
	struct box *b = box_create(NULL, (css_computed_style *) style, false,
			NULL, NULL, NULL, NULL, content->bctx), *e;
	if (b == NULL)
		return;
	b->type = block ? BOX_INLINE_BLOCK : BOX_INLINE;
	box_add_child(ic, b);
	if (block) {
		/* (patch 0031: an empty one too, an icon sized by CSS) */
		if (text[0] != 0)
			zgen_text_box(content, b, NULL, style, text);
		return;
	}
	zgen_text_box(content, NULL, ic, style, text);
	e = box_create(NULL, (css_computed_style *) style, false, NULL, NULL,
			NULL, NULL, content->bctx);
	if (e == NULL)
		return;
	e->type = BOX_INLINE_END;
	box_add_child(ic, e);
	b->inline_end = e;
	e->inline_end = b;
}

static void
box_construct_generate(dom_node *n,
		       html_content *content,
		       struct box *box,
		       const css_computed_style *style)
{
	struct box *gen = NULL;
	enum css_display_e d;
	const css_computed_content_item *c_item;
	char *text;
	bool flex = box->type == BOX_FLEX || box->type == BOX_INLINE_FLEX;

	/* (Zenix patch 0027) content generated: its text in an inline text
	 * box (in the box's inline container, or after an inline box), in an
	 * inline block or a block of its own for those displays; counters
	 * and quotes kept in document order. NetSurf 3.11 made only an empty
	 * block (the clearfix hack). */
	if (style == NULL ||
			css_computed_content(style, &c_item) ==
			CSS_CONTENT_NORMAL ||
			css_computed_content(style, &c_item) ==
			CSS_CONTENT_NONE)
		return;
	if (box->type != BOX_BLOCK && box->type != BOX_INLINE_BLOCK &&
			box->type != BOX_TABLE_CELL && !flex &&
			box->type != BOX_INLINE)
		return;
	d = ns_computed_display(style, false);
	if (d == CSS_DISPLAY_NONE)
		return;
	zgen_apply_counters(style);
	text = zgen_text(n, style);
	if (text == NULL)
		return;

	if (box->type == BOX_INLINE) {
		/* after the inline box (::before) or its last child
		 * (::after, before its INLINE_END comes) */
		if ((text[0] != 0 || d == CSS_DISPLAY_INLINE_BLOCK) &&
				box->parent != NULL &&
				box->parent->type == BOX_INLINE_CONTAINER)
			zgen_inline(content, box->parent, style, text,
					d == CSS_DISPLAY_INLINE_BLOCK);
	} else if (flex || d == CSS_DISPLAY_BLOCK || d == CSS_DISPLAY_TABLE ||
			d == CSS_DISPLAY_FLEX || d == CSS_DISPLAY_LIST_ITEM ||
			css_computed_position(style) == CSS_POSITION_ABSOLUTE ||
			css_computed_position(style) == CSS_POSITION_FIXED ||
			css_computed_float(style) == CSS_FLOAT_LEFT ||
			css_computed_float(style) == CSS_FLOAT_RIGHT) {
		/** \todo Not wise to drop const from the computed style */
		gen = box_create(NULL, (css_computed_style *) style,
				false, NULL, NULL, NULL, NULL, content->bctx);
		if (gen != NULL) {
			gen->type = BOX_BLOCK;
			if (css_computed_float(style) == CSS_FLOAT_LEFT ||
					css_computed_float(style) ==
					CSS_FLOAT_RIGHT) {
				/* (as box_construct_element floats one) */
				struct box *flt = box_create(NULL, NULL, false,
						NULL, NULL, NULL, NULL,
						content->bctx);
				struct box *ic = box->last != NULL &&
					box->last->type == BOX_INLINE_CONTAINER ?
					box->last : NULL;
				if (flt != NULL && ic == NULL) {
					ic = box_create(NULL, NULL, false, NULL,
						NULL, NULL, NULL, content->bctx);
					if (ic != NULL) {
						ic->type = BOX_INLINE_CONTAINER;
						box_add_child(box, ic);
					}
				}
				if (flt != NULL && ic != NULL) {
					flt->type = css_computed_float(style) ==
						CSS_FLOAT_LEFT ? BOX_FLOAT_LEFT :
						BOX_FLOAT_RIGHT;
					box_add_child(ic, flt);
					box_add_child(flt, gen);
				}
			} else {
				box_add_child(box, gen);
			}
			if (text[0] != 0)
				zgen_text_box(content, gen, NULL, style, text);
		}
	} else if (text[0] != 0 || d == CSS_DISPLAY_INLINE_BLOCK) {
		struct box *ic = box->last != NULL &&
				box->last->type == BOX_INLINE_CONTAINER ?
				box->last : NULL;
		if (ic == NULL) {
			ic = box_create(NULL, NULL, false, NULL, NULL, NULL,
					NULL, content->bctx);
			if (ic == NULL) {
				free(text);
				return;
			}
			ic->type = BOX_INLINE_CONTAINER;
			box_add_child(box, ic);
		}
		zgen_inline(content, ic, style, text,
				d == CSS_DISPLAY_INLINE_BLOCK);
	}
	free(text);
}


/**
 * Construct a list marker box
 *
 * \param box      Box to attach marker to
 * \param title    Current title attribute
 * \param ctx      Box construction context
 * \param parent   Current block-level container
 * \return true on success, false on memory exhaustion
 */
static bool
box_construct_marker(struct box *box,
		     const char *title,
		     struct box_construct_ctx *ctx,
		     struct box *parent)
{
	lwc_string *image_uri;
	struct box *marker;
	enum css_list_style_type_e list_style_type;

	marker = box_create(NULL, box->style, false, NULL, NULL, title,
			NULL, ctx->bctx);
	if (marker == false)
		return false;

	marker->type = BOX_BLOCK;

	list_style_type = css_computed_list_style_type(box->style);

	/** \todo marker content (list-style-type) */
	switch (list_style_type) {
	case CSS_LIST_STYLE_TYPE_DISC:
		/* 2022 BULLET */
		marker->text = (char *) "\342\200\242";
		marker->length = 3;
		break;

	case CSS_LIST_STYLE_TYPE_CIRCLE:
		/* 25CB WHITE CIRCLE */
		marker->text = (char *) "\342\227\213";
		marker->length = 3;
		break;

	case CSS_LIST_STYLE_TYPE_SQUARE:
		/* 25AA BLACK SMALL SQUARE */
		marker->text = (char *) "\342\226\252";
		marker->length = 3;
		break;

	default:
		/* Numerical list counters get handled in layout. */
		/* Fall through. */
	case CSS_LIST_STYLE_TYPE_NONE:
		marker->text = NULL;
		marker->length = 0;
		break;
	}

	if (css_computed_list_style_image(box->style, &image_uri) == CSS_LIST_STYLE_IMAGE_URI &&
	    (image_uri != NULL) &&
	    (nsoption_bool(foreground_images) == true)) {
		nsurl *url;
		nserror error;

		/* TODO: we get a url out of libcss as a lwc string, but
		 *       earlier we already had it as a nsurl after we
		 *       nsurl_joined it.  Can this be improved?
		 *       For now, just making another nsurl. */
		error = nsurl_create(lwc_string_data(image_uri), &url);
		if (error != NSERROR_OK)
			return false;

		if (html_fetch_object(ctx->content,
				      url,
				      marker,
				      image_types,
				      false) ==	false) {
			nsurl_unref(url);
			return false;
		}
		nsurl_unref(url);
	}

	box->list_marker = marker;
	marker->parent = box;

	return true;
}

static inline bool box__style_is_float(const struct box *box)
{
	return css_computed_float(box->style) == CSS_FLOAT_LEFT ||
	       css_computed_float(box->style) == CSS_FLOAT_RIGHT;
}

static inline bool box__is_flex(const struct box *box)
{
	return box->type == BOX_FLEX || box->type == BOX_INLINE_FLEX;
}

static inline bool box__containing_block_is_flex(
		const struct box_construct_props *props)
{
	return props->containing_block != NULL &&
	       box__is_flex(props->containing_block);
}

/**
 * Construct the box tree for an XML element.
 *
 * \param ctx               Tree construction context
 * \param convert_children  Whether to convert children
 * \return  true on success, false on memory exhaustion
 */
/**
 * (Zenix patch 0047) Boxes inside each other are drawn and laid out by calls
 * inside each other, about 700 bytes of stack a box (html_redraw_box 584,
 * html_redraw_box_children 88), and the browser's stack is 128 KB: past 120
 * boxes an element's contents are left out.  A table's part without the parts
 * around it counts for those too: box_normalise makes them.
 */
#define BOX_NEST_MAX 120

static bool box_nests_too_deep(const struct box *box, const struct box *parent,
		int *most)
{
	int n = 0;

	for (; parent != NULL && n <= BOX_NEST_MAX;
			box = parent, parent = parent->parent) {
		n++;
		if (box->type == BOX_TABLE_CELL && parent->type != BOX_TABLE_ROW)
			n += 3;
		else if (box->type == BOX_TABLE_ROW &&
				parent->type != BOX_TABLE_ROW_GROUP)
			n += 2;
		else if (box->type == BOX_TABLE_ROW_GROUP &&
				parent->type != BOX_TABLE)
			n++;
	}
	if (n > *most)		/* (Zenix patch 0051) */
		*most = n;
	return n > BOX_NEST_MAX;
}

static bool
box_construct_element(struct box_construct_ctx *ctx, bool *convert_children)
{
	dom_string *title0, *s;
	lwc_string *id = NULL;
	enum css_display_e css_display;
	struct box *box = NULL, *old_box;
	css_select_results *styles = NULL;
	lwc_string *bgimage_uri;
	dom_exception err;
	struct box_construct_props props;
	const css_computed_style *root_style = NULL;

	assert(ctx->n != NULL);

	box_extract_properties(ctx->n, &props);

	if (props.containing_block != NULL) {
		/* In case the containing block is a pre block, we clear
		 * the PRE_STRIP flag since it is not used if we follow
		 * the pre with a tag */
		props.containing_block->flags &= ~PRE_STRIP;
	}

	if (props.node_is_root == false) {
		root_style = ctx->root_box->style;
	}

	styles = box_get_style(ctx->content, props.parent_style, root_style,
			ctx->n);
	if (styles == NULL)
		return false;

	/* Extract title attribute, if present */
	err = dom_element_get_attribute(ctx->n, corestring_dom_title, &title0);
	if (err != DOM_NO_ERR)
		return false;

	if (title0 != NULL) {
		char *t = squash_whitespace(dom_string_data(title0));

		dom_string_unref(title0);

		if (t == NULL)
			return false;

		props.title = talloc_strdup(ctx->bctx, t);

		free(t);

		if (props.title == NULL)
			return false;
	}

	/* Extract id attribute, if present */
	err = dom_element_get_attribute(ctx->n, corestring_dom_id, &s);
	if (err != DOM_NO_ERR)
		return false;

	if (s != NULL) {
		err = dom_string_intern(s, &id);
		if (err != DOM_NO_ERR)
			id = NULL;

		dom_string_unref(s);
	}

	box = box_create(styles, styles->styles[CSS_PSEUDO_ELEMENT_NONE], false,
			props.href, props.target, props.title, id,
			ctx->bctx);
	if (box == NULL)
		return false;

	/* If this is the root box, add it to the context */
	if (props.node_is_root)
		ctx->root_box = box;

	/* Deal with colspan/rowspan */
	err = dom_element_get_attribute(ctx->n, corestring_dom_colspan, &s);
	if (err != DOM_NO_ERR)
		return false;

	if (s != NULL) {
		const char *val = dom_string_data(s);

		if ('0' <= val[0] && val[0] <= '9')
			box->columns = strtol(val, NULL, 10);

		dom_string_unref(s);
	}

	err = dom_element_get_attribute(ctx->n, corestring_dom_rowspan, &s);
	if (err != DOM_NO_ERR)
		return false;

	if (s != NULL) {
		const char *val = dom_string_data(s);

		if ('0' <= val[0] && val[0] <= '9')
			box->rows = strtol(val, NULL, 10);

		dom_string_unref(s);
	}

	css_display = ns_computed_display_static(box->style);

	/* Set box type from computed display */
	if ((css_computed_position(box->style) == CSS_POSITION_ABSOLUTE ||
	     css_computed_position(box->style) == CSS_POSITION_FIXED) &&
			(css_display == CSS_DISPLAY_INLINE ||
			 css_display == CSS_DISPLAY_INLINE_BLOCK ||
			 css_display == CSS_DISPLAY_INLINE_TABLE ||
			 css_display == CSS_DISPLAY_INLINE_FLEX)) {
		/* Special case for absolute positioning: make absolute inlines
		 * into inline block so that the boxes are constructed in an
		 * inline container as if they were not absolutely positioned.
		 * Layout expects and handles this. */
		box->type = box_map[CSS_DISPLAY_INLINE_BLOCK];
	} else if (props.node_is_root) {
		/* Special case for root element: force it to BLOCK, or the
		 * rest of the layout will break. */
		box->type = BOX_BLOCK;
	} else {
		/* Normal mapping */
		box->type = box_map[ns_computed_display(box->style,
				props.node_is_root)];

		if (props.containing_block->type == BOX_FLEX ||
		    props.containing_block->type == BOX_INLINE_FLEX) {
			/* Blockification (Zenix patch 0013: an inline
			 * element too, so that each <span> of a flex box is
			 * its own flex item, as CSS says, not one run of
			 * text with its siblings) */
			switch (box->type) {
			case BOX_INLINE:
				box->type = BOX_BLOCK;
				break;
			case BOX_INLINE_FLEX:
				box->type = BOX_FLEX;
				break;
			case BOX_INLINE_BLOCK:
				box->type = BOX_BLOCK;
				break;
			default:
				break;
			}
		}
	}

	if (convert_special_elements(ctx->n,
				     ctx->content,
				     box,
				     convert_children) == false) {
		return false;
	}

	/* (Zenix patch 0026) a text field in a flex or grid box is a flex
	 * item too (its converter made it an inline block again: an <input>
	 * with flex: 1 did not grow; box_input_text lays a block one out, a
	 * <button> as a block loses its contents) */
	if (box->type == BOX_INLINE_BLOCK && props.node_is_root == false &&
			box->gadget != NULL &&
			(box->gadget->type == GADGET_TEXTBOX ||
			box->gadget->type == GADGET_PASSWORD ||
			box->gadget->type == GADGET_SUBMIT ||	/* (patch 0032) */
			box->gadget->type == GADGET_RESET ||
			box->gadget->type == GADGET_BUTTON) &&
			(props.containing_block->type == BOX_FLEX ||
			props.containing_block->type == BOX_INLINE_FLEX) &&
			css_computed_position(box->style) !=
			CSS_POSITION_ABSOLUTE &&
			css_computed_position(box->style) != CSS_POSITION_FIXED)
		box->type = BOX_BLOCK;
	/* (Zenix patch 0038) a <button> shown as a block, flex or grid box
	 * is block-level (on a line of its own), its width its content's as
	 * Firefox's (layout.c layout_block_find_dimensions): it was an inline
	 * block whatever its display, beside the next button (a shop's "Skapa
	 * konto" sat 10 pixels high on a line with an inline neighbour) */
	else if (box->type == BOX_INLINE_BLOCK && props.node_is_root == false &&
			box->gadget != NULL &&
			box->gadget->type == GADGET_BUTTON &&
			box->style != NULL &&
			css_computed_float(box->style) == CSS_FLOAT_NONE &&
			css_computed_position(box->style) !=
			CSS_POSITION_ABSOLUTE &&
			css_computed_position(box->style) != CSS_POSITION_FIXED &&
			(ns_computed_display(box->style, false) ==
				CSS_DISPLAY_BLOCK ||
			ns_computed_display(box->style, false) ==
				CSS_DISPLAY_FLEX ||
			ns_computed_display(box->style, false) ==
				CSS_DISPLAY_GRID))
		box->type = BOX_BLOCK;

	/* (Zenix patch 0027) the element's counters, then its ::before */
	if (props.node_is_root)
		zgen_reset();
	if (box->type != BOX_NONE && ns_computed_display(box->style,
			props.node_is_root) != CSS_DISPLAY_NONE)
		zgen_apply_counters(box->style);

	/* Handle the :before pseudo element (an inline box's once it is in
	 * its inline container, below) */
	if (!(box->flags & IS_REPLACED) && box->type != BOX_INLINE) {
		box_construct_generate(ctx->n, ctx->content, box,
				box->styles->styles[CSS_PSEUDO_ELEMENT_BEFORE]);
	}

	if (box->type == BOX_NONE || (ns_computed_display(box->style,
			props.node_is_root) == CSS_DISPLAY_NONE &&
			props.node_is_root == false)) {
		css_select_results_destroy(styles);
		box->styles = NULL;
		box->style = NULL;

		/* Invalidate associated gadget, if any */
		if (box->gadget != NULL) {
			box->gadget->box = NULL;
			box->gadget = NULL;
		}

		/* Can't do this, because the lifetimes of boxes and gadgets
		 * are inextricably linked. Fortunately, talloc will save us
		 * (for now) */
		/* box_free_box(box); */

		*convert_children = false;

		return true;
	}

	/* Attach DOM node to box */
	err = dom_node_set_user_data(ctx->n,
			corestring_dom___ns_key_box_node_data, box, NULL,
			(void *) &old_box);
	if (err != DOM_NO_ERR)
		return false;

	/* Attach box to DOM node */
	box->node = dom_node_ref(ctx->n);

	if (props.inline_container == NULL &&
			(box->type == BOX_INLINE ||
			 box->type == BOX_BR ||
			 box->type == BOX_INLINE_BLOCK ||
			 box->type == BOX_INLINE_FLEX ||
			 (box__style_is_float(box) &&
			  !box__containing_block_is_flex(&props))) &&
			props.node_is_root == false) {
		/* Found an inline child of a block without a current container
		 * (i.e. this box is the first child of its parent, or was
		 * preceded by block-level siblings) */
		assert(props.containing_block != NULL &&
				"Box must have containing block.");

		props.inline_container = box_create(NULL, NULL, false, NULL,
				NULL, NULL, NULL, ctx->bctx);
		if (props.inline_container == NULL)
			return false;

		props.inline_container->type = BOX_INLINE_CONTAINER;

		box_add_child(props.containing_block, props.inline_container);
	}

	/* Kick off fetch for any background image */
	if (css_computed_background_image(box->style, &bgimage_uri) ==
			CSS_BACKGROUND_IMAGE_IMAGE && bgimage_uri != NULL &&
			nsoption_bool(background_images) == true) {
		nsurl *url;
		nserror error;

		/* TODO: we get a url out of libcss as a lwc string, but
		 *       earlier we already had it as a nsurl after we
		 *       nsurl_joined it.  Can this be improved?
		 *       For now, just making another nsurl. */
		error = nsurl_create(lwc_string_data(bgimage_uri), &url);
		if (error == NSERROR_OK) {
			/* Fetch image if we got a valid URL */
			if (html_fetch_object(ctx->content,
					      url,
					      box,
					      image_types,
					      true) == false) {
				nsurl_unref(url);
				return false;
			}
			nsurl_unref(url);
		}
	}

	if (*convert_children && box->type != BOX_INLINE &&
			box_nests_too_deep(box, props.containing_block,
				&ctx->content->box_nest)) {
		NSLOG(netsurf, INFO, "boxes nested too deeply: contents left out");
		*convert_children = false;
	}
	if (*convert_children)
		box->flags |= CONVERT_CHILDREN;

	if (box->type == BOX_INLINE || box->type == BOX_BR ||
			box->type == BOX_INLINE_FLEX ||
			box->type == BOX_INLINE_BLOCK) {
		/* Inline container must exist, as we'll have
		 * created it above if it didn't */
		assert(props.inline_container != NULL);

		box_add_child(props.inline_container, box);
		if (box->type == BOX_INLINE && !(box->flags & IS_REPLACED) &&
				*convert_children)
			box_construct_generate(ctx->n, ctx->content, box,
				box->styles->styles[CSS_PSEUDO_ELEMENT_BEFORE]);
	} else {
		if (ns_computed_display(box->style, props.node_is_root) ==
				CSS_DISPLAY_LIST_ITEM) {
			/* List item: compute marker */
			if (box_construct_marker(box, props.title, ctx,
					props.containing_block) == false)
				return false;
		}

		if (props.node_is_root == false &&
				box__containing_block_is_flex(&props) == false &&
				(css_computed_float(box->style) ==
				CSS_FLOAT_LEFT ||
				css_computed_float(box->style) ==
				CSS_FLOAT_RIGHT)) {
			/* Float: insert a float between the parent and box. */
			struct box *flt = box_create(NULL, NULL, false,
					props.href, props.target, props.title,
					NULL, ctx->bctx);
			if (flt == NULL)
				return false;

			if (css_computed_float(box->style) == CSS_FLOAT_LEFT)
				flt->type = BOX_FLOAT_LEFT;
			else
				flt->type = BOX_FLOAT_RIGHT;

			box_add_child(props.inline_container, flt);
			box_add_child(flt, box);
		} else {
			/* Non-floated block-level box: add to containing block
			 * if there is one. If we're the root box, then there
			 * won't be. */
			if (props.containing_block != NULL)
				box_add_child(props.containing_block, box);
		}
	}

	return true;
}


/**
 * Complete construction of the box tree for an element.
 *
 * \param n        DOM node to construct for
 * \param content  Containing document
 *
 * This will be called after all children of an element have been processed
 */
/**
 * (Zenix slim-box, DESIGN D85) Called when an element's subtree has been
 * converted, before its own completion: zenith-web without JavaScript lets go
 * there of what its children no longer need (zenix/zslim.c), so a page's
 * peak is not its whole DOM and its whole box tree at once. NULL: nothing.
 */
void (*box_construct_after_hook)(dom_node *n, html_content *content);

/**
 * (Zenix slim-inline, DESIGN D87) zenith-web without JavaScript sets this
 * (zenix/zslim.c): an inline that draws nothing of its own loses its box and
 * its INLINE_END box when its subtree is done (box_inline_dissolve).
 */
bool box_construct_dissolve_inlines;

/* the fonts two styles plot with are the same (a space is as wide) */
static bool box_font_same(const css_unit_ctx *u, const css_computed_style *a,
		const css_computed_style *b)
{
	plot_font_style_t fa, fb;
	lwc_string * const *x, * const *y;

	if (a == b)
		return true;
	if (a == NULL || b == NULL)
		return false;
	font_plot_style_from_css(u, a, &fa);
	font_plot_style_from_css(u, b, &fb);
	if (fa.family != fb.family || fa.size != fb.size ||
			fa.weight != fb.weight || fa.flags != fb.flags)
		return false;
	x = fa.families;
	y = fb.families;
	if (x == NULL || y == NULL)
		return x == y;
	for (; *x != NULL && *y != NULL; x++, y++)
		if (*x != *y)
			return false;
	return *x == *y;
}

/* an inline style that adds nothing of its own to the drawing or the layout
 * (layout.c: a non-replaced inline adds its margins, borders and padding;
 * redraw.c: its background, borders and text decoration span its boxes) */
static bool box_inline_plain(const css_computed_style *s)
{
	css_fixed len;
	css_unit unit;
	css_color col;
	lwc_string *uri = NULL;
	uint8_t (*const margin[4])(const css_computed_style *, css_fixed *,
			css_unit *) = { css_computed_margin_top,
			css_computed_margin_right, css_computed_margin_bottom,
			css_computed_margin_left };
	uint8_t (*const padding[4])(const css_computed_style *, css_fixed *,
			css_unit *) = { css_computed_padding_top,
			css_computed_padding_right, css_computed_padding_bottom,
			css_computed_padding_left };
	uint8_t (*const border[4])(const css_computed_style *) = {
			css_computed_border_top_style,
			css_computed_border_right_style,
			css_computed_border_bottom_style,
			css_computed_border_left_style };
	int i;

	if (css_computed_position(s) != CSS_POSITION_STATIC ||
			css_computed_vertical_align(s, &len, &unit) !=
				CSS_VERTICAL_ALIGN_BASELINE ||
			css_computed_text_decoration(s) !=
				CSS_TEXT_DECORATION_NONE)
		return false;
	if (css_computed_background_image(s, &uri) ==
			CSS_BACKGROUND_IMAGE_IMAGE && uri != NULL)
		return false;
	css_computed_background_color(s, &col);
	if (!nscss_color_is_transparent(col))
		return false;
	for (i = 0; i < 4; i++) {
		uint8_t b = border[i](s);
		if (b != CSS_BORDER_STYLE_NONE && b != CSS_BORDER_STYLE_HIDDEN)
			return false;
		len = 0;
		padding[i](s, &len, &unit);
		if (len != 0)
			return false;
		len = 0;
		if (margin[i](s, &len, &unit) != CSS_MARGIN_AUTO && len != 0)
			return false;
	}
	return true;
}

/**
 * (Zenix slim-inline, DESIGN D87) An inline box whose subtree is done, all of
 * its boxes after it in its inline container, that draws nothing of its own:
 * it and the INLINE_END box it would get go (half of the boxes of a page of
 * <font>, <span> and <b>). Its boxes keep the style they share with it (the
 * selection results go to one of them, which frees them with itself); a
 * space after it goes to its last box, which must be a text or an inline's
 * end (layout.c drops a space after a replaced box), must not have one yet
 * and must plot with the same font, so the page is laid out and drawn as
 * before.
 * -> true it went
 */
static bool box_inline_dissolve(struct box *box, html_content *content)
{
	struct box *b, *last = box->parent->last, *heir = NULL;
	bool used = false;
	void *old;

	if (box->type != BOX_INLINE || last == box || last->space != 0 ||
			(last->type != BOX_TEXT && last->type != BOX_INLINE_END) ||
			box->children != NULL ||
			box->style == NULL || box->styles == NULL ||
			(box->flags & (STYLE_OWNED | IS_REPLACED | CLONE)) ||
			box->id != NULL || box->gadget != NULL ||
			box->object != NULL || box->background != NULL ||
			box->list_marker != NULL || box->iframe != NULL ||
			box->usemap != NULL || box->scroll_x != NULL ||
			box->scroll_y != NULL || box->inline_end != NULL)
		return false;
	if (!box_inline_plain(box->style) ||
			!box_font_same(&content->unit_len_ctx, last->style,
				box->style))
		return false;
	for (b = box->next; b != NULL; b = b->next) {
		if (b->style != box->style)
			continue;
		used = true;
		if (heir == NULL && b->styles == NULL &&
				!(b->flags & (STYLE_OWNED | CLONE)))
			heir = b;
	}
	if (used && heir == NULL)
		return false;

	if (dom_node_set_user_data(box->node,
			corestring_dom___ns_key_box_node_data, NULL, NULL,
			&old) != DOM_NO_ERR)
		return false;
	if (box->prev != NULL)
		box->prev->next = box->next;
	else
		box->parent->children = box->next;
	box->next->prev = box->prev;
	if (heir != NULL)
		heir->styles = box->styles;
	else
		css_select_results_destroy(box->styles);
	box->styles = NULL;
	box->style = NULL;
	box_free_box(box);
	return true;
}

static void box_construct_element_after(dom_node *n, html_content *content)
{
	struct box_construct_props props;
	struct box *box = box_for_node(n);

	if (box_construct_after_hook != NULL)
		box_construct_after_hook(n, content);

	assert(box != NULL);

	box_extract_properties(n, &props);

	if (box->type == BOX_INLINE || box->type == BOX_BR) {
		/* Insert INLINE_END into containing block */
		struct box *inline_end;
		bool has_children;
		dom_exception err;

		err = dom_node_has_child_nodes(n, &has_children);
		if (err != DOM_NO_ERR)
			return;

		/* (Zenix patch 0031: an empty inline element with generated
		 * content, an icon <i>, gets its end and its ::after too) */
		const css_computed_content_item *ci;
		bool gen = box->styles != NULL &&
			((box->styles->styles[CSS_PSEUDO_ELEMENT_BEFORE] != NULL &&
			css_computed_content(box->styles->styles[
			CSS_PSEUDO_ELEMENT_BEFORE], &ci) == CSS_CONTENT_SET) ||
			(box->styles->styles[CSS_PSEUDO_ELEMENT_AFTER] != NULL &&
			css_computed_content(box->styles->styles[
			CSS_PSEUDO_ELEMENT_AFTER], &ci) == CSS_CONTENT_SET));
		if ((has_children == false && !gen) ||
				(box->flags & CONVERT_CHILDREN) == 0) {
			/* No children, or didn't want children converted */
			return;
		}

		if (box_construct_dissolve_inlines &&
				!content->enable_scripting &&	/* (patch 0041) */
				props.inline_container == box->parent &&
				box_inline_dissolve(box, content))
			return;

		if (props.inline_container == NULL) {
			/* Create inline container if we don't have one */
			props.inline_container = box_create(NULL, NULL, false,
					NULL, NULL, NULL, NULL, content->bctx);
			if (props.inline_container == NULL)
				return;

			props.inline_container->type = BOX_INLINE_CONTAINER;

			box_add_child(props.containing_block,
					props.inline_container);
		}

		/* (Zenix patch 0027) an inline box's ::after, before its end */
		if (!(box->flags & IS_REPLACED) && box->styles != NULL)
			box_construct_generate(n, content, box,
				box->styles->styles[CSS_PSEUDO_ELEMENT_AFTER]);

		inline_end = box_create(NULL, box->style, false,
				box->href, box->target, box->title,
				box->id == NULL ? NULL :
				lwc_string_ref(box->id), content->bctx);
		if (inline_end != NULL) {
			inline_end->type = BOX_INLINE_END;

			assert(props.inline_container != NULL);

			box_add_child(props.inline_container, inline_end);

			box->inline_end = inline_end;
			inline_end->inline_end = box;
		}
	} else if (!(box->flags & IS_REPLACED)) {
		/* Handle the :after pseudo element */
		box_construct_generate(n, content, box,
				box->styles->styles[CSS_PSEUDO_ELEMENT_AFTER]);
	}
}


/**
 * Find the next node in the DOM tree, completing element construction
 * where appropriate.
 *
 * \param n                 Current node
 * \param content           Containing content
 * \param convert_children  Whether to consider children of \a n
 * \return Next node to process, or NULL if complete
 *
 * \note \a n will be unreferenced
 */
static dom_node *
next_node(dom_node *n, html_content *content, bool convert_children)
{
	dom_node *next = NULL;
	bool has_children;
	dom_exception err;

	err = dom_node_has_child_nodes(n, &has_children);
	if (err != DOM_NO_ERR) {
		dom_node_unref(n);
		return NULL;
	}

	if (convert_children && has_children) {
		err = dom_node_get_first_child(n, &next);
		if (err != DOM_NO_ERR) {
			dom_node_unref(n);
			return NULL;
		}
		dom_node_unref(n);
	} else {
		err = dom_node_get_next_sibling(n, &next);
		if (err != DOM_NO_ERR) {
			dom_node_unref(n);
			return NULL;
		}

		if (next != NULL) {
			if (box_for_node(n) != NULL)
				box_construct_element_after(n, content);
			dom_node_unref(n);
		} else {
			if (box_for_node(n) != NULL)
				box_construct_element_after(n, content);

			while (box_is_root(n) == false) {
				dom_node *parent = NULL;
				dom_node *parent_next = NULL;

				err = dom_node_get_parent_node(n, &parent);
				if (err != DOM_NO_ERR) {
					dom_node_unref(n);
					return NULL;
				}

				assert(parent != NULL);

				err = dom_node_get_next_sibling(parent,
						&parent_next);
				if (err != DOM_NO_ERR) {
					dom_node_unref(parent);
					dom_node_unref(n);
					return NULL;
				}

				if (parent_next != NULL) {
					dom_node_unref(parent_next);
					dom_node_unref(parent);
					break;
				}

				dom_node_unref(n);
				n = parent;
				parent = NULL;

				if (box_for_node(n) != NULL) {
					box_construct_element_after(
							n, content);
				}
			}

			if (box_is_root(n) == false) {
				dom_node *parent = NULL;

				err = dom_node_get_parent_node(n, &parent);
				if (err != DOM_NO_ERR) {
					dom_node_unref(n);
					return NULL;
				}

				assert(parent != NULL);

				err = dom_node_get_next_sibling(parent, &next);
				if (err != DOM_NO_ERR) {
					dom_node_unref(parent);
					dom_node_unref(n);
					return NULL;
				}

				if (box_for_node(parent) != NULL) {
					box_construct_element_after(parent,
							content);
				}

				dom_node_unref(parent);
			}

			dom_node_unref(n);
		}
	}

	return next;
}


/**
 * Apply the CSS text-transform property to given text for its ASCII chars.
 *
 * \param  s	string to transform
 * \param  len  length of s
 * \param  tt	transform type
 */
static void
box_text_transform(char *s, unsigned int len, enum css_text_transform_e tt)
{
	unsigned int i;
	if (len == 0)
		return;
	switch (tt) {
		case CSS_TEXT_TRANSFORM_UPPERCASE:
			for (i = 0; i < len; ++i)
				if ((unsigned char) s[i] < 0x80)
					s[i] = ascii_to_upper(s[i]);
			break;
		case CSS_TEXT_TRANSFORM_LOWERCASE:
			for (i = 0; i < len; ++i)
				if ((unsigned char) s[i] < 0x80)
					s[i] = ascii_to_lower(s[i]);
			break;
		case CSS_TEXT_TRANSFORM_CAPITALIZE:
			if ((unsigned char) s[0] < 0x80)
				s[0] = ascii_to_upper(s[0]);
			for (i = 1; i < len; ++i)
				if ((unsigned char) s[i] < 0x80 &&
						ascii_is_space(s[i - 1]))
					s[i] = ascii_to_upper(s[i]);
			break;
		default:
			break;
	}
}


/**
 * Construct the box tree for an XML text node.
 *
 * \param  ctx  Tree construction context
 * \return  true on success, false on memory exhaustion
 */
/**
 * (Zenix patch 0044) The space before a text that starts with one, collapsed
 * across inline boxes (CSS 2.1 16.6.1): it goes to the box before, which
 * layout gives the space after it.  Layout honours that on a text, an
 * inline's end or a replaced box, never on an inline's start, so starts are
 * passed over ("AB<span> (C)</span>": the space goes to "AB"; before, it was
 * put on the span's start and lost: Hacker News's "Caught(space.com)").  When
 * the text before already ends with a space, nothing is added.
 */
static void box_space_before(struct box *prev)
{
	struct box *b = prev;
	while (b != NULL && b->type == BOX_INLINE && b->space == 0)
		b = b->prev;
	if (b == NULL || b->space != 0)
		return;
	b->space = UNKNOWN_WIDTH;
}

static bool box_construct_text(struct box_construct_ctx *ctx)
{
	struct box_construct_props props;
	struct box *box = NULL;
	dom_string *content;
	dom_exception err;

	assert(ctx->n != NULL);

	box_extract_properties(ctx->n, &props);

	assert(props.containing_block != NULL);

	err = dom_characterdata_get_data(ctx->n, &content);
	if (err != DOM_NO_ERR || content == NULL)
		return false;

	if (css_computed_white_space(props.parent_style) ==
			CSS_WHITE_SPACE_NORMAL ||
			css_computed_white_space(props.parent_style) ==
			CSS_WHITE_SPACE_NOWRAP) {
		char *text;

		text = squash_whitespace(dom_string_data(content));

		dom_string_unref(content);

		if (text == NULL)
			return false;

		/* if the text is just a space, combine it with the preceding
		 * text node, if any */
		if (text[0] == ' ' && text[1] == 0) {
			if (props.inline_container != NULL) {
				assert(props.inline_container->last != NULL);

				box_space_before(props.inline_container->last);
			}

			free(text);

			return true;
		}

		if (props.inline_container == NULL) {
			/* Child of a block without a current container
			 * (i.e. this box is the first child of its parent, or
			 * was preceded by block-level siblings) */
			props.inline_container = box_create(NULL, NULL, false,
					NULL, NULL, NULL, NULL, ctx->bctx);
			if (props.inline_container == NULL) {
				free(text);
				return false;
			}

			props.inline_container->type = BOX_INLINE_CONTAINER;

			box_add_child(props.containing_block,
					props.inline_container);
		}

		/** \todo Dropping const here is not clever */
		box = box_create(NULL,
				(css_computed_style *) props.parent_style,
				false, props.href, props.target, props.title,
				NULL, ctx->bctx);
		if (box == NULL) {
			free(text);
			return false;
		}

		box->type = BOX_TEXT;

		box->text = talloc_strdup(ctx->bctx, text);
		free(text);
		if (box->text == NULL)
			return false;

		box->length = strlen(box->text);

		/* strip ending space char off */
		if (box->length > 1 && box->text[box->length - 1] == ' ') {
			box->space = UNKNOWN_WIDTH;
			box->length--;
		}

		if (css_computed_text_transform(props.parent_style) !=
				CSS_TEXT_TRANSFORM_NONE)
			box_text_transform(box->text, box->length,
				css_computed_text_transform(
					props.parent_style));

		box_add_child(props.inline_container, box);

		if (box->text[0] == ' ') {
			box->length--;

			memmove(box->text, &box->text[1], box->length);

			if (box->prev != NULL)
				box_space_before(box->prev);
		}
	} else {
		/* white-space: pre */
		char *text;
		size_t text_len = dom_string_byte_length(content);
		size_t i;
		char *current;
		enum css_white_space_e white_space =
				css_computed_white_space(props.parent_style);

		/* note: pre-wrap/pre-line are unimplemented */
		assert(white_space == CSS_WHITE_SPACE_PRE ||
				white_space == CSS_WHITE_SPACE_PRE_LINE ||
				white_space == CSS_WHITE_SPACE_PRE_WRAP);

		text = malloc(text_len + 1);
		dom_string_unref(content);

		if (text == NULL)
			return false;

		memcpy(text, dom_string_data(content), text_len);
		text[text_len] = '\0';

		/* TODO: Handle tabs properly */
		for (i = 0; i < text_len; i++)
			if (text[i] == '\t')
				text[i] = ' ';

		if (css_computed_text_transform(props.parent_style) !=
				CSS_TEXT_TRANSFORM_NONE)
			box_text_transform(text, strlen(text),
				css_computed_text_transform(
						props.parent_style));

		current = text;

		/* swallow a single leading new line */
		if (props.containing_block->flags & PRE_STRIP) {
			switch (*current) {
			case '\n':
				current++;
				break;
			case '\r':
				current++;
				if (*current == '\n')
					current++;
				break;
			}
			props.containing_block->flags &= ~PRE_STRIP;
		}

		do {
			size_t len = strcspn(current, "\r\n");

			char old = current[len];

			current[len] = 0;

			if (props.inline_container == NULL) {
				/* Child of a block without a current container
				 * (i.e. this box is the first child of its
				 * parent, or was preceded by block-level
				 * siblings) */
				props.inline_container = box_create(NULL, NULL,
						false, NULL, NULL, NULL, NULL,
						ctx->bctx);
				if (props.inline_container == NULL) {
					free(text);
					return false;
				}

				props.inline_container->type =
						BOX_INLINE_CONTAINER;

				box_add_child(props.containing_block,
						props.inline_container);
			}

			/** \todo Dropping const isn't clever */
			box = box_create(NULL,
				(css_computed_style *) props.parent_style,
				false, props.href, props.target, props.title,
				NULL, ctx->bctx);
			if (box == NULL) {
				free(text);
				return false;
			}

			box->type = BOX_TEXT;

			box->text = talloc_strdup(ctx->bctx, current);
			if (box->text == NULL) {
				free(text);
				return false;
			}

			box->length = strlen(box->text);

			box_add_child(props.inline_container, box);

			current[len] = old;

			current += len;

			if (current[0] != '\0') {
				/* Linebreak: create new inline container */
				props.inline_container = box_create(NULL, NULL,
						false, NULL, NULL, NULL, NULL,
						ctx->bctx);
				if (props.inline_container == NULL) {
					free(text);
					return false;
				}

				props.inline_container->type =
						BOX_INLINE_CONTAINER;

				box_add_child(props.containing_block,
						props.inline_container);

				if (current[0] == '\r' && current[1] == '\n')
					current += 2;
				else
					current++;
			}
		} while (*current);

		free(text);
	}

	return true;
}


/**
 * Convert an ELEMENT node to a box tree fragment,
 * then schedule conversion of the next ELEMENT node
 */
static void convert_xml_to_box(struct box_construct_ctx *ctx)
{
	dom_node *next;
	bool convert_children;
	uint32_t num_processed = 0;
	const uint32_t max_processed_before_yield = 10;

again:
	do {
		convert_children = true;

		assert(ctx->n != NULL);

		if (box_construct_element(ctx, &convert_children) == false) {
			ctx->cb(ctx->content, false);
			dom_node_unref(ctx->n);
			free(ctx);
			return;
		}

		/* Find next element to process, converting text nodes as we go */
		next = next_node(ctx->n, ctx->content, convert_children);
		while (next != NULL) {
			dom_node_type type;
			dom_exception err;

			err = dom_node_get_node_type(next, &type);
			if (err != DOM_NO_ERR) {
				ctx->cb(ctx->content, false);
				dom_node_unref(next);
				free(ctx);
				return;
			}

			if (type == DOM_ELEMENT_NODE)
				break;

			if (type == DOM_TEXT_NODE) {
				ctx->n = next;
				if (box_construct_text(ctx) == false) {
					ctx->cb(ctx->content, false);
					dom_node_unref(ctx->n);
					free(ctx);
					return;
				}
			}

			next = next_node(next, ctx->content, true);
		}

		ctx->n = next;

		if (next == NULL) {
			/* Conversion complete */
			struct box root;

			memset(&root, 0, sizeof(root));

			root.type = BOX_BLOCK;
			root.children = root.last = ctx->root_box;
			root.children->parent = &root;

			/** \todo Remove box_normalise_block */
			if (box_normalise_block(&root, ctx->root_box,
					ctx->content) == false) {
				ctx->cb(ctx->content, false);
			} else {
				ctx->content->layout = root.children;
				ctx->content->layout->parent = NULL;

				ctx->cb(ctx->content, true);
			}

			assert(ctx->n == NULL);

			free(ctx);
			return;
		}
	} while (++num_processed < max_processed_before_yield);

	if (ctx->synchronous) {
		/* a rebuild after a script's change: no yielding */
		num_processed = 0;
		goto again;
	}

	/* More work to do: schedule a continuation */
	guit->misc->schedule(0, (void *)convert_xml_to_box, ctx);
}


/* exported function documented in html/box_construct.h */
nserror
dom_to_box(dom_node *n,
	   html_content *c,
	   box_construct_complete_cb cb,
	   void **box_conversion_context)
{
	struct box_construct_ctx *ctx;

	assert(box_conversion_context != NULL);

	if (c->bctx == NULL) {
		/* create a context allocation for this box tree */
		c->bctx = talloc_zero(0, int);
		if (c->bctx == NULL) {
			return NSERROR_NOMEM;
		}
	}

	ctx = malloc(sizeof(*ctx));
	if (ctx == NULL) {
		return NSERROR_NOMEM;
	}

	ctx->content = c;
	ctx->n = dom_node_ref(n);
	ctx->root_box = NULL;
	ctx->cb = cb;
	ctx->bctx = c->bctx;
	ctx->synchronous = false;

	*box_conversion_context = ctx;

	return guit->misc->schedule(0, (void *)convert_xml_to_box, ctx);
}


static void dom_to_box_sync_done(html_content *c, bool success)
{
	c->box_conversion_context = success ? NULL : (void *)c;
}

/* exported function documented in html/box_construct.h (Zenix patch 0001, from netsurf-switch) */
nserror dom_to_box_sync(dom_node *n, html_content *c)
{
	struct box_construct_ctx *ctx;

	if (c->bctx == NULL) {
		c->bctx = talloc_zero(0, int);
		if (c->bctx == NULL) {
			return NSERROR_NOMEM;
		}
	}

	ctx = malloc(sizeof(*ctx));
	if (ctx == NULL) {
		return NSERROR_NOMEM;
	}

	ctx->content = c;
	ctx->n = dom_node_ref(n);
	ctx->root_box = NULL;
	ctx->cb = dom_to_box_sync_done;
	ctx->bctx = c->bctx;
	ctx->synchronous = true;

	c->box_conversion_context = NULL;
	convert_xml_to_box(ctx);
	if (c->box_conversion_context != NULL) {
		/* failure was reported */
		c->box_conversion_context = NULL;
		return NSERROR_BOX_CONVERT;
	}
	return NSERROR_OK;
}

/* exported function documented in html/box_construct.h */
nserror cancel_dom_to_box(void *box_conversion_context)
{
	struct box_construct_ctx *ctx = box_conversion_context;
	nserror err;

	err = guit->misc->schedule(-1, (void *)convert_xml_to_box, ctx);
	if (err != NSERROR_OK) {
		return err;
	}

	dom_node_unref(ctx->n);
	free(ctx);

	return NSERROR_OK;
}


/* exported function documented in html/box_construct.h */
struct box *box_for_node(dom_node *n)
{
	struct box *box = NULL;
	dom_exception err;

	err = dom_node_get_user_data(n, corestring_dom___ns_key_box_node_data,
			(void *) &box);
	if (err != DOM_NO_ERR)
		return NULL;

	return box;
}

/* exported function documented in html/box_construct.h */
bool
box_extract_link(const html_content *content,
		 const dom_string *dsrel,
		 nsurl *base,
		 nsurl **result)
{
	char *s, *s1, *apos0 = 0, *apos1 = 0, *quot0 = 0, *quot1 = 0;
	unsigned int i, j, end;
	nserror error;
	const char *rel;

	rel = dom_string_data(dsrel);

	s1 = s = malloc(3 * strlen(rel) + 1);
	if (!s)
		return false;

	/* copy to s, removing white space and control characters */
	for (i = 0; rel[i] && ascii_is_space(rel[i]); i++)
		;
	for (end = strlen(rel);
	     (end != i) && ascii_is_space(rel[end - 1]);
	     end--)
		;
	for (j = 0; i != end; i++) {
		if ((unsigned char) rel[i] < 0x20) {
			; /* skip control characters */
		} else if (rel[i] == ' ') {
			s[j++] = '%';
			s[j++] = '2';
			s[j++] = '0';
		} else {
			s[j++] = rel[i];
		}
	}
	s[j] = 0;

	if (content->enable_scripting == false) {
		/* extract first quoted string out of "javascript:" link */
		if (strncmp(s, "javascript:", 11) == 0) {
			apos0 = strchr(s, '\'');
			if (apos0)
				apos1 = strchr(apos0 + 1, '\'');
			quot0 = strchr(s, '"');
			if (quot0)
				quot1 = strchr(quot0 + 1, '"');
			if (apos0 && apos1 &&
					(!quot0 || !quot1 || apos0 < quot0)) {
				*apos1 = 0;
				s1 = apos0 + 1;
			} else if (quot0 && quot1) {
				*quot1 = 0;
				s1 = quot0 + 1;
			}
		}
	}

	/* construct absolute URL */
	error = nsurl_join(base, s1, result);
	free(s);
	if (error != NSERROR_OK) {
		*result = NULL;
		return false;
	}

	return true;
}
