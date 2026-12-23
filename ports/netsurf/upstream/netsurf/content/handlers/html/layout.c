/*
 * Copyright 2005 Richard Wilson <info@tinct.net>
 * Copyright 2006 James Bursa <bursa@users.sourceforge.net>
 * Copyright 2008 Michael Drake <tlsa@netsurf-browser.org>
 * Copyright 2003 Phil Mellor <monkeyson@users.sourceforge.net>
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
 * HTML layout implementation.
 *
 * Layout is carried out in two stages:
 *
 * 1. + calculation of minimum / maximum box widths, and
 *    + determination of whether block level boxes will have >zero height
 *
 * 2. + layout (position and dimensions)
 *
 * In most cases the functions for the two stages are a corresponding pair
 * layout_minmax_X() and layout_X().
 */

#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dom/dom.h>

#include "utils/log.h"
#include "utils/talloc.h"
#include "utils/utils.h"
#include "utils/utf8.h"
#include "utils/nsoption.h"
#include "utils/corestrings.h"
#include "utils/nsurl.h"
#include "netsurf/inttypes.h"
#include "netsurf/content.h"
#include "netsurf/browser_window.h"
#include "netsurf/layout.h"
#include "content/content.h"
#include "content/content_protected.h"
#include "css/utils.h"
#include "css/select.h"
#include "desktop/scrollbar.h"
#include "desktop/textarea.h"

#include "html/html.h"
#include "html/html_save.h"
#include "html/private.h"
#include "html/box.h"
#include "html/box_inspect.h"
#include "html/font.h"
#include "html/form_internal.h"
#include "html/layout.h"
#include "html/layout_internal.h"
#include "html/table.h"
#include "html/box_construct.h"

static void layout_textarea_size(const struct box *b, const css_unit_ctx *uc,
		int *w, int *h);
static int layout_input_width(const struct box *b, const css_unit_ctx *uc);


/** Array of per-side access functions for computed style margins. */
const css_len_func margin_funcs[4] = {
	[TOP]    = css_computed_margin_top,
	[RIGHT]  = css_computed_margin_right,
	[BOTTOM] = css_computed_margin_bottom,
	[LEFT]   = css_computed_margin_left,
};

/** Array of per-side access functions for computed style paddings. */
const css_len_func padding_funcs[4] = {
	[TOP]    = css_computed_padding_top,
	[RIGHT]  = css_computed_padding_right,
	[BOTTOM] = css_computed_padding_bottom,
	[LEFT]   = css_computed_padding_left,
};

/** Array of per-side access functions for computed style border_widths. */
const css_len_func border_width_funcs[4] = {
	[TOP]    = css_computed_border_top_width,
	[RIGHT]  = css_computed_border_right_width,
	[BOTTOM] = css_computed_border_bottom_width,
	[LEFT]   = css_computed_border_left_width,
};

/** Array of per-side access functions for computed style border styles. */
const css_border_style_func border_style_funcs[4] = {
	[TOP]    = css_computed_border_top_style,
	[RIGHT]  = css_computed_border_right_style,
	[BOTTOM] = css_computed_border_bottom_style,
	[LEFT]   = css_computed_border_left_style,
};

/** Array of per-side access functions for computed style border colors. */
const css_border_color_func border_color_funcs[4] = {
	[TOP]    = css_computed_border_top_color,
	[RIGHT]  = css_computed_border_right_color,
	[BOTTOM] = css_computed_border_bottom_color,
	[LEFT]   = css_computed_border_left_color,
};

/* forward declaration to break cycles */
static void layout_minmax_block(
		struct box *block,
		const struct gui_layout_table *font_func,
		const html_content *content);

/**
 * Compute the size of replaced boxes with auto dimensions, according to
 * content.
 *
 * \param  box     Box with object
 * \param  width   Width value in px or AUTO.  If AUTO, updated to value in px.
 * \param  height  Height value in px or AUTO. If AUTO, updated to value in px.
 * \param  min_width  Box's min width, as given by layout_find_dimensions.
 * \param  max_width  Box's max width, as given by layout_find_dimensions.
 * \param  min_height  Box's min height, as given by layout_find_dimensions.
 * \param  max_height  Box's max height, as given by layout_find_dimensions.
 *
 * See CSS 2.1 sections 10.3 and 10.6.
 */
static void
layout_get_object_dimensions(struct box *box,
			     int *width, int *height,
			     int min_width, int max_width,
			     int min_height, int max_height)
{
	assert(box->object != NULL);
	assert(width != NULL && height != NULL);

	if (*width == AUTO && *height == AUTO) {
		/* No given dimensions */

		bool scaled = false;
		int intrinsic_width = content_get_width(box->object);
		int intrinsic_height = content_get_height(box->object);

		/* use intrinsic dimensions */
		*width = intrinsic_width;
		*height = intrinsic_height;

		/* Deal with min/max-width first */
		if (min_width >  0 && min_width > *width) {
			*width = min_width;
			scaled = true;
		}
		if (max_width >= 0 && max_width < *width) {
			*width = max_width;
			scaled = true;
		}

		if (scaled && (intrinsic_width != 0)) {
			/* Update height */
			*height = (*width * intrinsic_height) /
					intrinsic_width;
		}

		scaled = false;
		/* Deal with min/max-height */
		if (min_height >  0 && min_height > *height) {
			*height = min_height;
			scaled = true;
		}
		if (max_height >= 0 && max_height < *height) {
			*height = max_height;
			scaled = true;
		}

		if (scaled && (intrinsic_height != 0)) {
			/* Update width */
			*width = (*height * intrinsic_width) /
					intrinsic_height;
		}

	} else if (*width == AUTO) {
		/* Have given height; width is calculated from the given height
		 * and ratio of intrinsic dimensions */
		int intrinsic_width = content_get_width(box->object);
		int intrinsic_height = content_get_height(box->object);

		if (intrinsic_height != 0)
			*width = (*height * intrinsic_width) /
					intrinsic_height;
		else
			*width = intrinsic_width;

		if (min_width >  0 && min_width > *width)
			*width = min_width;
		if (max_width >= 0 && max_width < *width)
			*width = max_width;

	} else if (*height == AUTO) {
		/* Have given width; height is calculated from the given width
		 * and ratio of intrinsic dimensions */
		int intrinsic_width = content_get_width(box->object);
		int intrinsic_height = content_get_height(box->object);

		if (min_width >  0 && min_width > *width)
			*width = min_width;
		if (max_width >= 0 && max_width < *width)
			*width = max_width;

		if (intrinsic_width != 0)
			*height = (*width * intrinsic_height) /
					intrinsic_width;
		else
			*height = intrinsic_height;
	}
}


/**
 * Calculate the text-indent length.
 *
 * \param  style  style of block
 * \param  width  width of containing block
 * \return  length of indent
 */
static int layout_text_indent(
		const css_unit_ctx *unit_len_ctx,
		const css_computed_style *style, int width)
{
	css_fixed value = 0;
	css_unit unit = CSS_UNIT_PX;

	css_computed_text_indent(style, &value, &unit);

	if (unit == CSS_UNIT_PCT) {
		return FPCT_OF_INT_TOINT(value, width);
	} else if (unit == CSS_UNIT_CALC) {	/* (Zenix patch 0024) */
		return FIXTOINT(css_unit_calc2device_px(style, unit_len_ctx,
				value, width));
	} else {
		return FIXTOINT(css_unit_len2device_px(style, unit_len_ctx,
				value, unit));
	}
}


/* (Zenix patch 0026) Firefox's automatic table layout (its
 * BasicTableLayoutStrategy): share w among the n columns from c0.  kind 0
 * shares a spanning cell's minimum width, 1 its preferred one (each column's
 * share raises out[]); 2 the table's width (the shares are the columns'
 * widths).  The sets of widths, smallest first: every column at its minimum;
 * the percentage columns at their percentages; the columns with a given
 * width at it; every column at its preferred width.  w between two of them
 * goes to the columns that gain, in proportion to the gain; above the last,
 * auto columns grow by their preferred widths, else those with a given
 * width, else percentage ones by their percentages, else all equally. */
static void layout_table_share(struct column *col, unsigned int c0,
		unsigned int n, int w, int kind, int *out)
{
	int g_min = 0, g_pct = 0, g_spec = 0, g_pref = 0;
	int flex_pref = 0, fix_pref = 0, zero = 0, cols = 0, stage, x = 0;
	float tpct = 0, space = 0, basis = 1, acc = 0;
	unsigned int j;

	if (w < 0)
		w = 0;
	for (j = c0; j < c0 + n; j++) {
		struct column *c = &col[j];
		float pct = kind == 0 ? 0 : c->pct;
		if (c->positioned)
			continue;
		cols++;
		g_min += c->min;
		if (pct > 0) {
			int v = pct * w;
			if (v < c->min)
				v = c->min;
			tpct += pct;
			g_pct += v;
			g_pref += v;
		} else {
			g_pref += c->max;
			g_pct += c->min;
			if (c->spec) {
				g_spec += c->max - c->min;
				fix_pref += c->max;
			} else if (c->max == 0)
				zero++;
			else
				flex_pref += c->max;
		}
	}
	g_spec += g_pct;
	if (w < g_pref) {
		if (w <= g_min)
			stage = 0;
		else if (w < g_pct)
			stage = 1, space = w - g_min, basis = g_pct - g_min;
		else if (w < g_spec)
			stage = 2, space = w - g_pct, basis = g_spec - g_pct;
		else
			stage = 3, space = w - g_spec, basis = g_pref - g_spec;
	} else {
		space = w - g_pref;
		stage = flex_pref ? 4 : zero ? 5 : fix_pref ? 6 :
				tpct > 0 ? 7 : 8;
	}
	if (basis <= 0)
		basis = 1;
	for (j = c0; j < c0 + n; j++) {
		struct column *c = &col[j];
		float pct = kind == 0 ? 0 : c->pct, v;
		int pv = 0, r;

		if (c->positioned) {
			if (kind == 2)
				c->width = 0;
			continue;
		}
		if (pct > 0) {
			pv = pct * w;
			if (pv < c->min)
				pv = c->min;
		}
		v = pct > 0 ? pv : c->max;
		if (stage == 0)
			v = c->min;
		else if (stage == 1)
			v = pct > 0 ? c->min + (pv - c->min) * space / basis :
					c->min;
		else if (stage == 2 && pct == 0)
			v = c->spec ? c->min + (c->max - c->min) * space /
					basis : c->min;
		else if (stage == 3 && pct == 0 && !c->spec)
			v = c->min + (c->max - c->min) * space / basis;
		else if (stage == 4 && pct == 0 && !c->spec)
			v += space * c->max / flex_pref;
		else if (stage == 5 && pct == 0 && !c->spec && c->max == 0)
			v += space / zero;
		else if (stage == 6 && pct == 0)
			v += space * c->max / fix_pref;
		else if (stage == 7 && pct > 0)
			v += space * pct / tpct;
		else if (stage == 8)
			v += space / cols;
		acc += v;
		r = (int) (acc + 0.5f) - x;	/* (the sum stays exact) */
		x += r;
		if (kind == 2)
			c->width = r;
		else if (out[j] < r)
			out[j] = r;
	}
}

/* (Zenix patch 0026) the columns' minimum (*tmin) and preferred widths in
 * all; the preferred one large enough for each percentage column's share */
static int layout_table_pref(struct column *col, unsigned int n, int *tmin)
{
	int rest = 0, need = 0, max = 0;
	float tp = 0;
	unsigned int i;

	*tmin = 0;
	for (i = 0; i != n; i++) {
		if (col[i].positioned)
			continue;
		*tmin += col[i].min;
		max += col[i].max;
		tp += col[i].pct;
		if (col[i].pct > 0) {
			int v = col[i].max / col[i].pct;
			if (need < v)
				need = v;
		} else
			rest += col[i].max;
	}
	if (tp > 0 && tp < 1 && need < rest / (1 - tp))
		need = rest / (1 - tp);
	else if (tp >= 1 && rest)
		need = 1000000;
	return max < need ? need : max;
}

/* (Zenix patch 0026) a given width (in pixels, a cell's as its border box)
 * or -1; a percentage given as 0 to 1 in *pct */
static int layout_table_given(const css_computed_style *style,
		const html_content *content, bool cell, float *pct)
{
	css_fixed v = 0;
	css_unit u = CSS_UNIT_PX;
	int w, fixed = 0;
	float frac = 0;

	*pct = 0;
	if (css_computed_width(style, &v, &u) != CSS_WIDTH_SET ||
			u == CSS_UNIT_CALC)
		return -1;
	if (u == CSS_UNIT_PCT) {
		*pct = FIXTOFLT(v) / 100;
		return -1;
	}
	w = FIXTOINT(css_unit_len2device_px(style, &content->unit_len_ctx,
			v, u));
	if (cell && css_computed_box_sizing(style) !=
			CSS_BOX_SIZING_BORDER_BOX) {
		calculate_mbp_width(&content->unit_len_ctx, style, LEFT,
				false, true, true, &fixed, &frac);
		calculate_mbp_width(&content->unit_len_ctx, style, RIGHT,
				false, true, true, &fixed, &frac);
	}
	w += fixed;
	return w < 0 ? 0 : w;
}

/* (Zenix patch 0026) a cell's or <col>'s widths into its column
 * (Firefox's nsTableColFrame::AddCoords: once a given width came, the
 * preferred width is the largest given one, or a minimum) */
static void layout_table_col_add(struct column *c, int min, int pref,
		bool spec, float pct)
{
	if (spec && !c->spec) {
		c->max = c->min;
		c->spec = true;
	}
	if (!spec && c->spec)
		pref = min;
	if (c->min < min)
		c->min = min;
	if (c->max < pref)
		c->max = pref;
	if (c->max < c->min)
		c->max = c->min;
	if (c->pct < pct)
		c->pct = pct;
}

/* (Zenix patch 0026) one <col>'s (or a <colgroup>'s without <col>s) widths
 * into the columns it spans; its style is given back */
static void layout_table_col1(const html_content *content, struct column *col,
		unsigned int *i, unsigned int columns, dom_node *e,
		dom_string *span_name, css_select_results *cs)
{
	dom_string *sv = NULL;
	unsigned int sp = 1, m;
	float pct;
	int w;

	if (dom_element_get_attribute(e, span_name, &sv) == DOM_NO_ERR && sv) {
		sp = atoi(dom_string_data(sv));
		dom_string_unref(sv);
		if (sp < 1 || sp > 1000)
			sp = 1;
	}
	if (cs != NULL && cs->styles[CSS_PSEUDO_ELEMENT_NONE] != NULL) {
		w = layout_table_given(cs->styles[CSS_PSEUDO_ELEMENT_NONE],
				content, false, &pct);
		for (m = 0; m != sp && *i + m < columns; m++)
			layout_table_col_add(&col[*i + m], 0, w < 0 ? 0 : w,
					w >= 0, pct);
	}
	*i += sp;
}

/* (Zenix patch 0026) the element's tag if an element, else UNKNOWN */
static dom_html_element_type layout_tag(dom_node *n)
{
	dom_html_element_type t;
	dom_node_type nt;

	if (dom_node_get_node_type(n, &nt) != DOM_NO_ERR ||
			nt != DOM_ELEMENT_NODE ||
			dom_html_element_get_tag_type(n, &t) != DOM_NO_ERR)
		return DOM_HTML_ELEMENT_TYPE__UNKNOWN;
	return t;
}

/* (Zenix patch 0026) the widths of the table's <col>s and <colgroup>s */
static void layout_table_cols(struct box *table, const html_content *content,
		struct column *col)
{
	html_content *c = (html_content *) content;
	dom_node *n = NULL, *next, *k, *kn;
	dom_string *span_name = NULL;
	unsigned int i = 0;

	if (table->node == NULL || dom_string_create((const uint8_t *) "span",
			4, &span_name) != DOM_NO_ERR)
		return;
	dom_node_get_first_child(table->node, &n);
	while (n != NULL) {
		dom_html_element_type t = layout_tag(n);
		css_select_results *gs, *cs;

		/* (styled once already: the box tree's construction) */
		if (t == DOM_HTML_ELEMENT_TYPE_COL ||
				t == DOM_HTML_ELEMENT_TYPE_COLGROUP)
			nscss_invalidate_node_data(n);
		if (i < table->columns && t == DOM_HTML_ELEMENT_TYPE_COL) {
			cs = box_style_of(c, table->style, n);
			layout_table_col1(content, col, &i, table->columns, n,
					span_name, cs);
			if (cs)
				css_select_results_destroy(cs);
		} else if (i < table->columns &&
				t == DOM_HTML_ELEMENT_TYPE_COLGROUP) {
			bool found = false;
			gs = box_style_of(c, table->style, n);
			k = NULL;
			dom_node_get_first_child(n, &k);
			for (; k != NULL; k = kn) {
				if (gs && layout_tag(k) ==
						DOM_HTML_ELEMENT_TYPE_COL) {
					cs = box_style_of(c, gs->styles[
						CSS_PSEUDO_ELEMENT_NONE], k);
					layout_table_col1(content, col, &i,
						table->columns, k, span_name,
						cs);
					if (cs)
						css_select_results_destroy(cs);
					found = true;
				}
				kn = NULL;
				dom_node_get_next_sibling(k, &kn);
				dom_node_unref(k);
			}
			if (!found)
				layout_table_col1(content, col, &i,
						table->columns, n, span_name, gs);
			if (gs)
				css_select_results_destroy(gs);
		}
		next = NULL;
		dom_node_get_next_sibling(n, &next);
		dom_node_unref(n);
		n = next;
	}
	dom_string_unref(span_name);
}

/* (Zenix patch 0026) a line may break after text[i]: a hyphen between
 * letters (not before a digit), a slash before a letter or digit (not in
 * "//"), as Firefox's line breaker; the front ends' split does the same */
static bool layout_break_after(const char *t, size_t n, size_t i)
{
	unsigned char c = t[i], p, x;

	if (i == 0 || i + 1 >= n || (c != '-' && c != '/'))
		return false;
	p = t[i - 1];
	x = t[i + 1];
	if (c == '-')
		return (p >= 0x80 || ((p | 32) >= 'a' && (p | 32) <= 'z')) &&
				x != ' ' && x != '-' && !(x >= '0' && x <= '9');
	return p != '/' && p != ' ' && (x >= 0x80 || (x >= '0' && x <= '9') ||
			((x | 32) >= 'a' && (x | 32) <= 'z'));
}

/* (Zenix patch 0026) how a word that does not fit may break: 0 not at all,
 * 1 anywhere (overflow-wrap: break-word), 2 anywhere and its minimum width
 * is a character's (word-break: break-all, break-word; overflow-wrap:
 * anywhere) */
static int layout_wrap_anywhere(const css_computed_style *s)
{
	lwc_string *wb, *ow;

	if (s == NULL)
		return 0;
	wb = css_computed_zx(s, CSS_ZX_WORD_BREAK);
	ow = css_computed_zx(s, CSS_ZX_OVERFLOW_WRAP);
	if (wb != NULL && (!strcasecmp(lwc_string_data(wb), "break-all") ||
			!strcasecmp(lwc_string_data(wb), "break-word")))
		return 2;
	if (ow != NULL && !strcasecmp(lwc_string_data(ow), "anywhere"))
		return 2;
	return ow != NULL && !strcasecmp(lwc_string_data(ow), "break-word");
}

/* (Zenix patch 0032) the space after an inline block or a replaced box (a
 * picture, a checkbox): white space after one is kept on it (box_construct.c),
 * and upstream dropped it; measured in the surrounding text's font */
static int layout_atomic_space(const css_unit_ctx *uc,
		const struct gui_layout_table *font_func, struct box *b)
{
	if (b->space == UNKNOWN_WIDTH) {
		plot_font_style_t fs;
		const css_computed_style *st = b->parent && b->parent->parent &&
			b->parent->parent->style ? b->parent->parent->style :
			b->style;
		b->space = 0;
		if (st == NULL)
			return 0;
		font_plot_style_from_css(uc, st, &fs);
		font_func->width(&fs, " ", 1, &b->space);
	}
	return b->space;
}

/* (Zenix patch 0026) the bytes of text (at most len) that fit in w pixels
 * (*fw their width), at least one character; a soft hyphen's break counts
 * its hyphen ("-") */
static size_t layout_fit_chars(const struct gui_layout_table *font_func,
		const plot_font_style_t *fstyle, const char *text, size_t len,
		int w, int *fw)
{
	size_t p = 0;
	int px = 0;

	font_func->position(fstyle, text, len, w, &p, &px);
	if (p > len)
		p = len;
	while (p > 0) {
		font_func->width(fstyle, text, p, &px);
		if (px <= w)
			break;
		p = utf8_prev(text, p);
	}
	if (p == 0) {
		p = utf8_next(text, len, 0);
		font_func->width(fstyle, text, p, &px);
	}
	*fw = px;
	return p;
}

/* (Zenix patch 0026) the last soft hyphen (U+00AD) of the word at
 * text[from..] where the text up to it and a "-" fit in w: the length to
 * just after it (*fw: the width, the hyphen's included), else 0 */
static size_t layout_shy_fit(const struct gui_layout_table *font_func,
		const plot_font_style_t *fstyle, const char *text, size_t len,
		size_t from, int w, int *fw)
{
	size_t e = from, q, best = 0;
	int hw = 0, tw = 0;

	while (e < len && text[e] != ' ')
		e++;
	for (q = from; q + 1 < e; q++)
		if ((unsigned char) text[q] == 0xC2 &&
				(unsigned char) text[q + 1] == 0xAD) {
			if (hw == 0)
				font_func->width(fstyle, "-", 1, &hw);
			font_func->width(fstyle, text, q + 2, &tw);
			if (tw + hw > w)
				break;
			best = q + 2;
			*fw = tw + hw;
		}
	return best;
}

/* (Zenix patch 0027) a <canvas> drawn by script: its width and height
 * attributes (300 x 150 without them) are its intrinsic size, kept in ratio
 * when CSS gives one dimension, as Firefox does (they were presentational
 * hints: width: 160px made a 320 x 256 canvas 160 x 256) */
static bool layout_is_canvas(const struct box *b)
{
	dom_html_element_type t;
	return (b->flags & REPLACE_DIM) && b->node != NULL && b->gadget == NULL &&
			dom_html_element_get_tag_type(b->node, &t) == DOM_NO_ERR &&
			t == DOM_HTML_ELEMENT_TYPE_CANVAS;
}
static int layout_canvas_attr(const struct box *b, dom_string *name, int dflt)
{
	dom_string *v = NULL;
	int n = dflt;
	if (dom_element_get_attribute(b->node, name, &v) == DOM_NO_ERR && v) {
		const char *s = dom_string_data(v);
		if (*s >= '0' && *s <= '9')
			n = atoi(s);
		dom_string_unref(v);
	}
	return n < 0 ? 0 : n;
}
static void layout_canvas_dimensions(const struct box *b, int *width,
		int *height, int min_width, int max_width, int min_height,
		int max_height)
{
	int iw = layout_canvas_attr(b, corestring_dom_width, 300);
	int ih = layout_canvas_attr(b, corestring_dom_height, 150);
	if (*width == AUTO && *height == AUTO) {
		*width = iw;
		*height = ih;
		if (min_width > 0 && *width < min_width) *width = min_width;
		if (max_width >= 0 && *width > max_width) *width = max_width;
		if (*width != iw && iw > 0)
			*height = (int) ((long) *width * ih / iw);
	} else if (*width == AUTO) {
		*width = ih > 0 ? (int) ((long) *height * iw / ih) : iw;
		if (min_width > 0 && *width < min_width) *width = min_width;
		if (max_width >= 0 && *width > max_width) *width = max_width;
	} else if (*height == AUTO) {
		if (min_width > 0 && *width < min_width) *width = min_width;
		if (max_width >= 0 && *width > max_width) *width = max_width;
		*height = iw > 0 ? (int) ((long) *width * ih / iw) : ih;
	}
	if (min_height > 0 && *height < min_height) *height = min_height;
	if (max_height >= 0 && *height > max_height) *height = max_height;
}

/**
 * Calculate minimum and maximum width of a table.
 *
 * \param table box of type TABLE
 * \param font_func Font functions
 * \param content  The HTML content we are laying out.
 * \post  table->min_width and table->max_width filled in,
 *        0 <= table->min_width <= table->max_width
 */
static void layout_minmax_table(struct box *table,
		const struct gui_layout_table *font_func,
		const html_content *content)
{
	unsigned int i, j;
	int border_spacing_h = 0;
	int table_min = 0, table_max = 0;
	int extra_fixed = 0;
	float extra_frac = 0;
	struct column *col;
	struct box *row_group, *row, *cell;
	enum css_width_e wtype;
	css_fixed value = 0;
	css_unit unit = CSS_UNIT_PX;

	/* check if the widths have already been calculated */
	if (table->max_width != UNKNOWN_MAX_WIDTH)
		return;

	if (table_calculate_column_types(&content->unit_len_ctx, table) == false) {
		NSLOG(netsurf, ERROR,
				"Could not establish table column types.");
		return;
	}
	col = table->col;

	/* (Zenix patch 0026) the columns' minimum and preferred widths,
	 * given widths and percentages, as Firefox finds them: <col>s first,
	 * then cells of one column, then spanning cells by their span */
	for (i = 0; i != table->columns; i++) {
		col[i].min = col[i].max = 0;
		col[i].spec = false;
		col[i].pct = 0;
	}

	/* border-spacing is used in the separated borders model */
	if (css_computed_border_collapse(table->style) ==
			CSS_BORDER_COLLAPSE_SEPARATE) {
		css_fixed h = 0, v = 0;
		css_unit hu = CSS_UNIT_PX, vu = CSS_UNIT_PX;

		css_computed_border_spacing(table->style, &h, &hu, &v, &vu);

		border_spacing_h = FIXTOINT(css_unit_len2device_px(
				table->style,
				&content->unit_len_ctx,
				h, hu));
	}

	layout_table_cols(table, content, col);
	{
	unsigned int span, more = 1;
	int *smin = malloc(2 * table->columns * sizeof smin[0]);
	int *spref = smin + table->columns;
	float tp = 0;

	for (span = 1; more && (span == 1 || smin); span++) {
		more = 0;
		if (span > 1)
			memset(smin, 0, 2 * table->columns * sizeof smin[0]);
		for (row_group = table->children; row_group;
				row_group = row_group->next)
		for (row = row_group->children; row; row = row->next)
		for (cell = row->children; cell; cell = cell->next) {
			float pct;
			int spec, pref, inner;

			assert(cell->type == BOX_TABLE_CELL);
			assert(cell->style);
			assert(cell->columns != 0);
			if (cell->columns > span)
				more = 1;
			if (cell->columns != span)
				continue;
			layout_minmax_block(cell, font_func, content);
			i = cell->start_column;
			spec = layout_table_given(cell->style, content, true,
					&pct);
			pref = cell->max_width;
			if (spec >= 0)
				pref = spec < cell->min_width ?
						cell->min_width : spec;
			if (span == 1) {
				if (col[i].positioned)
					continue;
				layout_table_col_add(&col[i], cell->min_width,
						pref, spec >= 0, pct);
				continue;
			}
			inner = (span - 1) * border_spacing_h;
			layout_table_share(col, i, span, cell->min_width -
					inner, 0, smin);
			layout_table_share(col, i, span, pref - inner, 1,
					spref);
			if (pct > 0) {
				/* the percentage the spanned columns lack,
				 * to those without one, by their widths */
				float have = 0;
				int sum = 0, none = 0;
				for (j = i; j != i + span; j++) {
					have += col[j].pct;
					if (col[j].pct == 0)
						sum += col[j].max, none++;
				}
				for (j = i; none && pct > have &&
						j != i + span; j++)
					if (col[j].pct == 0)
						col[j].pct = (pct - have) *
							(sum ? (float) col[j].max /
							sum : 1.0f / none);
			}
		}
		for (i = 0; span > 1 && i != table->columns; i++) {
			if (col[i].min < smin[i])
				col[i].min = smin[i];
			if (col[i].max < spref[i])
				col[i].max = spref[i];
			if (col[i].max < col[i].min)
				col[i].max = col[i].min;
		}
	}
	free(smin);

	/* percentages above 100 % in all are cut */
	for (i = 0; i != table->columns; i++) {
		if (tp + col[i].pct > 1)
			col[i].pct = 1 - tp;
		tp += col[i].pct;
	}
	table_max = layout_table_pref(col, table->columns, &table_min);
	}

	/* fixed width takes priority, unless it is too narrow */
	wtype = css_computed_width(table->style, &value, &unit);
	if (wtype == CSS_WIDTH_SET && unit != CSS_UNIT_PCT && unit != CSS_UNIT_CALC) {
		int width = FIXTOINT(css_unit_len2device_px(
					table->style,
					&content->unit_len_ctx,
					value, unit));
		if (table_min < width)
			table_min = width;
		if (table_max < width)
			table_max = width;
	}

	/* add margins, border, padding to min, max widths */
	calculate_mbp_width(&content->unit_len_ctx,
			table->style, LEFT, true, true, true,
			&extra_fixed, &extra_frac);
	calculate_mbp_width(&content->unit_len_ctx,
			table->style, RIGHT, true, true, true,
			&extra_fixed, &extra_frac);
	if (extra_fixed < 0)
		extra_fixed = 0;
	if (extra_frac < 0)
		extra_frac = 0;
	if (1.0 <= extra_frac)
		extra_frac = 0.9;
	table->min_width = (table_min + extra_fixed) / (1.0 - extra_frac);
	table->max_width = (table_max + extra_fixed) / (1.0 - extra_frac);
	table->min_width += (table->columns + 1) * border_spacing_h;
	table->max_width += (table->columns + 1) * border_spacing_h;

	assert(0 <= table->min_width && table->min_width <= table->max_width);
}

