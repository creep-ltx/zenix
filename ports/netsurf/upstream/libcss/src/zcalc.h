/*
 * This file is part of LibCSS (Zenix patch 0024, DESIGN D100: calc()).
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */
/* calc(), min(), max() and clamp() of mixed units: the expression's text, interned once, is kept in a table and a
 * length holds its index with the unit CSS_UNIT_CALC (unit.c works it out at layout time). */
#ifndef css_zcalc_h_
#define css_zcalc_h_

#include <libwapcaplet/libwapcaplet.h>
#include <libcss/types.h>

#define CSS_ZCALC_MAX 1024              /* distinct expressions kept (a page's style sheets use a few dozen) */

int css__calc_intern(lwc_string *expr);     /* -> its index, or -1 (the table is full) */
lwc_string *css__calc_get(css_fixed index);

#endif
