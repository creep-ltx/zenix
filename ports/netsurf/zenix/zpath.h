/* SPDX-License-Identifier: GPL-2.0-only */
/* SVG paths as spans of coverage (docs/d94-render.md section 25): zplot.c's path plotter and the PC's headless front
 * end (tools/host/browser-host.c) draw with the same code. */
#ifndef ZPATH_H
#define ZPATH_H

/* a run of pixels x0..x1 - 1 on row y, each covered cov/256 (256: whole) */
typedef void (*zpath_out)(void *u, int x0, int y, int x1, unsigned cov);

#define ZPATH_EVENODD 1                 /* fill-rule: evenodd (else nonzero, SVG's default) */
#define ZPATH_AA      2                 /* coverage in 16 steps (else whole pixels: a pixel half covered or more) */
#define ZPATH_ROUND   4                 /* a stroke's open ends round (stroke-linecap: round; else butt) */

/* NetSurf's path (PLOTTER_PATH_MOVE x y, LINE x y, BEZIER x1 y1 x2 y2 x y, CLOSE; n floats) through the matrix t,
 * every sub-path together (holes by the fill rule), cut to clip (x0, y0, x1, y1): filled (width <= 0) or its outline
 * stroked width wide (in the path's units, scaled by t; round joins, the ends butt or ZPATH_ROUND). 0, or -1: out of memory or more than
 * ZPATH_EDGES edges (nothing drawn: the caller says so) */
#define ZPATH_EDGES 32768
int zpath_draw(const float *p, unsigned n, const float t[6], float width, int flags, const int clip[4],
               zpath_out out, void *u);
/* zplot.c's pointer to zpath_draw, set by the SVG part that holds it (zsvgpart.c); null until a page has SVG */
extern int (*zplot_path_draw)(const float *p, unsigned n, const float t[6], float width, int flags, const int clip[4],
                              zpath_out out, void *u);
/* the edge table given back (it is kept between paths while small) */
void zpath_release(void);

#endif