/**
 * Helper to check if a box has percentage max width.
 *
 * \param[in]  b  Box to check.
 * \return true iff box has percnetage max width.
 */
static inline bool box_has_percentage_max_width(struct box *b)
{
	css_unit unit = CSS_UNIT_PX;
	enum css_max_width_e type;
	css_fixed value = 0;

	assert(b != NULL);

	type = css_computed_max_width(b->style, &value, &unit);
	return ((type == CSS_MAX_WIDTH_SET) && (unit == CSS_UNIT_PCT));
}

/**
 * Calculate minimum and maximum width of a line.
 *
 * \param first       a box in an inline container
 * \param line_min    updated to minimum width of line starting at first
 * \param line_max    updated to maximum width of line starting at first
 * \param first_line  true iff this is the first line in the inline container
 * \param line_has_height  updated to true or false, depending on line
 * \param font_func Font functions.
 * \return  first box in next line, or 0 if no more lines
 * \post  0 <= *line_min <= *line_max
 */
static struct box *
layout_minmax_line(struct box *first,
		   int *line_min,
		   int *line_max,
		   bool first_line,
		   bool *line_has_height,
		   const struct gui_layout_table *font_func,
		   const html_content *content)
{
	int min = 0, max = 0, width, height, fixed;
	float frac;
	size_t i, j;
	struct box *b;
	struct box *block;
	plot_font_style_t fstyle;
	bool no_wrap;

	assert(first->parent);
	assert(first->parent->parent);
	assert(first->parent->parent->style);

	block = first->parent->parent;
	no_wrap = (css_computed_white_space(block->style) ==
			CSS_WHITE_SPACE_NOWRAP ||
			css_computed_white_space(block->style) ==
			CSS_WHITE_SPACE_PRE);

	*line_has_height = false;

	/* corresponds to the pass 1 loop in layout_line() */
	for (b = first; b; b = b->next) {
		enum css_width_e wtype;
		enum css_height_e htype;
		enum css_box_sizing_e bs;
		css_fixed value = 0;
		css_unit unit = CSS_UNIT_PX;

		assert(lh__box_is_inline_content(b));

		NSLOG(layout, DEBUG, "%p: min %i, max %i", b, min, max);

		if (b->type == BOX_BR) {
			b = b->next;
			break;
		}

		if (lh__box_is_float_box(b)) {
			assert(b->children);
			if (b->children->type == BOX_TABLE)
				layout_minmax_table(b->children, font_func,
						content);
			else
				layout_minmax_block(b->children, font_func,
						content);
			b->min_width = b->children->min_width;
			b->max_width = b->children->max_width;
			if (min < b->min_width)
				min = b->min_width;
			max += b->max_width;
			continue;
		}

		if (b->type == BOX_INLINE_BLOCK && b->style != NULL &&
				(css_computed_position(b->style) ==
				CSS_POSITION_ABSOLUTE ||
				css_computed_position(b->style) ==
				CSS_POSITION_FIXED)) {
			/* (Zenix patch 0032) out of the flow: no width in
			 * the line (a badge on a button) */
			layout_minmax_block(b, font_func, content);
			continue;
		}
		if (b->type == BOX_INLINE_BLOCK || b->type == BOX_INLINE_FLEX) {
			layout_minmax_block(b, font_func, content);
			if (min < b->min_width)
				min = b->min_width;
			max += b->max_width;
			if (b->next && b->space)	/* (Zenix patch 0032) */
				max += layout_atomic_space(
						&content->unit_len_ctx,
						font_func, b);

			if (b->flags & HAS_HEIGHT)
				*line_has_height = true;
			continue;
		}

		assert(b->style);
		font_plot_style_from_css(&content->unit_len_ctx, b->style, &fstyle);

		if (b->type == BOX_INLINE && !b->object &&
				!(b->flags & REPLACE_DIM) &&
				!(b->flags & IFRAME)) {
			fixed = frac = 0;
			calculate_mbp_width(&content->unit_len_ctx,
					b->style, LEFT, true, true, true,
					&fixed, &frac);
			if (!b->inline_end)
				calculate_mbp_width(&content->unit_len_ctx,
						b->style, RIGHT,
						true, true, true,
						&fixed, &frac);
			if (0 < fixed)
				max += fixed;
			*line_has_height = true;
			/* \todo  update min width, consider fractional extra */
		} else if (b->type == BOX_INLINE_END) {
			fixed = frac = 0;
			calculate_mbp_width(&content->unit_len_ctx,
					b->inline_end->style, RIGHT,
					true, true, true,
					&fixed, &frac);
			if (0 < fixed)
				max += fixed;

			if (b->next) {
				if (b->space == UNKNOWN_WIDTH) {
					font_func->width(&fstyle, " ", 1,
							 &b->space);
				}
				max += b->space;
			}

			*line_has_height = true;
			continue;
		}

		if (lh__box_is_replace(b) == false) {
			/* inline non-replaced, 10.3.1 and 10.6.1 */
			bool no_wrap_box;
			if (!b->text)
				continue;

			no_wrap_box = (css_computed_white_space(b->style) ==
					CSS_WHITE_SPACE_NOWRAP ||
					css_computed_white_space(b->style) ==
					CSS_WHITE_SPACE_PRE);

			if (b->width == UNKNOWN_WIDTH) {
				/** \todo handle errors */

				/* If it's a select element, we must use the
				 * width of the widest option text */
				if (b->parent->parent->gadget &&
						b->parent->parent->gadget->type
						== GADGET_SELECT) {
					int opt_maxwidth = 0;
					struct form_option *o;

					for (o = b->parent->parent->gadget->
							data.select.items; o;
							o = o->next) {
						int opt_width;
						font_func->width(&fstyle,
								o->text,
								strlen(o->text),
								&opt_width);

						if (opt_maxwidth < opt_width)
							opt_maxwidth =opt_width;
					}

					b->width = opt_maxwidth;
					if (nsoption_bool(core_select_menu))
						b->width += SCROLLBAR_WIDTH;

				} else {
					font_func->width(&fstyle, b->text,
						b->length, &b->width);
					b->flags |= MEASURED;
				}
			}
			max += b->width;
			if (b->next) {
				if (b->space == UNKNOWN_WIDTH) {
					font_func->width(&fstyle, " ", 1,
							 &b->space);
				}
				max += b->space;
			}

			if (no_wrap) {
				/* Don't wrap due to block style,
				 * so min is the same as max */
				min = max;

			} else if (no_wrap_box) {
				/* This inline box can't be wrapped,
				 * for min, consider box's width */
				if (min < b->width)
					min = b->width;

			} else if (b->parent->flags & NEED_MIN) {
				/* If we care what the minimum width is,
				 * calculate it.  (It's only needed if we're
				 * shrinking-to-fit.) */
				/* min = widest single word (Zenix patch
				 * 0026: or character) */
				if (layout_wrap_anywhere(b->style) == 2) {
					for (i = 0; i < b->length; i = j) {
						j = utf8_next(b->text, b->length, i);
						font_func->width(&fstyle, b->text + i,
								j - i, &width);
						if (min < width)
							min = width;
					}
					*line_has_height = true;
					continue;
				}
				i = 0;
				do {
					for (j = i; j != b->length &&
							b->text[j] != ' ' &&
							!layout_break_after(
							b->text, b->length,
							j); j++)
						;
					if (j != b->length && b->text[j] != ' ')
						j++;	/* (the hyphen's) */
					font_func->width(&fstyle, b->text + i,
							 j - i, &width);
					if (min < width)
						min = width;
					i = j + (j != b->length &&
							b->text[j] == ' ');
				} while (j != b->length);
			}

			*line_has_height = true;

			continue;
		}

		/* inline replaced, 10.3.2 and 10.6.2 */
		assert(b->style);

		/* calculate box width */
		wtype = css_computed_width(b->style, &value, &unit);
		bs = css_computed_box_sizing(block->style);
		if (wtype == CSS_WIDTH_SET) {
			if (unit == CSS_UNIT_PCT) {
				width = AUTO;
			} else {
				width = FIXTOINT(css_unit_len2device_px(
						b->style,
						&content->unit_len_ctx,
						value, unit));

				if (bs == CSS_BOX_SIZING_BORDER_BOX) {
					fixed = frac = 0;
					calculate_mbp_width(&content->unit_len_ctx,
							block->style, LEFT,
							false, true, true,
							&fixed, &frac);
					calculate_mbp_width(&content->unit_len_ctx,
							block->style, RIGHT,
							false, true, true,
							&fixed, &frac);
					if (width < fixed) {
						width = fixed;
					}
				}
				if (width < 0)
					width = 0;
			}
		} else {
			width = AUTO;
		}

		/* height */
		htype = css_computed_height(b->style, &value, &unit);
		if (htype == CSS_HEIGHT_SET) {
			height = FIXTOINT(css_unit_len2device_px(
					b->style,
					&content->unit_len_ctx,
					value, unit));
		} else {
			height = AUTO;
		}

		if (b->object || (b->flags & REPLACE_DIM)) {
			if (b->object) {
				int temp_height = height;
				layout_get_object_dimensions(b,
						&width, &temp_height,
						INT_MIN, INT_MAX,
						INT_MIN, INT_MAX);
			} else if (layout_is_canvas(b) && (width == AUTO ||
					height == AUTO)) {
				int temp_height = height;
				if (width != AUTO && width < 0)
					width = AUTO;
				layout_canvas_dimensions(b, &width,
						&temp_height, INT_MIN, -1,
						INT_MIN, -1);
			}

			fixed = frac = 0;
			if (bs == CSS_BOX_SIZING_BORDER_BOX) {
				calculate_mbp_width(&content->unit_len_ctx,
						b->style, LEFT,
						true, false, false,
						&fixed, &frac);
				calculate_mbp_width(&content->unit_len_ctx,
						b->style, RIGHT,
						true, false, false,
						&fixed, &frac);
			} else {
				calculate_mbp_width(&content->unit_len_ctx,
						b->style, LEFT,
						true, true, true,
						&fixed, &frac);
				calculate_mbp_width(&content->unit_len_ctx,
						b->style, RIGHT,
						true, true, true,
						&fixed, &frac);
			}
			if (0 < width + fixed)
				width += fixed;
		} else if (b->flags & IFRAME) {
			/* TODO: handle percentage widths properly */
			if (width == AUTO)
				width = 400;

			fixed = frac = 0;
			if (bs == CSS_BOX_SIZING_BORDER_BOX) {
				calculate_mbp_width(&content->unit_len_ctx,
						b->style, LEFT,
						true, false, false,
						&fixed, &frac);
				calculate_mbp_width(&content->unit_len_ctx,
						b->style, RIGHT,
						true, false, false,
						&fixed, &frac);
			} else {
				calculate_mbp_width(&content->unit_len_ctx,
						b->style, LEFT,
						true, true, true,
						&fixed, &frac);
				calculate_mbp_width(&content->unit_len_ctx,
						b->style, RIGHT,
						true, true, true,
						&fixed, &frac);
			}

			if (0 < width + fixed)
				width += fixed;

		} else {
			/* form control with no object */
			if (width == AUTO)
				width = FIXTOINT(css_unit_len2device_px(
						b->style,
						&content->unit_len_ctx,
						INTTOFIX(1), CSS_UNIT_EM));
		}

		if (min < width && !box_has_percentage_max_width(b))
			min = width;
		if (width > 0)
			max += width;

		*line_has_height = true;
	}

	if (first_line) {
		/* todo: handle percentage values properly */
		/* todo: handle text-indent interaction with floats */
		int text_indent = layout_text_indent(&content->unit_len_ctx,
				first->parent->parent->style, 100);
		min = (min + text_indent < 0) ? 0 : min + text_indent;
		max = (max + text_indent < 0) ? 0 : max + text_indent;
	}

	*line_min = min;
	*line_max = max;

	NSLOG(layout, DEBUG,  "line_min %i, line_max %i", min, max);

	assert(b != first);
	assert(0 <= *line_min);
	assert(*line_min <= *line_max);
	return b;
}


/**
 * Calculate minimum and maximum width of an inline container.
 *
 * \param inline_container  box of type INLINE_CONTAINER
 * \param[out] has_height set to true if container has height
 * \param font_func Font functions.
 * \post  inline_container->min_width and inline_container->max_width filled in,
 *        0 <= inline_container->min_width <= inline_container->max_width
 */
static void
layout_minmax_inline_container(struct box *inline_container,
			       bool *has_height,
			       const struct gui_layout_table *font_func,
			       const html_content *content)
{
	struct box *child;
	int line_min = 0, line_max = 0;
	int min = 0, max = 0;
	bool first_line = true;
	bool line_has_height;

	assert(inline_container->type == BOX_INLINE_CONTAINER);

	/* check if the widths have already been calculated */
	if (inline_container->max_width != UNKNOWN_MAX_WIDTH)
		return;

	*has_height = false;

	for (child = inline_container->children; child; ) {
		child = layout_minmax_line(child, &line_min, &line_max,
				first_line, &line_has_height, font_func,
				content);
		if (min < line_min)
			min = line_min;
		if (max < line_max)
			max = line_max;
		first_line = false;
		*has_height |= line_has_height;
	}

	inline_container->min_width = min;
	inline_container->max_width = max;

	assert(0 <= inline_container->min_width &&
			inline_container->min_width <=
			inline_container->max_width);
}

/**
 * Calculate minimum and maximum width of a block.
 *
 * \param block  box of type BLOCK, INLINE_BLOCK, or TABLE_CELL
 * \param font_func font functions
 * \param content The HTML content being layed out.
 * \post  block->min_width and block->max_width filled in,
 *        0 <= block->min_width <= block->max_width
 */
static void layout_minmax_block(
		struct box *block,
		const struct gui_layout_table *font_func,
		const html_content *content)
{
	struct box *child;
	int min = 0, max = 0;
	int extra_fixed = 0;
	float extra_frac = 0;
	enum css_width_e wtype = CSS_WIDTH_AUTO;
	css_fixed width = 0;
	css_unit wunit = CSS_UNIT_PX;
	enum css_height_e htype = CSS_HEIGHT_AUTO;
	css_fixed height = 0;
	css_unit hunit = CSS_UNIT_PX;
	enum css_box_sizing_e bs = CSS_BOX_SIZING_CONTENT_BOX;
	bool using_min_border_box = false;
	bool using_max_border_box = false;
	bool child_has_height = false;

	assert(block->type == BOX_BLOCK ||
			block->type == BOX_FLEX ||
			block->type == BOX_INLINE_FLEX ||
			block->type == BOX_INLINE_BLOCK ||
			block->type == BOX_TABLE_CELL);

	/* check if the widths have already been calculated */
	if (block->max_width != UNKNOWN_MAX_WIDTH)
		return;

	if (block->style != NULL) {
		wtype = css_computed_width(block->style, &width, &wunit);
		htype = css_computed_height(block->style, &height, &hunit);
		bs = css_computed_box_sizing(block->style);
	}

	/* set whether the minimum width is of any interest for this box */
	if (((block->parent && lh__box_is_float_box(block->parent)) ||
			block->type == BOX_INLINE_BLOCK ||
			block->type == BOX_INLINE_FLEX) &&
			wtype != CSS_WIDTH_SET) {
		/* box shrinks to fit; need minimum width */
		block->flags |= NEED_MIN;
	} else if (block->type == BOX_TABLE_CELL) {
		/* box shrinks to fit; need minimum width */
		block->flags |= NEED_MIN;
	} else if (block->parent && (block->parent->flags & NEED_MIN) &&
			wtype != CSS_WIDTH_SET) {
		/* box inside shrink-to-fit context; need minimum width */
		block->flags |= NEED_MIN;
	} else if (block->parent && (block->parent->type == BOX_FLEX)) {
		/* box is flex item */
		block->flags |= NEED_MIN;
	}

	if (block->gadget && (block->gadget->type == GADGET_TEXTBOX ||
			block->gadget->type == GADGET_PASSWORD ||
			block->gadget->type == GADGET_FILE ||
			block->gadget->type == GADGET_TEXTAREA) &&
			block->style && wtype == CSS_WIDTH_AUTO) {
		css_fixed size = INTTOFIX(13);
		css_unit unit = CSS_UNIT_EM;

		min = max = FIXTOINT(css_unit_len2device_px(block->style,
				&content->unit_len_ctx, size, unit));
		if (block->gadget->type != GADGET_FILE &&
		    block->gadget->type != GADGET_TEXTAREA)
			min = max = layout_input_width(block,
					&content->unit_len_ctx);
		if (block->gadget->type == GADGET_TEXTAREA) {
			int h = 0;		/* (patch 0031: its cols) */
			min = AUTO;
			layout_textarea_size(block, &content->unit_len_ctx,
					&min, &h);
			max = min;
		}

		block->flags |= HAS_HEIGHT;
	}

	if (block->gadget && (block->gadget->type == GADGET_RADIO ||
			block->gadget->type == GADGET_CHECKBOX) &&
			block->style && wtype == CSS_WIDTH_AUTO) {
		css_fixed size = INTTOFIX(1);
		css_unit unit = CSS_UNIT_EM;

		/* form checkbox or radio button
		 * if width is AUTO, set it to 1em */
		min = max = FIXTOINT(css_unit_len2device_px(block->style,
				&content->unit_len_ctx, size, unit));

		block->flags |= HAS_HEIGHT;
	}

	if (layout_is_canvas(block)) {
		int w = AUTO, h = AUTO;
		css_fixed v = 0;
		css_unit u = CSS_UNIT_PX;
		if (wtype == CSS_WIDTH_SET && wunit != CSS_UNIT_PCT &&
				wunit != CSS_UNIT_CALC)
			w = FIXTOINT(css_unit_len2device_px(block->style,
					&content->unit_len_ctx, width, wunit));
		if (htype == CSS_HEIGHT_SET && hunit != CSS_UNIT_PCT &&
				hunit != CSS_UNIT_CALC)
			h = FIXTOINT(css_unit_len2device_px(block->style,
					&content->unit_len_ctx, height, hunit));
		(void) v; (void) u;
		layout_canvas_dimensions(block, &w, &h, INT_MIN, -1, INT_MIN, -1);
		min = max = w;
		block->flags |= HAS_HEIGHT;
	} else if (block->object) {
		if (content_get_type(block->object) == CONTENT_HTML) {
			layout_minmax_block(html_get_box_tree(block->object),
					font_func, content);
			min = html_get_box_tree(block->object)->min_width;
			max = html_get_box_tree(block->object)->max_width;
		} else {
			/* (Zenix patch 0033) a given width, or a given
			 * height and the picture's ratio (a logo with
			 * width="707" height="192" sized by class to 32
			 * pixels high and width: auto, in a flex row) */
			int w = AUTO, h = AUTO;
			if (wtype == CSS_WIDTH_SET && wunit != CSS_UNIT_PCT &&
					wunit != CSS_UNIT_CALC)
				w = FIXTOINT(css_unit_len2device_px(
						block->style,
						&content->unit_len_ctx,
						width, wunit));
			if (htype == CSS_HEIGHT_SET &&
					hunit != CSS_UNIT_PCT &&
					hunit != CSS_UNIT_CALC)
				h = FIXTOINT(css_unit_len2device_px(
						block->style,
						&content->unit_len_ctx,
						height, hunit));
			if (w == AUTO && h == AUTO)
				w = content_get_width(block->object);
			else
				layout_get_object_dimensions(block, &w, &h,
						INT_MIN, INT_MAX,
						INT_MIN, INT_MAX);
			min = max = w;
		}

		block->flags |= HAS_HEIGHT;
	} else if (block->flags & IFRAME) {
		/** \todo do we need to know the min/max width of the iframe's
		 * content? */
		block->flags |= HAS_HEIGHT;
	} else {
		/* recurse through children */
		for (child = block->children; child; child = child->next) {
			switch (child->type) {
			case BOX_FLEX:
			case BOX_BLOCK:
				layout_minmax_block(child, font_func,
						content);
				if (child->flags & HAS_HEIGHT)
					child_has_height = true;
				break;
			case BOX_INLINE_CONTAINER:
				if (block->flags & NEED_MIN)
					child->flags |= NEED_MIN;

				layout_minmax_inline_container(child,
						&child_has_height, font_func,
						content);
				if (child_has_height &&
						child ==
						child->parent->children) {
					block->flags |= MAKE_HEIGHT;
				}
				break;
			case BOX_TABLE:
				layout_minmax_table(child, font_func,
						content);
				/* todo: fix for zero height tables */
				child_has_height = true;
				child->flags |= MAKE_HEIGHT;
				break;
			default:
				assert(0);
			}
			assert(child->max_width != UNKNOWN_MAX_WIDTH);

			if (child->style &&
					(css_computed_position(child->style) ==
							CSS_POSITION_ABSOLUTE ||
					css_computed_position(child->style) ==
							CSS_POSITION_FIXED)) {
				/* This child is positioned out of normal flow,
				 * so it will have no affect on width */
				continue;
			}

			if (lh__box_is_flex_container(block) &&
			    lh__flex_main_is_horizontal(block)) {
				if (block->style != NULL &&
				    css_computed_flex_wrap(block->style) ==
						CSS_FLEX_WRAP_NOWRAP) {
					min += child->min_width;
				} else {
					if (min < child->min_width)
						min = child->min_width;
				}
				max += child->max_width;

			} else {
				if (min < child->min_width)
					min = child->min_width;
				if (max < child->max_width)
					max = child->max_width;
			}

			if (child_has_height)
				block->flags |= HAS_HEIGHT;
		}

		/* (Zenix patch 0017: a flex row's gaps belong to its widths,
		 * or a shrink-to-fit flex box is too narrow by them and its
		 * last item wraps: "12,345.6 kr" on two lines) */
		if (lh__box_is_flex_container(block) &&
				lh__flex_main_is_horizontal(block) &&
				block->style != NULL) {
			css_fixed len = 0;
			css_unit unit = CSS_UNIT_PX;
			int n = 0, gap = 0;
			if (css_computed_column_gap(block->style, &len, &unit) ==
					CSS_COLUMN_GAP_SET &&
					unit != CSS_UNIT_PCT && unit != CSS_UNIT_CALC)
				gap = FIXTOINT(css_unit_len2device_px(
						block->style,
						&content->unit_len_ctx,
						len, unit));
			for (child = block->children; child;
					child = child->next)
				if (!child->style ||
						(css_computed_position(
						child->style) !=
						CSS_POSITION_ABSOLUTE &&
						css_computed_position(
						child->style) !=
						CSS_POSITION_FIXED))
					n++;
			if (gap > 0 && n > 1) {
				max += gap * (n - 1);
				if (css_computed_flex_wrap(block->style) ==
						CSS_FLEX_WRAP_NOWRAP)
					min += gap * (n - 1);
			}
		}
	}

	if (max < min) {
		box_dump(stderr, block, 0, true);
		assert(0);
	}

	/* (Zenix patch 0035) a flex item's given width is its contribution
	 * too while its flex-basis is auto (the width is then its basis): an
	 * <object> of 120 x 120 pixels whose picture is missing counted 0 in
	 * its row, so the heading beside it wrapped word by word */
	if (block->type != BOX_TABLE_CELL && lh__box_is_flex_item(block) &&
			wtype == CSS_WIDTH_SET && wunit != CSS_UNIT_PCT &&
			wunit != CSS_UNIT_CALC && block->style != NULL) {
		css_fixed bl = 0;
		css_unit bu = CSS_UNIT_PX;
		if (css_computed_flex_basis(block->style, &bl, &bu) ==
				CSS_FLEX_BASIS_AUTO) {
			/* (its minimum: the smaller of the two, as CSS's
			 * automatic minimum of a flex item) */
			max = FIXTOINT(css_unit_len2device_px(block->style,
					&content->unit_len_ctx, width, wunit));
			if (min > max)
				min = max;
			using_max_border_box = bs == CSS_BOX_SIZING_BORDER_BOX;
			using_min_border_box = using_max_border_box;
		}
	}

	/* fixed width takes priority */
	if (block->type != BOX_TABLE_CELL && !lh__box_is_flex_item(block)) {
		bool border_box = bs == CSS_BOX_SIZING_BORDER_BOX;
		enum css_max_width_e max_type;
		enum css_min_width_e min_type;
		css_unit unit = CSS_UNIT_PX;
		css_fixed value = 0;

		if (wtype == CSS_WIDTH_SET && wunit != CSS_UNIT_PCT && wunit != CSS_UNIT_CALC) {
			min = max = FIXTOINT(
					css_unit_len2device_px(block->style,
					&content->unit_len_ctx, width, wunit));
			using_max_border_box = border_box;
			using_min_border_box = border_box;
		}

		min_type = css_computed_min_width(block->style, &value, &unit);
		if (min_type == CSS_MIN_WIDTH_SET && unit != CSS_UNIT_PCT && unit != CSS_UNIT_CALC) {
			int val = FIXTOINT(css_unit_len2device_px(block->style,
					&content->unit_len_ctx, value, unit));

			if (min < val) {
				min = val;
				using_min_border_box = border_box;
			}
		}

		max_type = css_computed_max_width(block->style, &value, &unit);
		if (max_type == CSS_MAX_WIDTH_SET && unit != CSS_UNIT_PCT && unit != CSS_UNIT_CALC) {
			int val = FIXTOINT(css_unit_len2device_px(block->style,
					&content->unit_len_ctx, value, unit));

			if (val >= 0 && max > val) {
				max = val;
				using_max_border_box = border_box;
			}
		}
	}

	if (htype == CSS_HEIGHT_SET && hunit != CSS_UNIT_PCT &&
			height > INTTOFIX(0)) {
		block->flags |= MAKE_HEIGHT;
		block->flags |= HAS_HEIGHT;
	}

	/* add margins, border, padding to min, max widths */
	/* Note: we don't know available width here so percentage margin
	 * and paddings are wrong. */
	calculate_mbp_width(&content->unit_len_ctx, block->style, LEFT,
			false, true, true, &extra_fixed, &extra_frac);
	calculate_mbp_width(&content->unit_len_ctx, block->style, RIGHT,
			false, true, true, &extra_fixed, &extra_frac);

	if (using_max_border_box) {
		max -= extra_fixed;
		max = max(max, 0);
	}

	if (using_min_border_box) {
		min -= extra_fixed;
		min = max(min, 0);
	}

	if (max < min) {
		min = max;
	}

	calculate_mbp_width(&content->unit_len_ctx, block->style, LEFT,
			true, false, false, &extra_fixed, &extra_frac);
	calculate_mbp_width(&content->unit_len_ctx, block->style, RIGHT,
			true, false, false, &extra_fixed, &extra_frac);

	if (extra_fixed < 0)
		extra_fixed = 0;
	if (extra_frac < 0)
		extra_frac = 0;
	if (1.0 <= extra_frac)
		extra_frac = 0.9;
	if (block->style != NULL &&
			(css_computed_float(block->style) == CSS_FLOAT_LEFT ||
			css_computed_float(block->style) == CSS_FLOAT_RIGHT)) {
		/* floated boxs */
		block->min_width = min + extra_fixed;
		block->max_width = max + extra_fixed;
	} else {
		/* not floated */
		block->min_width = (min + extra_fixed) / (1.0 - extra_frac);
		block->max_width = (max + extra_fixed) / (1.0 - extra_frac);
	}

	assert(0 <= block->min_width);
	assert(block->min_width <= block->max_width);
}


