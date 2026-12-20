/*
 * This file is part of LibCSS (Zenix patch 0024, DESIGN D100).
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */
/* The properties libcss 0.9.2 lacks, parsed for real: CSS grid (grid-template-*, grid-auto-*, the placement
 * longhands and shorthands), justify-items/-self, row-gap and gap, place-*, the four border-*-radius corners and
 * border-radius; and the keywords start, end, normal, left, right of align-items/-self/-content and justify-content. The grid and radius
 * values are kept as their text (an interned string a property, cascaded like any other: select/properties/zenix.c)
 * and read by the layout; gap's column part is column-gap's own length. calc() and co. in any length:
 * css__parse_unit_specifier (utils.c) and css__zx_calc here. */
#include <string.h>
#include <strings.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"
#include "zcalc.h"

#define ZXBUF 512

/* a token's text appended to b (n used of cap): false when it does not fit */
static bool zx_add(char *b, size_t *n, size_t cap, const char *s, size_t l)
{
	if (*n + l + 1 > cap)
		return false;
	memcpy(b + *n, s, l);
	*n += l;
	b[*n] = 0;
	return true;
}
static bool zx_token(const css_token *t, char *b, size_t *n, size_t cap)
{
	const char *d = (const char *) t->data.data;
	size_t l = t->data.len;
	switch (t->type) {
	case CSS_TOKEN_S:
		return *n == 0 || b[*n - 1] == ' ' ? true : zx_add(b, n, cap, " ", 1);
	case CSS_TOKEN_STRING:
		return zx_add(b, n, cap, "\"", 1) && zx_add(b, n, cap, d, l) && zx_add(b, n, cap, "\"", 1);
	case CSS_TOKEN_PERCENTAGE:
		return zx_add(b, n, cap, d, l) && (l && d[l - 1] == '%' ? true : zx_add(b, n, cap, "%", 1));
	case CSS_TOKEN_FUNCTION:
		return zx_add(b, n, cap, d, l) && (l && d[l - 1] == '(' ? true : zx_add(b, n, cap, "(", 1));
	case CSS_TOKEN_HASH:	/* (patch 0027: with its "#": a shadow's or a stop's colour) */
		return zx_add(b, n, cap, "#", 1) && zx_add(b, n, cap, d, l);
	case CSS_TOKEN_IDENT: case CSS_TOKEN_NUMBER: case CSS_TOKEN_DIMENSION: case CSS_TOKEN_CHAR:
		return zx_add(b, n, cap, d, l);
	default:
		return false;
	}
}

/* the rest of a declaration's value as text (up to its "!important" or end; inside a function up to its ")"),
 * whitespace collapsed and trimmed */
static bool zx_text(const parserutils_vector *v, int32_t *ctx, char *b, size_t cap, int depth)
{
	size_t n = 0;
	b[0] = 0;
	for (;;) {
		int32_t at = *ctx;
		const css_token *t = parserutils_vector_peek(v, *ctx);
		if (t == NULL)
			break;
		if (depth == 0 && tokenIsChar(t, '!'))
			break;
		parserutils_vector_iterate(v, ctx);
		if (t->type == CSS_TOKEN_FUNCTION || tokenIsChar(t, '('))
			depth++;
		else if (tokenIsChar(t, ')')) {
			if (depth == 0) { *ctx = at; break; }
			depth--;
		}
		if (!zx_token(t, b, &n, cap))
			return false;
	}
	while (n && b[n - 1] == ' ')
		b[--n] = 0;
	return true;
}

/* calc(), min(), max(), clamp() at a FUNCTION token just read: its whole text interned, *index its table entry */
css_error css__zx_calc(css_language *c, const parserutils_vector *v, int32_t *ctx, const css_token *fn,
		css_fixed *index)
{
	char b[ZXBUF];
	size_t n = 0;
	int depth = 1;
	lwc_string *s;
	int k;
	(void) c;
	if (!zx_token(fn, b, &n, sizeof b))
		return CSS_INVALID;
	while (depth > 0) {
		const css_token *t = parserutils_vector_iterate(v, ctx);
		if (t == NULL)
			return CSS_INVALID;
		if (t->type == CSS_TOKEN_FUNCTION || tokenIsChar(t, '('))
			depth++;
		else if (tokenIsChar(t, ')'))
			depth--;
		if (!zx_token(t, b, &n, sizeof b))
			return CSS_INVALID;
	}
	if (lwc_intern_string(b, n, &s) != lwc_error_ok)
		return CSS_NOMEM;
	k = css__calc_intern(s);
	lwc_string_unref(s);
	if (k < 0)
		return CSS_INVALID;
	*index = (css_fixed) k;
	return CSS_OK;
}

