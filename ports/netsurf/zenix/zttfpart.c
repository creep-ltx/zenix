/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's TrueType part's entry (D116, docs/d94-render.md section 23; loaded by zplot.c at a page's first
 * character of the symbols font): display/ttf/ttf.c, ttf2font's reader and rasteriser, linked beside this file
 * (netsurf.mk), its four functions handed out as a table, so that neither browser carries the rasteriser until a
 * page needs it. */
#include "../../../display/ttf/ttf.h"
#include "zttf.h"

const struct zttf_api *zttfpart_start(void);
const struct zttf_api *zttfpart_start(void)
{
    static const struct zttf_api api = { ttf_open, ttf_index, ttf_hmetrics, ttf_grey };
    return &api;
}