static bool layout_ic_floats_only(const struct box *box);
/* (Zenix patch 0032) whether a block's first child in the flow (lines of
 * floats only skipped) clears: its top margin does not collapse with it */
static bool layout_first_inflow_clears(const struct box *box)
{
	const struct box *c;
	for (c = box->children; c != NULL; c = c->next) {
		if (layout_ic_floats_only(c))
			continue;
		return c->type == BOX_BLOCK && c->style != NULL &&
			css_computed_clear(c->style) != CSS_CLEAR_NONE &&
			c != box->children;
	}
	return false;
}

/* (Zenix patch 0032) an inline container holding only floats: it makes no
 * line, so margins collapse through it (CSS 2.1 8.3.1, 9.4.2) */
static bool layout_ic_floats_only(const struct box *box)
{
	const struct box *c;
	if (box->type != BOX_INLINE_CONTAINER || box->children == NULL)
		return false;
	for (c = box->children; c != NULL; c = c->next)
		if (!lh__box_is_float_box(c))
			return false;
	return true;
}

/**
 * Find next block that current margin collapses to.
 *
 * \param  unit_len_ctx  Length conversion context
 * \param  box    box to start tree-order search from (top margin is included)
 * \param  block  box responsible for current block fromatting context
 * \param  viewport_height  height of viewport in px
 * \param  max_pos_margin  updated to to maximum positive margin encountered
 * \param  max_neg_margin  updated to to maximum negative margin encountered
 * \return  next box that current margin collapses to, or NULL if none.
 */
static struct box*
layout_next_margin_block(const css_unit_ctx *unit_len_ctx,
			 struct box *box,
			 struct box *block,
			 int viewport_height,
			 int *max_pos_margin,
			 int *max_neg_margin)
{
	assert(block != NULL);

	while (box != NULL) {

		if (box->type == BOX_INLINE_CONTAINER || (box->style &&
				(css_computed_position(box->style) !=
					CSS_POSITION_ABSOLUTE &&
				 css_computed_position(box->style) !=
					CSS_POSITION_FIXED))) {
			/* Not positioned */

			/* Get margins */
			if (box->style) {
				layout_find_dimensions(unit_len_ctx,
						box->parent->width,
						viewport_height, box,
						box->style,
						NULL, NULL, NULL, NULL,
						NULL, NULL, box->margin,
						box->padding, box->border);

				/* Apply top margin */
				if (*max_pos_margin < box->margin[TOP])
					*max_pos_margin = box->margin[TOP];
				else if (*max_neg_margin < -box->margin[TOP])
					*max_neg_margin = -box->margin[TOP];
			}

			/* Check whether box is the box current margin collapses
			 * to */
			/* (Zenix: and a flex box, whose margins never
			 * collapse with its items; without it the margin
			 * collapsed to a later box and a flex box's own
			 * margins were lost) */
			if (box->flags & MAKE_HEIGHT ||
					box->type == BOX_FLEX ||
					layout_is_canvas(box) ||	/* (patch 0027) */
					(box->type == BOX_BLOCK &&	/* (patch 0032: */
					 lh__box_is_replace(box)) ||	/* a picture) */
					(box->type == BOX_BLOCK &&
					 layout_first_inflow_clears(box)) ||
					(box->type == BOX_BLOCK && box->style &&
					 css_computed_clear(box->style) !=
					 CSS_CLEAR_NONE) ||	/* (patch 0032) */
					/* (patch 0032: no collapse with a first child
					 * that has clearance: a clearfix) */
					box->border[TOP].width ||
					box->padding[TOP] ||
					(box->style &&
					css_computed_overflow_y(box->style) !=
					CSS_OVERFLOW_VISIBLE) ||
					lh__box_new_bfc(box) ||
					(box->type == BOX_INLINE_CONTAINER &&
					!box_is_first_child(box) &&
					!layout_ic_floats_only(box))) {
				/* Collapse to this box; return it */
				return box;
			}
		}


		/* Find next box */
		if (box->type == BOX_BLOCK && !box->object && box->children &&
				box->style &&
				css_computed_overflow_y(box->style) ==
				CSS_OVERFLOW_VISIBLE && !lh__box_new_bfc(box)) {
			/* Down into children. */
			box = box->children;
		} else {
			if (!box->next) {
				/* No more siblings:
				 * Go up to first ancestor with a sibling. */
				do {
					/* Apply bottom margin */
					if (*max_pos_margin <
							box->margin[BOTTOM])
						*max_pos_margin =
							box->margin[BOTTOM];
					else if (*max_neg_margin <
							-box->margin[BOTTOM])
						*max_neg_margin =
							-box->margin[BOTTOM];

					box = box->parent;
				} while (box != block && !box->next);

				if (box == block) {
					/* Margins don't collapse with stuff
					 * outside the block formatting context
					 */
					return block;
				}
			}

			/* Apply bottom margin */
			if (*max_pos_margin < box->margin[BOTTOM])
				*max_pos_margin = box->margin[BOTTOM];
			else if (*max_neg_margin < -box->margin[BOTTOM])
				*max_neg_margin = -box->margin[BOTTOM];

			/* To next sibling. */
			box = box->next;

			/* Get margins */
			if (box->style) {
				layout_find_dimensions(unit_len_ctx,
						box->parent->width,
						viewport_height, box,
						box->style,
						NULL, NULL, NULL, NULL,
						NULL, NULL, box->margin,
						box->padding, box->border);
			}
		}
	}

	return NULL;
}


/**
 * Find y coordinate which clears all floats on left and/or right.
 *
 * \param  fl	  first float in float list
 * \param  clear  type of clear
 * \return  y coordinate relative to ancestor box for floats
 */
static int layout_clear(struct box *fl, enum css_clear_e clear)
{
	int y = 0;
	for (; fl; fl = fl->next_float) {
		if ((clear == CSS_CLEAR_LEFT || clear == CSS_CLEAR_BOTH) &&
				fl->type == BOX_FLOAT_LEFT)
			if (y < fl->y + fl->height)
				y = fl->y + fl->height;
		if ((clear == CSS_CLEAR_RIGHT || clear == CSS_CLEAR_BOTH) &&
				fl->type == BOX_FLOAT_RIGHT)
			if (y < fl->y + fl->height)
				y = fl->y + fl->height;
	}
	return y;
}


/**
 * Find left and right edges in a vertical range.
 *
 * \param  fl	  first float in float list
 * \param  y0	  start of y range to search
 * \param  y1	  end of y range to search
 * \param  x0	  start left edge, updated to available left edge
 * \param  x1	  start right edge, updated to available right edge
 * \param  left	  returns float on left if present
 * \param  right  returns float on right if present
 */
static void
find_sides(struct box *fl,
	   int y0, int y1,
	   int *x0, int *x1,
	   struct box **left,
	   struct box **right)
{
	int fy0, fy1, fx0, fx1;

	NSLOG(layout, DEBUG, "y0 %i, y1 %i, x0 %i, x1 %i", y0, y1, *x0, *x1);

	*left = *right = 0;
	for (; fl; fl = fl->next_float) {
		fy1 = fl->y + fl->height;
		if (fy1 < y0) {
			/* Floats are sorted in order of decreasing bottom pos.
			 * Past here, all floats will be too high to concern us.
			 */
			return;
		}
		fy0 = fl->y;
		if (y0 < fy1 && fy0 <= y1) {
			if (fl->type == BOX_FLOAT_LEFT) {
				fx1 = fl->x + fl->width;
				if (*x0 < fx1) {
					*x0 = fx1;
					*left = fl;
				}
			} else {
				fx0 = fl->x;
				if (fx0 < *x1) {
					*x1 = fx0;
					*right = fl;
				}
			}
		}
	}

	NSLOG(layout, DEBUG,  "x0 %i, x1 %i, left %p, right %p", *x0, *x1,
	      *left, *right);
}




/**
 * Solve the width constraint as given in CSS 2.1 section 10.3.3.
 *
 * \param  box              Box to solve constraint for
 * \param  available_width  Max width available in pixels
 * \param  width	    Current box width
 * \param  lm		    Min left margin required to avoid floats in px.
 *				zero if not applicable
 * \param  rm		    Min right margin required to avoid floats in px.
 *				zero if not applicable
 * \param  max_width	    Box max-width ( -ve means no max-width to apply)
 * \param  min_width	    Box min-width ( <=0 means no min-width to apply)
 * \return		    New box width
 *
 * \post \a box's left/right margins will be updated.
 */
static int
layout_solve_width(struct box *box,
		   int available_width,
		   int width,
		   int lm,
		   int rm,
		   int max_width,
		   int min_width)
{
	bool auto_width = false;

	/* Increase specified left/right margins */
	if (box->margin[LEFT] != AUTO && box->margin[LEFT] < lm &&
			box->margin[LEFT] >= 0)
		box->margin[LEFT] = lm;
	if (box->margin[RIGHT] != AUTO && box->margin[RIGHT] < rm &&
			box->margin[RIGHT] >= 0)
		box->margin[RIGHT] = rm;

	/* Find width */
	if (width == AUTO) {
		int margin_left = box->margin[LEFT];
		int margin_right = box->margin[RIGHT];

		if (margin_left == AUTO) {
			margin_left = lm;
		}
		if (margin_right == AUTO) {
			margin_right = rm;
		}

		width = available_width -
				(margin_left + box->border[LEFT].width +
				box->padding[LEFT] + box->padding[RIGHT] +
				box->border[RIGHT].width + margin_right);
		width = width < 0 ? 0 : width;
		auto_width = true;
	}

	if (max_width >= 0 && width > max_width) {
		/* max-width is admissable and width exceeds max-width */
		width = max_width;
		auto_width = false;
	}

	if (min_width > 0 && width < min_width) {
		/* min-width is admissable and width is less than max-width */
		width = min_width;
		auto_width = false;
	}

	/* Width was auto, and unconstrained by min/max width, so we're done */
	if (auto_width) {
		/* any other 'auto' become 0 or the minimum required values */
		if (box->margin[LEFT] == AUTO) {
			box->margin[LEFT] = lm;
		}
		if (box->margin[RIGHT] == AUTO) {
			box->margin[RIGHT] = rm;
		}
		return width;
	}

	/* Width was not auto, or was constrained by min/max width
	 * Need to compute left/right margins */

	/* HTML alignment (only applies to over-constrained boxes) */
	if (box->margin[LEFT] != AUTO && box->margin[RIGHT] != AUTO &&
			box->parent != NULL && box->parent->style != NULL) {
		switch (css_computed_text_align(box->parent->style)) {
		case CSS_TEXT_ALIGN_LIBCSS_RIGHT:
			box->margin[LEFT] = AUTO;
			box->margin[RIGHT] = 0;
			break;
		case CSS_TEXT_ALIGN_LIBCSS_CENTER:
			box->margin[LEFT] = box->margin[RIGHT] = AUTO;
			break;
		case CSS_TEXT_ALIGN_LIBCSS_LEFT:
			box->margin[LEFT] = 0;
			box->margin[RIGHT] = AUTO;
			break;
		default:
			/* Leave it alone; no HTML alignment */
			break;
		}
	}

	if (box->margin[LEFT] == AUTO && box->margin[RIGHT] == AUTO) {
		/* make the margins equal, centering the element */
		box->margin[LEFT] = box->margin[RIGHT] =
				(available_width - lm - rm -
				(box->border[LEFT].width + box->padding[LEFT] +
				width + box->padding[RIGHT] +
				box->border[RIGHT].width)) / 2;

		if (box->margin[LEFT] < 0) {
			box->margin[RIGHT] += box->margin[LEFT];
			box->margin[LEFT] = 0;
		}

		box->margin[LEFT] += lm;

	} else if (box->margin[LEFT] == AUTO) {
		box->margin[LEFT] = available_width - lm -
				(box->border[LEFT].width + box->padding[LEFT] +
				width + box->padding[RIGHT] +
				box->border[RIGHT].width + box->margin[RIGHT]);
		box->margin[LEFT] = box->margin[LEFT] < lm
				? lm : box->margin[LEFT];
	} else {
		/* margin-right auto or "over-constrained" */
		box->margin[RIGHT] = available_width - rm -
				(box->margin[LEFT] + box->border[LEFT].width +
				 box->padding[LEFT] + width +
				 box->padding[RIGHT] +
				 box->border[RIGHT].width);
	}

	return width;
}


/* (Zenix patch 0032) aspect-ratio: the height its width gives ("W / H" or a
 * number; content boxes), or AUTO */
static int layout_aspect_height(const struct box *box)
{
	const char *t;
	float a = 0, b = 1, f;
	if (box->object != NULL || box->style == NULL || box->width <= 0 ||
			box->width == AUTO || box->width == UNKNOWN_WIDTH ||
			css_computed_zx(box->style, CSS_ZX_ASPECT_RATIO) == NULL)
		return AUTO;
	t = lwc_string_data(css_computed_zx(box->style, CSS_ZX_ASPECT_RATIO));
	while (*t != '\0' && !(*t >= '0' && *t <= '9') && *t != '.')
		t++;
	for (f = 0.1f; *t >= '0' && *t <= '9'; t++)
		a = a * 10 + (*t - '0');
	if (*t == '.')
		for (t++; *t >= '0' && *t <= '9'; t++, f /= 10)
			a += (*t - '0') * f;
	while (*t == ' ')
		t++;
	if (*t == '/') {
		for (t++; *t == ' '; t++)
			;
		for (b = 0, f = 0.1f; *t >= '0' && *t <= '9'; t++)
			b = b * 10 + (*t - '0');
		if (*t == '.')
			for (t++; *t >= '0' && *t <= '9'; t++, f /= 10)
				b += (*t - '0') * f;
	}
	if (a <= 0 || b <= 0)
		return AUTO;
	return (int) (box->width * b / a + 0.5f);
}

/**
 * Compute dimensions of box, margins, paddings, and borders for a block-level
 * element.
 *
 * \param  unit_len_ctx          Length conversion context
 * \param  available_width  Max width available in pixels
 * \param  viewport_height  Height of viewport in pixels or -ve if unknown
 * \param  lm		    min left margin required to avoid floats in px.
 *				zero if not applicable
 * \param  rm		    min right margin required to avoid floats in px.
 *				zero if not applicable
 * \param  box		    box to find dimensions of. updated with new width,
 *			    height, margins, borders and paddings
 *
 * See CSS 2.1 10.3.3, 10.3.4, 10.6.2, and 10.6.3.
 */
static void
layout_block_find_dimensions(const css_unit_ctx *unit_len_ctx,
			     int available_width,
			     int viewport_height,
			     int lm,
			     int rm,
			     struct box *box)
{
	int width, max_width, min_width;
	int height, max_height, min_height;
	int *margin = box->margin;
	int *padding = box->padding;
	struct box_border *border = box->border;
	const css_computed_style *style = box->style;

	layout_find_dimensions(unit_len_ctx, available_width, viewport_height, box,
			style, &width, &height, &max_width, &min_width,
			&max_height, &min_height, margin, padding, border);
	border = box->border;	/* (Zenix slim-boxside: box_set_border) */

	if (box->object && !(box->flags & REPLACE_DIM) &&
			content_get_type(box->object) != CONTENT_HTML) {
		/* block-level replaced element, see 10.3.4 and 10.6.2 */
		layout_get_object_dimensions(box, &width, &height,
				min_width, max_width, min_height, max_height);
	} else if (layout_is_canvas(box)) {
		layout_canvas_dimensions(box, &width, &height,
				min_width, max_width, min_height, max_height);
	} else if (width == AUTO && box->gadget != NULL &&
			(box->gadget->type == GADGET_TEXTBOX ||
			box->gadget->type == GADGET_PASSWORD)) {
		/* (Zenix patch 0037) a text field shown as a block keeps
		 * its own width, as Firefox's (it filled its line) */
		width = layout_input_width(box, unit_len_ctx);
	} else if (box->gadget != NULL &&
			box->gadget->type == GADGET_TEXTAREA) {
		if (width == AUTO)
			layout_textarea_size(box, unit_len_ctx, &width, &height);
	} else if (width == AUTO && box->gadget != NULL &&
			box->gadget->type == GADGET_BUTTON &&
			box->max_width != UNKNOWN_WIDTH) {
		/* (Zenix patch 0038) a <button> shown as a block: its
		 * content's width (fit-content), as Firefox's */
		int avail = available_width - lm - rm, w, fixed = 0;
		float frac = 0;
		w = min(max(box->min_width, avail), box->max_width);
		calculate_mbp_width(unit_len_ctx, style, LEFT, true, true,
				true, &fixed, &frac);
		calculate_mbp_width(unit_len_ctx, style, RIGHT, true, true,
				true, &fixed, &frac);
		w -= fixed;
		width = w > 0 ? w : 0;
	}

	if (width == AUTO && style != NULL &&
			css_computed_zx(style, CSS_ZX_WIDTH_KEYWORD) != NULL &&
			lwc_string_length(css_computed_zx(style,
			CSS_ZX_WIDTH_KEYWORD)) == 11 &&
			box->max_width != UNKNOWN_WIDTH) {
		/* (Zenix patch 0032) width: fit-content, max-content,
		 * min-content: the intrinsic widths (they hold margins,
		 * borders and padding: taken off as layout_minmax_block
		 * added them) */
		const char *k = lwc_string_data(css_computed_zx(style,
				CSS_ZX_WIDTH_KEYWORD));
		int avail = available_width - lm - rm, w, fixed = 0;
		float frac = 0;
		w = k[0] == 'f' ? min(max(box->min_width, avail),
			box->max_width) : k[1] == 'a' ? box->max_width :
			box->min_width;
		calculate_mbp_width(unit_len_ctx, style, LEFT, true, true,
				true, &fixed, &frac);
		calculate_mbp_width(unit_len_ctx, style, RIGHT, true, true,
				true, &fixed, &frac);
		w -= fixed;
		width = w > 0 ? w : 0;
	}
	box->width = layout_solve_width(box, available_width, width, lm, rm,
			max_width, min_width);
	box->height = height;
	if (height == AUTO)
		box->height = layout_aspect_height(box);	/* (patch 0032) */

	if (margin[TOP] == AUTO)
		margin[TOP] = 0;
	if (margin[BOTTOM] == AUTO)
		margin[BOTTOM] = 0;
}


/**
 * Manipulate a block's [RB]padding/height/width to accommodate scrollbars
 *
 * \param  box	  Box to apply scrollbar space too. Must be BOX_BLOCK.
 * \param  which  Which scrollbar to make space for. Must be RIGHT or BOTTOM.
 */
static void layout_block_add_scrollbar(struct box *box, int which)
{
	enum css_overflow_e overflow_x, overflow_y;

	assert(box->type == BOX_BLOCK && (which == RIGHT || which == BOTTOM));

	if (box->style == NULL)
		return;

	overflow_x = css_computed_overflow_x(box->style);
	overflow_y = css_computed_overflow_y(box->style);

	if (which == BOTTOM &&
			(overflow_x == CSS_OVERFLOW_SCROLL ||
			 overflow_x == CSS_OVERFLOW_AUTO ||
			(box->object &&
			 content_get_type(box->object) == CONTENT_HTML))) {
		/* make space for scrollbar, unless height is AUTO */
		if (box->height != AUTO &&
				(overflow_x == CSS_OVERFLOW_SCROLL ||
				box_hscrollbar_present(box))) {
			box->padding[BOTTOM] += SCROLLBAR_WIDTH;
		}

	} else if (which == RIGHT &&
			(overflow_y == CSS_OVERFLOW_SCROLL ||
			 overflow_y == CSS_OVERFLOW_AUTO ||
			(box->object &&
			 content_get_type(box->object) == CONTENT_HTML))) {
		/* make space for scrollbars, unless width is AUTO */
		enum css_height_e htype;
		css_fixed height = 0;
		css_unit hunit = CSS_UNIT_PX;
		htype = css_computed_height(box->style, &height, &hunit);

		if (which == RIGHT && box->width != AUTO &&
				htype == CSS_HEIGHT_SET &&
				(overflow_y == CSS_OVERFLOW_SCROLL ||
				box_vscrollbar_present(box))) {
			box->width -= SCROLLBAR_WIDTH;
			box->padding[RIGHT] += SCROLLBAR_WIDTH;
		}
	}
}


/**
 * Moves the children of a box by a specified amount
 *
 * \param  box  top of tree of boxes
 * \param  x	the amount to move children by horizontally
 * \param  y	the amount to move children by vertically
 */
static void layout_move_children(struct box *box, int x, int y)
{
	assert(box);

	for (box = box->children; box; box = box->next) {
		box->x += x;
		box->y += y;
	}
}