/* one property's value as text into the style: its opcode, ZX_SET and the string's number */
static css_error zx_emit(css_language *c, css_style *style, opcode_t op, const char *t, size_t n)
{
	lwc_string *s;
	uint32_t num;
	css_error e;
	while (n && *t == ' ') { t++; n--; }
	while (n && t[n - 1] == ' ') n--;
	if (n == 0)
		return CSS_INVALID;
	if ((n == 7 && !strncasecmp(t, "inherit", 7)) || (n == 7 && !strncasecmp(t, "initial", 7)) ||
			(n == 5 && !strncasecmp(t, "unset", 5)) || (n == 6 && !strncasecmp(t, "revert", 6)))
		return css_stylesheet_style_flag_value(style, t[0] == 'i' || t[0] == 'I' ?
				(t[2] == 'h' || t[2] == 'H' ? FLAG_VALUE_INHERIT : FLAG_VALUE_INITIAL) :
				t[0] == 'u' || t[0] == 'U' ? FLAG_VALUE_UNSET : FLAG_VALUE_REVERT, op);
	if (lwc_intern_string(t, n, &s) != lwc_error_ok)
		return CSS_NOMEM;
	e = css__stylesheet_string_add(c->sheet, s, &num);     /* (the sheet takes the reference) */
	if (e != CSS_OK)
		return e;
	e = css__stylesheet_style_appendOPV(style, op, 0, ZX_SET);
	if (e == CSS_OK)
		e = css__stylesheet_style_append(style, num);
	return e;
}

/* the parts of a value split at its top-level '/' (max 4) or spaces (sep ' '): -> count */
static int zx_split(const char *t, char sep, const char **p, size_t *l, int max)
{
	int k = 0, depth = 0;
	const char *s = t;
	for (const char *q = t; ; q++) {
		if (*q == '(') depth++;
		else if (*q == ')') depth--;
		if (*q == 0 || (depth == 0 && *q == sep && (sep != ' ' || q > s))) {
			if (k < max) {
				const char *a = s;
				size_t n = (size_t)(q - s);
				while (n && *a == ' ') { a++; n--; }
				while (n && a[n - 1] == ' ') n--;
				if (n || sep != ' ') { p[k] = a; l[k] = n; k++; }
			}
			if (*q == 0)
				break;
			s = q + 1;
		}
	}
	return k;
}

/* a placement's end when only its start is given: a name (not a number, span or auto) ends at the same name */
static size_t zx_end_of(const char *a, size_t n, const char **out)
{
	if (n && !(a[0] >= '0' && a[0] <= '9') && a[0] != '-' && strncasecmp(a, "span", 4) && strncasecmp(a, "auto", 4)) {
		*out = a;
		return n;
	}
	*out = "auto";
	return 4;
}

