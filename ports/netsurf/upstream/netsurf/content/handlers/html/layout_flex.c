/*
 * Copyright 2022 Michael Drake <tlsa@netsurf-browser.org>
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
 * HTML layout implementation: display: flex.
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

#include <string.h>
#include <stdlib.h>

#include "utils/log.h"
#include "utils/utils.h"

#include "html/box.h"
#include "html/html.h"
#include "html/private.h"
#include "html/box_inspect.h"
#include "html/layout_internal.h"

/**
 * Flex item data
 */
struct flex_item_data {
	enum css_flex_basis_e basis;
	css_fixed basis_length;
	css_unit basis_unit;
	struct box *box;

	css_fixed shrink;
	css_fixed grow;

	int min_main;
	int max_main;
	int min_cross;
	int max_cross;

	int target_main_size;
	int base_size;
	int main_size;
	size_t line;

	bool freeze;
	bool min_violation;
	bool max_violation;
};

/**
 * Flex line data
 */
struct flex_line_data {
	int main_size;
	int cross_size;

	int used_main_size;
	int main_auto_margin_count;

	int pos;

	size_t first;
	size_t count;
	size_t frozen;
};

/**
 * Flex layout context
 */
/* the gap between flex items and lines (Zenix patch 0010; in both browsers
 * since patch 0017: zenith-web has column-gap, zenith-web-js's CSS rewrite
 * also writes gap: as column-gap:) */
#define FLEX_GAP(ctx) ((ctx)->gap)

struct flex_ctx {
	html_content *content;
	const struct box *flex;
	const css_unit_ctx *unit_len_ctx;

	int main_size;
	int cross_size;

	int available_main;
	int available_cross;

	bool horizontal;
	bool main_reversed;
	enum css_flex_wrap_e wrap;
	int gap;	/* column-gap between items and lines, px (Zenix patch 0010) */

	struct flex_items {
		size_t count;
		struct flex_item_data *data;
	} item;

	struct flex_lines {
		size_t count;
		size_t alloc;
		struct flex_line_data *data;
	} line;
};

/**
 * Destroy a flex layout context
 *
 * \param[in] ctx  Flex layout context
 */
static void layout_flex_ctx__destroy(struct flex_ctx *ctx)
{
	if (ctx != NULL) {
		free(ctx->item.data);
		free(ctx->line.data);
		free(ctx);
	}
}

/**
 * Create a flex layout context
 *
 * \param[in] content  HTML content containing flex box
 * \param[in] flex     Box to create layout context for
 * \return flex layout context or NULL on error
 */
static struct flex_ctx *layout_flex_ctx__create(
		html_content *content,
		const struct box *flex)
{
	struct flex_ctx *ctx;

	ctx = calloc(1, sizeof(*ctx));
	if (ctx == NULL) {
		return NULL;
	}
	ctx->line.alloc = 1;

	ctx->item.count = box_count_children(flex);
	ctx->item.data = calloc(ctx->item.count, sizeof(*ctx->item.data));
	if (ctx->item.data == NULL) {
		layout_flex_ctx__destroy(ctx);
		return NULL;
	}

	ctx->line.alloc = 1;
	ctx->line.data = calloc(ctx->line.alloc, sizeof(*ctx->line.data));
	if (ctx->line.data == NULL) {
		layout_flex_ctx__destroy(ctx);
		return NULL;
	}

	ctx->flex = flex;
	ctx->content = content;
	ctx->unit_len_ctx = &content->unit_len_ctx;

	ctx->wrap = css_computed_flex_wrap(flex->style);
	ctx->horizontal = lh__flex_main_is_horizontal(flex);
	ctx->main_reversed = lh__flex_direction_reversed(flex);

	/* gap (Zenix patch 0010): libcss 0.9.2 has column-gap only; it is
	 * taken between the items and between the lines (zenith-web-js's
	 * CSS rewrite writes gap: as column-gap:) */
	{
		css_fixed len = 0;
		css_unit unit = CSS_UNIT_PX;
		if (css_computed_column_gap(flex->style, &len, &unit) ==
				CSS_COLUMN_GAP_SET && unit != CSS_UNIT_PCT)
			ctx->gap = FIXTOINT(css_unit_len2device_px(flex->style,
					ctx->unit_len_ctx, len, unit));
		if (ctx->gap < 0)
			ctx->gap = 0;
	}

	return ctx;
}

/**
 * Find box side representing the start of flex container in main direction.
 *
 * \param[in] ctx   Flex layout context.
 * \return the start side.
 */
static enum box_side layout_flex__main_start_side(
		const struct flex_ctx *ctx)
{
	if (ctx->horizontal) {
		return (ctx->main_reversed) ? RIGHT : LEFT;
	} else {
		return (ctx->main_reversed) ? BOTTOM : TOP;
	}
}

/**
 * Find box side representing the end of flex container in main direction.
 *
 * \param[in] ctx   Flex layout context.
 * \return the end side.
 */
static enum box_side layout_flex__main_end_side(
		const struct flex_ctx *ctx)
{
	if (ctx->horizontal) {
		return (ctx->main_reversed) ? LEFT : RIGHT;
	} else {
		return (ctx->main_reversed) ? TOP : BOTTOM;
	}
}

/**
 * Perform layout on a flex item
 *
 * \param[in] ctx              Flex layout context
 * \param[in] item             Item to lay out
 * \param[in] available_width  Available width for item in pixels
 * \return true on success false on failure
 */
static bool layout_flex_item(
		const struct flex_ctx *ctx,
		const struct flex_item_data *item,
		int available_width)
{
	bool success;
	struct box *b = item->box;

	switch (b->type) {
	case BOX_BLOCK:
		success = layout_block_context(b, -1, ctx->content);
		break;
	case BOX_TABLE:
		b->float_container = b->parent;
		success = layout_table(b, available_width, ctx->content);
		b->float_container = NULL;
		break;
	case BOX_FLEX:
		b->float_container = b->parent;
		success = layout_flex(b, available_width, ctx->content);
		b->float_container = NULL;
		break;
	default:
		assert(0 && "Bad flex item back type");
		success = false;
		break;
	}

	if (!success) {
		NSLOG(flex, ERROR, "box %p: layout failed", b);
	}

	return success;
}

/**
 * Calculate an item's base and target main sizes.
 *
 * \param[in] ctx              Flex layout context
 * \param[in] item             Item to get sizes of
 * \param[in] available_width  Available width in pixels
 * \return true on success false on failure
 */
static inline bool layout_flex__base_and_main_sizes(
		const struct flex_ctx *ctx,
		struct flex_item_data *item,
		int available_width)
{
	struct box *b = item->box;
	int content_min_width = b->min_width;
	int content_max_width = b->max_width;
	int delta_outer_main = lh__delta_outer_main(ctx->flex, b);

	NSLOG(flex, DEEPDEBUG, "box %p: delta_outer_main: %i",
			b, delta_outer_main);

	if (item->basis == CSS_FLEX_BASIS_SET) {
		if (item->basis_unit == CSS_UNIT_PCT) {
			item->base_size = FPCT_OF_INT_TOINT(
					item->basis_length,
					available_width);
		} else {
			if (!lh__zcalc(ctx->unit_len_ctx, b->style, "fb",
					item->basis_length, item->basis_unit,
					available_width, &item->base_size))
				item->base_size = FIXTOINT(css_unit_len2device_px(
					b->style, ctx->unit_len_ctx,
					item->basis_length,
					item->basis_unit));
		}
		/* (Zenix: with box-sizing: border-box the basis is the
		 * border box's, as a width is: its padding and border are
		 * not added again below) */
		if (css_computed_box_sizing(b->style) ==
				CSS_BOX_SIZING_BORDER_BOX) {
			int pb = ctx->horizontal ?
				b->padding[LEFT] + b->padding[RIGHT] +
				b->border[LEFT].width + b->border[RIGHT].width :
				b->padding[TOP] + b->padding[BOTTOM] +
				b->border[TOP].width + b->border[BOTTOM].width;
			item->base_size = item->base_size > pb ?
					item->base_size - pb : 0;
		}

	} else if (item->basis == CSS_FLEX_BASIS_AUTO) {
		item->base_size = ctx->horizontal ? b->width : b->height;
	} else {
		item->base_size = AUTO;
	}

	if (ctx->horizontal == false) {
		if (b->width == AUTO) {
			b->width = min(max(content_min_width, available_width),
					content_max_width);
			b->width -= lh__delta_outer_width(b);
		}

		if (!layout_flex_item(ctx, item, b->width)) {
			return false;
		}
	}

	if (item->base_size == AUTO) {
		if (ctx->horizontal == false) {
			item->base_size = b->height;
		} else {
			item->base_size = content_max_width - delta_outer_main;
		}
	}

	item->base_size += delta_outer_main;

	if (ctx->horizontal) {
		item->base_size = min(item->base_size, available_width);
		item->base_size = max(item->base_size, content_min_width);
	}

	item->target_main_size = item->base_size;
	item->main_size = item->base_size;

	if (item->max_main > 0 &&
	    item->main_size > item->max_main + delta_outer_main) {
		item->main_size = item->max_main + delta_outer_main;
	}

	if (item->main_size < item->min_main + delta_outer_main) {
		item->main_size = item->min_main + delta_outer_main;
	}

	NSLOG(flex, DEEPDEBUG, "flex-item box: %p: base_size: %i, main_size %i",
			b, item->base_size, item->main_size);

	return true;
}

/**
 * Fill out all item's data in a flex container.
 *
 * \param[in] ctx              Flex layout context
 * \param[in] flex             Flex box
 * \param[in] available_width  Available width in pixels
 */
static void layout_flex_ctx__populate_item_data(
		const struct flex_ctx *ctx,
		const struct box *flex,
		int available_width)
{
	size_t i = 0;
	bool horizontal = ctx->horizontal;

	for (struct box *b = flex->children; b != NULL; b = b->next) {
		struct flex_item_data *item = &ctx->item.data[i++];

		b->float_container = b->parent;
		layout_find_dimensions(ctx->unit_len_ctx, available_width, -1,
				b, b->style, &b->width, &b->height,
				horizontal ? &item->max_main : &item->max_cross,
				horizontal ? &item->min_main : &item->min_cross,
				horizontal ? &item->max_cross : &item->max_main,
				horizontal ? &item->min_cross : &item->min_main,
				b->margin, b->padding, b->border);
		b->float_container = NULL;

		NSLOG(flex, DEEPDEBUG, "flex-item box: %p: width: %i",
				b, b->width);

		item->box = b;
		item->basis = css_computed_flex_basis(b->style,
				&item->basis_length, &item->basis_unit);

		css_computed_flex_shrink(b->style, &item->shrink);
		css_computed_flex_grow(b->style, &item->grow);

		layout_flex__base_and_main_sizes(ctx, item, available_width);
	}

	/* (Zenix: the items in their CSS order, stably; the lines and their
	 * places are made from this array, the drawing keeps the boxes' own
	 * order) */
	for (size_t k = 1; k < i; k++) {
		struct flex_item_data t = ctx->item.data[k];
		int32_t ok;
		size_t j = k;
		css_computed_order(t.box->style, &ok);
		while (j > 0) {
			int32_t oj;
			css_computed_order(ctx->item.data[j - 1].box->style, &oj);
			if (oj <= ok)
				break;
			ctx->item.data[j] = ctx->item.data[j - 1];
			j--;
		}
		ctx->item.data[j] = t;
	}
}