/* Documented in layout_internal.h */
bool layout_table(
		struct box *table,
		int available_width,
		html_content *content)
{
	unsigned int columns = table->columns;  /* total columns */
	unsigned int i;
	unsigned int *row_span;
	int *excess_y;
	int table_width;
	int x, count = 0;
	int table_height = 0;
	int min_height = 0;
	int *xs;  /* array of column x positions */
	int auto_width;
	int spare_width;
	int border_spacing_h = 0, border_spacing_v = 0;
	int spare_height;
	int positioned_columns = 0;
	struct box *containing_block = NULL;
	struct box *c;
	struct box *row;
	struct box *row_group;
	struct box **row_span_cell;
	struct column *col;
	const css_computed_style *style = table->style;
	enum css_width_e wtype;
	enum css_height_e htype;
	css_fixed value = 0;
	css_unit unit = CSS_UNIT_PX;

	assert(table->type == BOX_TABLE);
	assert(style);
	assert(table->children && table->children->children);
	assert(columns);

	/* allocate working buffers */
	col = malloc(columns * sizeof col[0]);
	excess_y = malloc(columns * sizeof excess_y[0]);
	row_span = malloc(columns * sizeof row_span[0]);
	row_span_cell = malloc(columns * sizeof row_span_cell[0]);
	xs = malloc((columns + 1) * sizeof xs[0]);
	if (!col || !xs || !row_span || !excess_y || !row_span_cell) {
		free(col);
		free(excess_y);
		free(row_span);
		free(row_span_cell);
		free(xs);
		return false;
	}

	memcpy(col, table->col, sizeof(col[0]) * columns);

	/* find margins, paddings, and borders for table and cells */
	layout_find_dimensions(&content->unit_len_ctx, available_width, -1, table,
			style, 0, 0, 0, 0, 0, 0, table->margin, table->padding,
			table->border);
	if (css_computed_border_collapse(style) ==
			CSS_BORDER_COLLAPSE_COLLAPSE) {
		/* (Zenix patch 0032) a table with collapsing borders has no
		 * padding (CSS 2.1 17.6.2) */
		table->padding[TOP] = table->padding[RIGHT] =
			table->padding[BOTTOM] = table->padding[LEFT] = 0;
	}
	for (row_group = table->children; row_group;
			row_group = row_group->next) {
		for (row = row_group->children; row; row = row->next) {
			for (c = row->children; c; c = c->next) {
				enum css_overflow_e overflow_x;
				enum css_overflow_e overflow_y;

				assert(c->style);
				table_used_border_for_cell(
						&content->unit_len_ctx, c);
				layout_find_dimensions(&content->unit_len_ctx,
						available_width, -1, c,
						c->style, 0, 0, 0, 0, 0, 0,
						0, c->padding, c->border);

				overflow_x = css_computed_overflow_x(c->style);
				overflow_y = css_computed_overflow_y(c->style);

				if (overflow_x == CSS_OVERFLOW_SCROLL ||
						overflow_x ==
						CSS_OVERFLOW_AUTO) {
					c->padding[BOTTOM] += SCROLLBAR_WIDTH;
				}
				if (overflow_y == CSS_OVERFLOW_SCROLL ||
						overflow_y ==
						CSS_OVERFLOW_AUTO) {
					c->padding[RIGHT] += SCROLLBAR_WIDTH;
				}
			}
		}
	}

	/* border-spacing is used in the separated borders model */
	if (css_computed_border_collapse(style) ==
			CSS_BORDER_COLLAPSE_SEPARATE) {
		css_fixed h = 0, v = 0;
		css_unit hu = CSS_UNIT_PX, vu = CSS_UNIT_PX;

		css_computed_border_spacing(style, &h, &hu, &v, &vu);

		border_spacing_h = FIXTOINT(css_unit_len2device_px(
				style, &content->unit_len_ctx, h, hu));
		border_spacing_v = FIXTOINT(css_unit_len2device_px(
				style, &content->unit_len_ctx, v, vu));
	}

	/* find specified table width, or available width if auto-width */
	wtype = css_computed_width(style, &value, &unit);
	if (wtype == CSS_WIDTH_SET) {
		if (unit == CSS_UNIT_PCT) {
			table_width = FPCT_OF_INT_TOINT(value, available_width);
		} else if (unit == CSS_UNIT_CALC) {	/* (Zenix patch 0024) */
			table_width = FIXTOINT(css_unit_calc2device_px(style,
					&content->unit_len_ctx, value,
					available_width));
		} else {
			table_width =
				FIXTOINT(css_unit_len2device_px(
						style, &content->unit_len_ctx,
						value, unit));
		}

		/* specified width includes border (Zenix patch 0031: and
		 * padding: a table's width is its border box's, as
		 * Firefox's) */
		table_width -= table->border[LEFT].width +
				table->border[RIGHT].width +
				table->padding[LEFT] + table->padding[RIGHT];
		table_width = table_width < 0 ? 0 : table_width;

		auto_width = table_width;
	} else {
		table_width = AUTO;
		auto_width = available_width -
				((table->margin[LEFT] == AUTO ? 0 :
						table->margin[LEFT]) +
				 table->border[LEFT].width +
				 table->padding[LEFT] +
				 table->padding[RIGHT] +
				 table->border[RIGHT].width +
				 (table->margin[RIGHT] == AUTO ? 0 :
						table->margin[RIGHT]));
	}

	/* Find any table height specified within CSS/HTML */
	htype = css_computed_height(style, &value, &unit);
	if (htype == CSS_HEIGHT_SET) {
		if (unit == CSS_UNIT_PCT) {
			/* This is the minimum height for the table
			 * (see 17.5.3) */
			if (css_computed_position(table->style) ==
					CSS_POSITION_ABSOLUTE) {
				/* Table is absolutely positioned */
				assert(table->float_container);
				containing_block = table->float_container;
			} else if (table->float_container &&
					css_computed_position(table->style) !=
						CSS_POSITION_ABSOLUTE &&
					(css_computed_float(table->style) ==
						CSS_FLOAT_LEFT ||
					css_computed_float(table->style) ==
						CSS_FLOAT_RIGHT)) {
				/* Table is a float */
				assert(table->parent && table->parent->parent &&
						table->parent->parent->parent);
				containing_block =
						table->parent->parent->parent;
			} else if (table->parent && table->parent->type !=
					BOX_INLINE_CONTAINER) {
				/* Table is a block level element */
				containing_block = table->parent;
			} else if (table->parent && table->parent->type ==
					BOX_INLINE_CONTAINER) {
				/* Table is an inline block */
				assert(table->parent->parent);
				containing_block = table->parent->parent;
			}

			if (containing_block) {
				css_fixed ignored = 0;

				htype = css_computed_height(
						containing_block->style,
						&ignored, &unit);
			}

			if (containing_block &&
					containing_block->height != AUTO &&
					(css_computed_position(table->style) ==
							CSS_POSITION_ABSOLUTE ||
					htype == CSS_HEIGHT_SET)) {
				/* Table is absolutely positioned or its
				 * containing block has a valid specified
				 * height. (CSS 2.1 Section 10.5) */
				min_height = FPCT_OF_INT_TOINT(value,
						containing_block->height);
			}
		} else {
			/* This is the minimum height for the table
			 * (see 17.5.3) */
			min_height = FIXTOINT(css_unit_len2device_px(
					style, &content->unit_len_ctx,
					value, unit));
		}
	}

	/* (Zenix patch 0026) the table's width, then the columns' as Firefox
	 * shares it; table-layout: fixed with a given width its own way:
	 * the <col>s' and the first row's widths, the rest equally */
	for (i = 0; i != columns; i++)
		if (col[i].positioned)
			positioned_columns++;
	spare_width = (columns + 1 - positioned_columns) * border_spacing_h;
	if (table_width != AUTO && css_computed_table_layout(style) ==
			CSS_TABLE_LAYOUT_FIXED) {
		int w = table_width - spare_width, given = 0;
		float pct;

		for (i = 0; i != columns; i++) {
			col[i].max = col[i].width = 0;
			col[i].spec = false;
			col[i].pct = 0;
			col[i].positioned = false;
		}
		layout_table_cols(table, content, col);
		row = table->children->children;
		for (c = row ? row->children : NULL; c; c = c->next) {
			int g = layout_table_given(c->style, content, true,
					&pct);
			if (pct > 0)
				g = pct * w;
			for (i = c->start_column; g >= 0 && i !=
					c->start_column + c->columns; i++)
				if (!col[i].spec && col[i].pct == 0) {
					col[i].max = g / c->columns;
					col[i].spec = true;
				}
		}
		for (i = 0; i != columns; i++) {
			if (col[i].pct > 0) {
				col[i].max = col[i].pct * w;
				col[i].spec = true;
			}
			if (col[i].spec)
				given += col[i].max;
			else
				count++;
		}
		if (given > w)
			w = given;
		for (i = 0, x = 0; i != columns; i++) {
			if (count && col[i].spec)
				col[i].width = col[i].max;
			else if (count) {
				col[i].width = (w - given) * (x + 1) / count -
						(w - given) * x / count;
				x++;
			} else
				col[i].width = given ? col[i].max +
						(w - given) * col[i].max /
						given : w / columns;
		}
		table_width = w + spare_width;
	} else {
		int tmin, tpref = layout_table_pref(col, columns, &tmin);

		tmin += spare_width;
		tpref += spare_width;
		if (table_width == AUTO)
			table_width = auto_width < tpref ? auto_width : tpref;
		if (table_width < tmin)
			table_width = tmin;
		layout_table_share(col, 0, columns, table_width - spare_width,
				2, NULL);
	}
	xs[0] = x = border_spacing_h;
	for (i = 0; i != columns; i++) {
		if (!col[i].positioned)
			x += col[i].width + border_spacing_h;
		xs[i + 1] = x;
		row_span[i] = 0;
		excess_y[i] = 0;
		row_span_cell[i] = 0;
	}

	/* position cells */
	table_height = border_spacing_v;
	for (row_group = table->children; row_group;
			row_group = row_group->next) {
		int row_group_height = 0;
		for (row = row_group->children; row; row = row->next) {
			int row_height = 0;

			htype = css_computed_height(row->style, &value, &unit);
			if (htype == CSS_HEIGHT_SET && unit != CSS_UNIT_PCT) {
				row_height = FIXTOINT(css_unit_len2device_px(
						row->style,
						&content->unit_len_ctx,
						value, unit));
			}
			for (c = row->children; c; c = c->next) {
				assert(c->style);
				c->width = xs[c->start_column + c->columns] -
						xs[c->start_column] -
						border_spacing_h -
						c->border[LEFT].width -
						c->padding[LEFT] -
						c->padding[RIGHT] -
						c->border[RIGHT].width;
				c->float_children = 0;
				c->cached_place_below_level = 0;

				c->height = AUTO;
				if (!layout_block_context(c, -1, content)) {
					free(col);
					free(excess_y);
					free(row_span);
					free(row_span_cell);
					free(xs);
					return false;
				}
				/* warning: c->descendant_y0 and
				 * c->descendant_y1 used as temporary storage
				 * until after vertical alignment is complete */
				c->descendant_y0 = c->height;
				c->descendant_y1 = c->padding[BOTTOM];

				htype = css_computed_height(c->style,
						&value, &unit);

				if (htype == CSS_HEIGHT_SET &&
						unit != CSS_UNIT_PCT) {
					/* some sites use height="1" or similar
					 * to attempt to make cells as small as
					 * possible, so treat it as a minimum */
					int h = FIXTOINT(css_unit_len2device_px(
							c->style,
							&content->unit_len_ctx,
							value, unit));
					if (c->height < h)
						c->height = h;
				}
				/* specified row height is treated as a minimum
				 */
				if (c->height < row_height)
					c->height = row_height;
				c->x = xs[c->start_column] +
						c->border[LEFT].width;
				c->y = c->border[TOP].width;
				for (i = 0; i != c->columns; i++) {
					row_span[c->start_column + i] = c->rows;
					excess_y[c->start_column + i] =
							c->border[TOP].width +
							c->padding[TOP] +
							c->height +
							c->padding[BOTTOM] +
							c->border[BOTTOM].width;
					row_span_cell[c->start_column + i] = 0;
				}
				row_span_cell[c->start_column] = c;
				c->padding[BOTTOM] = -border_spacing_v -
						c->border[TOP].width -
						c->padding[TOP] -
						c->height -
						c->border[BOTTOM].width;
			}
			for (i = 0; i != columns; i++)
				if (row_span[i] != 0)
					row_span[i]--;
				else
					row_span_cell[i] = 0;
			if (row->next || row_group->next) {
				/* row height is greatest excess of a cell
				 * which ends in this row */
				for (i = 0; i != columns; i++)
					if (row_span[i] == 0 && row_height <
							excess_y[i])
						row_height = excess_y[i];
			} else {
				/* except in the last row */
				for (i = 0; i != columns; i++)
					if (row_height < excess_y[i])
						row_height = excess_y[i];
			}
			for (i = 0; i != columns; i++) {
				if (row_height < excess_y[i])
					excess_y[i] -= row_height;
				else
					excess_y[i] = 0;
				if (row_span_cell[i] != 0)
					row_span_cell[i]->padding[BOTTOM] +=
							row_height +
							border_spacing_v;
			}

			row->x = 0;
			row->y = row_group_height;
			row->width = table_width;
			row->height = row_height;
			row_group_height += row_height + border_spacing_v;
		}
		row_group->x = 0;
		row_group->y = table_height;
		row_group->width = table_width;
		row_group->height = row_group_height;
		table_height += row_group_height;
	}
	/* Table height is either the height of the contents, or specified
	 * height if greater */
	table_height = max(table_height, min_height);
	/** \todo distribute spare height over the row groups / rows / cells */

	/* perform vertical alignment */
	for (row_group = table->children; row_group;
			row_group = row_group->next) {
		for (row = row_group->children; row; row = row->next) {
			for (c = row->children; c; c = c->next) {
				enum css_vertical_align_e vertical_align;

				/* unextended bottom padding is in
				 * c->descendant_y1, and unextended
				 * cell height is in c->descendant_y0 */
				spare_height = (c->padding[BOTTOM] -
						c->descendant_y1) +
						(c->height - c->descendant_y0);

				vertical_align = css_computed_vertical_align(
						c->style, &value, &unit);

				switch (vertical_align) {
				case CSS_VERTICAL_ALIGN_SUB:
				case CSS_VERTICAL_ALIGN_SUPER:
				case CSS_VERTICAL_ALIGN_TEXT_TOP:
				case CSS_VERTICAL_ALIGN_TEXT_BOTTOM:
				case CSS_VERTICAL_ALIGN_SET:
				case CSS_VERTICAL_ALIGN_BASELINE:
					/* todo: baseline alignment, for now
					 * just use ALIGN_TOP */
				case CSS_VERTICAL_ALIGN_TOP:
					break;
				case CSS_VERTICAL_ALIGN_MIDDLE:
					c->padding[TOP] += spare_height / 2;
					c->padding[BOTTOM] -= spare_height / 2;
					layout_move_children(c, 0,
							spare_height / 2);
					break;
				case CSS_VERTICAL_ALIGN_BOTTOM:
					c->padding[TOP] += spare_height;
					c->padding[BOTTOM] -= spare_height;
					layout_move_children(c, 0,
							spare_height);
					break;
				case CSS_VERTICAL_ALIGN_INHERIT:
					assert(0);
					break;
				}
			}
		}
	}

	/* Top and bottom margins of 'auto' are set to 0.  CSS2.1 10.6.3 */
	if (table->margin[TOP] == AUTO)
		table->margin[TOP] = 0;
	if (table->margin[BOTTOM] == AUTO)
		table->margin[BOTTOM] = 0;

	free(col);
	free(excess_y);
	free(row_span);
	free(row_span_cell);
	free(xs);

	table->width = table_width;
	table->height = table_height;

	return true;
}


/**
 * Manimpulate box height according to CSS min-height and max-height properties
 *
 * \param  unit_len_ctx      CSS length conversion context for document.
 * \param  box		block to modify with any min-height or max-height
 * \param  container	containing block for absolutely positioned elements, or
 *			NULL for non absolutely positioned elements.
 * \return		whether the height has been changed
 */
/* (Zenix patch 0038) a min- or max-height of h as the content box's: with
 * box-sizing: border-box it is the border box's (the padding and borders
 * taken off, as layout_handle_box_sizing does for a height) */
static int zbs_height(const struct box *box, int h)
{
	if (box->style == NULL || css_computed_box_sizing(box->style) !=
			CSS_BOX_SIZING_BORDER_BOX)
		return h;
	h -= box->padding[TOP] + box->padding[BOTTOM] +
		box->border[TOP].width + box->border[BOTTOM].width;
	return h > 0 ? h : 0;
}

static bool layout_apply_minmax_height(
		const css_unit_ctx *unit_len_ctx,
		struct box *box,
		struct box *container)
{
	int h;
	struct box *containing_block = NULL;
	bool updated = false;

	/* Find containing block for percentage heights */
	if (box->style != NULL && css_computed_position(box->style) ==
			CSS_POSITION_ABSOLUTE) {
		/* Box is absolutely positioned */
		assert(container);
		containing_block = container;
	} else if (box->float_container && box->style != NULL &&
			(css_computed_float(box->style) == CSS_FLOAT_LEFT ||
			 css_computed_float(box->style) == CSS_FLOAT_RIGHT)) {
		/* Box is a float */
		assert(box->parent && box->parent->parent &&
				box->parent->parent->parent);
		containing_block = box->parent->parent->parent;
	} else if (box->parent && box->parent->type != BOX_INLINE_CONTAINER) {
		/* Box is a block level element */
		containing_block = box->parent;
	} else if (box->parent && box->parent->type == BOX_INLINE_CONTAINER) {
		/* Box is an inline block */
		assert(box->parent->parent);
		containing_block = box->parent->parent;
	}

	if (box->style) {
		enum css_height_e htype = CSS_HEIGHT_AUTO;
		css_fixed value = 0;
		css_unit unit = CSS_UNIT_PX;

		if (containing_block) {
			htype = css_computed_height(containing_block->style,
					&value, &unit);
		}

		/* max-height */
		if (css_computed_max_height(box->style, &value, &unit) ==
				CSS_MAX_HEIGHT_SET) {
			if (unit == CSS_UNIT_PCT) {
				if (containing_block &&
					containing_block->height != AUTO &&
					(css_computed_position(box->style) ==
							CSS_POSITION_ABSOLUTE ||
						htype == CSS_HEIGHT_SET)) {
					/* Box is absolutely positioned or its
					 * containing block has a valid
					 * specified height. (CSS 2.1
					 * Section 10.5) */
					h = zbs_height(box, FPCT_OF_INT_TOINT(
						value, containing_block->height));
					if (h < box->height) {
						box->height = h;
						updated = true;
					}
				}
			} else {
				h = zbs_height(box, FIXTOINT(
						css_unit_len2device_px(
						box->style, unit_len_ctx,
						value, unit)));
				if (h < box->height) {
					box->height = h;
					updated = true;
				}
			}
		}

		/* min-height */
		if (ns_computed_min_height(box->style, &value, &unit) ==
				CSS_MIN_HEIGHT_SET) {
			if (unit == CSS_UNIT_PCT) {
				if (containing_block &&
					containing_block->height != AUTO &&
					(css_computed_position(box->style) ==
							CSS_POSITION_ABSOLUTE ||
						htype == CSS_HEIGHT_SET)) {
					/* Box is absolutely positioned or its
					 * containing block has a valid
					 * specified height. (CSS 2.1
					 * Section 10.5) */
					h = zbs_height(box, FPCT_OF_INT_TOINT(
						value, containing_block->height));
					if (h > box->height) {
						box->height = h;
						updated = true;
					}
				}
			} else {
				h = zbs_height(box, FIXTOINT(
						css_unit_len2device_px(
						box->style, unit_len_ctx,
						value, unit)));
				if (h > box->height) {
					box->height = h;
					updated = true;
				}
			}
		}
	}
	return updated;
}


/**
 * Layout a block which contains an object.
 *
 * \param  block  box of type BLOCK, INLINE_BLOCK, TABLE, or TABLE_CELL
 * \return  true on success, false on memory exhaustion
 */
static bool layout_block_object(struct box *block)
{
	assert(block);
	assert(block->type == BOX_BLOCK ||
			block->type == BOX_FLEX ||
			block->type == BOX_INLINE_BLOCK ||
			block->type == BOX_INLINE_FLEX ||
			block->type == BOX_TABLE ||
			block->type == BOX_TABLE_CELL);
	assert(block->object);

	NSLOG(layout, DEBUG,  "block %p, object %p, width %i", block,
	      hlcache_handle_get_url(block->object), block->width);

	if (content_can_reformat(block->object)) {
		content_reformat(block->object, false, block->width, 1);
	} else {
		/* Non-HTML objects */
		/* this case handled already in
		 * layout_block_find_dimensions() */
	}

	return true;
}


/**
 * Insert a float into a container.
 *
 * \param  cont	  block formatting context block, used to contain float
 * \param  b      box to add to float
 *
 * This sorts floats in order of descending bottom edges.
 */
static void add_float_to_container(struct box *cont, struct box *b)
{
	struct box *box = cont->float_children;
	int b_bottom = b->y + b->height;

	assert(b->type == BOX_FLOAT_LEFT || b->type == BOX_FLOAT_RIGHT);

	if (box == NULL) {
		/* No other float children */
		b->next_float = NULL;
		cont->float_children = b;
		return;
	} else if (b_bottom >= box->y + box->height) {
		/* Goes at start of list */
		b->next_float = cont->float_children;
		cont->float_children = b;
	} else {
		struct box *prev = NULL;
		while (box != NULL && b_bottom < box->y + box->height) {
			prev = box;
			box = box->next_float;
		}
		if (prev != NULL) {
			b->next_float = prev->next_float;
			prev->next_float = b;
		}
	}
}


/**
 * Split a text box.
 *
 * \param  content     memory pool for any new boxes
 * \param  fstyle      style for text in text box
 * \param  split_box   box with text to split
 * \param  new_length  new length for text in split_box, after splitting
 * \param  new_width   new width for text in split_box, after splitting
 * \return  true on success, false on memory exhaustion
 *
 * A new box is created and inserted into the box tree after split_box,
 * containing the text after new_length excluding the initial space character.
 */
static bool
layout_text_box_split(html_content *content,
		      plot_font_style_t *fstyle,
		      struct box *split_box,
		      size_t new_length,
		      int new_width)
{
	int space_width = split_box->space;
	struct box *c2;
	const struct gui_layout_table *font_func = content->font_func;
	bool space = (split_box->text[new_length] == ' ');
	int used_length = new_length + (space ? 1 : 0);

	if ((space && space_width == 0) || space_width == UNKNOWN_WIDTH) {
		/* We're need to add a space, and we don't know how big
		 * it's to be, OR we have a space of unknown width anyway;
		 * Calculate space width */
		font_func->width(fstyle, " ", 1, &space_width);
	}

	if (split_box->space == UNKNOWN_WIDTH)
		split_box->space = space_width;
	if (!space)
		space_width = 0;

	/* Create clone of split_box, c2 */
	c2 = talloc_memdup(content->bctx, split_box, sizeof *c2);
	if (!c2)
		return false;
	c2->flags |= CLONE;

	/* Set remaining text in c2 */
	c2->text += used_length;

	/* Set c2 according to the remaining text */
	c2->width -= new_width + space_width;
	c2->flags &= ~MEASURED; /* width has been estimated */
	c2->length = split_box->length - used_length;

	/* Update split_box for its reduced text */
	split_box->width = new_width;
	split_box->flags |= MEASURED;
	split_box->length = new_length;
	split_box->space = space_width;

	/* Insert c2 into box list */
	c2->next = split_box->next;
	split_box->next = c2;
	c2->prev = split_box;
	if (c2->next)
		c2->next->prev = c2;
	else
		c2->parent->last = c2;

	NSLOG(layout, DEBUG,
	      "split_box %p len: %" PRIsizet " \"%.*s\"",
	      split_box,
	      split_box->length,
	      (int)split_box->length,
	      split_box->text);
	NSLOG(layout, DEBUG,
	      "  new_box %p len: %" PRIsizet " \"%.*s\"",
	      c2,
	      c2->length,
	      (int)c2->length,
	      c2->text);

	return true;
}


/**
 * Compute dimensions of box, margins, paddings, and borders for a floating
 * element using shrink-to-fit. Also used for inline-blocks.
 *
 * \param  unit_len_ctx          CSS length conversion context for document.
 * \param  available_width  Max width available in pixels
 * \param  style	    Box's style
 * \param  box		    Box for which to find dimensions
 *				Box margins, borders, paddings, width and
 *				height are updated.
 */
static void
layout_float_find_dimensions(
		const css_unit_ctx *unit_len_ctx,
		int available_width,
		const css_computed_style *style,
		struct box *box)
{
	int width, height, max_width, min_width, max_height, min_height;
	int *margin = box->margin;
	int *padding = box->padding;
	struct box_border *border = box->border;
	enum css_overflow_e overflow_x = css_computed_overflow_x(style);
	enum css_overflow_e overflow_y = css_computed_overflow_y(style);
	int scrollbar_width_x =
			(overflow_x == CSS_OVERFLOW_SCROLL ||
			 overflow_x == CSS_OVERFLOW_AUTO) ?
			SCROLLBAR_WIDTH : 0;
	int scrollbar_width_y =
			(overflow_y == CSS_OVERFLOW_SCROLL ||
			 overflow_y == CSS_OVERFLOW_AUTO) ?
			SCROLLBAR_WIDTH : 0;

	layout_find_dimensions(unit_len_ctx, available_width, -1, box, style,
			&width, &height, &max_width, &min_width,
			&max_height, &min_height, margin, padding, border);
	border = box->border;	/* (Zenix slim-boxside: box_set_border) */

	if (margin[LEFT] == AUTO)
		margin[LEFT] = 0;
	if (margin[RIGHT] == AUTO)
		margin[RIGHT] = 0;

	if (box->gadget == NULL) {
		padding[RIGHT] += scrollbar_width_y;
		padding[BOTTOM] += scrollbar_width_x;
	}

	if (box->object && !(box->flags & REPLACE_DIM) &&
			content_get_type(box->object) != CONTENT_HTML) {
		/* Floating replaced element, with intrinsic width or height.
		 * See 10.3.6 and 10.6.2 */
		layout_get_object_dimensions(box, &width, &height,
				min_width, max_width, min_height, max_height);
	} else if (layout_is_canvas(box)) {
		layout_canvas_dimensions(box, &width, &height,
				min_width, max_width, min_height, max_height);
	} else if (box->gadget && (box->gadget->type == GADGET_TEXTBOX ||
			box->gadget->type == GADGET_PASSWORD ||
			box->gadget->type == GADGET_FILE ||
			box->gadget->type == GADGET_TEXTAREA)) {
		css_fixed size = 0;
		css_unit unit = CSS_UNIT_EM;

		/* Give sensible dimensions to gadgets, with auto width/height,
		 * that don't shrink to fit contained text. */
		assert(box->style);

		if (box->gadget->type == GADGET_TEXTBOX ||
				box->gadget->type == GADGET_PASSWORD ||
				box->gadget->type == GADGET_FILE) {
			if (width == AUTO &&
			    box->gadget->type == GADGET_FILE) {
				size = INTTOFIX(13);	/* (Zenix: as wide as Firefox's 20 characters) */
				width = FIXTOINT(css_unit_len2device_px(
						box->style, unit_len_ctx,
						size, unit));
			} else if (width == AUTO) {
				width = layout_input_width(box, unit_len_ctx);
			}
			if (box->gadget->type == GADGET_FILE &&
					height == AUTO) {
				size = FLTTOFIX(1.5);
				height = FIXTOINT(css_unit_len2device_px(
						box->style, unit_len_ctx,
						size, unit));
			}
		}
		if (box->gadget->type == GADGET_TEXTAREA)
			layout_textarea_size(box, unit_len_ctx, &width, &height);
	} else if (width == AUTO) {
		/* CSS 2.1 section 10.3.5 */
		width = min(max(box->min_width, available_width),
				box->max_width);

		/* width includes margin, borders and padding */
		if (width == available_width) {
			width -= box->margin[LEFT] + box->border[LEFT].width +
					box->padding[LEFT] +
					box->padding[RIGHT] +
					box->border[RIGHT].width +
					box->margin[RIGHT];
		} else {
			/* width was obtained from a min_width or max_width
			 * value, so need to use the same method for calculating
			 * mbp as was used in layout_minmax_block() */
			int fixed = 0;
			float frac = 0;
			calculate_mbp_width(unit_len_ctx, box->style, LEFT,
					true, true, true, &fixed, &frac);
			calculate_mbp_width(unit_len_ctx, box->style, RIGHT,
					true, true, true, &fixed, &frac);
			if (fixed < 0)
				fixed = 0;

			width -= fixed;
		}

		if (max_width >= 0 && width > max_width) width = max_width;
		if (min_width >  0 && width < min_width) width = min_width;

	} else {
		if (max_width >= 0 && width > max_width) width = max_width;
		if (min_width >  0 && width < min_width) width = min_width;
		width -= scrollbar_width_y;
	}

	box->width = width;
	box->height = height;

	if (margin[TOP] == AUTO)
		margin[TOP] = 0;
	if (margin[BOTTOM] == AUTO)
		margin[BOTTOM] = 0;
}


/**
 * Layout the contents of a float or inline block.
 *
 * \param  b	  float or inline block box
 * \param  width  available width
 * \param  content  memory pool for any new boxes
 * \return  true on success, false on memory exhaustion
 */
static bool layout_float(struct box *b, int width, html_content *content)
{
	assert(b->type == BOX_TABLE ||
	       b->type == BOX_BLOCK ||
	       b->type == BOX_INLINE_BLOCK ||
	       b->type == BOX_FLEX ||
	       b->type == BOX_INLINE_FLEX);
	layout_float_find_dimensions(&content->unit_len_ctx, width, b->style, b);
	if (b->type == BOX_TABLE || b->type == BOX_INLINE_FLEX) {
		if (b->type == BOX_TABLE) {
			if (!layout_table(b, width, content))
				return false;
		} else {
			if (!layout_flex(b, width, content))
				return false;
		}
		if (b->margin[LEFT] == AUTO)
			b->margin[LEFT] = 0;
		if (b->margin[RIGHT] == AUTO)
			b->margin[RIGHT] = 0;
		if (b->margin[TOP] == AUTO)
			b->margin[TOP] = 0;
		if (b->margin[BOTTOM] == AUTO)
			b->margin[BOTTOM] = 0;
	} else {
		return layout_block_context(b, -1, content);
	}
	return true;
}


/**
 * Position a float in the first available space.
 *
 * \param  c	  float box to position
 * \param  width  available width
 * \param  cx	  x coordinate relative to cont to place float right of
 * \param  y	  y coordinate relative to cont to place float below
 * \param  cont	  ancestor box which defines horizontal space, for floats
 */
static void
place_float_below(struct box *c, int width, int cx, int y, struct box *cont)
{
	int x0, x1, yy;
	struct box *left;
	struct box *right;

	yy = y > cont->cached_place_below_level ?
			y : cont->cached_place_below_level;

	NSLOG(layout, DEBUG,
	      "c %p, width %i, cx %i, y %i, cont %p", c,
	      width, cx, y, cont);

	do {
		y = yy;
		x0 = cx;
		x1 = cx + width;
		find_sides(cont->float_children, y, y + c->height, &x0, &x1,
				&left, &right);
		if (left != 0 && right != 0) {
			yy = (left->y + left->height <
					right->y + right->height ?
					left->y + left->height :
					right->y + right->height);
		} else if (left == 0 && right != 0) {
			yy = right->y + right->height;
		} else if (left != 0 && right == 0) {
			yy = left->y + left->height;
		}
	} while ((left != 0 || right != 0) && (c->width > x1 - x0));

	if (c->type == BOX_FLOAT_LEFT) {
		c->x = x0;
	} else {
		c->x = x1 - c->width;
	}
	c->y = y;
	cont->cached_place_below_level = y;
}


/* (Zenix patch 0027) the Go family's ascent and descent at a style's font
 * size, rounded as line_height() has them */
static void layout_font_ad(const css_unit_ctx *uc,
		const css_computed_style *style, int *a, int *d)
{
	css_fixed em = css_unit_len2device_px(style, uc, F_1, CSS_UNIT_EM);
	if (em > INTTOFIX(1000) || em < 0)
		em = INTTOFIX(1000);
	*a = ((((em * 1935 / 32) + 512) / 1024) + 63) / 64;
	*d = ((((em * 432 / 32) + 512) / 1024) + 63) / 64;
}

/* (Zenix patch 0027) whether a box holds text (a line), a few levels down */
static bool layout_has_text(const struct box *b, int depth)
{
	const struct box *c;
	int n = 0;
	if (b->gadget != NULL)
		return true;
	if (depth > 4)
		return false;
	for (c = b->children; c != NULL && n < 64; c = c->next, n++)
		if (c->type == BOX_TEXT || layout_has_text(c, depth + 1))
			return true;
	return false;
}

/* (Zenix patch 0032) the baseline of a block's last line, from the top of its
 * padding box: an inline block sits on it (CSS 2.1 10.8.1), not on a line at
 * its bottom (a block with a height and text at its top) */
static bool layout_last_baseline(const css_unit_ctx *uc, const struct box *b,
		int depth, int *y)
{
	const struct box *c, *t;
	if (depth > 6 || b->object || b->gadget)
		return false;
	for (c = b->last; c != NULL; c = c->prev) {
		if (c->type == BOX_INLINE_CONTAINER) {
			for (t = c->last; t != NULL; t = t->prev)
				if (t->type == BOX_TEXT && t->style) {
					int a, d;
					layout_font_ad(uc, t->style, &a, &d);
					*y = c->y + t->y +
						(t->height - a - d) / 2 + a;
					return true;
				}
		} else if (c->type == BOX_BLOCK && c->style &&
				css_computed_position(c->style) !=
					CSS_POSITION_ABSOLUTE &&
				css_computed_position(c->style) !=
					CSS_POSITION_FIXED &&
				css_computed_overflow_y(c->style) ==
					CSS_OVERFLOW_VISIBLE &&
				layout_last_baseline(uc, c, depth + 1, y)) {
			*y += c->y;
			return true;
		}
	}
	return false;
}

/**
 * Calculate line height from a style.
 */
static int line_height(
		const css_unit_ctx *unit_len_ctx,
		const css_computed_style *style)
{
	enum css_line_height_e lhtype;
	css_fixed lhvalue = 0;
	css_unit lhunit = CSS_UNIT_PX;
	css_fixed line_height;

	assert(style);

	lhtype = css_computed_line_height(style, &lhvalue, &lhunit);
	if (lhtype == CSS_LINE_HEIGHT_NORMAL) {
		/* (Zenix: the font's own normal, as Firefox has it: its
		 * ascent and descent each rounded up to whole pixels after
		 * rounding to 64ths; Zenix draws all text in the Go family,
		 * 1935 and 432 units of its 2048-unit em: 20 pixels at 16,
		 * 57 at 48, where upstream's 1.3 em gave 20 and 62) */
		css_fixed em = css_unit_len2device_px(style, unit_len_ctx,
				F_1, CSS_UNIT_EM);
		int32_t a, d;
		if (em > INTTOFIX(1000))
			em = INTTOFIX(1000);
		a = ((em * 1935 / 32) + 512) / 1024;	/* (64ths) */
		d = ((em * 432 / 32) + 512) / 1024;
		return (a + 63) / 64 + (d + 63) / 64;
	}

	if (lhtype == CSS_LINE_HEIGHT_NUMBER ||
			lhunit == CSS_UNIT_PCT) {
		line_height = css_unit_len2device_px(style, unit_len_ctx,
				lhvalue, CSS_UNIT_EM);

		if (lhtype != CSS_LINE_HEIGHT_NUMBER)
			line_height = FDIV(line_height, F_100);
	} else {
		assert(lhunit != CSS_UNIT_PCT);

		line_height = css_unit_len2device_px(style, unit_len_ctx,
				lhvalue, lhunit);
	}

	/* (Zenix patch 0032) rounded, not cut: 1.6 x 15 pixels came out of
	 * the fixed point as 23.99 and every line a pixel short */
	return FIXTOINT(line_height + INTTOFIX(1) / 2);
}

