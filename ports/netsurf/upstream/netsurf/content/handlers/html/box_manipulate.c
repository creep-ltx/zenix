/*
 * Copyright 2005-2007 James Bursa <bursa@users.sourceforge.net>
 * Copyright 2003 Phil Mellor <monkeyson@users.sourceforge.net>
 * Copyright 2005 John M Bell <jmb202@ecs.soton.ac.uk>
 * Copyright 2008 Michael Drake <tlsa@netsurf-browser.org>
 * Copyright 2020 Vincent Sanders <vince@netsurf-browser.org>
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
 * implementation of box tree manipulation.
 */


#include <string.h>
#include "utils/errors.h"
#include "utils/talloc.h"
#include "utils/nsurl.h"
#include "netsurf/types.h"
#include "netsurf/mouse.h"
#include "desktop/scrollbar.h"

#include "html/private.h"
#include "html/form_internal.h"
#include "html/interaction.h"
#include "html/box.h"
#include "html/box_manipulate.h"


/**
 * Destructor for box nodes which own styles
 *
 * \param b The box being destroyed.
 * \return 0 to allow talloc to continue destroying the tree.
 */
static int box_talloc_destructor(struct box *b)
{
	struct html_scrollbar_data *data;

	if ((b->flags & STYLE_OWNED) && b->style != NULL) {
		css_computed_style_destroy(b->style);
		b->style = NULL;
	}

	if (b->styles != NULL) {
		css_select_results_destroy(b->styles);
		b->styles = NULL;
	}

	if (b->href != NULL)
		nsurl_unref(b->href);

	if (b->id != NULL) {
		lwc_string_unref(b->id);
	}

	free(b->col);			/* (Zenix slim-box: table.c's malloc) */
	b->col = NULL;

	if (b->border != box_border_none)	/* (Zenix slim-boxside) */
		free(b->border);
	b->border = box_border_none;

	if (b->node != NULL) {
		dom_node_unref(b->node);
	}

	if (b->scroll_x != NULL) {
		data = scrollbar_get_data(b->scroll_x);
		scrollbar_destroy(b->scroll_x);
		free(data);
	}

	if (b->scroll_y != NULL) {
		data = scrollbar_get_data(b->scroll_y);
		scrollbar_destroy(b->scroll_y);
		free(data);
	}

	return 0;
}


/*
 * (Zenix slim-box, DESIGN D85) Boxes come from an arena per talloc context
 * (the content's bctx), in chunks of BOX_CHUNK, not one talloc block each:
 * talloc's 48-byte header and the allocator's 8 bytes were a fifth of every
 * box (aminet.net's front page: 13,793 boxes, 0.77 MB). A freed box runs the
 * destructor it had and goes on its arena's free list; the arena goes with its
 * context (a talloc child of it), running the destructor of every box still
 * in use, as talloc did. box->arena names the arena (1..BOX_ARENAS).
 */
/* (Zenix slim-boxside, DESIGN D87) as many as fit in 4,088 bytes, the block
 * zenith-web's small-block pool gives back when a slab empties (18 boxes of
 * 224 bytes on a 32-bit build) */
#define BOX_CHUNK ((4088 - sizeof(void *)) / sizeof(struct box))
#define BOX_ARENAS 255
#define BOX_UNUSED 0xff			/* box->type of a box not in use */
struct box_chunk {
	struct box_chunk *next;
	struct box b[BOX_CHUNK];
};
struct box_arena {
	const void *ctx;
	struct box_chunk *chunks;
	struct box *free;		/* (the next one in ->next) */
};
static struct box_arena *box_arenas[BOX_ARENAS + 1];

static int box_arena_destructor(struct box_arena **ref)
{
	struct box_arena *a = *ref;
	struct box_chunk *c, *d;
	int i;

	for (c = a->chunks; c != NULL; c = d) {
		d = c->next;
		for (i = 0; i < BOX_CHUNK; i++)
			if (c->b[i].type != BOX_UNUSED)
				box_talloc_destructor(&c->b[i]);
		free(c);
	}
	for (i = 1; i <= BOX_ARENAS; i++)
		if (box_arenas[i] == a)
			box_arenas[i] = NULL;
	free(a);
	return 0;
}

static struct box *box_arena_alloc(void *ctx)
{
	struct box_arena *a = NULL, **ref;
	struct box_chunk *c;
	struct box *b;
	int i, id = 0, gap = 0;