/* align-items/-self/-content and justify-content with the keywords 3.11's parsers lack */
static int zx_align_word(const char *t, size_t n)
{
	if ((n == 5 && !strncasecmp(t, "start", 5)) || (n == 10 && !strncasecmp(t, "self-start", 10)) ||
			(n == 4 && !strncasecmp(t, "left", 4)) || (n == 10 && !strncasecmp(t, "flex-start", 10)))
		return 1;
	if ((n == 3 && !strncasecmp(t, "end", 3)) || (n == 8 && !strncasecmp(t, "self-end", 8)) ||
			(n == 5 && !strncasecmp(t, "right", 5)) || (n == 8 && !strncasecmp(t, "flex-end", 8)))
		return 2;
	if (n == 6 && !strncasecmp(t, "center", 6)) return 3;
	if (n == 7 && !strncasecmp(t, "stretch", 7)) return 0;
	if (n == 6 && !strncasecmp(t, "normal", 6)) return 0;
	if (n == 8 && !strncasecmp(t, "baseline", 8)) return 4;
	if (n == 13 && !strncasecmp(t, "space-between", 13)) return 5;
	if (n == 12 && !strncasecmp(t, "space-around", 12)) return 6;
	if (n == 12 && !strncasecmp(t, "space-evenly", 12)) return 7;
	return -1;
}
static css_error zx_align(css_style *style, opcode_t op, const char *t, size_t n)
{
	int w = zx_align_word(t, n);
	uint16_t v;
	if (w < 0)
		return CSS_INVALID;
	if (op == CSS_PROP_JUSTIFY_CONTENT) {
		static const uint16_t m[8] = { JUSTIFY_CONTENT_FLEX_START, JUSTIFY_CONTENT_FLEX_START,
			JUSTIFY_CONTENT_FLEX_END, JUSTIFY_CONTENT_CENTER, JUSTIFY_CONTENT_FLEX_START,
			JUSTIFY_CONTENT_SPACE_BETWEEN, JUSTIFY_CONTENT_SPACE_AROUND, JUSTIFY_CONTENT_SPACE_EVENLY };
		v = m[w];
	} else if (op == CSS_PROP_ALIGN_CONTENT) {
		static const uint16_t m[8] = { ALIGN_CONTENT_STRETCH, ALIGN_CONTENT_FLEX_START,
			ALIGN_CONTENT_FLEX_END, ALIGN_CONTENT_CENTER, ALIGN_CONTENT_FLEX_START,
			ALIGN_CONTENT_SPACE_BETWEEN, ALIGN_CONTENT_SPACE_AROUND, ALIGN_CONTENT_SPACE_EVENLY };
		v = m[w];
	} else {
		static const uint16_t m[5] = { ALIGN_ITEMS_STRETCH, ALIGN_ITEMS_FLEX_START, ALIGN_ITEMS_FLEX_END,
			ALIGN_ITEMS_CENTER, ALIGN_ITEMS_BASELINE };
		if (w > 4)
			return CSS_INVALID;
		v = m[w];
	}
	return css__stylesheet_style_appendOPV(style, op, 0, v);
}

/* the names this file parses; for the four align ones only the keywords their own parsers refuse */
static const struct { const char *name; uint16_t op; } zx_names[] = {
	{ "grid-template-columns", CSS_PROP_GRID_TEMPLATE_COLUMNS }, { "grid-template-rows", CSS_PROP_GRID_TEMPLATE_ROWS },
	{ "grid-template-areas", CSS_PROP_GRID_TEMPLATE_AREAS }, { "grid-auto-columns", CSS_PROP_GRID_AUTO_COLUMNS },
	{ "grid-auto-rows", CSS_PROP_GRID_AUTO_ROWS }, { "grid-auto-flow", CSS_PROP_GRID_AUTO_FLOW },
	{ "grid-column-start", CSS_PROP_GRID_COLUMN_START }, { "grid-column-end", CSS_PROP_GRID_COLUMN_END },
	{ "grid-row-start", CSS_PROP_GRID_ROW_START }, { "grid-row-end", CSS_PROP_GRID_ROW_END },
	{ "justify-items", CSS_PROP_JUSTIFY_ITEMS }, { "justify-self", CSS_PROP_JUSTIFY_SELF },
	{ "row-gap", CSS_PROP_ROW_GAP }, { "grid-row-gap", CSS_PROP_ROW_GAP },
	{ "border-top-left-radius", CSS_PROP_BORDER_TOP_LEFT_RADIUS },
	{ "border-top-right-radius", CSS_PROP_BORDER_TOP_RIGHT_RADIUS },
	{ "border-bottom-right-radius", CSS_PROP_BORDER_BOTTOM_RIGHT_RADIUS },
	{ "border-bottom-left-radius", CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS },
	{ "transform", CSS_PROP_TRANSFORM }, { "box-shadow", CSS_PROP_BOX_SHADOW },	/* (patch 0025) */
	{ "text-overflow", CSS_PROP_TEXT_OVERFLOW },
	{ "word-break", CSS_PROP_WORD_BREAK }, { "overflow-wrap", CSS_PROP_OVERFLOW_WRAP },	/* (patch 0026) */
	{ "word-wrap", CSS_PROP_OVERFLOW_WRAP },
	{ "background-size", CSS_PROP_BACKGROUND_SIZE },	/* (patch 0031) */
	/* (patch 0032) animations, run by zenith-web-js */
	{ "animation", CSS_PROP_ANIMATION },
	{ "animation-name", CSS_PROP_ANIMATION_NAME },
	{ "animation-duration", CSS_PROP_ANIMATION_DURATION },
	{ "animation-delay", CSS_PROP_ANIMATION_DELAY },
	{ "animation-iteration-count", CSS_PROP_ANIMATION_ITERATION_COUNT },
	{ "animation-fill-mode", CSS_PROP_ANIMATION_FILL_MODE },
	{ "animation-timing-function", CSS_PROP_ANIMATION_TIMING_FUNCTION },
	{ "aspect-ratio", CSS_PROP_ASPECT_RATIO },
	{ "text-shadow", CSS_PROP_TEXT_SHADOW },	/* (patch 0035) */
	{ "object-fit", CSS_PROP_OBJECT_FIT }, { "object-position", CSS_PROP_OBJECT_POSITION },
	{ "filter", CSS_PROP_FILTER }, { "isolation", CSS_PROP_ISOLATION },	/* (patch 0036) */
	{ "fill", CSS_PROP_FILL },
	/* shorthands and the rest: op 0 */
	{ "grid-column", 0 }, { "grid-row", 0 }, { "grid-area", 0 }, { "grid-template", 0 }, { "gap", 0 },
	{ "grid-gap", 0 }, { "grid-column-gap", 0 }, { "place-items", 0 }, { "place-self", 0 },
	{ "place-content", 0 }, { "border-radius", 0 },
	{ "align-items", CSS_PROP_ALIGN_ITEMS }, { "align-self", CSS_PROP_ALIGN_SELF },
	{ "align-content", CSS_PROP_ALIGN_CONTENT }, { "justify-content", CSS_PROP_JUSTIFY_CONTENT },
};

