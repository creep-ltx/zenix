/*
 * This file is part of LibCSS (Zenix patch 0024, DESIGN D100).
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */
/* The properties kept as their text (parse/properties/zenix.c): grid, justify-items/-self, row-gap, the border
 * radii. None is inherited; each lives in the computed style as an interned string (NULL: its initial value),
 * so styles compare and hash as before (pointers to interned strings). "inherit" keeps the marker zx_inherit
 * until composition takes the parent's. */
#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "select/propset.h"
#include "select/propget.h"
#include "utils/utils.h"

#include "select/properties/properties.h"
#include "select/properties/helpers.h"

static lwc_string *zx_inherit;          /* (the string "inherit", interned once) */

static css_error zx_set(css_computed_style *style, int k, lwc_string *s)
{
	lwc_string *old = style->i.zx[k];
	style->i.zx[k] = s != NULL ? lwc_string_ref(s) : NULL;
	if (old != NULL)
		lwc_string_unref(old);
	return CSS_OK;
}

static css_error zx_cascade(int k, uint32_t opv, css_style *style, css_select_state *state)
{
	lwc_string *s = NULL;
	enum flag_value f = getFlagValue(opv);
	if (!hasFlagValue(opv)) {
		css__stylesheet_string_get(style->sheet, *((css_code_t *) style->bytecode), &s);
		advance_bytecode(style, sizeof(css_code_t));
	}
	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state, f)) {
		if (f == FLAG_VALUE_INHERIT) {
			if (zx_inherit == NULL && lwc_intern_string("inherit", 7, &zx_inherit) != lwc_error_ok)
				return CSS_NOMEM;
			s = zx_inherit;
		}
		return zx_set(state->computed, k, s);
	}
	return CSS_OK;
}

static css_error zx_compose(int k, const css_computed_style *parent, const css_computed_style *child,
		css_computed_style *result)
{
	lwc_string *s = child->i.zx[k];
	if (s != NULL && s == zx_inherit)
		s = parent->i.zx[k];
	return zx_set(result, k, s);
}

#define ZX_FUNCS(pname, k) \
css_error css__cascade_##pname(uint32_t opv, css_style *style, css_select_state *state) \
{ return zx_cascade(k, opv, style, state); } \
css_error css__set_##pname##_from_hint(const css_hint *hint, css_computed_style *style) \
{ (void) hint; return zx_set(style, k, NULL); } \
css_error css__initial_##pname(css_select_state *state) \
{ return zx_set(state->computed, k, NULL); } \
css_error css__copy_##pname(const css_computed_style *from, css_computed_style *to) \
{ return from == to ? CSS_OK : zx_set(to, k, from->i.zx[k]); } \
css_error css__compose_##pname(const css_computed_style *parent, const css_computed_style *child, \
		css_computed_style *result) \
{ return zx_compose(k, parent, child, result); }

ZX_FUNCS(grid_template_columns, CSS_ZX_GRID_TEMPLATE_COLUMNS)
ZX_FUNCS(grid_template_rows, CSS_ZX_GRID_TEMPLATE_ROWS)
ZX_FUNCS(grid_template_areas, CSS_ZX_GRID_TEMPLATE_AREAS)
ZX_FUNCS(grid_auto_columns, CSS_ZX_GRID_AUTO_COLUMNS)
ZX_FUNCS(grid_auto_rows, CSS_ZX_GRID_AUTO_ROWS)
ZX_FUNCS(grid_auto_flow, CSS_ZX_GRID_AUTO_FLOW)
ZX_FUNCS(grid_column_start, CSS_ZX_GRID_COLUMN_START)
ZX_FUNCS(grid_column_end, CSS_ZX_GRID_COLUMN_END)
ZX_FUNCS(grid_row_start, CSS_ZX_GRID_ROW_START)
ZX_FUNCS(grid_row_end, CSS_ZX_GRID_ROW_END)
ZX_FUNCS(justify_items, CSS_ZX_JUSTIFY_ITEMS)
ZX_FUNCS(justify_self, CSS_ZX_JUSTIFY_SELF)
ZX_FUNCS(row_gap, CSS_ZX_ROW_GAP)
ZX_FUNCS(border_top_left_radius, CSS_ZX_BORDER_TOP_LEFT_RADIUS)
ZX_FUNCS(border_top_right_radius, CSS_ZX_BORDER_TOP_RIGHT_RADIUS)
ZX_FUNCS(border_bottom_right_radius, CSS_ZX_BORDER_BOTTOM_RIGHT_RADIUS)
ZX_FUNCS(border_bottom_left_radius, CSS_ZX_BORDER_BOTTOM_LEFT_RADIUS)
ZX_FUNCS(transform, CSS_ZX_TRANSFORM)                   /* (Zenix patch 0025) */
ZX_FUNCS(box_shadow, CSS_ZX_BOX_SHADOW)
ZX_FUNCS(text_overflow, CSS_ZX_TEXT_OVERFLOW)

