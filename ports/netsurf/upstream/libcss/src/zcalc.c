/*
 * This file is part of LibCSS (Zenix patch 0024, DESIGN D100: calc()).
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */
#include "zcalc.h"

static lwc_string *zcalc_tab[CSS_ZCALC_MAX];
static int zcalc_n;

int css__calc_intern(lwc_string *expr)
{
	for (int i = 0; i < zcalc_n; i++)
		if (zcalc_tab[i] == expr)       /* (interned: the same text is the same string) */
			return i;
	if (zcalc_n == CSS_ZCALC_MAX)
		return -1;
	zcalc_tab[zcalc_n] = lwc_string_ref(expr);
	return zcalc_n++;
}

lwc_string *css__calc_get(css_fixed index)
{
	return index >= 0 && index < zcalc_n ? zcalc_tab[index] : NULL;
}