/**
 * Ensure context's lines array has a free space
 *
 * \param[in] ctx  Flex layout context
 * \return true on success false on out of memory
 */
static bool layout_flex_ctx__ensure_line(struct flex_ctx *ctx)
{
	struct flex_line_data *temp;
	size_t line_alloc = ctx->line.alloc * 2;

	if (ctx->line.alloc > ctx->line.count) {
		return true;
	}

	temp = realloc(ctx->line.data, sizeof(*ctx->line.data) * line_alloc);
	if (temp == NULL) {
		return false;
	}
	ctx->line.data = temp;

	memset(ctx->line.data + ctx->line.alloc, 0,
	       sizeof(*ctx->line.data) * (line_alloc - ctx->line.alloc));
	ctx->line.alloc = line_alloc;

	return true;
}

/**
 * Assigns flex items to the line and returns the line
 *
 * \param[in] ctx         Flex layout context
 * \param[in] item_index  Index to first item to assign to this line
 * \return Pointer to the new line, or NULL on error.
 */
static struct flex_line_data *layout_flex__build_line(struct flex_ctx *ctx,
		size_t item_index)
{
	enum box_side start_side = layout_flex__main_start_side(ctx);
	enum box_side end_side = layout_flex__main_end_side(ctx);
	struct flex_line_data *line;
	int used_main = 0;

	if (!layout_flex_ctx__ensure_line(ctx)) {
		return NULL;
	}

	line = &ctx->line.data[ctx->line.count];
	line->first = item_index;

	NSLOG(flex, DEEPDEBUG, "flex container %p: available main: %i",
			ctx->flex, ctx->available_main);

	while (item_index < ctx->item.count) {
		struct flex_item_data *item = &ctx->item.data[item_index];
		struct box *b = item->box;
		int pos_main;

		pos_main = ctx->horizontal ?
				item->main_size :
				b->height + lh__delta_outer_main(ctx->flex, b);

		if (line->count > 0 && !lh__box_is_absolute(item->box))
			pos_main += FLEX_GAP(ctx);	/* (Zenix patch 0010) */
		if (ctx->wrap == CSS_FLEX_WRAP_NOWRAP ||
		    pos_main + used_main <= ctx->available_main ||
		    lh__box_is_absolute(item->box) ||
		    ctx->available_main == AUTO ||
		    line->count == 0 ||
		    pos_main == 0) {
			if (lh__box_is_absolute(item->box) == false) {
				line->main_size += item->main_size;
				used_main += pos_main;

				if (b->margin[start_side] == AUTO) {
					line->main_auto_margin_count++;
				}
				if (b->margin[end_side] == AUTO) {
					line->main_auto_margin_count++;
				}
			}
			item->line = ctx->line.count;
			line->count++;
			item_index++;
		} else {
			break;
		}
	}

	if (line->count > 0) {
		ctx->line.count++;
	} else {
		NSLOG(layout, ERROR, "Failed to fit any flex items");
	}

	return line;
}

/**
 * Freeze an item on a line
 *
 * \param[in] line  Line to containing item
 * \param[in] item  Item to freeze
 */
static inline void layout_flex__item_freeze(
		struct flex_line_data *line,
		struct flex_item_data *item)
{
	item->freeze = true;
	line->frozen++;

	if (!lh__box_is_absolute(item->box)){
		line->used_main_size += item->target_main_size;
	}

	NSLOG(flex, DEEPDEBUG, "flex-item box: %p: "
			"Frozen at target_main_size: %i",
			item->box, item->target_main_size);
}

/**
 * Calculate remaining free space and unfrozen item factor sum
 *
 * \param[in]  ctx                  Flex layout context
 * \param[in]  line                 Line to calculate free space on
 * \param[out] unfrozen_factor_sum  Returns sum of unfrozen item's flex factors
 * \param[in]  initial_free_main    Initial free space in main direction
 * \param[in]  available_main       Available space in main direction
 * \param[in]  grow                 Whether to grow or shrink
 * return remaining free space on line
 */
static inline int layout_flex__remaining_free_main(
		struct flex_ctx *ctx,
		struct flex_line_data *line,
		css_fixed *unfrozen_factor_sum,
		int initial_free_main,
		int available_main,
		bool grow)
{
	int remaining_free_main = available_main;
	size_t item_count = line->first + line->count;

	*unfrozen_factor_sum = 0;

	for (size_t i = line->first; i < item_count; i++) {
		struct flex_item_data *item = &ctx->item.data[i];

		if (item->freeze) {
			remaining_free_main -= item->target_main_size;
		} else {
			remaining_free_main -= item->base_size;

			*unfrozen_factor_sum += grow ?
					item->grow : item->shrink;
		}
	}

	if (*unfrozen_factor_sum < F_1) {
		int free_space = FIXTOINT(FMUL(INTTOFIX(initial_free_main),
				*unfrozen_factor_sum));

		if (free_space < remaining_free_main) {
			remaining_free_main = free_space;
		}
	}

	NSLOG(flex, DEEPDEBUG, "Remaining free space: %i",
			remaining_free_main);

	return remaining_free_main;
}

/**
 * Clamp flex item target main size and get min/max violations
 *
 * \param[in] ctx   Flex layout context
 * \param[in] line  Line to align items on
 * return total violation in pixels
 */
static inline int layout_flex__get_min_max_violations(
		struct flex_ctx *ctx,
		struct flex_line_data *line)
{

	int total_violation = 0;
	size_t item_count = line->first + line->count;

	for (size_t i = line->first; i < item_count; i++) {
		struct flex_item_data *item = &ctx->item.data[i];
		int target_main_size = item->target_main_size;

		NSLOG(flex, DEEPDEBUG, "item %p: target_main_size: %i",
					item->box, target_main_size);

		if (item->freeze) {
			continue;
		}

		if (item->max_main > 0 &&
		    target_main_size > item->max_main) {
			target_main_size = item->max_main;
			item->max_violation = true;
			NSLOG(flex, DEEPDEBUG, "Violation: max_main: %i",
					item->max_main);
		}

		if (target_main_size < item->min_main) {
			target_main_size = item->min_main;
			item->min_violation = true;
			NSLOG(flex, DEEPDEBUG, "Violation: min_main: %i",
					item->min_main);
		}

		if (target_main_size < item->box->min_width) {
			target_main_size = item->box->min_width;
			item->min_violation = true;
			NSLOG(flex, DEEPDEBUG, "Violation: box min_width: %i",
					item->box->min_width);
		}

		if (target_main_size < 0) {
			target_main_size = 0;
			item->min_violation = true;
			NSLOG(flex, DEEPDEBUG, "Violation: less than 0");
		}

		total_violation += target_main_size - item->target_main_size;
		item->target_main_size = target_main_size;
	}

	NSLOG(flex, DEEPDEBUG, "Total violation: %i", total_violation);

	return total_violation;
}

/**
 * Distribute remaining free space proportional to the flex factors.
 *
 * Remaining free space may be negative.
 *
 * \param[in] ctx                  Flex layout context
 * \param[in] line                 Line to distribute free space on
 * \param[in] unfrozen_factor_sum  Sum of unfrozen item's flex factors
 * \param[in] remaining_free_main  Remaining free space in main direction
 * \param[in] grow                 Whether to grow or shrink
 */
static inline void layout_flex__distribute_free_main(
		struct flex_ctx *ctx,
		struct flex_line_data *line,
		css_fixed unfrozen_factor_sum,
		int remaining_free_main,
		bool grow)
{
	size_t item_count = line->first + line->count;

	if (grow) {
		css_fixed remainder = 0;
		for (size_t i = line->first; i < item_count; i++) {
			struct flex_item_data *item = &ctx->item.data[i];
			css_fixed result;
			css_fixed ratio;

			if (item->freeze) {
				continue;
			}

			ratio = FDIV(item->grow, unfrozen_factor_sum);
			result = FMUL(INTTOFIX(remaining_free_main), ratio) +
					remainder;

			item->target_main_size = item->base_size +
					FIXTOINT(result);
			remainder = FIXFRAC(result);
		}
	} else {
		css_fixed scaled_shrink_factor_sum = 0;
		css_fixed remainder = 0;

		for (size_t i = line->first; i < item_count; i++) {
			struct flex_item_data *item = &ctx->item.data[i];
			css_fixed scaled_shrink_factor;

			if (item->freeze) {
				continue;
			}

			scaled_shrink_factor = FMUL(
					item->shrink,
					INTTOFIX(item->base_size));
			scaled_shrink_factor_sum += scaled_shrink_factor;
		}

		for (size_t i = line->first; i < item_count; i++) {
			struct flex_item_data *item = &ctx->item.data[i];
			css_fixed scaled_shrink_factor;
			css_fixed result;
			css_fixed ratio;

			if (item->freeze) {
				continue;
			} else if (scaled_shrink_factor_sum == 0) {
				item->target_main_size = item->main_size;
				layout_flex__item_freeze(line, item);
				continue;
			}

			scaled_shrink_factor = FMUL(
					item->shrink,
					INTTOFIX(item->base_size));
			ratio = FDIV(scaled_shrink_factor,
			             scaled_shrink_factor_sum);
			result = FMUL(INTTOFIX(abs(remaining_free_main)),
			              ratio) + remainder;

			item->target_main_size = item->base_size -
					FIXTOINT(result);
			remainder = FIXFRAC(result);
		}
	}
}

/**
 * Resolve flexible item lengths along a line.
 *
 * See 9.7 of Tests CSS Flexible Box Layout Module Level 1.
 *
 * \param[in] ctx   Flex layout context
 * \param[in] line  Line to resolve
 * \return true on success, false on failure.
 */
static bool layout_flex__resolve_line(
		struct flex_ctx *ctx,
		struct flex_line_data *line)
{
	size_t item_count = line->first + line->count;
	int available_main = ctx->available_main;
	int initial_free_main;
	bool grow;