/* (Zenix patch 0032) a line height as given, not rounded (fixed point; 0 for
 * normal, which is whole pixels already): lines of 22.5 pixels are drawn 22
 * and 23 in turn, as Firefox's fractional lines land */
static css_fixed line_height_fx(const css_unit_ctx *unit_len_ctx,
		const css_computed_style *style)
{
	css_fixed v = 0, lh;
	css_unit u = CSS_UNIT_PX;
	enum css_line_height_e t = css_computed_line_height(style, &v, &u);
	if (t == CSS_LINE_HEIGHT_NORMAL || u == CSS_UNIT_CALC)
		return 0;
	if (t == CSS_LINE_HEIGHT_NUMBER || u == CSS_UNIT_PCT) {
		lh = css_unit_len2device_px(style, unit_len_ctx, v, CSS_UNIT_EM);
		if (t != CSS_LINE_HEIGHT_NUMBER)
			lh = FDIV(lh, F_100);
	} else
		lh = css_unit_len2device_px(style, unit_len_ctx, v, u);
	return lh;
}


/* (Zenix patch 0031) a textarea's size from its cols and rows (20 x 2 by
 * default), as Firefox makes it: cols of its font's character width (the Go
 * Mono family's 0.6 em) and 14 pixels more, rows of its line height and 2 more */
static void layout_textarea_size(const struct box *b, const css_unit_ctx *uc,
		int *w, int *h)
{
	dom_string *v = NULL;
	int cols = 20, rows = 2, cw, lh;
	dom_string *names[2] = { corestring_dom_cols, corestring_dom_rows };
	int *vals[2] = { &cols, &rows };
	for (int k = 0; k < 2 && b->node != NULL; k++) {
		if (dom_element_get_attribute(b->node, names[k], &v) ==
				DOM_NO_ERR && v != NULL) {
			int n = atoi(dom_string_data(v));
			if (n > 0 && n < 1000)
				*vals[k] = n;
			dom_string_unref(v);
			v = NULL;
		}
	}
	cw = FIXTOINT(css_unit_len2device_px(b->style, uc, FLTTOFIX(0.6),
			CSS_UNIT_EM) + F_0_5);
	lh = line_height(uc, b->style);
	if (*w == AUTO)
		*w = cols * cw + 14;
	if (*h == AUTO)
		*h = rows * lh + 2;
}

/**
 * (Zenix patch 0037) a text field's own width, as Firefox's: its size
 * attribute (20 when it has none) characters of 0.6 em each, and the font's
 * widest advance less 4 pixels (Go's: 1.09375 em) as Firefox adds for the
 * caret and the edges (size 20 at 13.33 pixels: 171, it was 159)
 */
static int layout_input_width(const struct box *b, const css_unit_ctx *uc)
{
	dom_string *v = NULL;
	int size = 20, cw, pad;

	if (b->node != NULL && dom_element_get_attribute(b->node,
			corestring_dom_size, &v) == DOM_NO_ERR && v != NULL) {
		int n = atoi(dom_string_data(v));
		if (n > 0 && n < 1000)
			size = n;
		dom_string_unref(v);
	}
	cw = FIXTOINT(css_unit_len2device_px(b->style, uc, FLTTOFIX(0.6),
			CSS_UNIT_EM) + F_0_5);
	pad = FIXTOINT(css_unit_len2device_px(b->style, uc,
			FLTTOFIX(1.09375), CSS_UNIT_EM) + F_0_5) -
			FIXTOINT(css_unit_len2device_px(b->style, uc,
			INTTOFIX(4), CSS_UNIT_PX) + F_0_5);
	return size * cw + (pad > 0 ? pad : 0);
}

/**
 * Position a line of boxes in inline formatting context.
 *
 * \param  first   box at start of line
 * \param  width   available width on input, updated with actual width on output
 *                 (may be incorrect if the line gets split?)
 * \param  y	   coordinate of top of line, updated on exit to bottom
 * \param  cx	   coordinate of left of line relative to cont
 * \param  cy	   coordinate of top of line relative to cont
 * \param  cont	   ancestor box which defines horizontal space, for floats
 * \param  indent  apply any first-line indent
 * \param  has_text_children  at least one TEXT in the inline_container
 * \param  next_box  updated to first box for next line, or 0 at end
 * \param  content  memory pool for any new boxes
 * \return  true on success, false on memory exhaustion
 */
static bool
layout_line(struct box *first,
	    int *width,
	    int *y,
	    int cx,
	    int cy,
	    struct box *cont,
	    bool indent,
	    bool has_text_children,
	    html_content *content,
	    struct box **next_box)
{
	int height, used_height;
	int x0 = 0;
	int x1 = *width;
	int x, h, x_previous;
	int fy = cy;
	struct box *left;
	struct box *right;
	struct box *b;
	struct box *split_box = 0;
	struct box *d;
	struct box *br_box = 0;
	bool move_y = false;
	bool place_below = false;
	int space_before = 0, space_after = 0;
	bool line_nowrap;	/* (patch 0032) */
	unsigned int inline_count = 0;
	unsigned int i;
	const struct gui_layout_table *font_func = content->font_func;
	plot_font_style_t fstyle;

	NSLOG(layout, DEBUG,
	      "first %p, first->text '%.*s', width %i, y %i, cx %i, cy %i",
	      first,
	      (int)first->length,
	      first->text,
	      *width,
	      *y,
	      cx,
	      cy);

	/* find sides at top of line */
	x0 += cx;
	x1 += cx;
	find_sides(cont->float_children, cy, cy, &x0, &x1, &left, &right);
	x0 -= cx;
	x1 -= cx;

	if (indent)
		x0 += layout_text_indent(&content->unit_len_ctx,
				first->parent->parent->style, *width);

	if (x1 < x0)
		x1 = x0;

	/* get minimum line height from containing block.
	 * this is the line-height if there are text children and also in the
	 * case of an initially empty text input */
	if (has_text_children || first->parent->parent->gadget)
		used_height = height = line_height(&content->unit_len_ctx,
				first->parent->parent->style);
	else
		/* inline containers with no text are usually for layout and
		 * look better with no minimum line-height */
		used_height = height = 0;

	/* pass 1: find height of line assuming sides at top of line: loop
	 * body executed at least once
	 * keep in sync with the loop in layout_minmax_line() */

	NSLOG(layout, DEBUG,  "x0 %i, x1 %i, x1 - x0 %i", x0, x1, x1 - x0);


	/* (Zenix patch 0032) a block's white-space: nowrap (or pre) keeps all
	 * its line's boxes on one line, not only each box's own text */
	line_nowrap = first->parent && first->parent->parent &&
		first->parent->parent->style &&
		(css_computed_white_space(first->parent->parent->style) ==
			CSS_WHITE_SPACE_NOWRAP ||
		 css_computed_white_space(first->parent->parent->style) ==
			CSS_WHITE_SPACE_PRE);
	for (x = 0, b = first; (x <= x1 - x0 || line_nowrap) && b != 0;
			b = b->next) {
		int min_width, max_width, min_height, max_height;

		assert(lh__box_is_inline_content(b));

		NSLOG(layout, DEBUG,  "pass 1: b %p, x %i", b, x);

		if (b->type == BOX_BR)
			break;

		if (lh__box_is_float_box(b))
			continue;
		if (b->type == BOX_INLINE_BLOCK &&
				(css_computed_position(b->style) ==
						CSS_POSITION_ABSOLUTE ||
				 css_computed_position(b->style) ==
						CSS_POSITION_FIXED))
			continue;

		assert(b->style != NULL);
		font_plot_style_from_css(&content->unit_len_ctx, b->style, &fstyle);

		x += space_after;

		if (b->type == BOX_INLINE_BLOCK ||
		    b->type == BOX_INLINE_FLEX) {
			if (b->max_width != UNKNOWN_WIDTH)
				if (!layout_float(b, *width, content))
					return false;
			h = b->border[TOP].width + b->padding[TOP] + b->height +
					b->padding[BOTTOM] +
					b->border[BOTTOM].width;
			if (height < h)
				height = h;
			x += b->margin[LEFT] + b->border[LEFT].width +
					b->padding[LEFT] + b->width +
					b->padding[RIGHT] +
					b->border[RIGHT].width +
					b->margin[RIGHT];
			space_after = layout_atomic_space(&content->unit_len_ctx,
					font_func, b);
			continue;
		}

		if (b->type == BOX_INLINE) {
			/* calculate borders, margins, and padding */
			layout_find_dimensions(&content->unit_len_ctx,
					*width, -1, b, b->style, 0, 0, 0, 0,
					0, 0, b->margin, b->padding, b->border);
			for (i = 0; i != 4; i++)
				if (b->margin[i] == AUTO)
					b->margin[i] = 0;
			x += b->margin[LEFT] + b->border[LEFT].width +
					b->padding[LEFT];
			if (b->inline_end) {
				b->inline_end->margin[RIGHT] = b->margin[RIGHT];
				b->inline_end->padding[RIGHT] =
						b->padding[RIGHT];
				struct box_border bd[4];	/* (Zenix slim-boxside) */
				memcpy(bd, b->inline_end->border, sizeof bd);
				bd[RIGHT] = b->border[RIGHT];
				box_set_border(b->inline_end, bd);
			} else {
				x += b->padding[RIGHT] +
						b->border[RIGHT].width +
						b->margin[RIGHT];
			}
		} else if (b->type == BOX_INLINE_END) {
			b->width = 0;
			if (b->space == UNKNOWN_WIDTH) {
				font_func->width(&fstyle, " ", 1, &b->space);
				/** \todo handle errors */
			}
			space_after = b->space;

			x += b->padding[RIGHT] + b->border[RIGHT].width +
					b->margin[RIGHT];
			continue;
		}

		if (lh__box_is_replace(b) == false) {
			/* inline non-replaced, 10.3.1 and 10.6.1 */
			b->height = line_height(&content->unit_len_ctx,
					b->style ? b->style :
					b->parent->parent->style);
			if (height < b->height)
				height = b->height;

			if (!b->text) {
				b->width = 0;
				space_after = 0;
				continue;
			}

			if (b->width == UNKNOWN_WIDTH) {
				/** \todo handle errors */

				/* If it's a select element, we must use the
				 * width of the widest option text */
				if (b->parent->parent->gadget &&
						b->parent->parent->gadget->type
						== GADGET_SELECT) {
					int opt_maxwidth = 0;
					struct form_option *o;

					for (o = b->parent->parent->gadget->
							data.select.items; o;
							o = o->next) {
						int opt_width;
						font_func->width(&fstyle,
								o->text,
								strlen(o->text),
								&opt_width);

						if (opt_maxwidth < opt_width)
							opt_maxwidth =opt_width;
					}
					b->width = opt_maxwidth;
					if (nsoption_bool(core_select_menu))
						b->width += SCROLLBAR_WIDTH;
				} else {
					font_func->width(&fstyle, b->text,
							b->length, &b->width);
					b->flags |= MEASURED;
				}
			}

			/* If the current text has not been measured (i.e. its
			 * width was estimated after splitting), and it fits on
			 * the line, measure it properly, so next box is placed
			 * correctly. */
			if (b->text && (x + b->width < x1 - x0) &&
					!(b->flags & MEASURED) &&
					b->next) {
				font_func->width(&fstyle, b->text,
						 b->length, &b->width);
				b->flags |= MEASURED;
			}

			x += b->width;
			if (b->space == UNKNOWN_WIDTH) {
				font_func->width(&fstyle, " ", 1, &b->space);
				/** \todo handle errors */
			}
			space_after = b->space;
			continue;
		}

		space_after = 0;

		/* inline replaced, 10.3.2 and 10.6.2 */
		assert(b->style);

		layout_find_dimensions(&content->unit_len_ctx,
				*width, -1, b, b->style,
				&b->width, &b->height,
				&max_width, &min_width,
				&max_height, &min_height,
				NULL, NULL, NULL);

		if (b->object && !(b->flags & REPLACE_DIM)) {
			layout_get_object_dimensions(b, &b->width, &b->height,
					min_width, max_width,
					min_height, max_height);
		} else if (layout_is_canvas(b)) {
			layout_canvas_dimensions(b, &b->width, &b->height,
					min_width, max_width,
					min_height, max_height);
		} else if (b->flags & IFRAME) {
			/* TODO: should we look at the content dimensions? */
			if (b->width == AUTO)
				b->width = 400;
			if (b->height == AUTO)
				b->height = 300;

			/* We reformat the iframe browser window to new
			 * dimensions in pass 2 */
		} else {
			/* form control with no object */
			if (b->width == AUTO)
				b->width = FIXTOINT(css_unit_len2device_px(
						b->style,
						&content->unit_len_ctx, INTTOFIX(1),
						CSS_UNIT_EM));
			if (b->height == AUTO)
				b->height = FIXTOINT(css_unit_len2device_px(
						b->style,
						&content->unit_len_ctx, INTTOFIX(1),
						CSS_UNIT_EM));
		}

		/* Reformat object to new box size */
		if (b->object && content_can_reformat(b->object) &&
				b->width !=
				content_get_available_width(b->object)) {
			css_fixed value = 0;
			css_unit unit = CSS_UNIT_PX;
			enum css_height_e htype = css_computed_height(b->style,
					&value, &unit);

			content_reformat(b->object, false, b->width, b->height);

			if (htype == CSS_HEIGHT_AUTO)
				b->height = content_get_height(b->object);
		}

		if (height < b->height)
			height = b->height;

		x += b->width;
		space_after = layout_atomic_space(&content->unit_len_ctx,
				font_func, b);
	}

	/* find new sides using this height */
	x0 = cx;
	x1 = cx + *width;
	find_sides(cont->float_children, cy, cy + height, &x0, &x1,
			&left, &right);
	x0 -= cx;
	x1 -= cx;

	if (indent)
		x0 += layout_text_indent(&content->unit_len_ctx,
				first->parent->parent->style, *width);

	if (x1 < x0)
		x1 = x0;

	space_after = space_before = 0;

	/* pass 2: place boxes in line: loop body executed at least once */

	NSLOG(layout, DEBUG,  "x0 %i, x1 %i, x1 - x0 %i", x0, x1, x1 - x0);

	for (x = x_previous = 0, b = first; (x <= x1 - x0 || line_nowrap) && b;
			b = b->next) {

		NSLOG(layout, DEBUG,  "pass 2: b %p, x %i", b, x);

		if (b->type == BOX_INLINE_BLOCK &&
				(css_computed_position(b->style) ==
						CSS_POSITION_ABSOLUTE ||
				 css_computed_position(b->style) ==
						CSS_POSITION_FIXED)) {
			b->x = x + space_after;

		} else if (lh__box_is_inline_flow(b)) {
			assert(b->width != UNKNOWN_WIDTH);

			x_previous = x;
			x += space_after;
			b->x = x;

			if ((b->type == BOX_INLINE && !b->inline_end) ||
					b->type == BOX_INLINE_BLOCK ||
					b->type == BOX_INLINE_FLEX) {
				b->x += b->margin[LEFT] + b->border[LEFT].width;
				x = b->x + b->padding[LEFT] + b->width +
						b->padding[RIGHT] +
						b->border[RIGHT].width +
						b->margin[RIGHT];
			} else if (b->type == BOX_INLINE) {
				b->x += b->margin[LEFT] + b->border[LEFT].width;
				x = b->x + b->padding[LEFT] + b->width;
			} else if (b->type == BOX_INLINE_END) {
				b->height = b->inline_end->height;
				x += b->padding[RIGHT] +
						b->border[RIGHT].width +
						b->margin[RIGHT];
			} else {
				x += b->width;
			}

			space_before = space_after;
			if (b->object || b->flags & REPLACE_DIM ||
					b->flags & IFRAME ||
					b->type == BOX_INLINE_BLOCK ||
					b->type == BOX_INLINE_FLEX ||
					(b->type == BOX_INLINE &&
					 b->inline_end == NULL &&
					 b->text == NULL))
				space_after = b->space != UNKNOWN_WIDTH ?
					b->space : layout_atomic_space(
					&content->unit_len_ctx, font_func, b);
			else if (b->text || b->type == BOX_INLINE_END) {
				if (b->space == UNKNOWN_WIDTH) {
					font_plot_style_from_css(
							&content->unit_len_ctx,
							b->style, &fstyle);
					/** \todo handle errors */
					font_func->width(&fstyle, " ", 1,
							 &b->space);
				}
				space_after = b->space;
			} else {
				space_after = 0;
			}
			split_box = b;
			move_y = true;
			inline_count++;
		} else if (b->type == BOX_BR) {
			b->x = x;
			b->width = 0;
			br_box = b;
			b = b->next;
			split_box = 0;
			move_y = true;
			break;

		} else {
			/* float */
			NSLOG(layout, DEBUG,  "float %p", b);

			d = b->children;
			d->float_children = 0;
			d->cached_place_below_level = 0;
			b->float_container = d->float_container = cont;

			if (!layout_float(d, *width, content))
				return false;

			NSLOG(layout, DEBUG,
			      "%p : %d %d",
			      d,
			      d->margin[TOP],
			      d->border[TOP].width);

			d->x = d->margin[LEFT] + d->border[LEFT].width;
			d->y = d->margin[TOP] + d->border[TOP].width;
			b->width = d->margin[LEFT] + d->border[LEFT].width +
					d->padding[LEFT] + d->width +
					d->padding[RIGHT] +
					d->border[RIGHT].width +
					d->margin[RIGHT];
			b->height = d->margin[TOP] + d->border[TOP].width +
					d->padding[TOP] + d->height +
					d->padding[BOTTOM] +
					d->border[BOTTOM].width +
					d->margin[BOTTOM];

			if (b->width > (x1 - x0) - x)
				place_below = true;
			if (d->style && (css_computed_clear(d->style) ==
						CSS_CLEAR_NONE ||
					(css_computed_clear(d->style) ==
						CSS_CLEAR_LEFT && left == 0) ||
					(css_computed_clear(d->style) ==
						CSS_CLEAR_RIGHT &&
						right == 0) ||
					(css_computed_clear(d->style) ==
						CSS_CLEAR_BOTH &&
						left == 0 && right == 0)) &&
					(!place_below ||
					(left == 0 && right == 0 && x == 0)) &&
					cy >= cont->clear_level &&
					cy >= cont->cached_place_below_level) {
				/* + not cleared or,
				 *   cleared and there are no floats to clear
				 * + fits without needing to be placed below or,
				 *   this line is empty with no floats
				 * + current y, cy, is below the clear level
				 *
				 * Float affects current line */
				if (b->type == BOX_FLOAT_LEFT) {
					b->x = cx + x0;
					if (b->width > 0)
						x0 += b->width;
					left = b;
				} else {
					b->x = cx + x1 - b->width;
					if (b->width > 0)
						x1 -= b->width;
					right = b;
				}
				b->y = cy;
			} else {
				/* cleared or doesn't fit on line */
				/* place below into next available space */
				int fcy = (cy > cont->clear_level) ? cy :
						cont->clear_level;
				fcy = (fcy > cont->cached_place_below_level) ?
						fcy :
						cont->cached_place_below_level;
				fy = (fy > fcy) ? fy : fcy;
				fy = (fy == cy) ? fy + height : fy;

				place_float_below(b, *width, cx, fy, cont);
				fy = b->y;
				if (d->style && (
						(css_computed_clear(d->style) ==
						CSS_CLEAR_LEFT && left != 0) ||
						(css_computed_clear(d->style) ==
						CSS_CLEAR_RIGHT &&
						right != 0) ||
						(css_computed_clear(d->style) ==
						CSS_CLEAR_BOTH &&
						(left != 0 || right != 0)))) {
					/* to be cleared below existing
					 * floats */
					if (b->type == BOX_FLOAT_LEFT)
						b->x = cx;
					else
						b->x = cx + *width - b->width;

					fcy = layout_clear(cont->float_children,
						css_computed_clear(d->style));
					if (fcy > cont->clear_level)
						cont->clear_level = fcy;
					if (b->y < fcy)
						b->y = fcy;
				}
				if (b->type == BOX_FLOAT_LEFT)
					left = b;
				else
					right = b;
			}
			add_float_to_container(cont, b);

			split_box = 0;
		}
	}

	if (x1 - x0 < x && split_box && !line_nowrap) {
		/* the last box went over the end */
		size_t split = 0;
		int w;
		bool no_wrap = css_computed_white_space(
				split_box->style) == CSS_WHITE_SPACE_NOWRAP ||
				css_computed_white_space(
				split_box->style) == CSS_WHITE_SPACE_PRE;

		x = x_previous;

		if (!no_wrap &&
		    (split_box->type == BOX_INLINE ||
		     split_box->type == BOX_TEXT) &&
		    !split_box->object &&
		    !(split_box->flags & REPLACE_DIM) &&
		    !(split_box->flags & IFRAME) &&
		    !split_box->gadget && split_box->text) {

			font_plot_style_from_css(&content->unit_len_ctx,
					split_box->style, &fstyle);
			/** \todo handle errors */
			font_func->split(&fstyle,
					 split_box->text,
					 split_box->length,
					 x1 - x0 - x - space_before,
					 &split,
					 &w);
		}

		/* split == 0 implies that text can't be split */

		if (split == 0)
			w = split_box->width;


		NSLOG(layout, DEBUG,
		      "splitting: split_box %p \"%.*s\", spilt %"PRIsizet
		      ", w %i, left %p, right %p, inline_count %u",
		      split_box,
		      (int)split_box->length,
		      split_box->text,
		      split,
		      w,
		      left,
		      right,
		      inline_count);

		if ((split == 0 || x1 - x0 <= x + space_before + w) &&
				!left && !right && inline_count == 1) {
			/* first word of box doesn't fit, but no floats and
			 * first box on line so force in */
			int ww = x1 - x0 - x - space_before;
			size_t sh = 0;
			if (!no_wrap && split_box->text && !split_box->object &&
					!split_box->gadget &&
					(split_box->type == BOX_TEXT ||
					split_box->type == BOX_INLINE) &&
					w > ww)
				sh = layout_shy_fit(font_func, &fstyle,
						split_box->text,
						split_box->length, 0, ww, &w);
			if (sh != 0) {
				/* (Zenix patch 0026) at a soft hyphen */
				if (!layout_text_box_split(content, &fstyle,
						split_box, sh, w))
					return false;
				b = split_box->next;
			} else if (!no_wrap && split_box->text && !split_box->object &&
					!split_box->gadget &&
					(split_box->type == BOX_TEXT ||
					split_box->type == BOX_INLINE) &&
					w > ww && layout_wrap_anywhere(
					split_box->style)) {
				/* (Zenix patch 0026) the word broken where
				 * the line ends */
				size_t p = layout_fit_chars(font_func, &fstyle,
						split_box->text, split ? split :
						split_box->length, ww, &w);
				if (p < split_box->length &&
						!layout_text_box_split(content,
						&fstyle, split_box, p, w))
					return false;
				b = split_box->next;
			} else if (split == 0 || split == split_box->length) {
				/* only one word in this box, or not text
				 * or white-space:nowrap */
				b = split_box->next;
			} else {
				/* cut off first word for this line */
				if (!layout_text_box_split(content, &fstyle,
						split_box, split, w))
					return false;
				b = split_box->next;
			}
			x += space_before + w;

			NSLOG(layout, DEBUG,  "forcing");

		} else if ((split == 0 || x1 - x0 <= x + space_before + w) &&
				inline_count == 1) {
			/* first word of first box doesn't fit, but a float is
			 * taking some of the width so move below it */
			assert(left || right);
			used_height = 0;
			if (left) {

				NSLOG(layout, DEBUG,
				      "cy %i, left->y %i, left->height %i",
				      cy,
				      left->y,
				      left->height);

				used_height = left->y + left->height - cy + 1;

				NSLOG(layout, DEBUG,  "used_height %i",
				      used_height);

			}
			if (right && used_height <
					right->y + right->height - cy + 1)
				used_height = right->y + right->height - cy + 1;

			if (used_height < 0)
				used_height = 0;

			b = split_box;

			NSLOG(layout, DEBUG,  "moving below float");

		} else if (split == 0 || x1 - x0 <= x + space_before + w) {
			/* first word of box doesn't fit so leave box for next
			 * line (Zenix patch 0026: but its part to a soft
			 * hyphen that fits stays) */
			size_t sh = split == 0 ? 0 : layout_shy_fit(font_func,
					&fstyle, split_box->text,
					split_box->length, 0,
					x1 - x0 - x - space_before, &w);
			b = split_box;
			if (sh != 0) {
				if (!layout_text_box_split(content, &fstyle,
						split_box, sh, w))
					return false;
				b = split_box->next;
				x += space_before + w;
			} else if (space_before == 0 && split_box != first) {
				/* (Zenix patch 0032) no space before it: no
				 * break there either ("<code>a b</code>,"
				 * does not break before the comma); the line
				 * ends at the last space before it */
				struct box *q;
				for (q = split_box->prev; q != NULL; q = q->prev) {
					if ((q->type == BOX_INLINE ||
							q->type == BOX_INLINE_END ||
							q->type == BOX_TEXT) &&
							q->space) {
						b = q->next;	/* (after it) */
						break;
					}
					if (q->type == BOX_TEXT && q->text &&
							q->length > 0 &&
							(q->text[q->length - 1] == '-' ||
							q->text[q->length - 1] == '/' ||
							(q->length >= 2 && (unsigned char)
							q->text[q->length - 1] == 0xAD &&
							(unsigned char) q->text[q->length - 2]
							== 0xC2)))
						break;	/* (a break after a hyphen,
							 * slash or soft hyphen) */
					if (q->type == BOX_INLINE ||
							q->type == BOX_INLINE_END) {
					} else if (q->type == BOX_TEXT && q->text) {
						size_t k = q->length;
						while (k > 0 && q->text[k - 1] != ' ')
							k--;
						if (k > 1) {
							plot_font_style_t qs;
							int qw = 0;
							font_plot_style_from_css(
								&content->unit_len_ctx,
								q->style, &qs);
							font_func->width(&qs, q->text,
									k - 1, &qw);
							if (!layout_text_box_split(
									content, &qs, q,
									k - 1, qw))
								return false;
							b = q->next;
							break;
						}
					} else
						break;
					if (q == first)
						break;
				}
			}

			NSLOG(layout, DEBUG,  "leaving for next line");

		} else {
			/* fit as many words as possible */
			assert(split != 0);

			NSLOG(layout, DEBUG,
			      "'%.*s' %i %"PRIsizet" %i",
			      (int)split_box->length, split_box->text,
			      x1 - x0, split, w);

			if (split != split_box->length) {
				/* (Zenix patch 0026) the next word's part to
				 * a soft hyphen, if one fits */
				int sw = w;
				size_t sh = layout_shy_fit(font_func, &fstyle,
						split_box->text,
						split_box->length, split +
						(split_box->text[split] == ' '),
						x1 - x0 - x - space_before, &sw);
				if (sh != 0)
					split = sh, w = sw;
				if (!layout_text_box_split(content, &fstyle,
						split_box, split, w))
					return false;
				b = split_box->next;
			}
			x += space_before + w;

			NSLOG(layout, DEBUG,  "fitting words");

		}
		move_y = true;
	}

	/* set positions */
	switch (css_computed_text_align(first->parent->parent->style)) {
	case CSS_TEXT_ALIGN_RIGHT:
	case CSS_TEXT_ALIGN_LIBCSS_RIGHT:
		x0 = x1 - x;
		break;
	case CSS_TEXT_ALIGN_CENTER:
	case CSS_TEXT_ALIGN_LIBCSS_CENTER:
		x0 = (x0 + (x1 - x)) / 2;
		break;
	case CSS_TEXT_ALIGN_LEFT:
	case CSS_TEXT_ALIGN_LIBCSS_LEFT:
	case CSS_TEXT_ALIGN_JUSTIFY:
		/* leave on left */
		break;
	case CSS_TEXT_ALIGN_DEFAULT:
		/* None; consider text direction */
		switch (css_computed_direction(first->parent->parent->style)) {
		case CSS_DIRECTION_LTR:
			/* leave on left */
			break;
		case CSS_DIRECTION_RTL:
			x0 = x1 - x;
			break;
		}
		break;
	}