	for (i = 1; i <= BOX_ARENAS; i++) {
		if (box_arenas[i] != NULL && box_arenas[i]->ctx == ctx) {
			id = i;
			break;
		}
		if (box_arenas[i] == NULL && gap == 0)
			gap = i;
	}
	if (id == 0) {
		if (gap == 0)
			return NULL;
		a = calloc(1, sizeof *a);
		ref = talloc(ctx, struct box_arena *);
		if (a == NULL || ref == NULL) {
			free(a);
			talloc_free(ref);
			return NULL;
		}
		a->ctx = ctx;
		*ref = a;
		talloc_set_destructor(ref, box_arena_destructor);
		box_arenas[id = gap] = a;
	}
	a = box_arenas[id];
	if (a->free == NULL) {
		c = malloc(sizeof *c);
		if (c == NULL)
			return NULL;
		c->next = a->chunks;
		a->chunks = c;
		for (i = BOX_CHUNK - 1; i >= 0; i--) {
			c->b[i].type = BOX_UNUSED;
			c->b[i].arena = id;
			c->b[i].next = a->free;
			a->free = &c->b[i];
		}
	}
	b = a->free;
	a->free = b->next;
	b->arena = id;
	return b;
}

static void box_arena_free(struct box *b)
{
	struct box_arena *a = box_arenas[b->arena];

	box_talloc_destructor(b);
	b->type = BOX_UNUSED;
	b->next = a->free;
	a->free = b;
}


/* Exported function documented in html/box.h */
struct box *
box_create(css_select_results *styles,
	   css_computed_style *style,
	   bool style_owned,
	   nsurl *href,
	   const char *target,
	   const char *title,
	   lwc_string *id,
	   void *context)
{
	unsigned int i;
	struct box *box;

	box = box_arena_alloc(context);
	if (!box) {
		return 0;
	}

	box->type = BOX_INLINE;
	box->flags = 0;
	box->flags = style_owned ? (box->flags | STYLE_OWNED) : box->flags;
	box->styles = styles;
	box->style = style;
	box->x = box->y = 0;
	box->width = UNKNOWN_WIDTH;
	box->height = 0;
	box->descendant_x0 = box->descendant_y0 = 0;
	box->descendant_x1 = box->descendant_y1 = 0;
	for (i = 0; i != 4; i++)
		box->margin[i] = box->padding[i] = 0;
	box->border = box_border_none;
	box->scroll_x = box->scroll_y = NULL;
	box->min_width = 0;
	box->max_width = UNKNOWN_MAX_WIDTH;
	box->byte_offset = 0;
	box->text = NULL;
	box->length = 0;
	box->space = 0;
	box->href = (href == NULL) ? NULL : nsurl_ref(href);
	box->target = target;
	box->title = title;
	box->columns = 1;
	box->rows = 1;
	box->start_column = 0;
	box->next = NULL;
	box->prev = NULL;
	box->children = NULL;
	box->last = NULL;
	box->parent = NULL;
	box->inline_end = NULL;
	box->float_children = NULL;
	box->float_container = NULL;
	box->next_float = NULL;
	box->cached_place_below_level = 0;
	box->list_value = 1;
	box->list_marker = NULL;
	box->col = NULL;
	box->gadget = NULL;
	box->usemap = NULL;
	box->id = id;
	box->background = NULL;
	box->object = NULL;
	box->object_params = NULL;
	box->iframe = NULL;
	box->node = NULL;

	return box;
}


/* (Zenix slim-boxside, DESIGN D87) exported, documented in box_manipulate.h */
struct box_border box_border_none[4] = {
	{ 0, 0, CSS_BORDER_STYLE_NONE }, { 0, 0, CSS_BORDER_STYLE_NONE },
	{ 0, 0, CSS_BORDER_STYLE_NONE }, { 0, 0, CSS_BORDER_STYLE_NONE },
};

bool box_set_border(struct box *box, const struct box_border *bd)
{
	if (bd[0].width == 0 && bd[1].width == 0 && bd[2].width == 0 &&
			bd[3].width == 0) {
		/* (nothing is drawn, so nothing reads the styles and colours
		 * of borders that are all 0 wide: redraw_border.c) */
		if (box->border != box_border_none)
			free(box->border);
		box->border = box_border_none;
		return true;
	}
	if (box->border == box_border_none) {
		struct box_border *b = malloc(4 * sizeof *b);
		if (b == NULL)
			return false;
		box->border = b;
	}
	if (box->border != bd)
		memcpy(box->border, bd, 4 * sizeof *bd);
	return true;
}