	if (available_main == AUTO) {
		available_main = INT_MAX;
	}
	else {
		/* the gaps are not the items' (Zenix patch 0010) */
		int n = 0;
		for (size_t i = line->first; i < item_count; i++)
			if (!lh__box_is_absolute(ctx->item.data[i].box))
				n++;
		if (n > 1)
			available_main -= FLEX_GAP(ctx) * (n - 1);
	}

	grow = (line->main_size < available_main);
	initial_free_main = available_main;

	NSLOG(flex, DEEPDEBUG, "box %p: line %zu: first: %zu, count: %zu",
			ctx->flex, line - ctx->line.data,
			line->first, line->count);
	NSLOG(flex, DEEPDEBUG, "Line main_size: %i, available_main: %i",
			line->main_size, available_main);

	for (size_t i = line->first; i < item_count; i++) {
		struct flex_item_data *item = &ctx->item.data[i];

		/* 3. Size inflexible items */
		if (grow) {
			if (item->grow == 0 ||
			    item->base_size > item->main_size) {
				item->target_main_size = item->main_size;
				layout_flex__item_freeze(line, item);
			}
		} else {
			if (item->shrink == 0 ||
			    item->base_size < item->main_size) {
				item->target_main_size = item->main_size;
				layout_flex__item_freeze(line, item);
			}
		}

		/* 4. Calculate initial free space */
		if (item->freeze) {
			initial_free_main -= item->target_main_size;
		} else {
			initial_free_main -= item->base_size;
		}
	}

	/* 5. Loop */
	while (line->frozen < line->count) {
		css_fixed unfrozen_factor_sum;
		int remaining_free_main;
		int total_violation;

		NSLOG(flex, DEEPDEBUG, "flex-container: %p: Resolver pass",
				ctx->flex);

		/* b */
		remaining_free_main = layout_flex__remaining_free_main(ctx,
				line, &unfrozen_factor_sum, initial_free_main,
				available_main, grow);

		/* c */
		if (remaining_free_main != 0) {
			layout_flex__distribute_free_main(ctx,
					line, unfrozen_factor_sum,
					remaining_free_main, grow);
		}

		/* d */
		total_violation = layout_flex__get_min_max_violations(
				ctx, line);

		/* e */
		for (size_t i = line->first; i < item_count; i++) {
			struct flex_item_data *item = &ctx->item.data[i];

			if (item->freeze) {
				continue;
			}

			if (total_violation == 0 ||
			    (total_violation > 0 && item->min_violation) ||
			    (total_violation < 0 && item->max_violation)) {
				layout_flex__item_freeze(line, item);
			}
		}
	}

	return true;
}

/**
 * Position items along a line
 *
 * \param[in] ctx   Flex layout context
 * \param[in] line  Line to resolve
 * \return true on success, false on failure.
 */
static bool layout_flex__place_line_items_main(
		struct flex_ctx *ctx,
		struct flex_line_data *line)
{
	int main_pos = ctx->flex->padding[layout_flex__main_start_side(ctx)];
	int post_multiplier = ctx->main_reversed ? 0 : 1;
	int pre_multiplier = ctx->main_reversed ? -1 : 0;
	size_t item_count = line->first + line->count;
	int extra_remainder = 0;
	int extra = 0;
	int gaps = 0;

	if (ctx->main_reversed) {
		main_pos = lh__box_size_main(ctx->horizontal, ctx->flex) -
				main_pos;
	}

	/* (the gaps between the items: Zenix patch 0010) */
	for (size_t i = line->first; i < item_count; i++)
		if (!lh__box_is_absolute(ctx->item.data[i].box))
			gaps++;
	gaps = gaps > 1 ? FLEX_GAP(ctx) * (gaps - 1) : 0;

	int gap = 0;
	if (ctx->available_main != AUTO &&
	    ctx->available_main != UNKNOWN_WIDTH &&
	    ctx->available_main > line->used_main_size + gaps) {
		if (line->main_auto_margin_count > 0) {
			extra = ctx->available_main - line->used_main_size -
					gaps;

			extra_remainder = extra % line->main_auto_margin_count;
			extra /= line->main_auto_margin_count;
		} else {
			/* justify-content (Zenix patch 0005: 3.11 places
			 * every line at its start) */
			int free_main = ctx->available_main -
					line->used_main_size - gaps;
			int n = 0, lead = 0;
			for (size_t i = line->first; i < item_count; i++) {
				if (!lh__box_is_absolute(ctx->item.data[i].box))
					n++;
			}
			switch (css_computed_justify_content(
					ctx->flex->style)) {
			case CSS_JUSTIFY_CONTENT_FLEX_END:
				lead = free_main;
				break;
			case CSS_JUSTIFY_CONTENT_CENTER:
				lead = free_main / 2;
				break;
			case CSS_JUSTIFY_CONTENT_SPACE_BETWEEN:
				gap = n > 1 ? free_main / (n - 1) : 0;
				break;
			case CSS_JUSTIFY_CONTENT_SPACE_AROUND:
				gap = n > 0 ? free_main / n : 0;
				lead = gap / 2;
				break;
			case CSS_JUSTIFY_CONTENT_SPACE_EVENLY:
				gap = free_main / (n + 1);
				lead = gap;
				break;
			default:
				break;
			}
			main_pos += ctx->main_reversed ? -lead : lead;
			if (ctx->main_reversed)
				gap = -gap;
		}
	}

	for (size_t i = line->first; i < item_count; i++) {
		enum box_side main_end = ctx->horizontal ? RIGHT : BOTTOM;
		enum box_side main_start = ctx->horizontal ? LEFT : TOP;
		struct flex_item_data *item = &ctx->item.data[i];
		struct box *b = item->box;
		int extra_total = 0;
		int extra_post = 0;
		int extra_pre = 0;
		int box_size_main;
		int *box_pos_main;

		if (ctx->horizontal) {
			b->width = item->target_main_size -
					lh__delta_outer_width(b);

			if (!layout_flex_item(ctx, item, b->width)) {
				return false;
			}
		}

		box_size_main = lh__box_size_main(ctx->horizontal, b);
		box_pos_main = ctx->horizontal ? &b->x : &b->y;

		if (!lh__box_is_absolute(b)) {
			if (b->margin[main_start] == AUTO) {
				extra_pre = extra + extra_remainder;
			}
			if (b->margin[main_end] == AUTO) {
				extra_post = extra + extra_remainder;
			}
			extra_total = extra_pre + extra_post;

			main_pos += pre_multiplier *
					(extra_total + box_size_main +
					 lh__delta_outer_main(ctx->flex, b));
		}

		*box_pos_main = main_pos + lh__non_auto_margin(b, main_start) +
				extra_pre + b->border[main_start].width;

		if (!lh__box_is_absolute(b)) {
			int cross_size;
			int box_size_cross = lh__box_size_cross(
					ctx->horizontal, b);

			main_pos += post_multiplier *
					(extra_total + box_size_main +
					 lh__delta_outer_main(ctx->flex, b));
			main_pos += gap;
			main_pos += ctx->main_reversed ? -FLEX_GAP(ctx) : FLEX_GAP(ctx);

			cross_size = box_size_cross + lh__delta_outer_cross(
					ctx->flex, b);
			if (line->cross_size < cross_size) {
				line->cross_size = cross_size;
			}
		}
	}

	return true;
}

/**
 * Collect items onto lines and place items along the lines
 *
 * \param[in] ctx   Flex layout context
 * \return true on success, false on failure.
 */
static bool layout_flex__collect_items_into_lines(
		struct flex_ctx *ctx)
{
	size_t pos = 0;

	while (pos < ctx->item.count) {
		struct flex_line_data *line;

		line = layout_flex__build_line(ctx, pos);
		if (line == NULL) {
			return false;
		}

		pos += line->count;

		NSLOG(flex, DEEPDEBUG, "flex-container: %p: "
				"fitted: %zu (total: %zu/%zu)",
				ctx->flex, line->count,
				pos, ctx->item.count);

		if (!layout_flex__resolve_line(ctx, line)) {
			return false;
		}

		if (!layout_flex__place_line_items_main(ctx, line)) {
			return false;
		}

		ctx->cross_size += line->cross_size +
				(ctx->line.count > 1 ? FLEX_GAP(ctx) : 0);
		{
			/* (with the gaps between its items: patch 0010) */
			int n = 0, size;
			for (size_t i = line->first;
					i < line->first + line->count; i++)
				if (!lh__box_is_absolute(ctx->item.data[i].box))
					n++;
			size = line->main_size + (n > 1 ? FLEX_GAP(ctx) * (n - 1) : 0);
			if (ctx->main_size < size)
				ctx->main_size = size;
		}
	}

	return true;
}

/**
 * Align items on a line.
 *
 * \param[in] ctx    Flex layout context
 * \param[in] line   Line to align items on
 * \param[in] extra  Extra line width in pixels
 */
static void layout_flex__place_line_items_cross(struct flex_ctx *ctx,
		struct flex_line_data *line, int extra)
{
	enum box_side cross_start = ctx->horizontal ? TOP : LEFT;
	size_t item_count = line->first + line->count;

	for (size_t i = line->first; i < item_count; i++) {
		struct flex_item_data *item = &ctx->item.data[i];
		struct box *b = item->box;
		int cross_free_space;
		int *box_size_cross;
		int *box_pos_cross;

		box_pos_cross = ctx->horizontal ? &b->y : &b->x;
		box_size_cross = lh__box_size_cross_ptr(ctx->horizontal, b);

		cross_free_space = line->cross_size + extra - *box_size_cross -
				lh__delta_outer_cross(ctx->flex, b);

		switch (lh__box_align_self(ctx->flex, b)) {
		default:
			/* Fall through. */
		case CSS_ALIGN_SELF_STRETCH:
			if (lh__box_size_cross_is_auto(ctx->horizontal, b)) {
				*box_size_cross += cross_free_space;

				/* Relayout children for stretch. */
				if (!layout_flex_item(ctx, item, b->width)) {
					return;
				}
			}
			/* Fall through. */
		case CSS_ALIGN_SELF_FLEX_START:
			*box_pos_cross = ctx->flex->padding[cross_start] +
					line->pos +
					lh__non_auto_margin(b, cross_start) +
					b->border[cross_start].width;
			break;

		case CSS_ALIGN_SELF_FLEX_END:
			*box_pos_cross = ctx->flex->padding[cross_start] +
					line->pos + cross_free_space +
					lh__non_auto_margin(b, cross_start) +
					b->border[cross_start].width;
			break;

		case CSS_ALIGN_SELF_BASELINE:
			/* Fall through. */
		case CSS_ALIGN_SELF_CENTER:
			*box_pos_cross = ctx->flex->padding[cross_start] +
					line->pos + cross_free_space / 2 +
					lh__non_auto_margin(b, cross_start) +
					b->border[cross_start].width;
			break;
		}
	}
}