/* a length for column-gap from text ("10px", "1rem", "2%", "0", "normal", "calc(...)") */
static css_error zx_gap_length(css_language *c, css_style *style, const char *t, size_t n)
{
	css_fixed num;
	size_t used = 0;
	uint32_t unit = UNIT_PX;
	if (n == 6 && !strncasecmp(t, "normal", 6))
		return css__stylesheet_style_appendOPV(style, CSS_PROP_COLUMN_GAP, 0, COLUMN_GAP_NORMAL);
	if (n > 5 && (!strncasecmp(t, "calc(", 5) || !strncasecmp(t, "min(", 4) || !strncasecmp(t, "max(", 4) ||
			!strncasecmp(t, "clamp(", 6))) {
		lwc_string *s;
		int k;
		if (lwc_intern_string(t, n, &s) != lwc_error_ok)
			return CSS_NOMEM;
		k = css__calc_intern(s);
		lwc_string_unref(s);
		if (k < 0)
			return CSS_INVALID;
		num = (css_fixed) k;
		unit = UNIT_CALC;
	} else {
		lwc_string *s;
		if (lwc_intern_string(t, n, &s) != lwc_error_ok)
			return CSS_NOMEM;
		num = css__number_from_lwc_string(s, false, &used);
		if (used < n && (css__parse_unit_keyword(t + used, n - used, &unit) != CSS_OK || unit == UNIT_PCT)) {
			if (!(n - used == 1 && t[used] == '%')) {
				lwc_string_unref(s);
				return CSS_INVALID;
			}
			unit = UNIT_PCT;
		} else if (used == 0) {
			lwc_string_unref(s);
			return CSS_INVALID;
		}
		lwc_string_unref(s);
	}
	css_error e = css__stylesheet_style_appendOPV(style, CSS_PROP_COLUMN_GAP, 0, COLUMN_GAP_SET);
	if (e == CSS_OK) e = css__stylesheet_style_vappend(style, 2, num, unit);
	(void) c;
	return e;
}