/* Exported function documented in html/box.h */
void box_add_child(struct box *parent, struct box *child)
{
	assert(parent);
	assert(child);

	if (parent->children != 0) {	/* has children already */
		parent->last->next = child;
		child->prev = parent->last;
	} else {			/* this is the first child */
		parent->children = child;
		child->prev = 0;
	}

	parent->last = child;
	child->parent = parent;
}


/* Exported function documented in html/box.h */
void box_insert_sibling(struct box *box, struct box *new_box)
{
	new_box->parent = box->parent;
	new_box->prev = box;
	new_box->next = box->next;
	box->next = new_box;
	if (new_box->next)
		new_box->next->prev = new_box;
	else if (new_box->parent)
		new_box->parent->last = new_box;
}


/* Exported function documented in html/box.h */
void box_unlink_and_free(struct box *box)
{
	struct box *parent = box->parent;
	struct box *next = box->next;
	struct box *prev = box->prev;

	if (parent) {
		if (parent->children == box)
			parent->children = next;
		if (parent->last == box)
			parent->last = next ? next : prev;
	}

	if (prev)
		prev->next = next;
	if (next)
		next->prev = prev;

	box_free(box);
}


/* Exported function documented in html/box.h */
void box_free(struct box *box)
{
	struct box *child, *next;

	/* free children first */
	for (child = box->children; child; child = next) {
		next = child->next;
		box_free(child);
	}

	/* last this box */
	box_free_box(box);
}


/* Exported function documented in html/box.h */
void box_free_box(struct box *box)
{
	if (!(box->flags & CLONE)) {
		if (box->gadget)
			form_free_control(box->gadget);
		if (box->scroll_x != NULL)
			scrollbar_destroy(box->scroll_x);
		if (box->scroll_y != NULL)
			scrollbar_destroy(box->scroll_y);
		if (box->styles != NULL)
			css_select_results_destroy(box->styles);
	}

	box_arena_free(box);
}


/* exported interface documented in html/box.h */
nserror
box_handle_scrollbars(struct content *c,
		      struct box *box,
		      bool bottom,
		      bool right)
{
	struct html_scrollbar_data *data;
	int visible_width, visible_height;
	int full_width, full_height;
	nserror res;

	if (!bottom && box->scroll_x != NULL) {
		data = scrollbar_get_data(box->scroll_x);
		scrollbar_destroy(box->scroll_x);
		free(data);
		box->scroll_x = NULL;
	}

	if (!right && box->scroll_y != NULL) {
		data = scrollbar_get_data(box->scroll_y);
		scrollbar_destroy(box->scroll_y);
		free(data);
		box->scroll_y = NULL;
	}

	if (!bottom && !right) {
		return NSERROR_OK;
	}

	visible_width = box->width + box->padding[RIGHT] + box->padding[LEFT];
	visible_height = box->height + box->padding[TOP] + box->padding[BOTTOM];

	full_width = ((box->descendant_x1 - box->border[RIGHT].width) >
			visible_width) ?
			box->descendant_x1 + box->padding[RIGHT] :
			visible_width;
	full_height = ((box->descendant_y1 - box->border[BOTTOM].width) >
			visible_height) ?
			box->descendant_y1 + box->padding[BOTTOM] :
			visible_height;

	if (right) {
		if (box->scroll_y == NULL) {
			data = malloc(sizeof(struct html_scrollbar_data));
			if (data == NULL) {
				return NSERROR_NOMEM;
			}
			data->c = c;
			data->box = box;
			res = scrollbar_create(false,
					       visible_height,
					       full_height,
					       visible_height,
					       data,
					       html_overflow_scroll_callback,
					       &(box->scroll_y));
			if (res != NSERROR_OK) {
				return res;
			}
		} else  {
			scrollbar_set_extents(box->scroll_y,
					      visible_height,
					      visible_height,
					      full_height);
		}
	}
	if (bottom) {
		if (box->scroll_x == NULL) {
			data = malloc(sizeof(struct html_scrollbar_data));
			if (data == NULL) {
				return NSERROR_OK;
			}
			data->c = c;
			data->box = box;
			res = scrollbar_create(true,
					       visible_width - (right ? SCROLLBAR_WIDTH : 0),
					       full_width,
					       visible_width,
					       data,
					       html_overflow_scroll_callback,
					       &box->scroll_x);
			if (res != NSERROR_OK) {
				return res;
			}
		} else {
			scrollbar_set_extents(box->scroll_x,
					visible_width -
					(right ? SCROLLBAR_WIDTH : 0),
					visible_width, full_width);
		}
	}

	if (right && bottom) {
		scrollbar_make_pair(box->scroll_x, box->scroll_y);
	}

	return NSERROR_OK;
}