/**
 * Place the lines and align the items on the line.
 *
 * \param[in] ctx  Flex layout context
 */
static void layout_flex__place_lines(struct flex_ctx *ctx)
{
	bool reversed = ctx->wrap == CSS_FLEX_WRAP_WRAP_REVERSE;
	int line_pos = reversed ? ctx->cross_size : 0;
	int post_multiplier = reversed ? 0 : 1;
	int pre_multiplier = reversed ? -1 : 0;
	int extra_remainder = 0;
	int extra = 0;

	if (ctx->available_cross != AUTO &&
	    ctx->available_cross > ctx->cross_size &&
	    ctx->line.count > 0) {
		extra = ctx->available_cross - ctx->cross_size;

		extra_remainder = extra % ctx->line.count;
		extra /= ctx->line.count;
	}

	for (size_t i = 0; i < ctx->line.count; i++) {
		struct flex_line_data *line = &ctx->line.data[i];

		line_pos += pre_multiplier * line->cross_size;
		line->pos = line_pos;
		line_pos += post_multiplier * line->cross_size +
				extra + extra_remainder;
		line_pos += reversed ? -FLEX_GAP(ctx) : FLEX_GAP(ctx);	/* (patch 0010) */

		layout_flex__place_line_items_cross(ctx, line,
				extra + extra_remainder);

		if (extra_remainder > 0) {
			extra_remainder--;
		}
	}
}

/**
 * Layout a flex container.
 *
 * \param[in] flex             table to layout
 * \param[in] available_width  width of containing block
 * \param[in] content          memory pool for any new boxes
 * \return  true on success, false on memory exhaustion
 */
/* the height an absolutely placed flex box is given by its top and bottom
 * (layout.c's layout_absolute), AUTO when none (Zenix patch 0005) */
int layout_flex_height = AUTO;

#ifdef ZWEB_JS
/* ---- CSS grid (Zenix patch 0021, DESIGN D98, docs/d94-render.md section 8) ----
 * libcss 0.9.2 has no grid properties. zenith-web-js's CSS rewrite (zcssvar.c) writes a grid container as a flex
 * box and carries its grid declarations as names of counter-reset (the container: "zg:" a grid, "zgc:" its
 * columns, "zgr:" rows, "zga:" areas, "zgar:" auto rows, "zgac:" auto columns, "zgf:" auto flow, "zrg:" the row
 * gap, "zji:" justify-items) and of counter-increment (an item: "zic:" grid-column, "zir:" grid-row, "zia:"
 * grid-area, "zjs:" justify-self); NetSurf draws no counters. Here the container's tracks are sized from them
 * (fixed lengths, percentages, fr, auto, min-content, max-content, minmax(), fit-content(), repeat() with a count,
 * auto-fill and auto-fit), its items placed (lines, spans, areas, auto placement row by row), laid out at their
 * areas' widths, the rows sized from them, the items aligned (stretch, start, centre, end) and the tracks by
 * justify-content. Not done: subgrid, dense packing, column auto flow, items spanning intrinsic tracks giving those
 * tracks size, baseline alignment. */
#define ZG_MAXT 64                      /* tracks of an axis */
#define ZG_MAXR 400                     /* rows placed */

enum { ZK_FIXED, ZK_AUTO, ZK_MINC, ZK_MAXC, ZK_FR };
struct zg_track { unsigned char mink, maxk; int minpx, maxpx; float fr; int base, limit; };
struct zg_item { struct box *b; int c0, c1, r0, r1; };   /* (lines, 0-based; c1, r1 past the end) */
struct zg_names { int n; struct { const char *s; unsigned char len; unsigned char line; } e[24]; };
static struct zg_names zg_cnames, zg_rnames;          /* (the container being laid out's line names) */

static const char *zg_find(const css_computed_style *s, bool reset, const char *key)
{
	const css_computed_counter *c = NULL;
	size_t kl = strlen(key);
	if (s == NULL)
		return NULL;
	if (reset) {
		if (css_computed_counter_reset(s, &c) != CSS_COUNTER_RESET_NAMED)
			return NULL;
	} else {
		if (css_computed_counter_increment(s, &c) !=
				CSS_COUNTER_INCREMENT_NAMED)
			return NULL;
	}
	for (; c && c->name; c++) {
		const char *n = lwc_string_data(c->name);
		if (lwc_string_length(c->name) > kl && !strncmp(n, key, kl) &&
				n[kl] == ':')
			return n + kl + 1;
	}
	return NULL;
}

static bool zgrid_is(const struct box *b)
{
	/* ("zg" from display: grid, or a template: a later rule's counter-reset for the same element replaces an
	 * earlier one's names, so the template's rule counts too) */
	return b->style && (zg_find(b->style, true, "zg") || zg_find(b->style, true, "zgc") ||
			zg_find(b->style, true, "zgr") || zg_find(b->style, true, "zga"));
}

static void zg_sp(const char **p) { while (**p == ' ') (*p)++; }

/* a length at *p (px em rem % vw vh pt, or a bare 0) in pixels; fr: *fr set; pct of `pct`; false: not a length */
static bool zg_len(const char **p, const struct box *box, const css_unit_ctx *uc, int pct, int *px, float *fr)
{
	const char *s = *p;
	float v = 0, f = 0.1f;
	bool neg = false, any = false;
	css_unit u;
	if (*s == '-') { neg = true; s++; }
	while (*s >= '0' && *s <= '9') { v = v * 10 + (*s++ - '0'); any = true; }
	if (*s == '.') for (s++; *s >= '0' && *s <= '9'; f /= 10) { v += (*s++ - '0') * f; any = true; }
	if (!any)
		return false;
	if (neg) v = -v;
	if (fr) *fr = 0;
	if (!strncmp(s, "fr", 2)) { if (!fr) return false; *fr = v; *px = 0; *p = s + 2; return true; }
	if (*s == '%') { *px = (int)(v * pct / 100); *p = s + 1; return true; }
	if (!strncmp(s, "px", 2)) { u = CSS_UNIT_PX; s += 2; }
	else if (!strncmp(s, "rem", 3)) { u = CSS_UNIT_REM; s += 3; }
	else if (!strncmp(s, "em", 2)) { u = CSS_UNIT_EM; s += 2; }
	else if (!strncmp(s, "vw", 2)) { u = CSS_UNIT_VW; s += 2; }
	else if (!strncmp(s, "vh", 2)) { u = CSS_UNIT_VH; s += 2; }
	else if (!strncmp(s, "pt", 2)) { u = CSS_UNIT_PT; s += 2; }
	else if (!strncmp(s, "ch", 2)) { u = CSS_UNIT_EM; v /= 2; s += 2; }
	else if (v == 0) u = CSS_UNIT_PX;
	else return false;
	*px = FIXTOINT(css_unit_len2device_px(box->style, uc, FLTTOFIX(v), u));
	*p = s;
	return true;
}

/* one sizing function at *p into a min or max kind */
static void zg_one(const char **p, const struct box *box, const css_unit_ctx *uc, int pct,
		unsigned char *k, int *px, float *fr)
{
	float f = 0;
	zg_sp(p);
	if (!strncmp(*p, "auto", 4)) { *k = ZK_AUTO; *p += 4; return; }
	if (!strncmp(*p, "min-content", 11)) { *k = ZK_MINC; *p += 11; return; }
	if (!strncmp(*p, "max-content", 11)) { *k = ZK_MAXC; *p += 11; return; }
	if (zg_len(p, box, uc, pct, px, &f)) {
		if (f > 0) { *k = ZK_FR; *fr = f; } else *k = ZK_FIXED;
		return;
	}
	*k = ZK_AUTO;                    /* (unknown: as auto) */
	while (**p && **p != ' ' && **p != ',' && **p != ')') (*p)++;
}

/* a track at *p into t; false at the end */
static bool zg_track_at(const char **p, const struct box *box, const css_unit_ctx *uc, int pct,
		struct zg_track *t)
{
	zg_sp(p);
	while (**p == '[')                      /* (line names: zg_tracks takes them) */
		return false;
	if (!**p || **p == ')')
		return false;
	memset(t, 0, sizeof *t);
	if (!strncmp(*p, "minmax(", 7)) {
		*p += 7;
		zg_one(p, box, uc, pct, &t->mink, &t->minpx, &t->fr);
		zg_sp(p);
		if (**p == ',') (*p)++;
		zg_one(p, box, uc, pct, &t->maxk, &t->maxpx, &t->fr);
		zg_sp(p);
		if (**p == ')') (*p)++;
		if (t->mink == ZK_FR) t->mink = ZK_AUTO;
	} else if (!strncmp(*p, "fit-content(", 12)) {
		*p += 12;
		t->mink = ZK_AUTO;
		zg_one(p, box, uc, pct, &t->maxk, &t->maxpx, &t->fr);
		if (t->maxk == ZK_FIXED) t->maxk = ZK_MAXC | 0x80; /* (max-content capped at maxpx) */
		zg_sp(p);
		if (**p == ')') (*p)++;
	} else {
		zg_one(p, box, uc, pct, &t->maxk, &t->maxpx, &t->fr);
		t->mink = t->maxk == ZK_FR ? ZK_AUTO : t->maxk;
		t->minpx = t->maxpx;
	}
	return true;
}

/* a track list (grid-template-columns/rows): n tracks into t; *autorep the auto-fill (1) / auto-fit (2) repeat's
 * first track index and *repn its length, or 0 */