/* (Zenix patch 0026) inherited ones: a clean style's NULL takes the parent's; the initial value is "normal" */
static lwc_string *zx_normal;
static css_error zx_initial_normal(int k, css_select_state *state)
{
	if (zx_normal == NULL && lwc_intern_string("normal", 6, &zx_normal) != lwc_error_ok)
		return CSS_NOMEM;
	return zx_set(state->computed, k, zx_normal);
}
#define ZX_IFUNCS(pname, k) \
css_error css__cascade_##pname(uint32_t opv, css_style *style, css_select_state *state) \
{ return zx_cascade(k, opv, style, state); } \
css_error css__set_##pname##_from_hint(const css_hint *hint, css_computed_style *style) \
{ (void) hint; return zx_set(style, k, NULL); } \
css_error css__initial_##pname(css_select_state *state) \
{ return zx_initial_normal(k, state); } \
css_error css__copy_##pname(const css_computed_style *from, css_computed_style *to) \
{ return from == to ? CSS_OK : zx_set(to, k, from->i.zx[k]); } \
css_error css__compose_##pname(const css_computed_style *parent, const css_computed_style *child, \
		css_computed_style *result) \
{ lwc_string *s = child->i.zx[k]; \
  return zx_set(result, k, s == NULL || s == zx_inherit ? parent->i.zx[k] : s); }

ZX_IFUNCS(word_break, CSS_ZX_WORD_BREAK)
ZX_IFUNCS(overflow_wrap, CSS_ZX_OVERFLOW_WRAP)

ZX_FUNCS(background_gradient, CSS_ZX_BACKGROUND_GRADIENT)       /* (Zenix patch 0027) */
ZX_FUNCS(background_size, CSS_ZX_BACKGROUND_SIZE)       /* (Zenix patch 0031) */
ZX_FUNCS(animation, CSS_ZX_ANIMATION)	/* (Zenix patch 0032) */
ZX_FUNCS(animation_name, CSS_ZX_ANIMATION_NAME)
ZX_FUNCS(animation_duration, CSS_ZX_ANIMATION_DURATION)
ZX_FUNCS(animation_delay, CSS_ZX_ANIMATION_DELAY)
ZX_FUNCS(animation_iteration_count, CSS_ZX_ANIMATION_ITERATION_COUNT)
ZX_FUNCS(animation_fill_mode, CSS_ZX_ANIMATION_FILL_MODE)
ZX_FUNCS(animation_timing_function, CSS_ZX_ANIMATION_TIMING_FUNCTION)
ZX_FUNCS(display_flow, CSS_ZX_DISPLAY_FLOW)
ZX_FUNCS(aspect_ratio, CSS_ZX_ASPECT_RATIO)
ZX_FUNCS(width_keyword, CSS_ZX_WIDTH_KEYWORD)

ZX_FUNCS(object_fit, CSS_ZX_OBJECT_FIT)             /* (Zenix patch 0035) */
ZX_FUNCS(object_position, CSS_ZX_OBJECT_POSITION)
ZX_FUNCS(filter, CSS_ZX_FILTER)                     /* (Zenix patch 0036) */
ZX_FUNCS(isolation, CSS_ZX_ISOLATION)

/* (Zenix patch 0036) fill (an inline SVG's paint, zsvg.c): inherited, as text-shadow below */
css_error css__cascade_fill(uint32_t opv, css_style *style, css_select_state *state)
{ return zx_cascade(CSS_ZX_FILL, opv, style, state); }
css_error css__set_fill_from_hint(const css_hint *hint, css_computed_style *style)
{ (void) hint; return zx_set(style, CSS_ZX_FILL, NULL); }
css_error css__initial_fill(css_select_state *state)
{ return zx_set(state->computed, CSS_ZX_FILL, NULL); }
css_error css__copy_fill(const css_computed_style *from, css_computed_style *to)
{ return from == to ? CSS_OK : zx_set(to, CSS_ZX_FILL, from->i.zx[CSS_ZX_FILL]); }
css_error css__compose_fill(const css_computed_style *parent, const css_computed_style *child,
		css_computed_style *result)
{ lwc_string *s = child->i.zx[CSS_ZX_FILL];
  return zx_set(result, CSS_ZX_FILL, s == NULL || s == zx_inherit ? parent->i.zx[CSS_ZX_FILL] : s); }

/* (Zenix patch 0035) text-shadow: inherited, its initial value none (NULL: a clean style takes the parent's) */
css_error css__cascade_text_shadow(uint32_t opv, css_style *style, css_select_state *state)
{ return zx_cascade(CSS_ZX_TEXT_SHADOW, opv, style, state); }
css_error css__set_text_shadow_from_hint(const css_hint *hint, css_computed_style *style)
{ (void) hint; return zx_set(style, CSS_ZX_TEXT_SHADOW, NULL); }
css_error css__initial_text_shadow(css_select_state *state)
{ return zx_set(state->computed, CSS_ZX_TEXT_SHADOW, NULL); }
css_error css__copy_text_shadow(const css_computed_style *from, css_computed_style *to)
{ return from == to ? CSS_OK : zx_set(to, CSS_ZX_TEXT_SHADOW, from->i.zx[CSS_ZX_TEXT_SHADOW]); }
css_error css__compose_text_shadow(const css_computed_style *parent, const css_computed_style *child,
		css_computed_style *result)
{ lwc_string *s = child->i.zx[CSS_ZX_TEXT_SHADOW];
  return zx_set(result, CSS_ZX_TEXT_SHADOW, s == NULL || s == zx_inherit ? parent->i.zx[CSS_ZX_TEXT_SHADOW] : s); }