	for (d = first; d != b; d = d->next) {
		d->flags &= ~NEW_LINE;

		if (d->type == BOX_INLINE_BLOCK &&
				(css_computed_position(d->style) ==
						CSS_POSITION_ABSOLUTE ||
				 css_computed_position(d->style) ==
						CSS_POSITION_FIXED)) {
			/* positioned inline-blocks:
			 * set static position (x,y) only, rest of positioning
			 * is handled later */
			d->x += x0;
			d->y = *y;
			continue;
		} else if ((d->type == BOX_INLINE &&
				lh__box_is_replace(d) == false) ||
				d->type == BOX_BR ||
				d->type == BOX_TEXT ||
				d->type == BOX_INLINE_END) {
			/* regular (non-replaced) inlines */
			d->x += x0;
			d->y = *y - d->padding[TOP];

			if (d->type == BOX_TEXT && d->height > used_height) {
				/* text */
				used_height = d->height;
			}
		} else if ((d->type == BOX_INLINE) ||
				d->type == BOX_INLINE_BLOCK) {
			/* replaced inlines and inline-blocks */
			d->x += x0;
			d->y = *y + d->border[TOP].width + d->margin[TOP];
			h = d->margin[TOP] + d->border[TOP].width +
					d->padding[TOP] + d->height +
					d->padding[BOTTOM] +
					d->border[BOTTOM].width +
					d->margin[BOTTOM];
			if (used_height < h)
				used_height = h;
		}
	}

	first->flags |= NEW_LINE;

	assert(b != first || (move_y && 0 < used_height && (left || right)));

	/* (Zenix patch 0027) vertical alignment as CSS has it: every box's
	 * baseline on the line's, the block's strut in the line (its line
	 * height, its font's baseline in it), a text's baseline half its
	 * leading above its font's ascent, an inline block's at its last
	 * line's (a form field's at its text's), a picture's bottom margin
	 * edge on the baseline; top, bottom, middle, text-top, text-bottom,
	 * super, sub and lengths. Upstream put inline blocks and pictures at
	 * the line's top and text at 0.75 of the leftover height. */
	{
		const struct css_unit_ctx *uc = &content->unit_len_ctx;
		const css_computed_style *bs = first->parent != NULL &&
				first->parent->parent != NULL ?
				first->parent->parent->style : NULL;
		int sa = 0, sd = 0, B = 0, bottom = 0, top_h = 0, ex = 0, pass;
		bool any = false;
		if (bs != NULL) {
			layout_font_ad(uc, bs, &sa, &sd);
			ex = (sa + sd) / 4;		/* (half the x-height) */
		}
		/* (the strut; not in quirks mode for a line without text) */
		if (bs != NULL && !(content->quirks ==
				DOM_DOCUMENT_QUIRKS_MODE_FULL &&
				!has_text_children)) {
			int lh = line_height(uc, bs);
			B = (lh - sa - sd) / 2 + sa;
			bottom = lh;			/* (the line's bottom) */
		}
		/* each box's height (hm) and baseline from its top (A) */
		for (pass = 0; pass < 2; pass++)
		for (d = (pass == 1 && bottom < top_h ? (bottom = top_h, first) :
				first); d != b; d = d->next) {
			int A, hm, va_off = 0, a = 0, dd = 0;
			enum css_vertical_align_e va;
			css_fixed value = 0;
			css_unit unit = CSS_UNIT_PX;
			bool block = d->type == BOX_INLINE_BLOCK ||
				(d->type == BOX_INLINE && d->inline_end == NULL);
			if (!(d->type == BOX_TEXT || d->type == BOX_BR ||
					d->type == BOX_INLINE ||
					d->type == BOX_INLINE_END ||
					d->type == BOX_INLINE_BLOCK) ||
					d->style == NULL)
				continue;
			/* (Zenix patch 0037) a positioned box keeps its static
			 * place at the line's top (Tailwind's sr-only 1 x 1
			 * box with overflow hidden sat on the baseline) */
			if (d->type == BOX_INLINE_BLOCK &&
					(css_computed_position(d->style) ==
					CSS_POSITION_ABSOLUTE ||
					css_computed_position(d->style) ==
					CSS_POSITION_FIXED))
				continue;
			any = true;
			layout_font_ad(uc, d->style, &a, &dd);
			if (block) {
				hm = d->margin[TOP] + d->border[TOP].width +
					d->padding[TOP] + d->height +
					d->padding[BOTTOM] +
					d->border[BOTTOM].width +
					d->margin[BOTTOM];
				if (d->object != NULL || (d->gadget != NULL &&
						(d->gadget->type == GADGET_CHECKBOX ||
						d->gadget->type == GADGET_RADIO ||
						d->gadget->type == GADGET_IMAGE)) ||
						!layout_has_text(d, 0)) {
					A = hm;		/* (bottom margin edge) */
				} else if (d->type == BOX_INLINE_BLOCK &&
						d->gadget == NULL &&
						css_computed_overflow_y(d->style)
						!= CSS_OVERFLOW_VISIBLE) {
					A = hm;		/* (CSS 2.1 10.8.1) */
				} else if (d->type == BOX_INLINE_BLOCK &&
						d->gadget == NULL &&
						layout_last_baseline(uc, d, 0,
						&A)) {
					A += d->margin[TOP] +
						d->border[TOP].width;
				} else {
					/* its last line's baseline: a field's
					 * text centred in it, else a line of
					 * its own line height at its bottom */
					int c = d->gadget != NULL ? d->height :
						line_height(uc, d->style);
					A = hm - d->margin[BOTTOM] -
						d->border[BOTTOM].width -
						d->padding[BOTTOM] -
						(c - ((c - a - dd) / 2 + a));
				}
			} else {
				hm = d->type == BOX_TEXT ? d->height :
					line_height(uc, d->style);
				A = (hm - a - dd) / 2 + a;
			}
			/* (a text straight in the block has the block's
			 * style: a cell's vertical-align is not the text's) */
			va = d->style == bs ? CSS_VERTICAL_ALIGN_BASELINE :
				css_computed_vertical_align(d->style, &value,
					&unit);
			switch (va) {
			case CSS_VERTICAL_ALIGN_SUPER:
				va_off = (sa + sd) / 3;
				break;
			case CSS_VERTICAL_ALIGN_SUB:
				va_off = -(sa + sd) / 5;
				break;
			case CSS_VERTICAL_ALIGN_SET:
				va_off = unit == CSS_UNIT_PCT ?
					FPCT_OF_INT_TOINT(value,
					line_height(uc, d->style)) :
					FIXTOINT(css_unit_len2device_px(
					d->style, uc, value, unit));
				break;
			default:
				break;
			}
			if (pass == 0) {
				/* the baseline and the depth below it */
				if (va == CSS_VERTICAL_ALIGN_TOP ||
						va == CSS_VERTICAL_ALIGN_BOTTOM) {
					if (top_h < hm)
						top_h = hm;
					continue;
				}
				if (va == CSS_VERTICAL_ALIGN_MIDDLE)
					A = hm / 2 + ex;
				else if (va == CSS_VERTICAL_ALIGN_TEXT_TOP)
					A = sa;
				else if (va == CSS_VERTICAL_ALIGN_TEXT_BOTTOM)
					A = hm - sd;
				A += va_off;
				if (B < A) {
					bottom += A - B;
					B = A;
				}
				if (bottom < B + hm - A)
					bottom = B + hm - A;
				continue;
			}
			/* pass 1: the box's top in the line */
			if (va == CSS_VERTICAL_ALIGN_TOP)
				A = B;
			else if (va == CSS_VERTICAL_ALIGN_BOTTOM)
				A = B - (bottom - hm);
			else if (va == CSS_VERTICAL_ALIGN_MIDDLE)
				A = hm / 2 + ex + va_off;
			else if (va == CSS_VERTICAL_ALIGN_TEXT_TOP)
				A = sa + va_off;
			else if (va == CSS_VERTICAL_ALIGN_TEXT_BOTTOM)
				A = hm - sd + va_off;
			else
				A += va_off;
			if (block)
				d->y = *y + B - A + d->margin[TOP] +
					d->border[TOP].width;
			else if (d->type == BOX_TEXT || d->type == BOX_BR)
				d->y = *y + B - A;
			else
				d->y = *y + B - A + (hm - d->height) / 2 -
					d->padding[TOP];
		}
		if (any)
			used_height = bottom < top_h ? top_h : bottom;
	}

	/* handle clearance for br */
	if (br_box && css_computed_clear(br_box->style) != CSS_CLEAR_NONE) {
		int clear_y = layout_clear(cont->float_children,
				css_computed_clear(br_box->style));
		if (used_height < clear_y - cy)
			used_height = clear_y - cy;
	}

	if (move_y)
		*y += used_height;
	*next_box = b;
	*width = x; /* return actual width */
	return true;
}


/* (Zenix patch 0032) the fraction of a pixel the lines of a block formatting
 * context have so far been drawn short (+) or long (-): carried from line to
 * line and block to block, as Firefox's fractional positions add up */
static css_fixed lh_frac;

/**
 * Layout lines of text or inline boxes with floats.
 *
 * \param box inline container box
 * \param width horizontal space available
 * \param cont ancestor box which defines horizontal space, for floats
 * \param cx box position relative to cont
 * \param cy box position relative to cont
 * \param content  memory pool for any new boxes
 * \return true on success, false on memory exhaustion
 */
static bool layout_inline_container(struct box *inline_container, int width,
		struct box *cont, int cx, int cy, html_content *content)
{
	bool first_line = true;
	bool has_text_children;
	struct box *c, *next;
	int y = 0;
	int curwidth,maxwidth = width;
	css_fixed lhx;		/* (patch 0032) */

	assert(inline_container->type == BOX_INLINE_CONTAINER);

	NSLOG(layout, DEBUG,
	      "inline_container %p, width %i, cont %p, cx %i, cy %i",
	      inline_container,
	      width,
	      cont,
	      cx,
	      cy);


	has_text_children = false;
	for (c = inline_container->children; c; c = c->next) {
		bool is_pre = false;

		if (c->style) {
			enum css_white_space_e whitespace;

			whitespace = css_computed_white_space(c->style);

			is_pre = (whitespace == CSS_WHITE_SPACE_PRE ||
				whitespace == CSS_WHITE_SPACE_PRE_LINE ||
				whitespace == CSS_WHITE_SPACE_PRE_WRAP);
		}

		if ((lh__box_is_object(c) == false &&
				c->text && (c->length || is_pre)) ||
				c->type == BOX_BR)
			has_text_children = true;
	}

	/** \todo fix wrapping so that a box with horizontal scrollbar will
	 * shrink back to 'width' if no word is wider than 'width' (Or just set
	 * curwidth = width and have the multiword lines wrap to the min width)
	 */
	{
		const css_computed_style *bs = inline_container->parent ?
			inline_container->parent->style : NULL;
		lhx = bs ? line_height_fx(&content->unit_len_ctx, bs) : 0;
		if ((lhx & (INTTOFIX(1) - 1)) == 0)
			lhx = 0;	/* (whole pixels: nothing to spread) */
	}
	for (c = inline_container->children; c; ) {
		int y0 = y;

		NSLOG(layout, DEBUG, "c %p", c);

		curwidth = inline_container->width;
		if (!layout_line(c, &curwidth, &y, cx, cy + y, cont, first_line,
				has_text_children, content, &next))
			return false;
		if (lhx && y - y0 == FIXTOINT(lhx + INTTOFIX(1) / 2)) {
			/* (patch 0032) a line of the block's own height: the
			 * fraction carried to the next */
			lh_frac += lhx - INTTOFIX(y - y0);
			if (lh_frac <= -INTTOFIX(1) / 2) {
				y--;
				lh_frac += INTTOFIX(1);
			} else if (lh_frac >= INTTOFIX(1) / 2) {
				y++;
				lh_frac -= INTTOFIX(1);
			}
		}
		maxwidth = max(maxwidth,curwidth);
		c = next;
		first_line = false;
	}

	inline_container->width = maxwidth;
	inline_container->height = y;

	/* (patch 0042) CSS 2.1 9.4.2: lines of nothing but empty inline
	 * boxes (no text, no margins, padding or borders, no replaced
	 * content such as an image or a form field: the halves of an <a>
	 * split around a block, as Hacker News's vote arrow) are zero
	 * height. */
	if (!has_text_children) {
		bool empty = inline_container->children != NULL;
		for (c = inline_container->children; c && empty; c = c->next) {
			int k;
			if ((c->type != BOX_INLINE && c->type != BOX_INLINE_END) ||
					lh__box_is_object(c) || c->gadget) {
				empty = false;
				break;
			}
			for (k = 0; k < 4; k++)
				if (c->margin[k] || c->padding[k] ||
						(c->border && c->border[k].width))
					empty = false;
		}
		if (empty)
			inline_container->height = 0;
	}

	return true;
}


/* Documented in layout_intertnal.h */
/* Multi-column layout (Zenix patch 0032): the block's content is laid out
 * once at the width of one column, then cut into pieces (each in-flow child
 * block whole, each line of an inline container), and the pieces are dealt
 * out into the columns in order, the columns as short as lets them all fit
 * (column-fill: balance). */
struct mc_piece { struct box *b; struct box *c; int top, bottom; };

static struct box *mc_busy;

static bool layout_multicol(struct box *block, int viewport_height,
		html_content *content)
{
	css_fixed len;
	css_unit unit;
	int32_t cnt = 0;
	int W = block->width, gap, cw, n = 0, i, np = 0, cap = 0, h, k;
	bool auto_h = block->height == AUTO, ok;
	struct mc_piece *p = NULL;
	struct box *c, *b, *save = mc_busy;

	if (css_computed_column_count(block->style, &cnt) ==
			CSS_COLUMN_COUNT_SET)
		n = FIXTOINT(cnt);
	gap = FIXTOINT(css_unit_len2device_px(block->style,
			&content->unit_len_ctx, INTTOFIX(1), CSS_UNIT_EM));
	if (css_computed_column_gap(block->style, &len, &unit) ==
			CSS_COLUMN_GAP_SET && unit != CSS_UNIT_PCT)
		gap = FIXTOINT(css_unit_len2device_px(block->style,
				&content->unit_len_ctx, len, unit));
	if (gap < 0)
		gap = 0;
	if (css_computed_column_width(block->style, &len, &unit) ==
			CSS_COLUMN_WIDTH_SET && unit != CSS_UNIT_PCT) {
		int w = FIXTOINT(css_unit_len2device_px(block->style,
				&content->unit_len_ctx, len, unit));
		int m = w > 0 ? (W + gap) / (w + gap) : 1;
		if (m < 1)
			m = 1;
		if (n <= 0 || m < n)
			n = m;
	}
	if (n > 64)
		n = 64;
	mc_busy = block;
	if (n <= 1) {
		ok = layout_block_context(block, viewport_height, content);
		mc_busy = save;
		return ok;
	}
	cw = (W - (n - 1) * gap) / n;
	if (cw < 1)
		cw = 1;
	block->width = cw;
	ok = layout_block_context(block, viewport_height, content);
	block->width = W;
	mc_busy = save;
	if (!ok)
		return false;

	/* the pieces */
	for (c = block->children; c; c = c->next) {
		if (c->style && (css_computed_position(c->style) ==
				CSS_POSITION_ABSOLUTE ||
				css_computed_position(c->style) ==
				CSS_POSITION_FIXED))
			continue;
		if (np + 64 > cap) {
			struct mc_piece *q = realloc(p, (cap + 256) *
					sizeof *p);
			if (q == NULL) {
				free(p);
				return true;	/* one column: still drawn */
			}
			p = q;
			cap += 256;
		}
		if (c->type == BOX_INLINE_CONTAINER) {
			int bot = INT_MIN;
			for (b = c->children; b; b = b->next) {
				int t, e;
				if (lh__box_is_float_box(b))
					continue;
				t = b->y - b->border[TOP].width;
				e = b->y + b->padding[TOP] + b->height +
					b->padding[BOTTOM] +
					b->border[BOTTOM].width;
				if (b->type == BOX_INLINE_END)
					continue;
				if (bot == INT_MIN || t >= bot) {
					if (np + 1 >= cap)
						break;
					p[np].b = b;
					p[np].c = c;
					p[np].top = c->y + t;
					p[np].bottom = c->y + e;
					np++;
					bot = e;
				} else {
					if (e > bot)
						bot = e;
					if (c->y + e > p[np - 1].bottom)
						p[np - 1].bottom = c->y + e;
					if (c->y + t < p[np - 1].top)
						p[np - 1].top = c->y + t;
				}
			}
		} else {
			p[np].b = c;
			p[np].c = NULL;
			p[np].top = c->y - c->border[TOP].width;
			p[np].bottom = c->y + c->padding[TOP] + c->height +
				c->padding[BOTTOM] + c->border[BOTTOM].width;
			np++;
		}
	}
	if (np < 2) {
		free(p);
		return true;
	}

	/* balance: the shortest column height that deals the pieces out
	 * into n columns */
	h = (p[np - 1].bottom - p[0].top + n - 1) / n;
	for (k = 0; k < 200; k++) {
		int cols = 1, s = p[0].top, more = INT_MAX;
		for (i = 1; i < np; i++) {
			if (p[i].bottom - s > h) {
				int over = p[i].bottom - s - h;
				if (over < more)
					more = over;
				cols++;
				s = p[i].top;
			}
		}
		if (cols <= n)
			break;
		h += more > 0 && more != INT_MAX ? more : 1;
	}

	/* deal them out */
	{
		int col = 0, s = p[0].top, s0 = p[0].top, tallest = 0;
		for (i = 0; i < np; i++) {
			int dx, dy;
			if (i > 0 && p[i].bottom - s > h && col < n - 1) {
				col++;
				s = p[i].top;
			}
			dx = col * (cw + gap);
			dy = s0 - s;
			if (p[i].bottom - s > tallest)
				tallest = p[i].bottom - s;
			if (p[i].c == NULL) {
				p[i].b->x += dx;
				p[i].b->y += dy;
			} else {
				struct box *e = i + 1 < np &&
					p[i + 1].c == p[i].c ? p[i + 1].b : NULL;
				for (b = p[i].b; b && b != e; b = b->next) {
					if (lh__box_is_float_box(b))
						continue;
					b->x += dx;
					b->y += dy;
				}
			}
		}
		/* (a margin at a column's end is truncated, as Firefox) */
		if (auto_h)
			block->height = s0 + tallest - block->padding[TOP];
	}
	free(p);
	return true;
}

static bool layout_block_context_1(struct box *block, int viewport_height,
		html_content *content);
bool layout_block_context(
		struct box *block,
		int viewport_height,
		html_content *content)
{
	/* (patch 0032) each formatting context its own line fraction */
	css_fixed was = lh_frac;
	bool ok;
	lh_frac = 0;
	ok = layout_block_context_1(block, viewport_height, content);
	lh_frac = was;
	return ok;
}

static bool layout_block_context_1(
		struct box *block,
		int viewport_height,
		html_content *content)
{
	struct box *box;
	int cx, cy;  /**< current coordinates */
	int max_pos_margin = 0;
	int max_neg_margin = 0;
	int y = 0;
	int lm, rm;
	struct box *margin_collapse = NULL;
	bool in_margin = false;
	int ic_pend = 0;	/* (patch 0032: a floats-only line's margin) */
	struct box *from;	/* (patch 0032) */
	css_fixed gadget_size;
	css_unit gadget_unit; /* Checkbox / radio buttons */

	assert(block->type == BOX_BLOCK ||
			block->type == BOX_INLINE_BLOCK ||
			block->type == BOX_TABLE_CELL ||
			block->type == BOX_FLEX ||
			block->type == BOX_INLINE_FLEX);
	assert(block->width != UNKNOWN_WIDTH);
	assert(block->width != AUTO);

	if (block != mc_busy && lh__box_is_multicol(block))
		return layout_multicol(block, viewport_height, content);
	if (block->height == AUTO)	/* (patch 0032: a flex or grid item) */
		block->height = layout_aspect_height(block);

	block->float_children = NULL;
	block->cached_place_below_level = 0;
	block->clear_level = 0;

	/* special case if the block contains an object */
	if (block->object) {
		int temp_width = block->width;
		if (!layout_block_object(block))
			return false;
		layout_get_object_dimensions(block, &temp_width,
				&block->height, INT_MIN, INT_MAX,
				INT_MIN, INT_MAX);
		return true;
	} else if (block->flags & REPLACE_DIM) {
		return true;
	}

	/* special case if the block contains an radio button or checkbox */
	if (block->gadget && (block->gadget->type == GADGET_RADIO ||
			block->gadget->type == GADGET_CHECKBOX)) {
		/* form checkbox or radio button
		 * if width or height is AUTO, set it to 1em */
		gadget_unit = CSS_UNIT_EM;
		gadget_size = INTTOFIX(1);
		if (block->height == AUTO)
			block->height = FIXTOINT(css_unit_len2device_px(
					block->style,
					&content->unit_len_ctx,
					gadget_size, gadget_unit));
	}

	box = block->children;
	/* set current coordinates to top-left of the block */
	cx = 0;
	y = cy = block->padding[TOP];
	if (box)
		box->y = block->padding[TOP];

	/* Step through the descendants of the block in depth-first order, but
	 * not into the children of boxes which aren't blocks. For example, if
	 * the tree passed to this function looks like this (box->type shown):
	 *
	 *  block -> BOX_BLOCK
	 *             BOX_BLOCK * (1)
	 *               BOX_INLINE_CONTAINER * (2)
	 *                 BOX_INLINE
	 *                 BOX_TEXT
	 *                 ...
	 *             BOX_BLOCK * (3)
	 *               BOX_TABLE * (4)
	 *                 BOX_TABLE_ROW
	 *                   BOX_TABLE_CELL
	 *                     ...
	 *                   BOX_TABLE_CELL
	 *                     ...
	 *               BOX_BLOCK * (5)
	 *                 BOX_INLINE_CONTAINER * (6)
	 *                   BOX_TEXT
	 *                   ...
	 * then the while loop will visit each box marked with *, setting box
	 * to each in the order shown. */
	while (box) {
		enum css_overflow_e overflow_x = CSS_OVERFLOW_VISIBLE;
		enum css_overflow_e overflow_y = CSS_OVERFLOW_VISIBLE;

		assert(box->type == BOX_BLOCK ||
				box->type == BOX_FLEX ||
				box->type == BOX_TABLE ||
				box->type == BOX_INLINE_CONTAINER);

		/* Tables are laid out before being positioned, because the
		 * position depends on the width which is calculated in
		 * table layout. Blocks and inline containers are positioned
		 * before being laid out, because width is not dependent on
		 * content, and the position is required during layout for
		 * correct handling of floats.
		 */

		if (box->style &&
				(css_computed_position(box->style) ==
					CSS_POSITION_ABSOLUTE ||
				 css_computed_position(box->style) ==
					CSS_POSITION_FIXED)) {
			box->x = box->parent->padding[LEFT];
			/* absolute positioned; this element will establish
			 * its own block context when it gets laid out later,
			 * so no need to look at its children now. */
			goto advance_to_next_box;
		}

		/* If we don't know which box the current margin collapses
		 * through to, find out.  Update the pos/neg margin values. */
		if (margin_collapse == NULL) {
			margin_collapse = layout_next_margin_block(
					&content->unit_len_ctx, box, block,
					viewport_height,
					&max_pos_margin, &max_neg_margin);
			/* We have a margin that has not yet been applied. */
			in_margin = true;
		}

		/* Clearance. */
		y = 0;
		if (box->style && css_computed_clear(box->style) !=
				CSS_CLEAR_NONE)
			y = layout_clear(block->float_children,
					css_computed_clear(box->style));

		/* Find box's overflow properties */
		if (box->style) {
			overflow_x = css_computed_overflow_x(box->style);
			overflow_y = css_computed_overflow_y(box->style);
		}

		/* Blocks establishing a block formatting context get minimum
		 * left and right margins to avoid any floats. */
		lm = rm = 0;

		if (box->type == BOX_FLEX ||
		    box->type == BOX_BLOCK ||
		    box->flags & IFRAME) {
			if (lh__box_is_object(box) == false &&
					box->style &&
					(overflow_x != CSS_OVERFLOW_VISIBLE ||
					 overflow_y != CSS_OVERFLOW_VISIBLE ||
					 lh__box_new_bfc(box))) {
				/* box establishes new block formatting context
				 * so available width may be diminished due to
				 * floats. */
				int x0, x1, top;
				struct box *left, *right;
				top = cy + max_pos_margin - max_neg_margin;
				top = (top > y) ? top : y;
				x0 = cx;
				x1 = cx + box->parent->width -
						box->parent->padding[LEFT] -
						box->parent->padding[RIGHT];
				find_sides(block->float_children, top, top,
						&x0, &x1, &left, &right);
				/* calculate min required left & right margins
				 * needed to avoid floats */
				lm = x0 - cx;
				rm = cx + box->parent->width -
						box->parent->padding[LEFT] -
						box->parent->padding[RIGHT] -
						x1;
			}
			layout_block_find_dimensions(&content->unit_len_ctx,
					box->parent->width,
					viewport_height, lm, rm, box);
			if (box->type == BOX_BLOCK && !(box->flags & IFRAME)) {
				layout_block_add_scrollbar(box, RIGHT);
				layout_block_add_scrollbar(box, BOTTOM);
			}
		} else if (box->type == BOX_TABLE) {
			if (box->style != NULL) {
				enum css_width_e wtype;
				css_fixed width = 0;
				css_unit unit = CSS_UNIT_PX;

				wtype = css_computed_width(box->style, &width,
						&unit);

				if (wtype == CSS_WIDTH_AUTO) {
					/* max available width may be
					 * diminished due to floats. */
					int x0, x1, top;
					struct box *left, *right;
					top = cy + max_pos_margin -
							max_neg_margin;
					top = (top > y) ? top : y;
					x0 = cx;
					x1 = cx + box->parent->width -
						box->parent->padding[LEFT] -
						box->parent->padding[RIGHT];
					find_sides(block->float_children,
						top, top, &x0, &x1,
						&left, &right);
					/* calculate min required left & right
					 * margins needed to avoid floats */
					lm = x0 - cx;
					rm = cx + box->parent->width -
						box->parent->padding[LEFT] -
						box->parent->padding[RIGHT] -
						x1;
				}
			}
			if (!layout_table(box, box->parent->width - lm - rm,
					content))
				return false;
			layout_solve_width(box, box->parent->width, box->width,
					lm, rm, -1, -1);
		}

		/* Position box: horizontal. */
		box->x = box->parent->padding[LEFT] + box->margin[LEFT] +
				box->border[LEFT].width;
		cx += box->x;

		/* Position box: vertical. */
		if (box->border[TOP].width) {
			box->y += box->border[TOP].width;
			cy += box->border[TOP].width;
		}

		/* Vertical margin */
		if (((box->type == BOX_BLOCK && (box->flags & HAS_HEIGHT)) ||
		     box->type == BOX_FLEX ||
		     box->type == BOX_TABLE ||
		     (box->type == BOX_INLINE_CONTAINER &&
		      !box_is_first_child(box) &&
		      !layout_ic_floats_only(box)) ||
		     margin_collapse == box) &&
		    in_margin == true) {
			/* Margin goes above this box. */
			cy += max_pos_margin - max_neg_margin;
			box->y += max_pos_margin - max_neg_margin;

			/* Current margin has been applied. */
			in_margin = false;
			max_pos_margin = max_neg_margin = 0;
		}

		/* Handle clearance */
		if (box->type != BOX_INLINE_CONTAINER &&
				(y > 0) && (cy < y)) {
			/* box clears something*/
			box->y += y - cy;
			cy = y;
		}

		/* Unless the box has an overflow style of visible, the box
		 * establishes a new block context. */
		if (box->type == BOX_FLEX ||
				(box->type == BOX_BLOCK && box->style &&
				 (overflow_x != CSS_OVERFLOW_VISIBLE ||
				  overflow_y != CSS_OVERFLOW_VISIBLE ||
				  lh__box_new_bfc(box)))) {

			if (box->type == BOX_FLEX) {
				if (!layout_flex(box, box->width, content)) {
					return false;
				}
			} else {
				layout_block_context(box,
						viewport_height, content);
			}

			cy += box->padding[TOP];

			if (box->height == AUTO) {
				box->height = 0;
				layout_block_add_scrollbar(box, BOTTOM);
			}

			cx -= box->x;
			cy += box->height + box->padding[BOTTOM] +
					box->border[BOTTOM].width;
			y = box->y + box->padding[TOP] + box->height +
					box->padding[BOTTOM] +
					box->border[BOTTOM].width;

			/* Skip children, because they are done in the new
			 * block context */
			goto advance_to_next_box;
		}

		NSLOG(layout, DEBUG,  "box %p, cx %i, cy %i, width %i",
				box, cx, cy, box->width);

		/* Layout (except tables). */
		if (box->object) {
			if (!layout_block_object(box))
				return false;

		} else if (box->type == BOX_INLINE_CONTAINER) {
			box->width = box->parent->width;
			if (in_margin && layout_ic_floats_only(box)) {
				/* (patch 0032) its floats below the margins so
				 * far, as Firefox; the margins go on collapsing
				 * with the next box's */
				ic_pend = max_pos_margin - max_neg_margin;
				box->y += ic_pend;
				cy += ic_pend;
			}
			if (!layout_inline_container(box, box->width, block,
					cx, cy, content))
				return false;
			cy -= ic_pend;

		} else if (box->type == BOX_TABLE) {
			/* Move down to avoid floats if necessary. */
			int x0, x1;
			struct box *left, *right;
			y = cy;
			while (1) {
				enum css_width_e wtype;
				css_fixed width = 0;
				css_unit unit = CSS_UNIT_PX;

				wtype = css_computed_width(box->style,
						&width, &unit);

				x0 = cx;
				x1 = cx + box->parent->width;
				find_sides(block->float_children, y,
						y + box->height,
						&x0, &x1, &left, &right);
				if (wtype == CSS_WIDTH_AUTO)
					break;
				if (box->width <= x1 - x0)
					break;
				if (!left && !right)
					break;
				else if (!left)
					y = right->y + right->height + 1;
				else if (!right)
					y = left->y + left->height + 1;
				else if (left->y + left->height <
						right->y + right->height)
					y = left->y + left->height + 1;
				else
					y = right->y + right->height + 1;
			}
			box->x += x0 - cx;
			cx = x0;
			box->y += y - cy;
			cy = y;
		}

		/* Advance to next box. */
		if (box->type == BOX_BLOCK && !box->object && !(box->iframe) &&
				box->children) {
			/* Down into children. */

			if (box == margin_collapse) {
				/* Current margin collapsed though to this box.
				 * Unset margin_collapse. */
				margin_collapse = NULL;
			}

			y = box->padding[TOP];
			box = box->children;
			box->y = y;
			cy += y;
			continue;
		} else if (box->type == BOX_BLOCK || box->object ||
				box->flags & IFRAME)
			cy += box->padding[TOP];

		if (box->type == BOX_BLOCK && box->height == AUTO) {
			box->height = 0;
			layout_block_add_scrollbar(box, BOTTOM);
		}

		cy += box->height + box->padding[BOTTOM] +
				box->border[BOTTOM].width;
		cx -= box->x;
		y = box->y + box->padding[TOP] + box->height +
				box->padding[BOTTOM] +
				box->border[BOTTOM].width - ic_pend;
		ic_pend = 0;

	advance_to_next_box:
		if (!box->next) {
			/* No more siblings:
			 * up to first ancestor with a sibling. */

			do {
				if (box == margin_collapse) {
					/* Current margin collapsed though to
					 * this box.  Unset margin_collapse. */
					margin_collapse = NULL;
				}

				/* Apply bottom margin */
				if (max_pos_margin < box->margin[BOTTOM])
					max_pos_margin = box->margin[BOTTOM];
				else if (max_neg_margin < -box->margin[BOTTOM])
					max_neg_margin = -box->margin[BOTTOM];

				from = box;
				box = box->parent;
				if (box == block)
					break;

				/* (Zenix patch 0032) a box with a bottom border
				 * or padding holds its last child's bottom
				 * margin (they do not collapse through it) */
				if (box->type == BOX_BLOCK && box->height == AUTO &&
						from->type != BOX_INLINE_CONTAINER &&
						(box->padding[BOTTOM] > 0 ||
						box->border[BOTTOM].width > 0)) {
					int m = max_pos_margin - max_neg_margin;
					y += m;
					cy += m;
					margin_collapse = NULL;
					in_margin = false;
					max_pos_margin = max_neg_margin = 0;
				}

				/* Margin is invalidated if this is a box
				 * margins can't collapse through. */
				if (box->type == BOX_BLOCK &&
						box->flags & MAKE_HEIGHT) {
					margin_collapse = NULL;
					in_margin = false;
					max_pos_margin = max_neg_margin = 0;
				}

				if (box->height == AUTO) {
					box->height = y - box->padding[TOP];

					if (box->type == BOX_BLOCK)
						layout_block_add_scrollbar(box,
								BOTTOM);
				} else
					cy += box->height -
							(y - box->padding[TOP]);

				/* Apply any min-height and max-height to
				 * boxes in normal flow */
				if (box->style &&
					css_computed_position(box->style) !=
						CSS_POSITION_ABSOLUTE &&
						layout_apply_minmax_height(
							&content->unit_len_ctx,
							box, NULL)) {
					/* Height altered */
					/* Set current cy */
					cy += box->height -
							(y - box->padding[TOP]);
				}

				cy += box->padding[BOTTOM] +
						box->border[BOTTOM].width;
				cx -= box->x;
				y = box->y + box->padding[TOP] + box->height +
						box->padding[BOTTOM] +
						box->border[BOTTOM].width;

			} while (box->next == NULL);
			if (box == block)
				break;
		}

		/* To next sibling. */

		if (box == margin_collapse) {
			/* Current margin collapsed though to this box.
			 * Unset margin_collapse. */
			margin_collapse = NULL;
		}

		if (max_pos_margin < box->margin[BOTTOM])
			max_pos_margin = box->margin[BOTTOM];
		else if (max_neg_margin < -box->margin[BOTTOM])
			max_neg_margin = -box->margin[BOTTOM];

		box = box->next;
		box->y = y;
	}

	/* Account for bottom margin of last contained block */
	cy += max_pos_margin - max_neg_margin;

	/* Increase height to contain any floats inside (CSS 2.1 10.6.7). */
	for (box = block->float_children; box; box = box->next_float) {
		y = box->y + box->height + box->padding[BOTTOM] +
				box->border[BOTTOM].width + box->margin[BOTTOM];
		if (cy < y)
			cy = y;
	}

	if (block->height == AUTO) {
		block->height = cy - block->padding[TOP];
		if (block->type == BOX_BLOCK)
			layout_block_add_scrollbar(block, BOTTOM);
	}

	if (block->style && css_computed_position(block->style) !=
			CSS_POSITION_ABSOLUTE) {
		/* Block is in normal flow */
		layout_apply_minmax_height(&content->unit_len_ctx, block, NULL);
	}

	if (block->gadget && (block->gadget->type == GADGET_SUBMIT ||
			block->gadget->type == GADGET_RESET ||
			block->gadget->type == GADGET_BUTTON) &&
			block->height > cy - block->padding[TOP]) {
		/* (Zenix patch 0037) a button's content centred in its height,
		 * as Firefox's (a 44-pixel tab's text sat at its top) */
		int d = (block->height - (cy - block->padding[TOP])) / 2;
		for (box = block->children; box != NULL; box = box->next)
			if (box->style == NULL || (css_computed_position(
					box->style) != CSS_POSITION_ABSOLUTE &&
					css_computed_position(box->style) !=
					CSS_POSITION_FIXED))
				box->y += d;
	}

	if (block->gadget &&
			(block->gadget->type == GADGET_TEXTAREA ||
			block->gadget->type == GADGET_PASSWORD ||
			block->gadget->type == GADGET_TEXTBOX)) {
		plot_font_style_t fstyle;
		int ta_width = block->padding[LEFT] + block->width +
				block->padding[RIGHT];
		int ta_height = block->padding[TOP] + block->height +
				block->padding[BOTTOM];
		font_plot_style_from_css(&content->unit_len_ctx,
				block->style, &fstyle);
		fstyle.background = NS_TRANSPARENT;
		textarea_set_layout(block->gadget->data.text.ta,
				&fstyle, ta_width, ta_height,
				block->padding[TOP], block->padding[RIGHT],
				block->padding[BOTTOM], block->padding[LEFT]);
	}

	return true;
}