static int zg_tracks(const char *s, const struct box *box, const css_unit_ctx *uc, int avail, int gap,
		struct zg_track *t, int *autofit, struct zg_names *names)
{
	int n = 0;
	*autofit = 0;
	if (names) names->n = 0;
	while (s && *s && n < ZG_MAXT) {
		zg_sp(&s);
		if (!*s)
			break;
		if (*s == '[') {                /* line names: this line's */
			s++;
			while (*s && *s != ']') {
				zg_sp(&s);
				const char *w = s;
				while (*s && *s != ' ' && *s != ']') s++;
				if (names && s > w && names->n < 24 && s - w < 250) {
					names->e[names->n].s = w;
					names->e[names->n].len = (unsigned char)(s - w);
					names->e[names->n].line = (unsigned char)n;
					names->n++;
				}
			}
			if (*s == ']') s++;
			continue;
		}
		if (!strncmp(s, "repeat(", 7)) {
			const char *q = s + 7, *body;
			int times = 0, mode = 0;
			zg_sp(&q);
			if (!strncmp(q, "auto-fill", 9)) { mode = 1; q += 9; }
			else if (!strncmp(q, "auto-fit", 8)) { mode = 2; q += 8; }
			else while (*q >= '0' && *q <= '9') times = times * 10 + (*q++ - '0');
			zg_sp(&q);
			if (*q == ',') q++;
			body = q;
			struct zg_track one[16];
			int m = 0;
			for (;;) {
				zg_sp(&q);
				if (*q == '[') { while (*q && *q != ']') q++; if (*q) q++; continue; }
				if (m >= 16 || !zg_track_at(&q, box, uc, avail, &one[m])) break;
				m++;
			}
			if (*q == ')') q++;
			if (m == 0) { s = q; continue; }
			if (mode) {
				/* as many as fit: each repeated track's fixed size (the max's, else the min's) */
				int w = 0;
				for (int i = 0; i < m; i++)
					w += one[i].maxk == ZK_FIXED ? one[i].maxpx :
						one[i].mink == ZK_FIXED ? one[i].minpx : 0;
				w += gap * m;
				times = w > 0 ? (avail + gap) / w : 1;
				if (times < 1) times = 1;
				*autofit = mode;
			}
			if (times < 1) times = 1;
			for (int r = 0; r < times && n < ZG_MAXT; r++)
				for (int i = 0; i < m && n < ZG_MAXT; i++)
					t[n++] = one[i];
			(void)body;
			s = q;
			continue;
		}
		if (!zg_track_at(&s, box, uc, avail, &t[n]))
			break;
		n++;
	}
	return n;
}

/* grid-template-areas: the name's rows and columns (lines); false: not there */
static bool zg_area(const char *areas, const char *name, size_t nl, int *r0, int *r1, int *c0, int *c1)
{
	int row = -1, found = 0;
	*r0 = *c0 = 1 << 20;
	*r1 = *c1 = -1;
	for (const char *p = areas; p && *p; ) {
		if (*p != '"') { p++; continue; }
		row++;
		p++;
		int col = 0;
		while (*p && *p != '"') {
			while (*p == ' ') p++;
			if (*p == '"' || !*p) break;
			const char *w = p;
			while (*p && *p != ' ' && *p != '"') p++;
			if ((size_t)(p - w) == nl && !strncmp(w, name, nl)) {
				found = 1;
				if (row < *r0) *r0 = row;
				if (row + 1 > *r1) *r1 = row + 1;
				if (col < *c0) *c0 = col;
				if (col + 1 > *c1) *c1 = col + 1;
			}
			col++;
		}
		if (*p == '"') p++;
	}
	return found;
}
static void zg_area_size(const char *areas, int *rows, int *cols)
{
	*rows = *cols = 0;
	for (const char *p = areas; p && *p; ) {
		if (*p != '"') { p++; continue; }
		p++;
		int col = 0;
		while (*p && *p != '"') {
			while (*p == ' ') p++;
			if (*p == '"' || !*p) break;
			while (*p && *p != ' ' && *p != '"') p++;
			col++;
		}
		if (*p == '"') p++;
		(*rows)++;
		if (col > *cols) *cols = col;
	}
}

/* one side of a placement ("3", "-1", "span 2", "auto", a name): line (0-based, -1 auto, < -1 from the end:
 * -2 = the last line), span */
static void zg_side(const char **p, int *line, int *span, const char *areas, bool start, bool row)
{
	zg_sp(p);
	*line = -1;
	*span = 0;
	if (!strncmp(*p, "span", 4)) {
		*p += 4;
		zg_sp(p);
		int n = 0;
		while (**p >= '0' && **p <= '9') n = n * 10 + (*(*p)++ - '0');
		*span = n > 0 ? n : 1;
	} else if (**p == '-' || (**p >= '0' && **p <= '9')) {
		bool neg = **p == '-';
		int n = 0;
		if (neg) (*p)++;
		while (**p >= '0' && **p <= '9') n = n * 10 + (*(*p)++ - '0');
		if (n > 0) *line = neg ? -1 - n : n - 1;
	} else if (!strncmp(*p, "auto", 4)) {
		*p += 4;
	} else {
		const char *w = *p;
		while (**p && **p != ' ' && **p != '/') (*p)++;
		size_t nl = (size_t)(*p - w);
		const struct zg_names *nm = row ? &zg_rnames : &zg_cnames;
		for (int i = 0; i < nm->n && *line < 0; i++)     /* a line's own name */
			if (nm->e[i].len == nl && !strncmp(nm->e[i].s, w, nl))
				*line = nm->e[i].line;
		for (int i = 0; i < nm->n && *line < 0; i++)     /* NAME-start / NAME-end of a name */
			if (nm->e[i].len == nl + (start ? 6 : 4) && !strncmp(nm->e[i].s, w, nl) &&
					!strncmp(nm->e[i].s + nl, start ? "-start" : "-end", start ? 6 : 4))
				*line = nm->e[i].line;
		if (*line < 0) {
			if (nl > 6 && !strncmp(w + nl - 6, "-start", 6)) nl -= 6;
			else if (nl > 4 && !strncmp(w + nl - 4, "-end", 4)) nl -= 4;
			int r0, r1, c0, c1;
			if (areas && zg_area(areas, w, nl, &r0, &r1, &c0, &c1))
				*line = row ? (start ? r0 : r1) : (start ? c0 : c1);
		}
	}
	zg_sp(p);
}

/* "A [/ B]" -> start line, end line (-1 auto), span */
static void zg_place(const char *s, const char *areas, bool row, int *a, int *b, int *span)
{
	int sa = 0, sb = 0;
	const char *s0 = s;
	*a = *b = -1;
	*span = 1;
	if (!s)
		return;
	zg_side(&s, a, &sa, areas, true, row);
	bool slash = *s == '/';
	if (slash) {
		s++;
		zg_side(&s, b, &sb, areas, false, row);
	}
	else if (areas && !sa && *a >= 0) {
		/* (a lone area name: its start and end lines) */
		const char *w = s0;
		while (*w == ' ') w++;
		if (!(*w >= '0' && *w <= '9') && *w != '-') {
			const char *e = w;
			int r0, r1, c0, c1;
			while (*e && *e != ' ') e++;
			if (zg_area(areas, w, (size_t)(e - w), &r0, &r1, &c0, &c1))
				*b = row ? r1 : c1;
		}
	}
	if (!slash && *b == -1 && !sa && *a >= 0) {
		/* (a lone NAME of line names NAME-start .. NAME-end: its end too) */
		const char *w = s0, *e;
		int sp;
		while (*w == ' ') w++;
		e = w;
		zg_side(&e, b, &sp, NULL, false, row);
		if (*b == *a) *b = -1;
	}
	if (sa) *span = sa;
	else if (sb) *span = sb;
}

static int zg_resolve(int line, int nlines)
{
	return line < -1 ? nlines + line + 1 : line;
}

static bool zg_layout_item(struct box *b, int width, html_content *content)
{
	bool ok;
	switch (b->type) {
	case BOX_BLOCK:
		ok = layout_block_context(b, -1, content);
		break;
	case BOX_TABLE:
		b->float_container = b->parent;
		ok = layout_table(b, width, content);
		b->float_container = NULL;
		break;
	case BOX_FLEX:
		b->float_container = b->parent;
		ok = layout_flex(b, width, content);
		b->float_container = NULL;
		break;
	default:
		ok = true;
		break;
	}
	return ok;
}

static void zg_size_tracks(struct zg_track *t, int n, int avail, int gap, bool stretch)
{
	int free = avail - gap * (n > 0 ? n - 1 : 0);
	float frs = 0;
	for (int i = 0; i < n; i++) {
		free -= t[i].base;
		if (t[i].maxk == ZK_FR) frs += t[i].fr;
	}
	/* maximise: grow every non-flexible track toward its limit, equally */
	for (int round = 0; round < 8 && free > 0; round++) {
		int k = 0;
		for (int i = 0; i < n; i++)
			if (t[i].maxk != ZK_FR && t[i].base < t[i].limit) k++;
		if (!k)
			break;
		int share = free / k;
		if (share < 1) share = 1;
		for (int i = 0; i < n && free > 0; i++)
			if (t[i].maxk != ZK_FR && t[i].base < t[i].limit) {
				int g = t[i].limit - t[i].base;
				if (g > share) g = share;
				if (g > free) g = free;
				t[i].base += g;
				free -= g;
			}
	}
	if (frs > 0) {
		/* the fr: the space left over the flexible tracks' share, those above it inflexible */
		int left = avail - gap * (n > 0 ? n - 1 : 0);
		for (int i = 0; i < n; i++)
			if (t[i].maxk != ZK_FR) left -= t[i].base;
		bool again = true;
		float hyp = 0;
		unsigned char fixed[ZG_MAXT] = { 0 };
		for (int round = 0; again && round < 8; round++) {
			int l = left;
			float f = 0;
			for (int i = 0; i < n; i++)
				if (t[i].maxk == ZK_FR) {
					if (fixed[i]) l -= t[i].base;
					else f += t[i].fr < 1 ? 1 : t[i].fr;
				}
			hyp = f > 0 && l > 0 ? l / f : 0;
			again = false;
			for (int i = 0; i < n; i++)
				if (t[i].maxk == ZK_FR && !fixed[i] && t[i].base > hyp * t[i].fr) {
					fixed[i] = 1;
					again = true;
				}
		}
		int used = 0, last = -1;
		for (int i = 0; i < n; i++)
			if (t[i].maxk == ZK_FR && !fixed[i]) {
				t[i].base = (int)(hyp * t[i].fr);
				used += t[i].base;
				last = i;
			}
		/* (the rounding's pixels to the last flexible track) */
		if (last >= 0 && hyp > 0) {
			int l = left;
			for (int i = 0; i < n; i++)
				if (t[i].maxk == ZK_FR && fixed[i]) l -= t[i].base;
			if (l - used > 0 && l - used < n + 1)
				t[last].base += l - used;
		}
	} else if (stretch && free > 0) {
		/* auto tracks stretched over what is left (justify-content: normal) */
		int k = 0;
		for (int i = 0; i < n; i++)
			if (t[i].maxk == ZK_AUTO) k++;
		for (int i = 0, d = 0; i < n && k; i++)
			if (t[i].maxk == ZK_AUTO) {
				int g = free / k + (d < free % k ? 1 : 0);
				d++;
				t[i].base += g;
			}
	}
}