/* parseProperty's first look: CSS_OK, an error, or CSS_PROPERTY_NOT_SET (not ours: the usual handler) */
css_error css__parse_zx(css_language *c, const css_token *property, const parserutils_vector *v, int32_t *ctx,
		css_style *style)
{
	const char *name = lwc_string_data(property->idata);
	size_t nl = lwc_string_length(property->idata), i;
	int32_t orig = *ctx;
	char b[ZXBUF];
	const char *p[4];
	size_t l[4];
	int k;
	css_error e = CSS_OK;
	for (i = 0; i < sizeof zx_names / sizeof zx_names[0]; i++)
		if (strlen(zx_names[i].name) == nl && !strncasecmp(zx_names[i].name, name, nl))
			break;
	if (i == sizeof zx_names / sizeof zx_names[0] && nl == 5 && !strncasecmp(name, "inset", 5)) {
		/* (patch 0032) inset: top, right, bottom and left as margin's
		 * four sides are read (the same values and codes) */
		uint32_t at = style->used, k;
		e = css__parse_margin(c, v, ctx, style);
		for (k = at; e == CSS_OK && k < style->used; ) {
			css_code_t opv = style->bytecode[k];
			opcode_t op = getOpcode(opv), no = op == CSS_PROP_MARGIN_TOP ? CSS_PROP_TOP :
				op == CSS_PROP_MARGIN_RIGHT ? CSS_PROP_RIGHT :
				op == CSS_PROP_MARGIN_BOTTOM ? CSS_PROP_BOTTOM : CSS_PROP_LEFT;
			style->bytecode[k] = (opv & ~(css_code_t) 0x3ff) | no;
			k += !hasFlagValue(opv) && getValue(opv) == MARGIN_SET ? 3 : 1;
		}
		return e;
	}
	if (i == sizeof zx_names / sizeof zx_names[0] && nl == 5 && !strncasecmp(name, "width", 5)) {
		/* (patch 0032) width: fit-content, max-content, min-content
		 * (an intrinsic width): width auto and width-keyword the word;
		 * any other width clears it */
		const css_token *t = parserutils_vector_peek(v, *ctx);
		const char *w = t != NULL && t->type == CSS_TOKEN_IDENT ? lwc_string_data(t->idata) : "";
		size_t wl = t != NULL && t->type == CSS_TOKEN_IDENT ? lwc_string_length(t->idata) : 0;
		if (wl > 5 && !strncasecmp(w, "-moz-", 5))
			w += 5, wl -= 5;
		if ((wl == 11 && !strncasecmp(w, "fit-content", 11)) || (wl == 11 &&
				!strncasecmp(w, "max-content", 11)) || (wl == 11 && !strncasecmp(w, "min-content", 11))) {
			parserutils_vector_iterate(v, ctx);
			e = css__stylesheet_style_appendOPV(style, CSS_PROP_WIDTH, 0, WIDTH_AUTO);
			if (e == CSS_OK)
				e = zx_emit(c, style, CSS_PROP_WIDTH_KEYWORD, w, wl);
			return e;
		}
		e = zx_emit(c, style, CSS_PROP_WIDTH_KEYWORD, "none", 4);
		return e == CSS_OK ? CSS_PROPERTY_NOT_SET : e;
	}
	if (i == sizeof zx_names / sizeof zx_names[0] && nl == 7 && !strncasecmp(name, "display", 7)) {
		/* (patch 0032) display: flow-root, a block that holds its
		 * floats (a new formatting context): display block and
		 * display-flow "flow-root"; any other display clears it */
		const css_token *t = parserutils_vector_peek(v, *ctx);
		if (t != NULL && t->type == CSS_TOKEN_IDENT && lwc_string_length(t->idata) == 9 &&
				!strncasecmp(lwc_string_data(t->idata), "flow-root", 9)) {
			parserutils_vector_iterate(v, ctx);
			e = css__stylesheet_style_appendOPV(style, CSS_PROP_DISPLAY, 0, DISPLAY_BLOCK);
			if (e == CSS_OK)
				e = zx_emit(c, style, CSS_PROP_DISPLAY_FLOW, "flow-root", 9);
			return e;
		}
		e = zx_emit(c, style, CSS_PROP_DISPLAY_FLOW, "normal", 6);
		return e == CSS_OK ? CSS_PROPERTY_NOT_SET : e;
	}
	if (i == sizeof zx_names / sizeof zx_names[0]) {
		/* (patch 0027) background and background-image: a gradient
		 * kept as its text (background-gradient); anything else to
		 * the usual parser, after a "none" that clears an earlier
		 * gradient */
		bool grad = false;
		if (!((nl == 10 && !strncasecmp(name, "background", 10)) ||
				(nl == 16 && !strncasecmp(name,
				"background-image", 16))))
			return CSS_PROPERTY_NOT_SET;
		for (int32_t at = *ctx; ; ) {
			const css_token *t = parserutils_vector_iterate(v, &at);
			if (t == NULL || tokenIsChar(t, '!'))
				break;
			if (t->type == CSS_TOKEN_FUNCTION && t->data.len > 9 &&
					strstr((const char *) lwc_string_data(
					t->idata), "gradient") != NULL)
				grad = true;
		}
		if (!grad) {
			e = zx_emit(c, style, CSS_PROP_BACKGROUND_GRADIENT,
					"none", 4);
			if (e == CSS_OK && nl == 10)	/* (the shorthand: size too) */
				e = zx_emit(c, style, CSS_PROP_BACKGROUND_SIZE,
						"auto", 4);
			return e == CSS_OK ? CSS_PROPERTY_NOT_SET : e;
		}
		consumeWhitespace(v, ctx);
		if (!zx_text(v, ctx, b, sizeof b, 0)) {
			*ctx = orig;
			return CSS_INVALID;
		}
		return zx_emit(c, style, CSS_PROP_BACKGROUND_GRADIENT, b,
				strlen(b));
	}
	consumeWhitespace(v, ctx);
	if (!zx_text(v, ctx, b, sizeof b, 0)) {
		*ctx = orig;
		return CSS_INVALID;
	}
	size_t n = strlen(b);
	uint16_t op = zx_names[i].op;
	if (op == CSS_PROP_ALIGN_ITEMS || op == CSS_PROP_ALIGN_SELF || op == CSS_PROP_ALIGN_CONTENT ||
			op == CSS_PROP_JUSTIFY_CONTENT) {
		/* (only the keywords the usual parser refuses: the rest goes to it) */
		int w = zx_align_word(b, n);
		bool own = (n == 5 && !strncasecmp(b, "start", 5)) || (n == 3 && !strncasecmp(b, "end", 3)) ||
			(n == 6 && !strncasecmp(b, "normal", 6)) || (n == 4 && !strncasecmp(b, "left", 4)) ||
			(n == 5 && !strncasecmp(b, "right", 5)) || (n == 10 && !strncasecmp(b, "self-start", 10)) ||
			(n == 8 && !strncasecmp(b, "self-end", 8));
		if (!own || w < 0) {
			*ctx = orig;
			return CSS_PROPERTY_NOT_SET;
		}
		return zx_align(style, op, b, n);
	}
	if (op)
		return zx_emit(c, style, op, b, n);
	/* shorthands */
	if (!strcasecmp(zx_names[i].name, "grid-column") || !strcasecmp(zx_names[i].name, "grid-row")) {
		bool col = zx_names[i].name[5] == 'c';
		const char *eo;
		size_t en;
		k = zx_split(b, '/', p, l, 2);
		if (k < 1) return CSS_INVALID;
		e = zx_emit(c, style, col ? CSS_PROP_GRID_COLUMN_START : CSS_PROP_GRID_ROW_START, p[0], l[0]);
		if (k > 1) { eo = p[1]; en = l[1]; } else en = zx_end_of(p[0], l[0], &eo);
		if (e == CSS_OK) e = zx_emit(c, style, col ? CSS_PROP_GRID_COLUMN_END : CSS_PROP_GRID_ROW_END, eo, en);
		return e;
	}
	if (!strcasecmp(zx_names[i].name, "grid-area")) {
		/* row-start / column-start / row-end / column-end; a lone name all four */
		static const uint16_t ops[4] = { CSS_PROP_GRID_ROW_START, CSS_PROP_GRID_COLUMN_START,
			CSS_PROP_GRID_ROW_END, CSS_PROP_GRID_COLUMN_END };
		k = zx_split(b, '/', p, l, 4);
		if (k < 1) return CSS_INVALID;
		for (int j = 0; j < 4 && e == CSS_OK; j++) {
			const char *t = j < k ? p[j] : NULL;
			size_t tn = j < k ? l[j] : 0;
			if (!t) {
				/* (missing: the start's name for column-start and the ends, else auto) */
				int from = j == 3 && k > 1 ? 1 : 0;
				tn = zx_end_of(p[from], l[from], &t);
			}
			e = zx_emit(c, style, ops[j], t, tn);
		}
		return e;
	}
	if (!strcasecmp(zx_names[i].name, "grid-template")) {
		/* ROWS / COLUMNS, or "areas" strings (with sizes) [/ COLUMNS] */
		k = zx_split(b, '/', p, l, 2);
		if (k < 1) return CSS_INVALID;
		if (memchr(p[0], '"', l[0])) {
			char a[ZXBUF];
			size_t an = 0;
			for (size_t j = 0; j < l[0]; j++) {     /* (the strings alone are the areas) */
				if (p[0][j] != '"') continue;
				size_t q = j + 1;
				while (q < l[0] && p[0][q] != '"') q++;
				if (an) zx_add(a, &an, sizeof a, " ", 1);
				zx_add(a, &an, sizeof a, p[0] + j, q + 1 - j);
				j = q;
			}
			e = zx_emit(c, style, CSS_PROP_GRID_TEMPLATE_AREAS, a, an);
		} else
			e = zx_emit(c, style, CSS_PROP_GRID_TEMPLATE_ROWS, p[0], l[0]);
		if (e == CSS_OK && k > 1)
			e = zx_emit(c, style, CSS_PROP_GRID_TEMPLATE_COLUMNS, p[1], l[1]);
		return e;
	}
	if (!strcasecmp(zx_names[i].name, "gap") || !strcasecmp(zx_names[i].name, "grid-gap") ||
			!strcasecmp(zx_names[i].name, "grid-column-gap")) {
		bool only_col = !strcasecmp(zx_names[i].name, "grid-column-gap");
		k = zx_split(b, ' ', p, l, 2);
		if (k < 1) return CSS_INVALID;
		if (only_col)
			return zx_gap_length(c, style, p[0], l[0]);
		e = zx_emit(c, style, CSS_PROP_ROW_GAP, p[0], l[0]);
		if (e == CSS_OK)
			e = zx_gap_length(c, style, k > 1 ? p[1] : p[0], k > 1 ? l[1] : l[0]);
		return e;
	}
	if (!strcasecmp(zx_names[i].name, "place-items") || !strcasecmp(zx_names[i].name, "place-self") ||
			!strcasecmp(zx_names[i].name, "place-content")) {
		char w = zx_names[i].name[6];   /* i(tems) s(elf) c(ontent) */
		k = zx_split(b, ' ', p, l, 2);
		if (k < 1) return CSS_INVALID;
		e = zx_align(style, w == 'i' ? CSS_PROP_ALIGN_ITEMS : w == 's' ? CSS_PROP_ALIGN_SELF :
				CSS_PROP_ALIGN_CONTENT, p[0], l[0]);
		if (e != CSS_OK) return e;
		if (w == 'c')
			return zx_align(style, CSS_PROP_JUSTIFY_CONTENT, k > 1 ? p[1] : p[0], k > 1 ? l[1] : l[0]);
		return zx_emit(c, style, w == 'i' ? CSS_PROP_JUSTIFY_ITEMS : CSS_PROP_JUSTIFY_SELF,
				k > 1 ? p[1] : p[0], k > 1 ? l[1] : l[0]);
	}
	if (!strcasecmp(zx_names[i].name, "border-radius")) {
		/* 1-4 radii (top-left, top-right, bottom-right, bottom-left) [/ vertical ones: the horizontal kept] */
		static const uint16_t ops[4] = { CSS_PROP_BORDER_TOP_LEFT_RADIUS, CSS_PROP_BORDER_TOP_RIGHT_RADIUS,
			CSS_PROP_BORDER_BOTTOM_RIGHT_RADIUS, CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS };
		static const int pick[4][4] = { { 0, 0, 0, 0 }, { 0, 1, 0, 1 }, { 0, 1, 2, 1 }, { 0, 1, 2, 3 } };
		char *sl = strchr(b, '/');
		if (sl) *sl = 0;
		k = zx_split(b, ' ', p, l, 4);
		if (k < 1) return CSS_INVALID;
		for (int j = 0; j < 4 && e == CSS_OK; j++)
			e = zx_emit(c, style, ops[j], p[pick[k - 1][j]], l[pick[k - 1][j]]);
		return e;
	}
	return CSS_INVALID;
}