/**
 * Get a dom node's element tag type.
 *
 * \param[in]  node  Node to get tag type of.
 * \param[in]  type  Returns element tag type on success.
 * \return true if on success, false otherwise.
 */
static bool
layout__get_element_tag(
		const dom_node *node,
		dom_html_element_type *type)
{
	dom_html_element_type element_type;
	dom_node_type node_type;
	dom_exception exc;

	exc = dom_node_get_node_type(node, &node_type);
	if (exc != DOM_NO_ERR ||
	    node_type != DOM_ELEMENT_NODE) {
		return false;
	}

	exc = dom_html_element_get_tag_type(node, &element_type);
	if (exc != DOM_NO_ERR) {
		return false;
	}

	*type = element_type;
	return true;
}


/**
 * Check a node's tag type.
 *
 * \param[in]  node  Node to check tag type of.
 * \param[in]  type  Tag type to test for.
 * \return true if if node has given type, false otherwise.
 */
static inline bool
layout__check_element_type(
		const dom_node *node,
		dom_html_element_type type)
{
	dom_html_element_type element_type;

	if (!layout__get_element_tag(node, &element_type)) {
		return false;
	}

	return element_type == type;
}


/**
 * Helper to get attribute value from a LI node.
 *
 * \param[in]  li_node    DOM node for the LI element;
 * \param[out] value_out  Returns the value on success.
 * \return true if node has value, otherwise false.
 */
static bool
layout__get_li_value(dom_node *li_node, dom_long *value_out)
{
	dom_exception exc;
	dom_long value;
	bool has_value;

	/** \todo
	 * dom_html_li_element_get_value() is rubbish and we can't tell
	 * a lack of value attribute or invalid value from a perfectly
	 * valid '-1'.
	 *
	 * This helps for the common case of no value.  However we should
	 * fix libdom to have some kind of sane interface to get numerical
	 * attributes.
	 */
	exc = dom_element_has_attribute(li_node,
			corestring_dom_value,
			&has_value);
	if (exc != DOM_NO_ERR || has_value == false) {
		return false;
	}

	exc = dom_html_li_element_get_value(
			(dom_html_li_element *)li_node,
			&value);
	if (exc != DOM_NO_ERR) {
		return false;
	}

	*value_out = value;
	return true;
}


/**
 * Helper to get start attribute value from a OL node.
 *
 * \param[in]  ol_node    DOM node for the OL element;
 * \param[out] start_out  Returns the value on success.
 * \return true if node has value, otherwise false.
 */
static bool
layout__get_ol_start(dom_node *ol_node, dom_long *start_out)
{
	dom_exception exc;
	dom_long start;
	bool has_start;

	/** \todo
	 * see layout__get_li_value().
	 */
	exc = dom_element_has_attribute(ol_node,
			corestring_dom_start,
			&has_start);
	if (exc != DOM_NO_ERR || has_start == false) {
		return false;
	}

	exc = dom_html_olist_element_get_start(
			(dom_html_olist_element *)ol_node,
			&start);
	if (exc != DOM_NO_ERR) {
		return false;
	}

	*start_out = start;
	return true;
}


/**
 * Helper to get reversed attribute value from a OL node.
 *
 * \param[in]  ol_node    DOM node for the OL element;
 * \return true if node has reversed, otherwise false.
 */
static bool
layout__get_ol_reversed(dom_node *ol_node)
{
	dom_exception exc;
	bool has_reversed;

	exc = dom_element_has_attribute(ol_node,
			corestring_dom_reversed,
			&has_reversed);
	if (exc != DOM_NO_ERR) {
		return false;
	}

	return has_reversed;
}


/**
 * Get the number of list items for a list owner.
 *
 * \param[in]  list_owner  DOM node to count list items for.
 * \param[in]  count_out   Returns list item count on success.
 * \return true on success, otherwise false.
 */
static bool
layout__get_list_item_count(
		dom_node *list_owner, dom_long *count_out)
{
	dom_html_element_type tag_type;
	dom_exception exc;
	dom_node *child;
	int count;

	if (list_owner == NULL) {
		return false;
	}

	if (!layout__get_element_tag(list_owner, &tag_type)) {
		return false;
	}

	if (tag_type != DOM_HTML_ELEMENT_TYPE_OL &&
	    tag_type != DOM_HTML_ELEMENT_TYPE_UL) {
		return false;
	}

	exc = dom_node_get_first_child(list_owner, &child);
	if (exc != DOM_NO_ERR) {
		return false;
	}

	count = 0;
	while (child != NULL) {
		dom_node *temp_node;

		if (layout__check_element_type(child,
				DOM_HTML_ELEMENT_TYPE_LI)) {
			struct box *child_box;
			if (dom_node_get_user_data(child,
					corestring_dom___ns_key_box_node_data,
					&child_box) != DOM_NO_ERR) {
				dom_node_unref(child);
				return false;
			}

			if (child_box != NULL &&
			    child_box->list_marker != NULL) {
				count++;
			}
		}

		exc = dom_node_get_next_sibling(child, &temp_node);
		dom_node_unref(child);
		if (exc != DOM_NO_ERR) {
			return false;
		}

		child = temp_node;
	}

	*count_out = count;
	return true;
}


/**
 * Handle list item counting, if this is a list owner box.
 *
 * \param[in]  box  Box to do list item counting for.
 */
static void
layout__ordered_list_count(
		struct box *box)
{
	dom_html_element_type tag_type;
	dom_exception exc;
	dom_node *child;
	int step = 1;
	dom_long next;

	if (box->node == NULL) {
		return;
	}

	if (!layout__get_element_tag(box->node, &tag_type)) {
		return;
	}

	if (tag_type != DOM_HTML_ELEMENT_TYPE_OL &&
	    tag_type != DOM_HTML_ELEMENT_TYPE_UL) {
		return;
	}

	next = 1;
	if (tag_type == DOM_HTML_ELEMENT_TYPE_OL) {
		bool have_start = layout__get_ol_start(box->node, &next);
		bool have_reversed = layout__get_ol_reversed(box->node);

		if (have_reversed) {
			step = -1;
		}

		if (!have_start && have_reversed) {
			layout__get_list_item_count(box->node, &next);
		}
	}

	exc = dom_node_get_first_child(box->node, &child);
	if (exc != DOM_NO_ERR) {
		return;
	}

	while (child != NULL) {
		dom_node *temp_node;

		if (layout__check_element_type(child,
				DOM_HTML_ELEMENT_TYPE_LI)) {
			struct box *child_box;

			if (dom_node_get_user_data(child,
					corestring_dom___ns_key_box_node_data,
					&child_box) != DOM_NO_ERR) {
				dom_node_unref(child);
				return;
			}

			if (child_box != NULL &&
			    child_box->list_marker != NULL) {
				dom_long value;
				struct box *marker = child_box->list_marker;
				if (layout__get_li_value(child, &value)) {
					marker->list_value = value;
					next = marker->list_value;
				} else {
					marker->list_value = next;
				}
				next += step;
			}
		}

		exc = dom_node_get_next_sibling(child, &temp_node);
		dom_node_unref(child);
		if (exc != DOM_NO_ERR) {
			return;
		}

		child = temp_node;
	}
}

/**
 * Set up the marker text for a numerical list item.
 *
 * \param[in]  content  The HTML content.
 * \param[in]  box      The list item's main box.
 */
static void
layout__set_numerical_marker_text(
		const html_content *content,
		struct box *box)
{
	struct box *marker = box->list_marker;
	size_t counter_len;
	css_error css_res;
	enum {
		/**
		 * initial length of a list marker buffer
		 *
		 * enough for 9,999,999,999,999,999,999 in decimal
		 * or five characters for 4-byte UTF-8.
		 */
		LIST_MARKER_SIZE = 20,
	};

	marker->text = talloc_array(content->bctx, char, LIST_MARKER_SIZE);
	if (marker->text == NULL) {
		return;
	}

	css_res = css_computed_format_list_style(box->style, marker->list_value,
			marker->text, LIST_MARKER_SIZE, &counter_len);
	if (css_res == CSS_OK) {
		if (counter_len > LIST_MARKER_SIZE) {
			/* Use computed size as marker did not fit in
			 * default allocation. */
			marker->text = talloc_realloc(content->bctx,
					marker->text,
					char,
					counter_len);
			if (marker->text == NULL) {
				return;
			}
			css_computed_format_list_style(box->style,
					marker->list_value, marker->text,
					counter_len, &counter_len);
		}
		marker->length = counter_len;
	}
}

/**
 * Find out if box's style represents a numerical list style type.
 *
 * \param[in]  b  Box with style to test.
 * \return true if box has numerical list style type, false otherwise.
 */
static bool
layout__list_item_is_numerical(
		const struct box *b)
{
	enum css_list_style_type_e t = css_computed_list_style_type(b->style);

	switch (t) {
	case CSS_LIST_STYLE_TYPE_DISC:   /* Fall through. */
	case CSS_LIST_STYLE_TYPE_CIRCLE: /* Fall through. */
	case CSS_LIST_STYLE_TYPE_SQUARE: /* Fall through. */
	case CSS_LIST_STYLE_TYPE_NONE:
		return false;

	default:
		return true;
	}
}

/**
 * Layout list markers.
 */
static void
layout_lists(const html_content *content, struct box *box)
{
	struct box *child;

	layout__ordered_list_count(box);

	for (child = box->children; child; child = child->next) {
		if (child->list_marker) {
			struct box *marker = child->list_marker;

			if (layout__list_item_is_numerical(child)) {
				if (marker->text == NULL) {
					layout__set_numerical_marker_text(
							content, child);
				}
			}
			if (marker->object) {
				marker->width =
					content_get_width(marker->object);
				marker->x = -marker->width;
				marker->height =
					content_get_height(marker->object);
				marker->y = (line_height(
						&content->unit_len_ctx,
						marker->style) -
						marker->height) / 2;
			} else if (marker->text) {
				if (marker->width == UNKNOWN_WIDTH) {
					plot_font_style_t fstyle;
					font_plot_style_from_css(
							&content->unit_len_ctx,
							marker->style,
							&fstyle);
					content->font_func->width(&fstyle,
							marker->text,
							marker->length,
							&marker->width);
					marker->flags |= MEASURED;
				}
				marker->x = -marker->width;
				marker->y = 0;
				marker->height = line_height(
						&content->unit_len_ctx,
						marker->style);
			} else {
				marker->x = 0;
				marker->y = 0;
				marker->width = 0;
				marker->height = 0;
			}
			/* Gap between marker and content */
			marker->x -= 4;
		}
		layout_lists(content, child);
	}
}


/**
 * Compute box offsets for a relatively or absolutely positioned box with
 * respect to a box.
 *
 * \param  unit_len_ctx           Length conversion context
 * \param  box               box to compute offsets for
 * \param  containing_block  box to compute percentages with respect to
 * \param  top               updated to top offset, or AUTO
 * \param  right             updated to right offset, or AUTO
 * \param  bottom            updated to bottom offset, or AUTO
 * \param  left              updated to left offset, or AUTO
 *
 * See CSS 2.1 9.3.2. containing_block must have width and height.
 */
static void
layout_compute_offsets(const css_unit_ctx *unit_len_ctx,
		       struct box *box,
		       struct box *containing_block,
		       int *top,
		       int *right,
		       int *bottom,
		       int *left)
{
	uint32_t type;
	css_fixed value = 0;
	css_unit unit = CSS_UNIT_PX;

	assert(containing_block->width != UNKNOWN_WIDTH);
	assert(containing_block->width != AUTO);
	assert(containing_block->height != AUTO);

	/* left */
	type = css_computed_left(box->style, &value, &unit);
	if (type == CSS_LEFT_SET) {
		if (unit == CSS_UNIT_PCT) {
			*left = FPCT_OF_INT_TOINT(value,
					containing_block->width);
		} else if (unit == CSS_UNIT_CALC) {	/* (Zenix patch 0024) */
			*left = FIXTOINT(css_unit_calc2device_px(box->style,
					unit_len_ctx, value, containing_block->width));
		} else {
			*left = FIXTOINT(css_unit_len2device_px(
					box->style, unit_len_ctx,
					value, unit));
		}
	} else {
		*left = AUTO;
	}

	/* right */
	type = css_computed_right(box->style, &value, &unit);
	if (type == CSS_RIGHT_SET) {
		if (unit == CSS_UNIT_PCT) {
			*right = FPCT_OF_INT_TOINT(value,
					containing_block->width);
		} else if (unit == CSS_UNIT_CALC) {	/* (Zenix patch 0024) */
			*right = FIXTOINT(css_unit_calc2device_px(box->style,
					unit_len_ctx, value, containing_block->width));
		} else {
			*right = FIXTOINT(css_unit_len2device_px(
					box->style, unit_len_ctx,
					value, unit));
		}
	} else {
		*right = AUTO;
	}

	/* top */
	type = css_computed_top(box->style, &value, &unit);
	if (type == CSS_TOP_SET) {
		if (unit == CSS_UNIT_PCT) {
			*top = FPCT_OF_INT_TOINT(value,
					containing_block->height);
		} else if (unit == CSS_UNIT_CALC) {	/* (Zenix patch 0024) */
			*top = FIXTOINT(css_unit_calc2device_px(box->style,
					unit_len_ctx, value, containing_block->height));
		} else {
			*top = FIXTOINT(css_unit_len2device_px(
					box->style, unit_len_ctx,
					value, unit));
		}
	} else {
		*top = AUTO;
	}

	/* bottom */
	type = css_computed_bottom(box->style, &value, &unit);
	if (type == CSS_BOTTOM_SET) {
		if (unit == CSS_UNIT_PCT) {
			*bottom = FPCT_OF_INT_TOINT(value,
					containing_block->height);
		} else if (unit == CSS_UNIT_CALC) {	/* (Zenix patch 0024) */
			*bottom = FIXTOINT(css_unit_calc2device_px(box->style,
					unit_len_ctx, value, containing_block->height));
		} else {
			*bottom = FIXTOINT(css_unit_len2device_px(
					box->style, unit_len_ctx,
					value, unit));
		}
	} else {
		*bottom = AUTO;
	}
}


/**
 * Layout and position an absolutely positioned box.
 *
 * \param  box               absolute box to layout and position
 * \param  containing_block  containing block
 * \param  cx                position of box relative to containing_block
 * \param  cy                position of box relative to containing_block
 * \param  content           memory pool for any new boxes
 * \return  true on success, false on memory exhaustion
 */