static bool layout_grid(struct box *flex, int available_width, html_content *content)
{
	const css_unit_ctx *uc = &content->unit_len_ctx;
	const css_computed_style *cs = flex->style;
	int max_height, min_height;
	struct zg_track *col = NULL, *row = NULL;
	struct zg_item *it = NULL;
	unsigned char *occ = NULL;
	bool ok = false;
	int ni = 0, nc, nr0, ncols, nrows, cgap = 0, rgap = 0, autofit, dummy;

	layout_find_dimensions(uc, available_width, -1, flex, flex->style, NULL, &flex->height, NULL, NULL,
			&max_height, &min_height, flex->margin, flex->padding, flex->border);
	if (flex->height == AUTO && layout_flex_height != AUTO && layout_flex_height > 0)
		flex->height = layout_flex_height;
	layout_flex_height = AUTO;
	int W = min(available_width, flex->width);

	{
		css_fixed len = 0;
		css_unit unit = CSS_UNIT_PX;
		if (css_computed_column_gap(cs, &len, &unit) == CSS_COLUMN_GAP_SET)
			cgap = unit == CSS_UNIT_PCT ? FIXTOINT(FDIV(FMUL(len, INTTOFIX(W)), F_100)) :
					FIXTOINT(css_unit_len2device_px(cs, uc, len, unit));
		const char *rg = zg_find(cs, true, "zrg");
		rgap = cgap;		/* (gap: one value is both; zcssvar.c carries a row gap only when it differs) */
		if (rg) zg_len(&rg, flex, uc, flex->height != AUTO ? flex->height : 0, &rgap, NULL);
		if (cgap < 0) cgap = 0;
		if (rgap < 0) rgap = 0;
	}
	const char *areas = zg_find(cs, true, "zga");
	int arows = 0, acols = 0;
	zg_area_size(areas, &arows, &acols);

	col = calloc(ZG_MAXT, sizeof *col);
	row = calloc(ZG_MAXT, sizeof *row);
	for (struct box *c = flex->children; c; c = c->next) ni++;
	it = calloc(ni ? ni : 1, sizeof *it);
	if (!col || !row || !it)
		goto done;

	nc = zg_tracks(zg_find(cs, true, "zgc"), flex, uc, W, cgap, col, &autofit, &zg_cnames);
	nr0 = zg_tracks(zg_find(cs, true, "zgr"), flex, uc, flex->height != AUTO ? flex->height : 0, rgap, row,
			&dummy, &zg_rnames);
	struct zg_track acol, arow;
	{
		const char *a = zg_find(cs, true, "zgac");
		if (!a || !zg_track_at(&a, flex, uc, W, &acol)) { memset(&acol, 0, sizeof acol); acol.mink = acol.maxk = ZK_AUTO; }
		a = zg_find(cs, true, "zgar");
		if (!a || !zg_track_at(&a, flex, uc, 0, &arow)) { memset(&arow, 0, sizeof arow); arow.mink = arow.maxk = ZK_AUTO; }
	}
	if (nc < acols) for (; nc < acols && nc < ZG_MAXT; nc++) col[nc] = acol;
	if (nc == 0) col[nc++] = acol;
	if (nr0 < arows) for (; nr0 < arows && nr0 < ZG_MAXT; nr0++) row[nr0] = arow;

	/* ---- placement ---- */
	ni = 0;
	for (struct box *c = flex->children; c; c = c->next) {
		if (lh__box_is_absolute(c))
			continue;
		struct zg_item *g = &it[ni++];
		int ca, cb, cspan, ra, rb, rspan;
		const char *ga = zg_find(c->style, false, "zia");
		g->b = c;
		ca = cb = ra = rb = -1;
		cspan = rspan = 1;
		if (ga) {
			/* grid-area: a name, or row-start / column-start / row-end / column-end */
			int r0, r1, c0, c1;
			const char *s = ga;
			while (*s && *s != ' ' && *s != '/') s++;
			if (areas && !(ga[0] >= '0' && ga[0] <= '9') && ga[0] != '-' &&
					zg_area(areas, ga, (size_t)(s - ga), &r0, &r1, &c0, &c1)) {
				ra = r0; rb = r1; ca = c0; cb = c1;
			} else {
				int sp;
				s = ga;
				zg_side(&s, &ra, &sp, areas, true, true);
				if (sp) rspan = sp;
				if (*s == '/') { s++; zg_side(&s, &ca, &sp, areas, true, false); if (sp) cspan = sp; }
				if (*s == '/') { s++; zg_side(&s, &rb, &sp, areas, false, true); if (sp) rspan = sp; }
				if (*s == '/') { s++; zg_side(&s, &cb, &sp, areas, false, false); if (sp) cspan = sp; }
			}
		}
		const char *gc = zg_find(c->style, false, "zic"), *gr = zg_find(c->style, false, "zir");
		if (gc) zg_place(gc, areas, false, &ca, &cb, &cspan);
		if (gr) zg_place(gr, areas, true, &ra, &rb, &rspan);
		ca = zg_resolve(ca, nc + 1);
		cb = zg_resolve(cb, nc + 1);
		ra = zg_resolve(ra, (nr0 ? nr0 : 1) + 1);
		rb = zg_resolve(rb, (nr0 ? nr0 : 1) + 1);
		if (ca >= 0 && cb > ca) cspan = cb - ca;
		else if (ca < 0 && cb > 0) { ca = cb - cspan; if (ca < 0) ca = 0; }
		if (ra >= 0 && rb > ra) rspan = rb - ra;
		else if (ra < 0 && rb > 0) { ra = rb - rspan; if (ra < 0) ra = 0; }
		if (cspan < 1) cspan = 1;
		if (rspan < 1) rspan = 1;
		if (cspan > ZG_MAXT) cspan = ZG_MAXT;
		if (rspan > ZG_MAXR) rspan = ZG_MAXR;
		g->c0 = ca; g->c1 = cspan;      /* (c1: the span until placed) */
		g->r0 = ra; g->r1 = rspan;
		if (ca >= 0 && ca + cspan > nc)
			for (; nc < ca + cspan && nc < ZG_MAXT; nc++) col[nc] = acol;
		if (ca < 0 && cspan > nc)
			for (; nc < cspan && nc < ZG_MAXT; nc++) col[nc] = acol;
	}
	ncols = nc;
	/* auto-fit: the repeated tracks no item uses collapse (items placed one by one in a single row) */
	occ = calloc((size_t)ZG_MAXR * ncols, 1);
	if (!occ)
		goto done;
	nrows = nr0;
#define OCC(r, c) occ[(size_t)(r) * ncols + (c)]
	/* the items with a fixed row and column first, then the rest in order, row by row */
	for (int pass = 0; pass < 2; pass++)
		for (int i = 0, cr = 0, cc = 0; i < ni; i++) {
			struct zg_item *g = &it[i];
			int cs_ = g->c1, rs = g->r1;
			bool fixed = g->c0 >= 0 && g->r0 >= 0;
			if ((pass == 0) != fixed)
				continue;
			if (cs_ > ncols) cs_ = ncols;
			int r = g->r0 >= 0 ? g->r0 : cr, c = g->c0 >= 0 ? g->c0 : cc;
			if (!fixed) {
				if (g->c0 >= 0 && g->c0 < cc && g->r0 < 0) r++;
				for (int tries = 0; tries < ZG_MAXR * ncols; tries++) {
					bool fit = r + rs <= ZG_MAXR && c + cs_ <= ncols;
					for (int y = r; fit && y < r + rs; y++)
						for (int x = c; fit && x < c + cs_; x++)
							if (OCC(y, x)) fit = false;
					if (fit)
						break;
					if (g->c0 >= 0) r++;
					else if (++c + cs_ > ncols) {
						c = 0;
						if (g->r0 >= 0) break;
						r++;
					}
					if (r + rs > ZG_MAXR) break;
				}
			}
			if (r + rs > ZG_MAXR) r = ZG_MAXR - rs;
			if (c + cs_ > ncols) c = ncols - cs_;
			g->c0 = c; g->c1 = c + cs_;
			g->r0 = r; g->r1 = r + rs;
			for (int y = r; y < r + rs; y++)
				for (int x = c; x < c + cs_; x++)
					OCC(y, x) = 1;
			if (g->r1 > nrows) nrows = g->r1;
			if (!fixed && g->r0 < 0) { cr = r; cc = c + cs_; }
			else if (!fixed) { cr = r; cc = c + cs_; }
		}
	if (autofit == 2) {
		int used = 0;
		for (int i = 0; i < ni; i++) if (it[i].c1 > used) used = it[i].c1;
		if (used > 0 && used < ncols) ncols = used;
	}
	if (nrows < 1) nrows = 1;
	if (nrows > ZG_MAXR) nrows = ZG_MAXR;

	/* ---- columns: their base sizes and limits from the items in one column ---- */
	for (int i = 0; i < ncols; i++) {
		struct zg_track *t = &col[i];
		int mn = 0, mx = 0;
		for (int k = 0; k < ni; k++)
			if (it[k].c0 == i && it[k].c1 == i + 1) {
				if (it[k].b->min_width > mn) mn = it[k].b->min_width;
				if (it[k].b->max_width > mx) mx = it[k].b->max_width;
			}
		bool capped = (t->maxk & 0x80) != 0;
		unsigned char maxk = t->maxk & 0x7F;
		t->base = t->mink == ZK_FIXED ? t->minpx : t->mink == ZK_MAXC ? mx : mn;
		t->limit = maxk == ZK_FIXED ? t->maxpx : maxk == ZK_MINC ? mn : maxk == ZK_FR ? t->base : mx;
		if (capped && t->limit > t->maxpx) t->limit = t->maxpx > t->base ? t->maxpx : t->base;
		t->maxk = maxk == ZK_MAXC && capped ? ZK_MAXC : maxk;
		if (t->limit < t->base) t->limit = t->base;
	}
	/* (auto tracks stretch under justify-content: normal, which libcss 0.9.2 keeps as flex-start) */
	zg_size_tracks(col, ncols, W, cgap, css_computed_justify_content(cs) == CSS_JUSTIFY_CONTENT_FLEX_START);
	int cx[ZG_MAXT + 1];
	{
		int total = 0;
		for (int i = 0; i < ncols; i++) total += col[i].base;
		total += cgap * (ncols - 1);
		int free = W - total, off = 0, between = 0;
		if (free > 0) switch (css_computed_justify_content(cs)) {
		case CSS_JUSTIFY_CONTENT_CENTER: off = free / 2; break;
		case CSS_JUSTIFY_CONTENT_FLEX_END: off = free; break;
		case CSS_JUSTIFY_CONTENT_SPACE_BETWEEN: between = ncols > 1 ? free / (ncols - 1) : 0; break;
		case CSS_JUSTIFY_CONTENT_SPACE_AROUND: between = free / ncols; off = between / 2; break;
		case CSS_JUSTIFY_CONTENT_SPACE_EVENLY: between = free / (ncols + 1); off = between; break;
		default: break;
		}
		cx[0] = off;
		for (int i = 0; i < ncols; i++)
			cx[i + 1] = cx[i] + col[i].base + cgap + between;
	}

	/* ---- the items at their areas' widths ---- */
	const char *jis = zg_find(cs, true, "zji");
	for (int k = 0; k < ni; k++) {
		struct zg_item *g = &it[k];
		struct box *b = g->b;
		int aw = cx[g->c1] - cx[g->c0] - cgap;
		int mx, mn;
		b->float_container = b->parent;
		layout_find_dimensions(uc, aw, -1, b, b->style, &b->width, &b->height, &mx, &mn, NULL, NULL,
				b->margin, b->padding, b->border);
		b->float_container = NULL;
		const char *js = zg_find(b->style, false, "zjs");
		if (!js) js = jis;
		bool shrink = js && (!strncmp(js, "start", 5) || !strncmp(js, "center", 6) ||
				!strncmp(js, "end", 3) || !strncmp(js, "left", 4) || !strncmp(js, "right", 5));
		int inner = aw - lh__delta_outer_width(b);
		if (b->width == AUTO) {
			b->width = inner;
			if (shrink && b->max_width - lh__delta_outer_width(b) < inner)
				b->width = b->max_width - lh__delta_outer_width(b);
		}
		if (mx > 0 && b->width > mx) b->width = mx;
		if (mn > 0 && b->width < mn) b->width = mn;
		if (b->width < 0) b->width = 0;
		int dx = 0, slack = aw - b->width - lh__delta_outer_width(b);
		if (slack > 0 && js) {
			if (!strncmp(js, "center", 6)) dx = slack / 2;
			else if (!strncmp(js, "end", 3) || !strncmp(js, "right", 5)) dx = slack;
		}
		if (!zg_layout_item(b, b->width, content))
			goto done;
		b->x = flex->padding[LEFT] + cx[g->c0] + dx + lh__non_auto_margin(b, LEFT) + b->border[LEFT].width;
	}

	/* ---- rows: fixed ones, the rest from the items in one row; spanning items' excess to their last auto row */
	for (int r = 0; r < nrows; r++) {
		if (r >= nr0 || r >= ZG_MAXT) {
			if (r < ZG_MAXT) row[r] = arow;
		}
	}
	int nrt = nrows < ZG_MAXT ? nrows : ZG_MAXT;
	int *rh = calloc((size_t)nrows + 1, sizeof *rh);
	if (!rh)
		goto done;
	for (int r = 0; r < nrows; r++) {
		const struct zg_track *t = r < nrt ? &row[r] : &arow;
		rh[r] = t->mink == ZK_FIXED ? t->minpx : 0;
		if (t->maxk == ZK_FIXED && t->mink == ZK_FIXED)
			continue;
		for (int k = 0; k < ni; k++)
			if (it[k].r0 == r && it[k].r1 == r + 1) {
				int h = it[k].b->height + lh__delta_outer_height(it[k].b);
				if (h > rh[r]) rh[r] = h;
			}
		if (t->maxk == ZK_FIXED && rh[r] > t->maxpx && t->maxpx >= (t->mink == ZK_FIXED ? t->minpx : 0))
			rh[r] = t->maxpx;
	}
	for (int k = 0; k < ni; k++)
		if (it[k].r1 - it[k].r0 > 1) {
			int h = it[k].b->height + lh__delta_outer_height(it[k].b), have = rgap * (it[k].r1 - it[k].r0 - 1);
			for (int r = it[k].r0; r < it[k].r1; r++) have += rh[r];
			if (h > have) rh[it[k].r1 - 1] += h - have;
		}
	if (flex->height != AUTO) {
		/* fr rows share what the container's height leaves */
		float frs = 0;
		int left = flex->height - rgap * (nrows - 1);
		for (int r = 0; r < nrows; r++) {
			const struct zg_track *t = r < nrt ? &row[r] : &arow;
			if (t->maxk == ZK_FR) frs += t->fr; else left -= rh[r];
		}
		for (int r = 0; r < nrows && frs > 0 && left > 0; r++) {
			const struct zg_track *t = r < nrt ? &row[r] : &arow;
			if (t->maxk == ZK_FR && left * t->fr / frs > rh[r]) rh[r] = (int)(left * t->fr / frs);
		}
	}
	if (flex->height != AUTO) {
		/* auto rows stretched over what a container of a set height leaves (align-content: normal) */
		int left = flex->height - rgap * (nrows - 1), k = 0;
		for (int r = 0; r < nrows; r++) {
			const struct zg_track *t = r < nrt ? &row[r] : &arow;
			left -= rh[r];
			if (t->maxk == ZK_AUTO) k++;
		}
		for (int r = 0, d = 0; r < nrows && k && left > 0; r++) {
			const struct zg_track *t = r < nrt ? &row[r] : &arow;
			if (t->maxk == ZK_AUTO)
				rh[r] += left / k + (d++ < left % k ? 1 : 0);
		}
	}
	int *ry = calloc((size_t)nrows + 1, sizeof *ry);
	if (!ry) {
		free(rh);
		goto done;
	}
	for (int r = 0; r < nrows; r++)
		ry[r + 1] = ry[r] + rh[r] + rgap;

	/* ---- the items in their rows: stretched (auto height) or aligned ---- */
	for (int k = 0; k < ni; k++) {
		struct zg_item *g = &it[k];
		struct box *b = g->b;
		int ah = ry[g->r1] - ry[g->r0] - rgap;
		int slack = ah - b->height - lh__delta_outer_height(b), dy = 0;
		switch (lh__box_align_self(flex, b)) {
		case CSS_ALIGN_SELF_CENTER: dy = slack / 2; break;
		case CSS_ALIGN_SELF_FLEX_END: dy = slack; break;
		case CSS_ALIGN_SELF_FLEX_START:
		case CSS_ALIGN_SELF_BASELINE: break;
		default:
			if (slack > 0 && b->style) {
				css_fixed v;
				css_unit u;
				if (css_computed_height(b->style, &v, &u) == CSS_HEIGHT_AUTO)
					b->height += slack;
			}
			break;
		}
		if (dy < 0) dy = 0;
		b->y = flex->padding[TOP] + ry[g->r0] + dy + lh__non_auto_margin(b, TOP) + b->border[TOP].width;
	}
	if (flex->height == AUTO)
		flex->height = nrows > 0 ? ry[nrows] - rgap : 0;
	if (max_height >= 0 && flex->height > max_height) flex->height = max_height;
	if (min_height > 0 && flex->height < min_height) flex->height = min_height;
	free(rh);
	free(ry);
	ok = true;
done:
	free(col);
	free(row);
	free(it);
	free(occ);
	return ok;
}
#undef OCC

