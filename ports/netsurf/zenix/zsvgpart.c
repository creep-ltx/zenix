/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's SVG part's entry (docs/d94-render.md section 21; loaded by zsvg.c's stand-in): NetSurf's SVG handler,
 * compiled here so that its handler table can be handed out, with libsvgtiny linked beside it (netsurf.mk). The part
 * is linked with this function as its entry; it registers nothing itself (the program does, with the table given). */
#include "content/handlers/image/svg.c"

#include "zpath.h"

const content_handler *zsvgpart_start(void);
const content_handler *zsvgpart_start(void)
{
    zplot_path_draw = zpath_draw;       /* (round 14: the paths' drawing is the part's, docs/d94-render.md section 25) */
    return &svg_content_handler;
}