static bool
layout_absolute(struct box *box,
		struct box *containing_block,
		int cx, int cy,
		html_content *content)
{
	int static_left, static_top;  /* static position */
	int top, right, bottom, left;
	int width, height, max_width, min_width;
	int *margin = box->margin;
	int *padding = box->padding;
	struct box_border *border = box->border;
	int available_width = containing_block->width;
	int space;

	assert(box->type == BOX_BLOCK || box->type == BOX_TABLE ||
			box->type == BOX_INLINE_BLOCK ||
			box->type == BOX_FLEX ||
			box->type == BOX_INLINE_FLEX);

	/* The static position is where the box would be if it was not
	 * absolutely positioned. The x and y are filled in by
	 * layout_block_context(). */
	static_left = cx + box->x;
	static_top = cy + box->y;

	if (containing_block->type == BOX_BLOCK ||
			containing_block->type == BOX_INLINE_BLOCK ||
			containing_block->type == BOX_FLEX ||	/* (patch 0038) */
			containing_block->type == BOX_INLINE_FLEX ||
			containing_block->type == BOX_TABLE_CELL) {
		/* Block level container => temporarily increase containing
		 * block dimensions to include padding (we restore this
		 * again at the end). (Zenix patch 0038: a flex container's
		 * too: an absolute box's bottom and right were measured from
		 * its content box, 4 pixels off in a shop's search field) */
		containing_block->width += containing_block->padding[LEFT] +
				containing_block->padding[RIGHT];
		containing_block->height += containing_block->padding[TOP] +
				containing_block->padding[BOTTOM];
	}

	layout_compute_offsets(&content->unit_len_ctx, box, containing_block,
			&top, &right, &bottom, &left);

	/* Pass containing block into layout_find_dimensions via the float
	 * containing block box member. This is unused for absolutely positioned
	 * boxes because a box can't be floated and absolutely positioned. */
	box->float_container = containing_block;
	layout_find_dimensions(&content->unit_len_ctx, available_width, -1,
			box, box->style, &width, &height,
			&max_width, &min_width, 0, 0,
			margin, padding, border);
	border = box->border;	/* (Zenix slim-boxside: box_set_border) */
	box->float_container = NULL;

	/* 10.3.7 */
	NSLOG(layout, DEBUG,
	      "%i + %i + %i + %i + %i + %i + %i + %i + %i = %i",
	      left, margin[LEFT], border[LEFT].width, padding[LEFT], width,
	      padding[RIGHT], border[RIGHT].width, margin[RIGHT], right,
	      containing_block->width);


	if (left == AUTO && width == AUTO && right == AUTO) {
		if (margin[LEFT] == AUTO)
			margin[LEFT] = 0;
		if (margin[RIGHT] == AUTO)
			margin[RIGHT] = 0;
		left = static_left;

		width = min(max(box->min_width, available_width),
			box->max_width);
		width -= box->margin[LEFT] + box->border[LEFT].width +
			box->padding[LEFT] + box->padding[RIGHT] +
			box->border[RIGHT].width + box->margin[RIGHT];

		/* Adjust for {min|max}-width */
		if (max_width >= 0 && width > max_width) width = max_width;
		if (width < min_width) width = min_width;

		right = containing_block->width -
			left -
			margin[LEFT] - border[LEFT].width - padding[LEFT] -
			width -
			padding[RIGHT] - border[RIGHT].width - margin[RIGHT];
	} else if (left != AUTO && width != AUTO && right != AUTO) {

		/* Adjust for {min|max}-width */
		if (max_width >= 0 && width > max_width) width = max_width;
		if (min_width >  0 && width < min_width) width = min_width;

		if (margin[LEFT] == AUTO && margin[RIGHT] == AUTO) {
			space = containing_block->width -
					left - border[LEFT].width -
					padding[LEFT] - width - padding[RIGHT] -
					border[RIGHT].width - right;
			if (space < 0) {
				margin[LEFT] = 0;
				margin[RIGHT] = space;
			} else {
				margin[LEFT] = margin[RIGHT] = space / 2;
			}
		} else if (margin[LEFT] == AUTO) {
			margin[LEFT] = containing_block->width -
					left - border[LEFT].width -
					padding[LEFT] - width - padding[RIGHT] -
					border[RIGHT].width - margin[RIGHT] -
					right;
		} else if (margin[RIGHT] == AUTO) {
			margin[RIGHT] = containing_block->width -
					left - margin[LEFT] -
					border[LEFT].width -
					padding[LEFT] - width - padding[RIGHT] -
					border[RIGHT].width - right;
		} else {
			right = containing_block->width -
					left - margin[LEFT] -
					border[LEFT].width -
					padding[LEFT] - width - padding[RIGHT] -
					border[RIGHT].width - margin[RIGHT];
		}
	} else {
		if (margin[LEFT] == AUTO)
			margin[LEFT] = 0;
		if (margin[RIGHT] == AUTO)
			margin[RIGHT] = 0;

		if (left == AUTO && width == AUTO && right != AUTO) {
			available_width -= right;

			width = min(max(box->min_width, available_width),
				box->max_width);
			width -= box->margin[LEFT] + box->border[LEFT].width +
				box->padding[LEFT] + box->padding[RIGHT] +
				box->border[RIGHT].width + box->margin[RIGHT];

			/* Adjust for {min|max}-width */
			if (max_width >= 0 && width > max_width)
				width = max_width;
			if (width < min_width)
				width = min_width;

			left = containing_block->width -
					margin[LEFT] - border[LEFT].width -
					padding[LEFT] - width - padding[RIGHT] -
					border[RIGHT].width - margin[RIGHT] -
					right;
		} else if (left == AUTO && width != AUTO && right == AUTO) {

			/* Adjust for {min|max}-width */
			if (max_width >= 0 && width > max_width)
				width = max_width;
			if (min_width >  0 && width < min_width)
				width = min_width;

			left = static_left;
			right = containing_block->width -
					left - margin[LEFT] -
					border[LEFT].width -
					padding[LEFT] - width - padding[RIGHT] -
					border[RIGHT].width - margin[RIGHT];
		} else if (left != AUTO && width == AUTO && right == AUTO) {
			available_width -= left;

			width = min(max(box->min_width, available_width),
				box->max_width);
			width -= box->margin[LEFT] + box->border[LEFT].width +
				box->padding[LEFT] + box->padding[RIGHT] +
				box->border[RIGHT].width + box->margin[RIGHT];

			/* Adjust for {min|max}-width */
			if (max_width >= 0 && width > max_width)
				width = max_width;
			if (width < min_width)
				width = min_width;

			right = containing_block->width -
					left - margin[LEFT] -
					border[LEFT].width -
					padding[LEFT] - width - padding[RIGHT] -
					border[RIGHT].width - margin[RIGHT];
		} else if (left == AUTO && width != AUTO && right != AUTO) {

			/* Adjust for {min|max}-width */
			if (max_width >= 0 && width > max_width)
				width = max_width;
			if (width < min_width)
				width = min_width;

			left = containing_block->width -
					margin[LEFT] - border[LEFT].width -
					padding[LEFT] - width - padding[RIGHT] -
					border[RIGHT].width - margin[RIGHT] -
					right;
		} else if (left != AUTO && width == AUTO && right != AUTO) {
			width = containing_block->width -
					left - margin[LEFT] -
					border[LEFT].width -
					padding[LEFT] - padding[RIGHT] -
					border[RIGHT].width - margin[RIGHT] -
					right;

			/* Adjust for {min|max}-width */
			if (max_width >= 0 && width > max_width)
				width = max_width;
			if (width < min_width)
				width = min_width;

		} else if (left != AUTO && width != AUTO && right == AUTO) {

			/* Adjust for {min|max}-width */
			if (max_width >= 0 && width > max_width)
				width = max_width;
			if (width < min_width)
				width = min_width;

			right = containing_block->width -
					left - margin[LEFT] -
					border[LEFT].width -
					padding[LEFT] - width - padding[RIGHT] -
					border[RIGHT].width - margin[RIGHT];
		}
	}

	NSLOG(layout, DEBUG,
	      "%i + %i + %i + %i + %i + %i + %i + %i + %i = %i",
	      left, margin[LEFT], border[LEFT].width, padding[LEFT], width,
	      padding[RIGHT], border[RIGHT].width, margin[RIGHT], right,
	      containing_block->width);

	box->x = left + margin[LEFT] + border[LEFT].width - cx;
	if (containing_block->type == BOX_BLOCK ||
			containing_block->type == BOX_INLINE_BLOCK ||
			containing_block->type == BOX_FLEX ||	/* (patch 0038) */
			containing_block->type == BOX_INLINE_FLEX ||
			containing_block->type == BOX_TABLE_CELL) {
		/* Block-level ancestor => reset container's width */
		containing_block->width -= containing_block->padding[LEFT] +
				containing_block->padding[RIGHT];
	} else {
		/** \todo inline ancestors */
	}
	box->width = width;
	box->height = height;

	if (box->type == BOX_BLOCK || box->type == BOX_INLINE_BLOCK ||
			box->object || box->flags & IFRAME) {
		if (!layout_block_context(box, -1, content))
			return false;
	} else if (box->type == BOX_TABLE) {
		/* layout_table also expects the containing block to be
		 * stored in the float_container field */
		box->float_container = containing_block;
		/* \todo  layout_table considers margins etc. again */
		if (!layout_table(box, width, content))
			return false;
		box->float_container = NULL;
		layout_solve_width(box, box->parent->width, box->width, 0, 0,
				-1, -1);
	} else if (box->type == BOX_FLEX || box->type == BOX_INLINE_FLEX) {
		/* layout_table also expects the containing block to be
		 * stored in the float_container field */
		box->float_container = containing_block;
		/* a flex box held by top and bottom has that height while
		 * its items are aligned (Zenix patch 0005: centred items of
		 * a full-window overlay) */
		if (top != AUTO && height == AUTO && bottom != AUTO)
			layout_flex_height = containing_block->height -
					top - (margin[TOP] == AUTO ? 0 : margin[TOP]) -
					border[TOP].width - padding[TOP] -
					padding[BOTTOM] - border[BOTTOM].width -
					(margin[BOTTOM] == AUTO ? 0 : margin[BOTTOM]) -
					bottom;
		if (!layout_flex(box, width, content)) {
			layout_flex_height = AUTO;
			return false;
		}
		layout_flex_height = AUTO;
		box->float_container = NULL;
	}

	/* 10.6.4 */
	NSLOG(layout, DEBUG,
	      "%i + %i + %i + %i + %i + %i + %i + %i + %i = %i",
	      top, margin[TOP], border[TOP].width, padding[TOP], height,
	      padding[BOTTOM], border[BOTTOM].width, margin[BOTTOM], bottom,
	      containing_block->height);

	if (top == AUTO && height == AUTO && bottom == AUTO) {
		top = static_top;
		height = box->height;
		if (margin[TOP] == AUTO)
			margin[TOP] = 0;
		if (margin[BOTTOM] == AUTO)
			margin[BOTTOM] = 0;
		bottom = containing_block->height -
				top - margin[TOP] - border[TOP].width -
				padding[TOP] - height - padding[BOTTOM] -
				border[BOTTOM].width - margin[BOTTOM];
	} else if (top != AUTO && height != AUTO && bottom != AUTO) {
		if (margin[TOP] == AUTO && margin[BOTTOM] == AUTO) {
			space = containing_block->height -
					top - border[TOP].width - padding[TOP] -
					height - padding[BOTTOM] -
					border[BOTTOM].width - bottom;
			margin[TOP] = margin[BOTTOM] = space / 2;
		} else if (margin[TOP] == AUTO) {
			margin[TOP] = containing_block->height -
					top - border[TOP].width - padding[TOP] -
					height - padding[BOTTOM] -
					border[BOTTOM].width - margin[BOTTOM] -
					bottom;
		} else if (margin[BOTTOM] == AUTO) {
			margin[BOTTOM] = containing_block->height -
					top - margin[TOP] - border[TOP].width -
					padding[TOP] - height -
					padding[BOTTOM] - border[BOTTOM].width -
					bottom;
		} else {
			bottom = containing_block->height -
					top - margin[TOP] - border[TOP].width -
					padding[TOP] - height -
					padding[BOTTOM] - border[BOTTOM].width -
					margin[BOTTOM];
		}
	} else {
		if (margin[TOP] == AUTO)
			margin[TOP] = 0;
		if (margin[BOTTOM] == AUTO)
			margin[BOTTOM] = 0;
		if (top == AUTO && height == AUTO && bottom != AUTO) {
			height = box->height;
			top = containing_block->height -
					margin[TOP] - border[TOP].width -
					padding[TOP] - height -
					padding[BOTTOM] - border[BOTTOM].width -
					margin[BOTTOM] - bottom;
		} else if (top == AUTO && height != AUTO && bottom == AUTO) {
			top = static_top;
			bottom = containing_block->height -
					top - margin[TOP] - border[TOP].width -
					padding[TOP] - height -
					padding[BOTTOM] - border[BOTTOM].width -
					margin[BOTTOM];
		} else if (top != AUTO && height == AUTO && bottom == AUTO) {
			height = box->height;
			bottom = containing_block->height -
					top - margin[TOP] - border[TOP].width -
					padding[TOP] - height -
					padding[BOTTOM] - border[BOTTOM].width -
					margin[BOTTOM];
		} else if (top == AUTO && height != AUTO && bottom != AUTO) {
			top = containing_block->height -
					margin[TOP] - border[TOP].width -
					padding[TOP] - height -
					padding[BOTTOM] - border[BOTTOM].width -
					margin[BOTTOM] - bottom;
		} else if (top != AUTO && height == AUTO && bottom != AUTO) {
			height = containing_block->height -
					top - margin[TOP] - border[TOP].width -
					padding[TOP] - padding[BOTTOM] -
					border[BOTTOM].width - margin[BOTTOM] -
					bottom;
		} else if (top != AUTO && height != AUTO && bottom == AUTO) {
			bottom = containing_block->height -
					top - margin[TOP] - border[TOP].width -
					padding[TOP] - height -
					padding[BOTTOM] - border[BOTTOM].width -
					margin[BOTTOM];
		}
	}

	NSLOG(layout, DEBUG,
	      "%i + %i + %i + %i + %i + %i + %i + %i + %i = %i",
	      top, margin[TOP], border[TOP].width, padding[TOP], height,
	      padding[BOTTOM], border[BOTTOM].width, margin[BOTTOM], bottom,
	      containing_block->height);

	box->y = top + margin[TOP] + border[TOP].width - cy;
	if (containing_block->type == BOX_BLOCK ||
			containing_block->type == BOX_INLINE_BLOCK ||
			containing_block->type == BOX_FLEX ||	/* (patch 0038) */
			containing_block->type == BOX_INLINE_FLEX ||
			containing_block->type == BOX_TABLE_CELL) {
		/* Block-level ancestor => reset container's height */
		containing_block->height -= containing_block->padding[TOP] +
				containing_block->padding[BOTTOM];
	} else {
		/** \todo Inline ancestors */
	}
	box->height = height;
	layout_apply_minmax_height(&content->unit_len_ctx, box, containing_block);

	return true;
}


/**
 * Recursively layout and position absolutely positioned boxes.
 *
 * \param  box               tree of boxes to layout
 * \param  containing_block  current containing block
 * \param  cx                position of box relative to containing_block
 * \param  cy                position of box relative to containing_block
 * \param  content           memory pool for any new boxes
 * \return  true on success, false on memory exhaustion
 */
static bool
layout_position_absolute(struct box *box,
			 struct box *containing_block,
			 int cx, int cy,
			 html_content *content)
{
	struct box *c;

	for (c = box->children; c; c = c->next) {
		if ((c->type == BOX_BLOCK || c->type == BOX_TABLE ||
				c->type == BOX_INLINE_BLOCK ||
				c->type == BOX_FLEX ||
				c->type == BOX_INLINE_FLEX) &&
				(css_computed_position(c->style) ==
						CSS_POSITION_ABSOLUTE ||
				 css_computed_position(c->style) ==
						CSS_POSITION_FIXED)) {
			if (css_computed_position(c->style) ==
					CSS_POSITION_FIXED &&
					content->layout != NULL &&
					content->unit_len_ctx.viewport_height > 0) {
				/* (Zenix patch 0035) a fixed box's containing
				 * block is the view (the page's width, the
				 * window's height), not its nearest positioned
				 * ancestor: a "fixed inset-0" background was
				 * the whole page tall, or its parent's size */
				struct box vp = *content->layout;
				int ax, ay;
				box_coords(box, &ax, &ay);
				vp.x = vp.y = 0;
				vp.height = FIXTOINT(content->unit_len_ctx.
						viewport_height);
				vp.padding[TOP] = vp.padding[BOTTOM] = 0;
				vp.padding[LEFT] = vp.padding[RIGHT] = 0;
				if (!layout_absolute(c, &vp, ax, ay, content))
					return false;
			} else if (!layout_absolute(c, containing_block,
					cx, cy, content))
				return false;
			if (!layout_position_absolute(c, c, 0, 0, content))
				return false;
		} else if (c->style && css_computed_position(c->style) ==
				CSS_POSITION_RELATIVE) {
			if (!layout_position_absolute(c, c, 0, 0, content))
				return false;
		} else {
			int px, py;
			if (c->style && (css_computed_float(c->style) ==
						CSS_FLOAT_LEFT ||
					css_computed_float(c->style) ==
						CSS_FLOAT_RIGHT)) {
				/* Float x/y coords are relative to nearest
				 * ansestor with float_children, rather than
				 * relative to parent. Need to get x/y relative
				 * to parent */
				struct box *p;
				px = c->x;
				py = c->y;
				for (p = box->parent; p && !p->float_children;
						p = p->parent) {
					px -= p->x;
					py -= p->y;
				}
			} else {
				/* Not a float, so box x/y coords are relative
				 * to parent */
				px = c->x;
				py = c->y;
			}
			if (!layout_position_absolute(c, containing_block,
					cx + px, cy + py, content))
				return false;
		}
	}

	return true;
}


/**
 * Compute a box's relative offset as per CSS 2.1 9.4.3
 *
 * \param  unit_len_ctx  Length conversion context
 * \param  box	Box to compute relative offsets for.
 * \param  x	Receives relative offset in x.
 * \param  y	Receives relative offset in y.
 */
static void layout_compute_relative_offset(
		const css_unit_ctx *unit_len_ctx,
		struct box *box,
		int *x,
		int *y)
{
	int left, right, top, bottom;
	struct box *containing_block;

	assert(box && box->parent && box->style &&
			css_computed_position(box->style) ==
			CSS_POSITION_RELATIVE);

	if (box->float_container &&
			(css_computed_float(box->style) == CSS_FLOAT_LEFT ||
			css_computed_float(box->style) == CSS_FLOAT_RIGHT)) {
		containing_block = box->float_container;
	} else {
		containing_block = box->parent;
	}

	layout_compute_offsets(unit_len_ctx, box, containing_block,
			&top, &right, &bottom, &left);

	if (left == AUTO && right == AUTO)
		left = right = 0;
	else if (left == AUTO)
		/* left is auto => computed = -right */
		left = -right;
	else if (right == AUTO)
		/* right is auto => computed = -left */
		right = -left;
	else {
		/* over constrained => examine direction property
		 * of containing block */
		if (containing_block->style &&
				css_computed_direction(
				containing_block->style) ==
				CSS_DIRECTION_RTL) {
			/* right wins */
			left = -right;
		} else {
			/* assume LTR in all other cases */
			right = -left;
		}
	}

	assert(left == -right);

	if (top == AUTO && bottom == AUTO) {
		top = bottom = 0;
	} else if (top == AUTO) {
		top = -bottom;
	} else {
		/* bottom is AUTO, or neither are AUTO */
		bottom = -top;
	}

	NSLOG(layout, DEBUG,  "left %i, right %i, top %i, bottom %i", left,
	      right, top, bottom);

	*x = left;
	*y = top;
}


/**
 * (Zenix patch 0025) The translate(), translateX() and translateY() of a box's
 * transform added to *x, *y: lengths, or percentages of the box's own border
 * box; other functions (scale, rotate) are not drawn.
 */
static void layout_translate(const css_unit_ctx *unit_len_ctx, struct box *box,
		int *x, int *y)
{
	const char *t = lwc_string_data(css_computed_zx(box->style, CSS_ZX_TRANSFORM));
	const struct box_border *b = box->border;
	int bw = box->padding[LEFT] + box->width + box->padding[RIGHT] +
		b[LEFT].width + b[RIGHT].width;
	int bh = box->padding[TOP] + box->height + box->padding[BOTTOM] +
		b[TOP].width + b[BOTTOM].width;
	while ((t = strstr(t, "translate")) != NULL) {
		int axis = t[9] == 'X' || t[9] == 'x' ? 1 : t[9] == 'Y' || t[9] == 'y' ? 2 : 0;
		t = strchr(t, '(');
		if (t == NULL)
			break;
		t++;
		for (int k = 0; k < 2 && *t && *t != ')'; k++) {
			float v = 0, f = 0.1f;
			bool neg = false;
			int d, a = axis ? axis : k + 1;
			css_unit u = CSS_UNIT_PX;
			while (*t == ' ' || *t == ',') t++;
			if (*t == '-') { neg = true; t++; }
			while (*t >= '0' && *t <= '9') v = v * 10 + (*t++ - '0');
			if (*t == '.') for (t++; *t >= '0' && *t <= '9'; f /= 10) v += (*t++ - '0') * f;
			if (neg) v = -v;
			if (*t == '%') { d = (int)(v * (a == 1 ? bw : bh) / 100); t++; }
			else {
				if (!strncmp(t, "rem", 3)) u = CSS_UNIT_REM;
				else if (!strncmp(t, "em", 2)) u = CSS_UNIT_EM;
				else if (!strncmp(t, "vw", 2)) u = CSS_UNIT_VW;
				else if (!strncmp(t, "vh", 2)) u = CSS_UNIT_VH;
				d = FIXTOINT(css_unit_len2device_px(box->style, unit_len_ctx, FLTTOFIX(v), u));
				while ((*t >= 'a' && *t <= 'z') || (*t >= 'A' && *t <= 'Z')) t++;
			}
			if (a == 1) *x += d; else *y += d;
			if (axis) break;
			while (*t == ' ') t++;
		}
	}
}


/**
 * Adjust positions of relatively positioned boxes.
 *
 * \param  unit_len_ctx  Length conversion context
 * \param  root  box to adjust the position of
 * \param  fp    box which forms the block formatting context for children of
 *		 "root" which are floats
 * \param  fx    x offset due to intervening relatively positioned boxes
 *               between current box, "root", and the block formatting context
 *               box, "fp", for float children of "root"
 * \param  fy    y offset due to intervening relatively positioned boxes
 *               between current box, "root", and the block formatting context
 *               box, "fp", for float children of "root"
 */
static void
layout_position_relative(
		const css_unit_ctx *unit_len_ctx,
		struct box *root,
		struct box *fp,
		int fx,
		int fy)
{
	struct box *box; /* for children of "root" */
	struct box *fn;  /* for block formatting context box for children of
			  * "box" */
	struct box *fc;  /* for float children of the block formatting context,
			  * "fp" */
	int x, y;	 /* for the offsets resulting from any relative
			  * positioning on the current block */
	int fnx, fny;    /* for affsets which apply to flat children of "box" */

	/**\todo ensure containing box is large enough after moving boxes */

	assert(root);

	/* Normal children */
	for (box = root->children; box; box = box->next) {

		if (box->type == BOX_TEXT)
			continue;

		/* If relatively positioned, get offsets */
		if (box->style && css_computed_position(box->style) ==
				CSS_POSITION_RELATIVE)
			layout_compute_relative_offset(
					unit_len_ctx, box, &x, &y);
		else
			x = y = 0;

		/* (Zenix patch 0025) transform: its translate()s move the box
		 * and what it holds, as relative positioning does */
		if (box->style && css_computed_zx(box->style, CSS_ZX_TRANSFORM))
			layout_translate(unit_len_ctx, box, &x, &y);

		/* Adjust float coordinates.
		 * (note float x and y are relative to their block formatting
		 * context box and not their parent) */
		if (box->style && (css_computed_float(box->style) ==
					CSS_FLOAT_LEFT ||
				css_computed_float(box->style) ==
					CSS_FLOAT_RIGHT) &&
				(fx != 0 || fy != 0)) {
			/* box is a float and there is a float offset to
			 * apply */
			for (fc = fp->float_children; fc; fc = fc->next_float) {
				if (box == fc->children) {
					/* Box is floated in the block
					 * formatting context block, fp.
					 * Apply float offsets. */
					box->x += fx;
					box->y += fy;
					fx = fy = 0;
				}
			}
		}

		if (box->float_children) {
			fn = box;
			fnx = fny = 0;
		} else {
			fn = fp;
			fnx = fx + x;
			fny = fy + y;
		}

		/* recurse first */
		layout_position_relative(unit_len_ctx, box, fn, fnx, fny);

		/* Ignore things we're not interested in (Zenix patch 0025:
		 * a translate() moves a box of any position) */
		if (!box->style || (box->style &&
				css_computed_position(box->style) !=
				CSS_POSITION_RELATIVE && x == 0 && y == 0))
			continue;

		box->x += x;
		box->y += y;

		/* Handle INLINEs - their "children" are in fact
		 * the sibling boxes between the INLINE and
		 * INLINE_END boxes */
		if (box->type == BOX_INLINE && box->inline_end) {
			struct box *b;
			for (b = box->next; b && b != box->inline_end;
					b = b->next) {
				b->x += x;
				b->y += y;
			}
		}
	}
}


/**
 * Find a box's bounding box relative to itself, i.e. the box's border edge box
 *
 * \param  unit_len_ctx  Length conversion context
 * \param  box      box find bounding box of
 * \param  desc_x0  updated to left of box's bbox
 * \param  desc_y0  updated to top of box's bbox
 * \param  desc_x1  updated to right of box's bbox
 * \param  desc_y1  updated to bottom of box's bbox
 */
static void
layout_get_box_bbox(
		const css_unit_ctx *unit_len_ctx,
		struct box *box,
		int *desc_x0, int *desc_y0,
		int *desc_x1, int *desc_y1)
{
	*desc_x0 = -box->border[LEFT].width;
	*desc_y0 = -box->border[TOP].width;
	*desc_x1 = box->padding[LEFT] + box->width + box->padding[RIGHT] +
			box->border[RIGHT].width;
	*desc_y1 = box->padding[TOP] + box->height + box->padding[BOTTOM] +
			box->border[BOTTOM].width;

	/* To stop the top of text getting clipped when css line-height is
	 * reduced, we increase the top of the descendant bbox. */
	if (box->type == BOX_BLOCK && box->style != NULL &&
			css_computed_overflow_y(box->style) ==
					CSS_OVERFLOW_VISIBLE &&
			box->object == NULL) {
		css_fixed font_size = 0;
		css_unit font_unit = CSS_UNIT_PT;
		int text_height;

		css_computed_font_size(box->style, &font_size, &font_unit);
		text_height = css_unit_len2device_px(box->style, unit_len_ctx,
				font_size, font_unit);
		text_height = FIXTOINT(text_height * 3 / 4);
		*desc_y0 = (*desc_y0 < -text_height) ? *desc_y0 : -text_height;
	}
}


/**
 * Apply changes to box descendant_[xy][01] values due to given child.
 *
 * \param  unit_len_ctx  Length conversion context
 * \param  box      box to update
 * \param  child    a box, which may affect box's descendant bbox
 * \param  off_x    offset to apply to child->x coord to treat as child of box
 * \param  off_y    offset to apply to child->y coord to treat as child of box
 */
static void
layout_update_descendant_bbox(
		const css_unit_ctx *unit_len_ctx,
		struct box *box,
		struct box *child,
		int off_x,
		int off_y)
{
	int child_desc_x0, child_desc_y0, child_desc_x1, child_desc_y1;

	/* get coordinates of child relative to box */
	int child_x = child->x - off_x;
	int child_y = child->y - off_y;

	bool html_object = (child->object &&
			content_get_type(child->object) == CONTENT_HTML);

	enum css_overflow_e overflow_x = CSS_OVERFLOW_VISIBLE;
	enum css_overflow_e overflow_y = CSS_OVERFLOW_VISIBLE;

	if (child->style != NULL) {
		overflow_x = css_computed_overflow_x(child->style);
		overflow_y = css_computed_overflow_y(child->style);
	}

	/* Get child's border edge */
	layout_get_box_bbox(unit_len_ctx, child,
			&child_desc_x0, &child_desc_y0,
			&child_desc_x1, &child_desc_y1);

	if (overflow_x == CSS_OVERFLOW_VISIBLE &&
			html_object == false) {
		/* get child's descendant bbox relative to box */
		child_desc_x0 = child->descendant_x0;
		child_desc_x1 = child->descendant_x1;
	}
	if (overflow_y == CSS_OVERFLOW_VISIBLE &&
			html_object == false) {
		/* get child's descendant bbox relative to box */
		child_desc_y0 = child->descendant_y0;
		child_desc_y1 = child->descendant_y1;
	}

	child_desc_x0 += child_x;
	child_desc_y0 += child_y;
	child_desc_x1 += child_x;
	child_desc_y1 += child_y;

	/* increase box's descendant bbox to contain descendants */
	if (child_desc_x0 < box->descendant_x0)
		box->descendant_x0 = child_desc_x0;
	if (child_desc_y0 < box->descendant_y0)
		box->descendant_y0 = child_desc_y0;
	if (box->descendant_x1 < child_desc_x1)
		box->descendant_x1 = child_desc_x1;
	if (box->descendant_y1 < child_desc_y1)
		box->descendant_y1 = child_desc_y1;
}


/**
 * Recursively calculate the descendant_[xy][01] values for a laid-out box tree
 * and inform iframe browser windows of their size and position.
 *
 * \param  unit_len_ctx  Length conversion context
 * \param  box      tree of boxes to update
 */
static void layout_calculate_descendant_bboxes(
		const css_unit_ctx *unit_len_ctx,
		struct box *box)
{
	struct box *child;

	assert(box->width != UNKNOWN_WIDTH);
	assert(box->height != AUTO);
	/* assert((box->width >= 0) && (box->height >= 0)); */

	/* Initialise box's descendant box to border edge box */
	layout_get_box_bbox(unit_len_ctx, box,
			&box->descendant_x0, &box->descendant_y0,
			&box->descendant_x1, &box->descendant_y1);

	/* Extend it to contain HTML contents if box is replaced */
	if (box->object && content_get_type(box->object) == CONTENT_HTML) {
		if (box->descendant_x1 < content_get_width(box->object))
			box->descendant_x1 = content_get_width(box->object);
		if (box->descendant_y1 < content_get_height(box->object))
			box->descendant_y1 = content_get_height(box->object);
	}

	if (box->iframe != NULL) {
		int x, y;
		box_coords(box, &x, &y);

		browser_window_set_position(box->iframe, x, y);
		browser_window_set_dimensions(box->iframe,
				box->width, box->height);
		browser_window_reformat(box->iframe, true,
				box->width, box->height);
	}

	if (box->type == BOX_INLINE || box->type == BOX_TEXT)
		return;

	if (box->type == BOX_INLINE_END) {
		box = box->inline_end;
		for (child = box->next; child;
				child = child->next) {
			if (child->type == BOX_FLOAT_LEFT ||
					child->type == BOX_FLOAT_RIGHT)
				continue;

			layout_update_descendant_bbox(unit_len_ctx, box, child,
					box->x, box->y);

			if (child == box->inline_end)
				break;
		}
		return;
	}

	if (box->flags & REPLACE_DIM)
		/* Box's children aren't displayed if the box is replaced */
		return;

	for (child = box->children; child; child = child->next) {
		if (child->type == BOX_FLOAT_LEFT ||
				child->type == BOX_FLOAT_RIGHT)
			continue;

		layout_calculate_descendant_bboxes(unit_len_ctx, child);

		if (box->style && css_computed_overflow_x(box->style) ==
				CSS_OVERFLOW_HIDDEN &&
				css_computed_overflow_y(box->style) ==
				CSS_OVERFLOW_HIDDEN)
			continue;

		layout_update_descendant_bbox(unit_len_ctx, box, child, 0, 0);
	}

	for (child = box->float_children; child; child = child->next_float) {
		assert(child->type == BOX_FLOAT_LEFT ||
				child->type == BOX_FLOAT_RIGHT);

		layout_calculate_descendant_bboxes(unit_len_ctx, child);

		layout_update_descendant_bbox(unit_len_ctx, box, child, 0, 0);
	}

	if (box->list_marker) {
		child = box->list_marker;
		layout_calculate_descendant_bboxes(unit_len_ctx, child);

		layout_update_descendant_bbox(unit_len_ctx, box, child, 0, 0);
	}
}


/* exported function documented in html/layout.h */
bool layout_document(html_content *content, int width, int height)
{
	bool ret;
	struct box *doc = content->layout;
	const struct gui_layout_table *font_func = content->font_func;

	NSLOG(layout, DEBUG, "Doing layout to %ix%i of %s",
			width, height, nsurl_access(content_get_url(
					&content->base)));

	layout_minmax_block(doc, font_func, content);

	layout_block_find_dimensions(&content->unit_len_ctx,
			width, height, 0, 0, doc);
	doc->x = doc->margin[LEFT] + doc->border[LEFT].width;
	doc->y = doc->margin[TOP] + doc->border[TOP].width;
	width -= doc->margin[LEFT] + doc->border[LEFT].width +
			doc->padding[LEFT] + doc->padding[RIGHT] +
			doc->border[RIGHT].width + doc->margin[RIGHT];
	if (width < 0) {
		width = 0;
	}
	doc->width = width;

	ret = layout_block_context(doc, height, content);

	/* make <html> and <body> fill available height */
	if (doc->y + doc->padding[TOP] + doc->height + doc->padding[BOTTOM] +
			doc->border[BOTTOM].width + doc->margin[BOTTOM] <
			height) {
		doc->height = height - (doc->y + doc->padding[TOP] +
				doc->padding[BOTTOM] +
				doc->border[BOTTOM].width +
				doc->margin[BOTTOM]);
		if (doc->children)
			doc->children->height = doc->height -
					(doc->children->margin[TOP] +
					 doc->children->border[TOP].width +
					 doc->children->padding[TOP] +
					 doc->children->padding[BOTTOM] +
					 doc->children->border[BOTTOM].width +
					 doc->children->margin[BOTTOM]);
	}

	layout_lists(content, doc);
	layout_position_absolute(doc, doc, 0, 0, content);
	layout_position_relative(&content->unit_len_ctx, doc, doc, 0, 0);

	layout_calculate_descendant_bboxes(&content->unit_len_ctx, doc);

	return ret;
}