/* ---- a calc() of mixed units (Zenix patch 0022, layout_internal.h's lh__zcalc): the expression the CSS rewrite
 * left in the rule's content string ("zc w=calc(100% - 40px)|ml=..."), worked out here: + - * /, parentheses,
 * calc(), min(), max(), clamp(); px % em rem vw vh vmin vmax pt ch ex ---- */
struct zc_ctx { const char *p; const css_unit_ctx *uc; const css_computed_style *st; int base; bool bad; };
static float zc_sum(struct zc_ctx *z, int depth);
static void zc_sp(struct zc_ctx *z) { while (*z->p == ' ') z->p++; }
static float zc_unit(struct zc_ctx *z, css_unit u)
{
	return FIXTOFLT(css_unit_len2device_px(z->st, z->uc, F_1, u));
}
static float zc_atom(struct zc_ctx *z, int depth, bool *len)
{
	zc_sp(z);
	*len = false;
	if (depth > 12) { z->bad = true; return 0; }
	if (*z->p == '(') {
		z->p++;
		float v = zc_sum(z, depth + 1);
		zc_sp(z);
		if (*z->p == ')') z->p++; else z->bad = true;
		*len = true;
		return v;
	}
	if ((*z->p >= 'a' && *z->p <= 'z')) {
		const char *n = z->p;
		while (*z->p >= 'a' && *z->p <= 'z') z->p++;
		size_t nl = (size_t)(z->p - n);
		if (*z->p != '(') { z->bad = true; return 0; }
		z->p++;
		float a[3];
		int k = 0;
		for (;;) {
			float v = zc_sum(z, depth + 1);
			if (k < 3) a[k++] = v;
			zc_sp(z);
			if (*z->p == ',') { z->p++; continue; }
			if (*z->p == ')') z->p++; else z->bad = true;
			break;
		}
		*len = true;
		if (nl == 4 && !strncmp(n, "calc", 4)) return a[0];
		if (nl == 3 && !strncmp(n, "min", 3)) { float r = a[0]; for (int i = 1; i < k; i++) if (a[i] < r) r = a[i]; return r; }
		if (nl == 3 && !strncmp(n, "max", 3)) { float r = a[0]; for (int i = 1; i < k; i++) if (a[i] > r) r = a[i]; return r; }
		if (nl == 5 && !strncmp(n, "clamp", 5) && k == 3) return a[1] < a[0] ? a[0] : a[1] > a[2] ? a[2] : a[1];
		z->bad = true;
		return 0;
	}
	float v = 0, f = 0.1f;
	bool neg = false, any = false;
	if (*z->p == '-' || *z->p == '+') neg = *z->p++ == '-';
	while (*z->p >= '0' && *z->p <= '9') { v = v * 10 + (*z->p++ - '0'); any = true; }
	if (*z->p == '.') for (z->p++; *z->p >= '0' && *z->p <= '9'; f /= 10) { v += (*z->p++ - '0') * f; any = true; }
	if (!any) { z->bad = true; return 0; }
	if (neg) v = -v;
	const char *u = z->p;
	while ((*z->p >= 'a' && *z->p <= 'z') || *z->p == '%') z->p++;
	size_t ul = (size_t)(z->p - u);
	if (!ul) return v;
	*len = true;
	if (ul == 1 && *u == '%') { if (z->base < 0) z->bad = true; return v * z->base / 100; }
	if (ul == 2 && !strncmp(u, "px", 2)) return v;
	if (ul == 2 && !strncmp(u, "em", 2)) return v * zc_unit(z, CSS_UNIT_EM);
	if (ul == 3 && !strncmp(u, "rem", 3)) return v * zc_unit(z, CSS_UNIT_REM);
	if (ul == 2 && !strncmp(u, "vw", 2)) return v * zc_unit(z, CSS_UNIT_VW);
	if (ul == 2 && !strncmp(u, "vh", 2)) return v * zc_unit(z, CSS_UNIT_VH);
	if (ul == 4 && !strncmp(u, "vmin", 4)) return v * zc_unit(z, CSS_UNIT_VMIN);
	if (ul == 4 && !strncmp(u, "vmax", 4)) return v * zc_unit(z, CSS_UNIT_VMAX);
	if (ul == 2 && !strncmp(u, "pt", 2)) return v * 4 / 3;
	if (ul == 2 && (!strncmp(u, "ch", 2) || !strncmp(u, "ex", 2))) return v * zc_unit(z, CSS_UNIT_EM) / 2;
	z->bad = true;
	return 0;
}
static float zc_prod(struct zc_ctx *z, int depth)
{
	bool len;
	float r = zc_atom(z, depth, &len);
	for (;;) {
		zc_sp(z);
		if (*z->p != '*' && *z->p != '/') return r;
		char op = *z->p++;
		float b = zc_atom(z, depth, &len);
		if (op == '*') r *= b;
		else if (b != 0) r /= b;
		else z->bad = true;
	}
}
static float zc_sum(struct zc_ctx *z, int depth)
{
	float r = zc_prod(z, depth);
	for (;;) {
		zc_sp(z);
		if ((*z->p != '+' && *z->p != '-') || z->bad) return r;
		char op = *z->p++;
		float b = zc_prod(z, depth);
		r = op == '+' ? r + b : r - b;
	}
}
static bool layout_zcalc_eval(const css_unit_ctx *uc, const css_computed_style *style, const char *key, int base,
		int *px)
{
	const css_computed_content_item *it = NULL;
	size_t kl = strlen(key);
	if (css_computed_content(style, &it) != CSS_CONTENT_SET || it == NULL)
		return false;
	for (; it->type != CSS_COMPUTED_CONTENT_NONE; it++) {
		if (it->type != CSS_COMPUTED_CONTENT_STRING)
			continue;
		const char *s = lwc_string_data(it->data.string);
		if (strncmp(s, "zc ", 3))
			continue;
		for (s += 3; *s; ) {
			const char *e = strchr(s, '|');
			if (!strncmp(s, key, kl) && s[kl] == '=') {
				char buf[256];
				size_t n = (e ? (size_t)(e - s) : strlen(s)) - kl - 1;
				if (n >= sizeof buf) return false;
				memcpy(buf, s + kl + 1, n);
				buf[n] = 0;
				struct zc_ctx z = { buf, uc, style, base, false };
				float v = zc_sum(&z, 0);
				if (z.bad) return false;
				*px = (int)(v < 0 ? v - 0.5f : v + 0.5f);
				return true;
			}
			if (!e) break;
			s = e + 1;
		}
	}
	return false;
}

/* ---- rounded corners (Zenix patch 0023, redraw.c's html_redraw_zround): the rule's first border-radius, carried
 * in its content string ("br=..."), against the border box's width; a plain background colour as a rounded polygon,
 * a uniform solid border as a rounded ring ---- */
#include "netsurf/plotters.h"
#include "netsurf/css.h"
static int zr_points(int *pt, int x0, int y0, int x1, int y1, int r)
{
	/* each corner's quarter circle in 6 steps, clockwise from the top left's left end (sines in 1/1024) */
	static const short sn[7] = { 0, 265, 512, 724, 887, 989, 1024 };
	int n = 0;
	if (r * 2 > x1 - x0) r = (x1 - x0) / 2;
	if (r * 2 > y1 - y0) r = (y1 - y0) / 2;
	if (r < 0) r = 0;
	for (int c = 0; c < 4; c++) {
		int cx = c == 0 || c == 3 ? x0 + r : x1 - r, cy = c < 2 ? y0 + r : y1 - r;
		for (int i = 0; i <= 6; i++) {
			int a = (r * sn[i]) / 1024, b = (r * sn[6 - i]) / 1024;
			pt[n++] = c == 0 ? cx - b : c == 1 ? cx + a : c == 2 ? cx + b : cx - a;
			pt[n++] = c == 0 ? cy - a : c == 1 ? cy - b : c == 2 ? cy + a : cy + b;
		}
	}
	return n / 2;
}
static bool zr_fill(const struct redraw_context *ctx, int x0, int y0, int x1, int y1, int r, colour c)
{
	int pt[2 * 28];
	plot_style_t ps = { .fill_type = PLOT_OP_TYPE_SOLID, .fill_colour = c, .stroke_type = PLOT_OP_TYPE_NONE };
	if (x1 <= x0 || y1 <= y0)
		return true;
	if (r <= 0) {
		struct rect q = { x0, y0, x1, y1 };
		return ctx->plot->rectangle(ctx, &ps, &q) == NSERROR_OK;
	}
	int n = zr_points(pt, x0, y0, x1, y1, r);
	return ctx->plot->polygon(ctx, &ps, pt, (unsigned)n) == NSERROR_OK;
}
/* the ring as one polygon: the outer edge, a cut to the inner edge and the inner edge back */
static bool zr_ring(const struct redraw_context *ctx, int x0, int y0, int x1, int y1, int r, int w, colour c)
{
	int o[2 * 28], in[2 * 28], pt[2 * 60], n = 0;
	plot_style_t ps = { .fill_type = PLOT_OP_TYPE_SOLID, .fill_colour = c, .stroke_type = PLOT_OP_TYPE_NONE };
	if (x1 - x0 <= 2 * w || y1 - y0 <= 2 * w)
		return zr_fill(ctx, x0, y0, x1, y1, r, c);
	int no = zr_points(o, x0, y0, x1, y1, r);
	int ni = zr_points(in, x0 + w, y0 + w, x1 - w, y1 - w, r - w > 0 ? r - w : 0);
	for (int i = 0; i < no; i++) { pt[n++] = o[2 * i]; pt[n++] = o[2 * i + 1]; }
	pt[n++] = o[0]; pt[n++] = o[1];
	for (int i = 0; i < ni; i++) { pt[n++] = in[2 * ((ni - i) % ni)]; pt[n++] = in[2 * ((ni - i) % ni) + 1]; }
	pt[n++] = in[0]; pt[n++] = in[1];
	return ctx->plot->polygon(ctx, &ps, pt, (unsigned)(n / 2)) == NSERROR_OK;
}
static int zround(const struct redraw_context *ctx, struct box *box, const css_unit_ctx *uc, float scale,
		int x0, int y0, int x1, int y1, const int bw[4], colour *bg)
{
	const struct box_border *bd = box->border;
	css_color c = 0;
	int px = 0;
	if (!box->parent || box->background || !(box->type == BOX_BLOCK || box->type == BOX_FLEX ||
			box->type == BOX_INLINE_BLOCK || box->type == BOX_INLINE_FLEX || box->type == BOX_TABLE_CELL))
		return 0;
	if (!layout_zcalc_eval(uc, box->style, "br", box->padding[LEFT] + box->width + box->padding[RIGHT] +
			(bd ? bd[LEFT].width + bd[RIGHT].width : 0), &px) || px <= 0)
		return 0;
	int r = (int)(px * scale);
	bool ring = bd && bw[0] > 0 && bw[0] == bw[1] && bw[0] == bw[2] && bw[0] == bw[3];
	for (int i = 0; ring && i < 4; i++)
		if (bd[i].style != CSS_BORDER_STYLE_SOLID || bd[i].c != bd[0].c)
			ring = false;
	css_computed_background_color(box->style, &c);
	if (!nscss_color_is_transparent(c)) {
		if (ring) {
			if (!zr_fill(ctx, x0, y0, x1, y1, r, nscss_color_to_ns(bd[0].c)) ||
					!zr_fill(ctx, x0 + bw[0], y0 + bw[0], x1 - bw[0], y1 - bw[0], r - bw[0],
					nscss_color_to_ns(c)))
				return -1;
		} else if (!zr_fill(ctx, x0, y0, x1, y1, r, nscss_color_to_ns(c)))
			return -1;
		*bg = nscss_color_to_ns(c);
		return ring ? 3 : 1;
	}
	if (ring) {
		if (!zr_ring(ctx, x0, y0, x1, y1, r, bw[0], nscss_color_to_ns(bd[0].c)))
			return -1;
		return 2;
	}
	return 0;
}
extern int (*html_redraw_zround)(const struct redraw_context *ctx, struct box *box, const css_unit_ctx *uc,
		float scale, int x0, int y0, int x1, int y1, const int bw[4], colour *bg);
void layout_zcalc_init(void) { layout_zcalc = layout_zcalc_eval; html_redraw_zround = zround; }
#endif /* ZWEB_JS */


bool layout_flex(struct box *flex, int available_width,
		html_content *content)
{
	int max_height, min_height;
	struct flex_ctx *ctx;
	bool success = false;

#ifdef ZWEB_JS
	if (zgrid_is(flex))			/* (Zenix patch 0021) */
		return layout_grid(flex, available_width, content);
#endif
	ctx = layout_flex_ctx__create(content, flex);
	if (ctx == NULL) {
		return false;
	}

	NSLOG(flex, DEEPDEBUG, "box %p: %s, available_width %i, width: %i",
			flex, ctx->horizontal ? "horizontal" : "vertical",
			available_width, flex->width);

	layout_find_dimensions(
			ctx->unit_len_ctx, available_width, -1,
			flex, flex->style, NULL, &flex->height,
			NULL, NULL, &max_height, &min_height,
			flex->margin, flex->padding, flex->border);

	if (flex->height == AUTO && layout_flex_height != AUTO &&
	    layout_flex_height > 0) {
		flex->height = layout_flex_height;	/* (Zenix patch 0005) */
	}
	layout_flex_height = AUTO;

	available_width = min(available_width, flex->width);

	if (ctx->horizontal) {
		ctx->available_main = available_width;
		ctx->available_cross = ctx->flex->height;
	} else {
		ctx->available_main = ctx->flex->height;
		ctx->available_cross = available_width;
	}

	NSLOG(flex, DEEPDEBUG, "box %p: available_main: %i",
			flex, ctx->available_main);
	NSLOG(flex, DEEPDEBUG, "box %p: available_cross: %i",
			flex, ctx->available_cross);

	layout_flex_ctx__populate_item_data(ctx, flex, available_width);

	/* Place items onto lines. */
	success = layout_flex__collect_items_into_lines(ctx);
	if (!success) {
		goto cleanup;
	}

	layout_flex__place_lines(ctx);

	if (flex->height == AUTO) {
		flex->height = ctx->horizontal ?
				ctx->cross_size :
				ctx->main_size;
	}

	if (flex->height != AUTO) {
		if (max_height >= 0 && flex->height > max_height) {
			flex->height = max_height;
		}
		if (min_height >  0 && flex->height < min_height) {
			flex->height = min_height;
		}
	}

	success = true;

cleanup:
	layout_flex_ctx__destroy(ctx);

	NSLOG(flex, DEEPDEBUG, "box %p: %s: w: %i, h: %i", flex,
			success ? "success" : "failure",
			flex->width, flex->height);
	return success;
}
