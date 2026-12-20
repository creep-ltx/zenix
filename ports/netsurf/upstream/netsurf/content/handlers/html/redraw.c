/*
 * Copyright 2004-2008 James Bursa <bursa@users.sourceforge.net>
 * Copyright 2004-2007 John M Bell <jmb202@ecs.soton.ac.uk>
 * Copyright 2004-2007 Richard Wilson <info@tinct.net>
 * Copyright 2005-2006 Adrian Lees <adrianl@users.sourceforge.net>
 * Copyright 2006 Rob Kendrick <rjek@netsurf-browser.org>
 * Copyright 2008 Michael Drake <tlsa@netsurf-browser.org>
 * Copyright 2009 Paul Blokus <paul_pl@users.sourceforge.net>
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
 *
 * Redrawing CONTENT_HTML implementation.
 */

#include "utils/config.h"
#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dom/dom.h>

#include "utils/log.h"
#include "utils/messages.h"
#include "utils/utils.h"
#include "utils/nsoption.h"
#include "utils/corestrings.h"
#include "netsurf/content.h"
#include "netsurf/browser_window.h"
#include "netsurf/plotters.h"
#include "netsurf/bitmap.h"
#include "netsurf/layout.h"
#include "content/content.h"
#include "content/content_protected.h"
#include "content/textsearch.h"
#include "css/utils.h"
#include "desktop/selection.h"
#include "desktop/print.h"
#include "desktop/scrollbar.h"
#include "desktop/textarea.h"
#include "desktop/gui_internal.h"
#include "desktop/bitmap.h"
#include "utils/utf8.h"

#include "html/box.h"
#include "html/box_inspect.h"
#include "html/box_manipulate.h"
#include "html/font.h"
#include "html/form_internal.h"
#include "html/private.h"
#include "html/layout.h"


bool html_redraw_debug = false;


/* ---- (Zenix patches 0023, 0024) rounded corners: libcss (patch 0024) keeps the four border-*-radius values as
 * text (css_computed_zx). A box with a radius and a plain background colour gets its background drawn as a rounded
 * polygon, and a uniform solid border round it as a rounded ring (also without a background); other boxes as
 * before (pictures, borders of mixed styles stay square). 6 steps a quarter circle. ---- */
static int zr_len(const struct box *box, const css_unit_ctx *uc, enum css_zx_e which, int base)
{
	lwc_string *l = css_computed_zx(box->style, which);
	const char *s = l != NULL ? lwc_string_data(l) : NULL;
	float v = 0, f = 0.1f;
	bool any = false;
	css_unit u = CSS_UNIT_PX;
	if (s == NULL)
		return 0;
	while (*s >= '0' && *s <= '9') { v = v * 10 + (*s++ - '0'); any = true; }
	if (*s == '.') for (s++; *s >= '0' && *s <= '9'; f /= 10) { v += (*s++ - '0') * f; any = true; }
	if (!any)
		return 0;
	if (*s == '%') return (int)(v * base / 100);
	if (!strncmp(s, "rem", 3)) u = CSS_UNIT_REM;
	else if (!strncmp(s, "em", 2)) u = CSS_UNIT_EM;
	else if (!strncmp(s, "vw", 2)) u = CSS_UNIT_VW;
	else if (!strncmp(s, "vh", 2)) u = CSS_UNIT_VH;
	else if (!strncmp(s, "pt", 2)) u = CSS_UNIT_PT;
	return FIXTOINT(css_unit_len2device_px(box->style, uc, FLTTOFIX(v), u));
}
static int zr_points(int *pt, int x0, int y0, int x1, int y1, const int *rr)
{
	/* each corner's quarter circle in 6 steps, clockwise from the top left's left end (sines in 1/1024) */
	static const short sn[7] = { 0, 265, 512, 724, 887, 989, 1024 };
	int n = 0;
	for (int c = 0; c < 4; c++) {
		int r = rr[c];
		if (r * 2 > x1 - x0) r = (x1 - x0) / 2;
		if (r * 2 > y1 - y0) r = (y1 - y0) / 2;
		if (r < 0) r = 0;
		int cx = c == 0 || c == 3 ? x0 + r : x1 - r, cy = c < 2 ? y0 + r : y1 - r;
		for (int i = 0; i <= 6; i++) {
			int a = (r * sn[i]) / 1024, b = (r * sn[6 - i]) / 1024;
			pt[n++] = c == 0 ? cx - b : c == 1 ? cx + a : c == 2 ? cx + b : cx - a;
			pt[n++] = c == 0 ? cy - a : c == 1 ? cy - b : c == 2 ? cy + a : cy + b;
		}
	}
	return n / 2;
}
static bool zr_fill(const struct redraw_context *ctx, int x0, int y0, int x1, int y1, const int *r, colour c)
{
	int pt[2 * 28];
	plot_style_t ps = { .fill_type = PLOT_OP_TYPE_SOLID, .fill_colour = c, .stroke_type = PLOT_OP_TYPE_NONE };
	if (x1 <= x0 || y1 <= y0)
		return true;
	int n = zr_points(pt, x0, y0, x1, y1, r);
	return ctx->plot->polygon(ctx, &ps, pt, (unsigned)n) == NSERROR_OK;
}
/* the ring as one polygon: the outer edge, a cut to the inner edge and the inner edge back */
static bool zr_ring(const struct redraw_context *ctx, int x0, int y0, int x1, int y1, const int *r, int w,
		colour c)
{
	int o[2 * 28], in[2 * 28], pt[2 * 60], n = 0, ri[4];
	plot_style_t ps = { .fill_type = PLOT_OP_TYPE_SOLID, .fill_colour = c, .stroke_type = PLOT_OP_TYPE_NONE };
	if (x1 - x0 <= 2 * w || y1 - y0 <= 2 * w)
		return zr_fill(ctx, x0, y0, x1, y1, r, c);
	for (int i = 0; i < 4; i++) ri[i] = r[i] - w > 0 ? r[i] - w : 0;
	int no = zr_points(o, x0, y0, x1, y1, r);
	int ni = zr_points(in, x0 + w, y0 + w, x1 - w, y1 - w, ri);
	for (int i = 0; i < no; i++) { pt[n++] = o[2 * i]; pt[n++] = o[2 * i + 1]; }
	pt[n++] = o[0]; pt[n++] = o[1];
	for (int i = 0; i < ni; i++) { pt[n++] = in[2 * ((ni - i) % ni)]; pt[n++] = in[2 * ((ni - i) % ni) + 1]; }
	pt[n++] = in[0]; pt[n++] = in[1];
	return ctx->plot->polygon(ctx, &ps, pt, (unsigned)(n / 2)) == NSERROR_OK;
}

/* (Zenix patch 0026) opacity, cheaply: what a box with opacity below 1 draws
 * (it and all it holds) goes through these plotters, which mix each colour
 * with the colour under the box; pictures are drawn as they are */
static const struct plotter_table *zop_real;
static unsigned int zop_a = 256;		/* (of 256) */
static colour zop_under;
/* (Zenix patch 0037) CSS filter's colour functions (grayscale, sepia,
 * saturate, hue-rotate, invert, brightness, contrast; opacity as opacity) as
 * one matrix on red, green and blue with an offset, in 1/4096: zfl[row * 4 +
 * column], the fourth column the offset (of 255 * 4096). Applied to every
 * colour and picture the box draws, as opacity is. (Zenix patch 0038)
 * blur() and drop-shadow(), cheaply: a picture is blurred (a box blur of its
 * pixels, once: the copy kept), a fill is drawn as four steps of its colour
 * across the blur's width; text is drawn sharp. The shadow is the box and
 * what it holds drawn first in the shadow's colour, moved by its offset,
 * blurred the same way */
static bool zfl_on;
static int zfl[12];
struct zsh_spec { bool on; float dx, dy, r; colour c; float a; };
static bool zsh_on;			/* (drawing a drop-shadow) */
static colour zsh_col;			/* (its colour, NetSurf's 0xBBGGRR) */
static int zbl_cur;			/* (the blur in effect, drawn pixels) */
static colour zbl_mix(colour c, int a);
static int zfl_ch(int m0, int m1, int m2, int off, int r, int g, int b)
{
	int v = (m0 * r + m1 * g + m2 * b + off) >> 12;
	return v < 0 ? 0 : v > 255 ? 255 : v;
}
static colour zfl_mix(colour c)
{
	int r = c & 0xff, g = (c >> 8) & 0xff, b = (c >> 16) & 0xff;
	int R = zfl_ch(zfl[0], zfl[1], zfl[2], zfl[3], r, g, b);
	int G = zfl_ch(zfl[4], zfl[5], zfl[6], zfl[7], r, g, b);
	int B = zfl_ch(zfl[8], zfl[9], zfl[10], zfl[11], r, g, b);
	return (c & 0xff000000) | (colour) R | (colour) G << 8 | (colour) B << 16;
}
/* the bytes of red, green and blue in a picture's pixel, alpha at ai */
static void zfl_order(int ai, int *ri, int *gi, int *bi)
{
	bool le = *(const unsigned char *) &(const unsigned int) { 1 } != 0;
	bool rfirst = true;
	int base = ai == 0 ? 1 : 0;
	switch (bitmap_fmt.layout) {
	case BITMAP_LAYOUT_B8G8R8A8: case BITMAP_LAYOUT_A8B8G8R8:
		rfirst = false; break;
	case BITMAP_LAYOUT_RGBA8888: case BITMAP_LAYOUT_ARGB8888:
		rfirst = !le; break;
	case BITMAP_LAYOUT_BGRA8888: case BITMAP_LAYOUT_ABGR8888:
		rfirst = le; break;
	default: break;
	}
	*ri = rfirst ? base : base + 2;
	*gi = base + 1;
	*bi = rfirst ? base + 2 : base;
}
/* the sine of d degrees, to a few millionths (no libm: sinf and cosf cost
 * zenith-web 5 KB) */
static float zfl_sin(float d)
{
	float x, x2;
	d -= 360.0f * (float) (int) (d / 360.0f);
	if (d < 0)
		d += 360;
	if (d > 180)
		return -zfl_sin(d - 180);
	if (d > 90)
		d = 180 - d;
	x = d / 57.29578f;
	x2 = x * x;
	return x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42 * (1 - x2 / 72))));
}
/* a filter's functions as one matrix (see zfl): false when none draws */
static void zfl_mul(int *m, const float *f)
{	/* m = f (a 3 x 4 in floats, offsets of 1) after m */
	int t[12], i, j;
	for (i = 0; i < 3; i++) {
		for (j = 0; j < 4; j++) {
			float v = f[i * 4 + 0] * m[j] + f[i * 4 + 1] * m[4 + j] +
				f[i * 4 + 2] * m[8 + j];
			if (j == 3)
				v += f[i * 4 + 3] * 255 * 4096;
			t[i * 4 + j] = (int) (v + (v < 0 ? -0.5f : 0.5f));
		}
	}
	memcpy(m, t, sizeof t);
}
/* (patch 0038) a length at *p (px, em and rem as 16 px, pt; no unit: px) */
static float zfl_len(const char **p, bool *got)
{
	char *e;
	float v;
	while (**p == ' ' || **p == ',')
		(*p)++;
	v = strtof(*p, &e);
	*got = e != *p;
	if (!*got)
		return 0;
	*p = e;
	if (strncmp(*p, "px", 2) == 0) {
		*p += 2;
	} else if (strncmp(*p, "rem", 3) == 0) {
		v *= 16; *p += 3;
	} else if (strncmp(*p, "em", 2) == 0) {
		v *= 16; *p += 2;
	} else if (strncmp(*p, "pt", 2) == 0) {
		v = v * 4 / 3; *p += 2;
	}
	return v;
}
/* a colour at *p (#rgb, #rgba, #rrggbb, #rrggbbaa, rgb(), rgba(), black,
 * white, transparent) -> true, *c (0xBBGGRR) and *a (0-1) */
static bool zfl_colour(const char **p, colour *c, float *a)
{
	const char *q = *p;
	unsigned int v[4] = { 0, 0, 0, 255 };
	int i, n;
	while (*q == ' ' || *q == ',')
		q++;
	if (*q == '#') {
		unsigned int h[8];
		for (n = 0; n < 8; n++) {
			char ch = q[1 + n];
			if (ch >= '0' && ch <= '9') h[n] = ch - '0';
			else if ((ch | 32) >= 'a' && (ch | 32) <= 'f')
				h[n] = (ch | 32) - 'a' + 10;
			else break;
		}
		if (n == 3 || n == 4)
			for (i = 0; i < n; i++) v[i] = h[i] * 17;
		else if (n == 6 || n == 8)
			for (i = 0; i < n / 2; i++)
				v[i] = h[2 * i] * 16 + h[2 * i + 1];
		else
			return false;
		q += 1 + n;
	} else if (strncmp(q, "rgb", 3) == 0) {
		q += 3;
		if (*q == 'a') q++;
		if (*q != '(') return false;
		q++;
		for (i = 0; i < 4; i++) {
			char *e;
			float f;
			while (*q == ' ' || *q == ',' || *q == '/') q++;
			if (*q == ')') break;
			f = strtof(q, &e);
			if (e == q) return false;
			q = e;
			if (*q == '%') { f = f * (i == 3 ? 255 : 255) / 100; q++; }
			else if (i == 3) f *= 255;
			v[i] = f < 0 ? 0 : f > 255 ? 255 : (unsigned int) (f + 0.5f);
		}
		while (*q != '\0' && *q != ')') q++;
		if (*q == ')') q++;
	} else if (strncmp(q, "black", 5) == 0) {
		q += 5;
	} else if (strncmp(q, "white", 5) == 0) {
		v[0] = v[1] = v[2] = 255; q += 5;
	} else if (strncmp(q, "transparent", 11) == 0) {
		v[3] = 0; q += 11;
	} else {
		return false;
	}
	*c = (colour) v[0] | (colour) v[1] << 8 | (colour) v[2] << 16;
	*a = v[3] / 255.0f;
	*p = q;
	return true;
}
/* (patch 0038) drop-shadow's arguments, a to e: offsets, blur, colour in
 * either order (currentcolor and no colour: cur) */
static void zfl_shadow(const char *a, const char *e, colour cur,
		struct zsh_spec *sh)
{
	char buf[128];
	const char *p = buf;
	float l[3] = { 0, 0, 0 };
	int nl = 0;
	size_t n = (size_t) (e - a) < sizeof buf - 1 ? (size_t) (e - a) :
			sizeof buf - 1;
	memcpy(buf, a, n);
	buf[n] = '\0';
	sh->c = cur;
	sh->a = 1;
	while (*p != '\0') {
		bool got;
		float v;
		while (*p == ' ' || *p == ',')
			p++;
		if (*p == '\0')
			break;
		if (zfl_colour(&p, &sh->c, &sh->a))
			continue;
		v = zfl_len(&p, &got);
		if (got) {
			if (nl < 3) l[nl++] = v;
			continue;
		}
		while (*p != '\0' && *p != ' ')	/* (currentcolor, a word) */
			p++;
	}
	if (nl < 2)
		return;
	sh->on = sh->a > 0;
	sh->dx = l[0];
	sh->dy = l[1];
	sh->r = l[2] > 0 ? l[2] : 0;
}
static bool zfl_parse(const char *s, int *m, float *op, bool *mat,
		float *blur, struct zsh_spec *sh, colour cur)
{
	static const int id[12] = { 4096, 0, 0, 0, 0, 4096, 0, 0, 0, 0, 4096, 0 };
	bool any = false;
	memcpy(m, id, sizeof id);
	*op = 1;
	*mat = false;
	*blur = 0;
	sh->on = false;
	while (*s != '\0') {
		char name[16];
		int n = 0;
		float a, f[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 }, x;
		char *e;
		while (*s == ' ' || *s == ',')
			s++;
		while (n < 15 && ((*s >= 'a' && *s <= 'z') || *s == '-'))
			name[n++] = *s++;
		name[n] = '\0';
		if (*s != '(')
			return false;		/* (none, url(), anything else) */
		s++;
		if (strcmp(name, "drop-shadow") == 0 ||
				strcmp(name, "blur") == 0) {
			/* (patch 0038: the arguments to the matching
			 * parenthesis, a colour's own included) */
			const char *a = s;
			int depth = 1;
			while (*s != '\0' && (depth > 1 || *s != ')')) {
				if (*s == '(') depth++;
				if (*s == ')') depth--;
				s++;
			}
			if (name[0] == 'b') {
				bool got;
				const char *q = a;
				float v = zfl_len(&q, &got);
				*blur = got && v > 0 ? v : 0;
				any = any || *blur > 0;
			} else {
				zfl_shadow(a, s, cur, sh);
				any = any || sh->on;
			}
			if (*s == ')')
				s++;
			continue;
		}
		while (*s == ' ')
			s++;
		a = strtof(s, &e);
		if (e == s)
			a = strcmp(name, "hue-rotate") == 0 ? 0 : 1;
		s = e;
		if (*s == '%') {
			a /= 100;
			s++;
		} else if (strncmp(s, "deg", 3) == 0) {
			s += 3;
		} else if (strncmp(s, "rad", 3) == 0) {
			a *= 57.29578f; s += 3;
		} else if (strncmp(s, "turn", 4) == 0) {
			a *= 360; s += 4;
		} else if (strncmp(s, "grad", 4) == 0) {
			a *= 0.9f; s += 4;
		}
		while (*s != '\0' && *s != ')')
			s++;
		if (*s == ')')
			s++;
		if (a < 0)
			a = 0;
		x = 1 - (a > 1 ? 1 : a);
		if (strcmp(name, "grayscale") == 0) {
			float g[12] = { 0.2126f + 0.7874f * x, 0.7152f - 0.7152f * x,
				0.0722f - 0.0722f * x, 0,
				0.2126f - 0.2126f * x, 0.7152f + 0.2848f * x,
				0.0722f - 0.0722f * x, 0,
				0.2126f - 0.2126f * x, 0.7152f - 0.7152f * x,
				0.0722f + 0.9278f * x, 0 };
			memcpy(f, g, sizeof g);
		} else if (strcmp(name, "sepia") == 0) {
			float g[12] = { 0.393f + 0.607f * x, 0.769f - 0.769f * x,
				0.189f - 0.189f * x, 0,
				0.349f - 0.349f * x, 0.686f + 0.314f * x,
				0.168f - 0.168f * x, 0,
				0.272f - 0.272f * x, 0.534f - 0.534f * x,
				0.131f + 0.869f * x, 0 };
			memcpy(f, g, sizeof g);
		} else if (strcmp(name, "saturate") == 0) {
			float g[12] = { 0.213f + 0.787f * a, 0.715f - 0.715f * a,
				0.072f - 0.072f * a, 0,
				0.213f - 0.213f * a, 0.715f + 0.285f * a,
				0.072f - 0.072f * a, 0,
				0.213f - 0.213f * a, 0.715f - 0.715f * a,
				0.072f + 0.928f * a, 0 };
			memcpy(f, g, sizeof g);
		} else if (strcmp(name, "hue-rotate") == 0) {
			float c = zfl_sin(a + 90), z = zfl_sin(a);
			float g[12] = {
				0.213f + c * 0.787f - z * 0.213f,
				0.715f - c * 0.715f - z * 0.715f,
				0.072f - c * 0.072f + z * 0.928f, 0,
				0.213f - c * 0.213f + z * 0.143f,
				0.715f + c * 0.285f + z * 0.140f,
				0.072f - c * 0.072f - z * 0.283f, 0,
				0.213f - c * 0.213f - z * 0.787f,
				0.715f - c * 0.715f + z * 0.715f,
				0.072f + c * 0.928f + z * 0.072f, 0 };
			memcpy(f, g, sizeof g);
		} else if (strcmp(name, "invert") == 0) {
			float v = 1 - x;	/* (the amount, at most 1) */
			f[0] = f[5] = f[10] = 1 - 2 * v;
			f[3] = f[7] = f[11] = v;
		} else if (strcmp(name, "brightness") == 0) {
			f[0] = f[5] = f[10] = a;
		} else if (strcmp(name, "contrast") == 0) {
			f[0] = f[5] = f[10] = a;
			f[3] = f[7] = f[11] = 0.5f - 0.5f * a;
		} else if (strcmp(name, "opacity") == 0) {
			*op *= a > 1 ? 1 : a;
			any = true;
			continue;
		} else {
			continue;	/* (url() and the unknown: not drawn) */
		}
		zfl_mul(m, f);
		any = true;
		*mat = true;
	}
	return any;
}
static colour zop_mix(colour c)
{
	unsigned int k, r = 0;
	if (c == NS_TRANSPARENT)
		return c;
	if (zsh_on)			/* (patch 0038: the drop-shadow's colour) */
		c = (c & 0xff000000) | zsh_col;
	else if (zfl_on)
		c = zfl_mix(c);
	if (zop_a >= 256)
		return c;
	for (k = 0; k < 24; k += 8) {
		int u = (zop_under >> k) & 0xff, v = (c >> k) & 0xff;
		r |= (unsigned int) ((u + ((v - u) * (int) zop_a >> 8)) & 0xff) << k;
	}
	return (c & 0xff000000) | r;
}
static plot_style_t zop_ps(const plot_style_t *s)
{
	plot_style_t t = *s;
	t.stroke_colour = zop_mix(t.stroke_colour);
	t.fill_colour = zop_mix(t.fill_colour);
	return t;
}
/* (patch 0038) blur(S): three box blurs of d pixels each, d as the Filter
 * Effects spec gives for a standard deviation S (3 S sqrt(2 pi) / 4), close
 * to a Gaussian, reaching 3 d / 2 past the edge; each pass a running sum, so
 * its cost is the pixels' whatever the blur */
static int zbl_d(int sd)
{
	int d = (sd * 1880 + 500) / 1000;
	return d < 1 ? 1 : d;
}
static int zbl_reach(int sd) { return sd > 0 ? (3 * zbl_d(sd) + 1) / 2 : 0; }
/* n values at a (step apart) blurred by a centred box of 2 r + 1, t a
 * scratch of n */
static void zbl_run(unsigned short *a, int step, int n, int r, unsigned short *t)
{
	int i, k = 2 * r + 1;
	unsigned int sum = 0;
	if (r <= 0)
		return;
	for (i = -r; i <= r; i++)
		sum += i >= 0 && i < n ? a[i * step] : 0;
	for (i = 0; i < n; i++) {
		int in = i + r + 1, out = i - r;
		t[i] = (unsigned short) (sum / k);
		sum += (in < n ? a[in * step] : 0) - (out >= 0 ? a[out * step] : 0);
	}
	for (i = 0; i < n; i++)
		a[i * step] = t[i];
}
static void zbl_three(unsigned short *a, int step, int n, int d, unsigned short *t)
{
	int p;
	for (p = 0; p < 3; p++)
		zbl_run(a, step, n, d / 2, t);
}
static nserror zop_clip(const struct redraw_context *c, const struct rect *r)
{
	if (zbl_cur > 0) {	/* (patch 0038: a blur spreads past the box's
				 * clip, its background's own included) */
		int g = zbl_reach(zbl_cur);
		struct rect e = { r->x0 - g, r->y0 - g, r->x1 + g, r->y1 + g };
		return zop_real->clip(c, &e);
	}
	return zop_real->clip(c, r);
}
static nserror zop_arc(const struct redraw_context *c, const plot_style_t *s,
		int x, int y, int r, int a1, int a2)
{ plot_style_t t = zop_ps(s); return zop_real->arc(c, &t, x, y, r, a1, a2); }
static nserror zop_disc(const struct redraw_context *c, const plot_style_t *s,
		int x, int y, int r)
{ plot_style_t t = zop_ps(s); return zop_real->disc(c, &t, x, y, r); }
static nserror zop_line(const struct redraw_context *c, const plot_style_t *s,
		const struct rect *l)
{ plot_style_t t = zop_ps(s); return zop_real->line(c, &t, l); }
/* (patch 0038) colour c mixed with the colour under the box, a of 256 of it */
static colour zbl_mix(colour c, int a)
{
	unsigned int k, r = 0;
	for (k = 0; k < 24; k += 8) {
		int u = (zop_under >> k) & 0xff, v = (c >> k) & 0xff;
		r |= (unsigned int) ((u + ((v - u) * a >> 8)) & 0xff) << k;
	}
	return (c & 0xff000000) | r;
}
/* (patch 0038) the alpha byte's place in a picture's pixel */
static int zbm_ai(void)
{
	bool le = *(const unsigned char *) &(const unsigned int) { 1 } != 0;
	switch (bitmap_fmt.layout) {
	case BITMAP_LAYOUT_A8R8G8B8: case BITMAP_LAYOUT_A8B8G8R8: return 0;
	case BITMAP_LAYOUT_RGBA8888: case BITMAP_LAYOUT_BGRA8888: return le ? 0 : 3;
	case BITMAP_LAYOUT_ARGB8888: case BITMAP_LAYOUT_ABGR8888: return le ? 3 : 0;
	default: return 3;
	}
}
/* (patch 0038) a blurred fill: the rectangle's coverage blurred (it is
 * separable: one profile across and one down, each blurred three times, the
 * pixel their product) in its colour and the opacity, a picture reaching the
 * blur past the rectangle, drawn in its place; a picture of at most 128 x 128
 * pixels (a bigger blur is made at a fraction of the size and stretched: it
 * holds no detail), the last four kept */
#define ZRC_N 4
static struct zrc {
	void *t;
	int w, h, sd, a;
	colour c;
} zrc[ZRC_N];
static int zrc_next;
static nserror zbl_fill(const struct redraw_context *c, const struct rect *r,
		colour col)
{
	int w = r->x1 - r->x0, h = r->y1 - r->y0, sd = zbl_cur, g = zbl_reach(sd);
	int W = w + 2 * g, H = h + 2 * g, k = 1, nw, nh, i, j, ai, ri, gi, bi;
	struct zrc *e = NULL;
	for (i = 0; i < ZRC_N; i++)
		if (zrc[i].t != NULL && zrc[i].w == w && zrc[i].h == h &&
				zrc[i].sd == sd && zrc[i].a == (int) zop_a &&
				zrc[i].c == col)
			e = &zrc[i];
	if (e == NULL) {
		unsigned short *px, *py, *tmp;
		unsigned char *dp;
		size_t ds;
		void *t;
		while ((long) ((W + k - 1) / k) * ((H + k - 1) / k) > 128L * 128)
			k++;
		nw = (W + k - 1) / k;
		nh = (H + k - 1) / k;
		px = malloc(sizeof *px * (size_t) (nw + nh + (nw > nh ? nw : nh)));
		t = px ? guit->bitmap->create(nw, nh, BITMAP_CLEAR) : NULL;
		dp = t ? guit->bitmap->get_buffer(t) : NULL;
		if (dp == NULL) {
			if (t) guit->bitmap->destroy(t);
			free(px);
			return NSERROR_NOMEM;
		}
		py = px + nw;
		tmp = py + nh;
		ds = guit->bitmap->get_rowstride(t);
		for (i = 0; i < nw; i++)	/* (255 x 16 inside) */
			px[i] = i * k + k / 2 >= g && i * k + k / 2 < g + w ? 4080 : 0;
		for (j = 0; j < nh; j++)
			py[j] = j * k + k / 2 >= g && j * k + k / 2 < g + h ? 4080 : 0;
		zbl_three(px, 1, nw, zbl_d(sd) / k, tmp);
		zbl_three(py, 1, nh, zbl_d(sd) / k, tmp);
		ai = zbm_ai();
		zfl_order(ai, &ri, &gi, &bi);
		for (j = 0; j < nh; j++)
			for (i = 0; i < nw; i++) {
				unsigned char *o = dp + (size_t) j * ds + i * 4;
				unsigned int A = (unsigned int) px[i] * py[j] /
						65280u * zop_a >> 8;	/* (4080^2/255) */
				unsigned int m = bitmap_fmt.pma ? A : 255;
				if (A > 255) A = 255;
				o[ri] = (unsigned char) ((col & 0xff) * m / 255);
				o[gi] = (unsigned char) (((col >> 8) & 0xff) * m / 255);
				o[bi] = (unsigned char) (((col >> 16) & 0xff) * m / 255);
				o[ai] = (unsigned char) A;
			}
		free(px);
		guit->bitmap->set_opaque(t, false);
		guit->bitmap->modified(t);
		e = &zrc[zrc_next];
		zrc_next = (zrc_next + 1) % ZRC_N;
		if (e->t != NULL)
			guit->bitmap->destroy(e->t);
		e->t = t; e->w = w; e->h = h; e->sd = sd; e->a = (int) zop_a;
		e->c = col;
	}
	return zop_real->bitmap(c, e->t, r->x0 - g, r->y0 - g, W, H,
			NS_TRANSPARENT, BITMAPF_NONE);
}
static nserror zop_rect(const struct redraw_context *c, const plot_style_t *s,
		const struct rect *r)
{
	plot_style_t t = zop_ps(s);
	unsigned int a = zop_a;
	colour col;
	if (zbl_cur <= 0 || t.fill_type == PLOT_OP_TYPE_NONE ||
			t.fill_colour == NS_TRANSPARENT ||
			r->x1 <= r->x0 || r->y1 <= r->y0)
		return zop_real->rectangle(c, &t, r);
	zop_a = 256;				/* (its own colour: the opacity */
	col = zop_mix(s->fill_colour) & 0xffffff;	/* goes into alpha) */
	zop_a = a;
	if (zbl_fill(c, r, col) != NSERROR_OK)
		return zop_real->rectangle(c, &t, r);
	if (s->stroke_type != PLOT_OP_TYPE_NONE) {
		plot_style_t o = zop_ps(s);
		o.fill_type = PLOT_OP_TYPE_NONE;
		return zop_real->rectangle(c, &o, r);
	}
	return NSERROR_OK;
}
static nserror zop_poly(const struct redraw_context *c, const plot_style_t *s,
		const int *p, unsigned int n)
{ plot_style_t t = zop_ps(s); return zop_real->polygon(c, &t, p, n); }
static nserror zop_path(const struct redraw_context *c, const plot_style_t *s,
		const float *p, unsigned int n, const float tr[6])
{ plot_style_t t = zop_ps(s); return zop_real->path(c, &t, p, n, tr); }
/* (patch 0038) a picture for a drop-shadow (its alpha in the shadow's
 * colour) or blurred: a copy with room for the blur round it, a box blur of
 * its pixels; the last four of at most 128 x 128 kept (a page redraws them
 * as it scrolls: 256 KB at most), each
 * known by its picture, size, what was asked and 16 of its pixels */
#define ZBC_N 4
static struct zbc {
	struct bitmap *src, *t;
	int bw, bh, pad;
	unsigned int key, sum;
} zbc[ZBC_N];
static int zbc_next;
static void zbl_box(unsigned char *p, size_t rs, int w, int h, int d)
{	/* three box blurs of d across, then down, every channel */
	int x, y, k, len = w > h ? w : h;
	unsigned short *v = malloc(sizeof *v * (size_t) len * 2), *t;
	if (v == NULL)
		return;
	t = v + len;
	for (y = 0; y < h; y++)
		for (k = 0; k < 4; k++) {
			unsigned char *row = p + (size_t) y * rs + k;
			for (x = 0; x < w; x++) v[x] = row[x * 4];
			zbl_three(v, 1, w, d, t);
			for (x = 0; x < w; x++) row[x * 4] = (unsigned char) v[x];
		}
	for (x = 0; x < w; x++)
		for (k = 0; k < 4; k++) {
			unsigned char *col = p + x * 4 + k;
			for (y = 0; y < h; y++) v[y] = col[(size_t) y * rs];
			zbl_three(v, 1, h, d, t);
			for (y = 0; y < h; y++) col[(size_t) y * rs] = (unsigned char) v[y];
		}
	free(v);
}
static nserror zbl_bitmap(const struct redraw_context *c, struct bitmap *b,
		int x, int y, int w, int h, colour bg, bitmap_flags_t f, int ai)
{
	int bw = guit->bitmap->get_width(b), bh = guit->bitmap->get_height(b);
	int pad, nw, nh, r, i, k, ri, gi, bi, px, py;
	unsigned int key, sum = 0;
	unsigned char *sp, *dp;
	size_t ss, ds;
	struct zbc *e = NULL;
	void *t;
	if (bw <= 0 || bh <= 0 || w <= 0 || h <= 0 ||
			(sp = guit->bitmap->get_buffer(b)) == NULL)
		return zop_real->bitmap(c, b, x, y, w, h, bg, f);
	ss = guit->bitmap->get_rowstride(b);
	pad = zbl_cur > 0 ? (zbl_reach(zbl_cur) * bw + w - 1) / w : 0;
	if (pad > 48)				/* (a 68020's memory: at most 48) */
		pad = 48;
	nw = bw + 2 * pad;
	nh = bh + 2 * pad;
	if ((long) nw * nh > 256L * 256) {
		if (zsh_on)
			return NSERROR_OK;	/* (a big picture's shadow: none) */
		pad = 0; nw = bw; nh = bh;
	}
	key = (zsh_on ? zsh_col * 2654435761u + 1 : 0) ^ zop_a * 40503u ^
			(unsigned int) pad << 24;
	if (zfl_on)
		for (i = 0; i < 12; i++)
			key = key * 31 + (unsigned int) zfl[i];
	for (i = 0; i < 16; i++) {		/* (16 of its pixels) */
		const unsigned char *q = sp + (size_t) (bh * i / 16) * ss +
				(size_t) (bw * ((i * 7) % 16) / 16) * 4;
		sum = sum * 33 + (q[0] | q[1] << 8 | q[2] << 16 |
				(unsigned int) q[3] << 24);
	}
	for (i = 0; i < ZBC_N; i++)
		if (zbc[i].t != NULL && zbc[i].src == b && zbc[i].bw == bw &&
				zbc[i].bh == bh && zbc[i].key == key &&
				zbc[i].sum == sum)
			e = &zbc[i];
	if (e == NULL) {
		t = guit->bitmap->create(nw, nh, BITMAP_CLEAR);
		if (t == NULL)
			return zop_real->bitmap(c, b, x, y, w, h, bg, f);
		dp = guit->bitmap->get_buffer(t);
		ds = guit->bitmap->get_rowstride(t);
		if (dp == NULL) {
			guit->bitmap->destroy(t);
			return zop_real->bitmap(c, b, x, y, w, h, bg, f);
		}
		zfl_order(ai, &ri, &gi, &bi);
		for (r = 0; r < bh; r++)
			for (i = 0; i < bw; i++) {
				const unsigned char *q = sp + r * ss + i * 4;
				unsigned char *o = dp + (r + pad) * ds +
						(i + pad) * 4;
				unsigned int A = (q[ai] * zop_a) >> 8;
				if (zsh_on) {
					unsigned int m = bitmap_fmt.pma ? A : 255;
					o[ri] = (unsigned char) ((zsh_col & 0xff) * m / 255);
					o[gi] = (unsigned char) (((zsh_col >> 8) & 0xff) * m / 255);
					o[bi] = (unsigned char) (((zsh_col >> 16) & 0xff) * m / 255);
					o[ai] = (unsigned char) A;
					continue;
				}
				for (k = 0; k < 4; k++)
					o[k] = bitmap_fmt.pma || k == ai ?
						(unsigned char) ((q[k] * zop_a) >> 8) : q[k];
				if (zfl_on) {
					int R = o[ri], G = o[gi], B = o[bi];
					int off = bitmap_fmt.pma ? (int) A : 255;
					o[ri] = zfl_ch(zfl[0], zfl[1], zfl[2], zfl[3] / 255 * off, R, G, B);
					o[gi] = zfl_ch(zfl[4], zfl[5], zfl[6], zfl[7] / 255 * off, R, G, B);
					o[bi] = zfl_ch(zfl[8], zfl[9], zfl[10], zfl[11] / 255 * off, R, G, B);
					if (bitmap_fmt.pma) {
						if (o[ri] > A) o[ri] = A;
						if (o[gi] > A) o[gi] = A;
						if (o[bi] > A) o[bi] = A;
					}
				}
			}
		if (pad > 0) {
			/* (blurred premultiplied: a picture whose colours are
			 * not would darken at its edges, mixed with the clear
			 * black round it) */
			if (!bitmap_fmt.pma)
				for (r = 0; r < nh; r++)
					for (i = 0; i < nw; i++) {
						unsigned char *o = dp + r * ds + i * 4;
						for (k = 0; k < 4; k++)
							if (k != ai) o[k] = (unsigned char) (o[k] * o[ai] / 255);
					}
			zbl_box(dp, ds, nw, nh, (zbl_d(zbl_cur) * bw + w - 1) / w);
			if (!bitmap_fmt.pma)
				for (r = 0; r < nh; r++)
					for (i = 0; i < nw; i++) {
						unsigned char *o = dp + r * ds + i * 4;
						for (k = 0; k < 4; k++)
							if (k != ai && o[ai]) {
								unsigned int v = o[k] * 255u / o[ai];
								o[k] = (unsigned char) (v > 255 ? 255 : v);
							}
					}
		}
		guit->bitmap->set_opaque(t, false);
		guit->bitmap->modified(t);
		if ((long) nw * nh > 128L * 128) {	/* (kept only if small) */
			nserror err = zop_real->bitmap(c, t, x - pad * w / bw,
					y - pad * h / bh, w + 2 * (pad * w / bw),
					h + 2 * (pad * h / bh), bg, f);
			guit->bitmap->destroy(t);
			return err;
		}
		e = &zbc[zbc_next];
		zbc_next = (zbc_next + 1) % ZBC_N;
		if (e->t != NULL)
			guit->bitmap->destroy(e->t);
		e->src = b; e->t = t; e->bw = bw; e->bh = bh; e->pad = pad;
		e->key = key; e->sum = sum;
	}
	px = e->pad * w / bw;
	py = e->pad * h / bh;
	return zop_real->bitmap(c, e->t, x - px, y - py, w + 2 * px,
			h + 2 * py, bg, f);
}
static nserror zop_bitmap(const struct redraw_context *c, struct bitmap *b,
		int x, int y, int w, int h, colour bg, bitmap_flags_t f)
{
	/* (Zenix patch 0027) a faded copy, drawn and given back: the
	 * alpha (and with premultiplied alpha every channel) scaled */
	int bw = guit->bitmap->get_width(b), bh = guit->bitmap->get_height(b);
	int ai = 3, k, r, i;
	unsigned char *sp, *dp;
	size_t ss, ds;
	void *t;
	nserror e;
	switch (bitmap_fmt.layout) {
	case BITMAP_LAYOUT_A8R8G8B8: case BITMAP_LAYOUT_A8B8G8R8: ai = 0; break;
	case BITMAP_LAYOUT_RGBA8888: case BITMAP_LAYOUT_BGRA8888:
		ai = (*(const unsigned char *) &(const unsigned int) { 1 }) ? 0 : 3;
		break;
	case BITMAP_LAYOUT_ARGB8888: case BITMAP_LAYOUT_ABGR8888:
		ai = (*(const unsigned char *) &(const unsigned int) { 1 }) ? 3 : 0;
		break;
	default: break;
	}
	if (zop_a >= 256 && !zfl_on && !zsh_on && zbl_cur <= 0)
		return zop_real->bitmap(c, b, x, y, w, h, bg, f);
	if (zsh_on || zbl_cur > 0)		/* (patch 0038) */
		return zbl_bitmap(c, b, x, y, w, h, bg, f, ai);
	if (bw <= 0 || bh <= 0 || (long) bw * bh > 512L * 512 ||
			(t = guit->bitmap->create(bw, bh, BITMAP_NONE)) == NULL)
		return zop_real->bitmap(c, b, x, y, w, h, bg, f);
	sp = guit->bitmap->get_buffer(b);
	dp = guit->bitmap->get_buffer(t);
	ss = guit->bitmap->get_rowstride(b);
	ds = guit->bitmap->get_rowstride(t);
	if (sp == NULL || dp == NULL) {
		guit->bitmap->destroy(t);
		return zop_real->bitmap(c, b, x, y, w, h, bg, f);
	}
	for (r = 0; r < bh; r++)
		for (i = 0; i < bw * 4; i += 4) {
			for (k = 0; k < 4; k++) {
				unsigned int v = sp[r * ss + i + k];
				dp[r * ds + i + k] = bitmap_fmt.pma || k == ai ?
						(v * zop_a) >> 8 : v;
			}
			if (zfl_on) {	/* (patch 0037: the filter's matrix;
					 * premultiplied: the offset times alpha) */
				unsigned char *q = dp + r * ds + i;
				int ri, gi, bi, R, G, B, A = q[ai];
				int o = bitmap_fmt.pma ? A : 255;
				zfl_order(ai, &ri, &gi, &bi);
				R = q[ri]; G = q[gi]; B = q[bi];
				q[ri] = zfl_ch(zfl[0], zfl[1], zfl[2],
						zfl[3] / 255 * o, R, G, B);
				q[gi] = zfl_ch(zfl[4], zfl[5], zfl[6],
						zfl[7] / 255 * o, R, G, B);
				q[bi] = zfl_ch(zfl[8], zfl[9], zfl[10],
						zfl[11] / 255 * o, R, G, B);
				if (bitmap_fmt.pma) {
					if (q[ri] > A) q[ri] = A;
					if (q[gi] > A) q[gi] = A;
					if (q[bi] > A) q[bi] = A;
				}
			}
		}
	guit->bitmap->set_opaque(t, false);
	guit->bitmap->modified(t);
	e = zop_real->bitmap(c, t, x, y, w, h, bg, f);
	guit->bitmap->destroy(t);
	return e;
}
static nserror zop_text(const struct redraw_context *c,
		const plot_font_style_t *fs, int x, int y, const char *t,
		size_t n)
{
	plot_font_style_t f = *fs;
	f.foreground = zop_mix(f.foreground);
	if (zbl_cur >= 3)	/* (patch 0038: text is not blurred itself;
				 * blurred by 3 pixels or more it is a faint smear
				 * in Firefox, and left out here) */
		return NSERROR_OK;
	if (zbl_cur > 0)	/* (less: faded, an eighth a pixel) */
		f.foreground = zbl_mix(f.foreground, 256 - zbl_cur * 32);
	return zop_real->text(c, &f, x, y, t, n);
}
static nserror zop_group_start(const struct redraw_context *c, const char *n)
{ return zop_real->group_start ? zop_real->group_start(c, n) : NSERROR_OK; }
static nserror zop_group_end(const struct redraw_context *c)
{ return zop_real->group_end ? zop_real->group_end(c) : NSERROR_OK; }
static nserror zop_flush(const struct redraw_context *c)
{ return zop_real->flush ? zop_real->flush(c) : NSERROR_OK; }
static const struct plotter_table zop_plot = {
	.clip = zop_clip, .arc = zop_arc, .disc = zop_disc, .line = zop_line,
	.rectangle = zop_rect, .polygon = zop_poly, .path = zop_path,
	.bitmap = zop_bitmap, .text = zop_text, .group_start = zop_group_start,
	.group_end = zop_group_end, .flush = zop_flush, .option_knockout = false,
};
static struct box *zop_box;		/* (the box being drawn faded) */
static struct box *zfl_box;		/* (patch 0037: the box being filtered) */
static struct box *zsc_box;		/* (the box being drawn scaled) */
static struct box *zan_box;		/* (patch 0032: the box being animated) */
static float zan_op = -1;		/* (its opacity now; below 0 its own) */

/* (Zenix patch 0027) transform's rotate(): what a turned box draws (it and
 * all it holds) goes through these plotters, which turn every point about its
 * centre: fills as polygons, lines, paths (their matrix), each character of a
 * text at its turned place (upright glyphs), pictures upright at their turned
 * centres; clips are the parent's (a turned clip is not a rectangle) */
static const struct plotter_table *zro_real;
static float zro_cx, zro_cy, zro_cs = 1, zro_sn;
static struct rect zro_clip;
static struct box *zro_box;
static struct rect zol_clip;		/* (patch 0027: the page's clip, for outlines) */
static int zro_round(float v)
{ int i = (int) v; return i - (v < i) + (v - (i - (v < i)) >= 0.5f); }
static int zro_x(float x, float y)
{ return zro_round(zro_cx + (x - zro_cx) * zro_cs - (y - zro_cy) * zro_sn); }
static int zro_y(float x, float y)
{ return zro_round(zro_cy + (x - zro_cx) * zro_sn + (y - zro_cy) * zro_cs); }
static nserror zro_clipf(const struct redraw_context *c, const struct rect *r)
{ (void) r; return zro_real->clip(c, &zro_clip); }
static nserror zro_poly(const struct redraw_context *c, const plot_style_t *s,
		const int *p, unsigned int n)
{
	int *q = malloc(n * 2 * sizeof *q);
	unsigned int i;
	nserror e;
	if (q == NULL)
		return NSERROR_NOMEM;
	for (i = 0; i < n; i++) {
		q[2 * i] = zro_x(p[2 * i], p[2 * i + 1]);
		q[2 * i + 1] = zro_y(p[2 * i], p[2 * i + 1]);
	}
	e = zro_real->polygon(c, s, q, n);
	free(q);
	return e;
}
static nserror zro_line(const struct redraw_context *c, const plot_style_t *s,
		const struct rect *l)
{
	struct rect t = { zro_x(l->x0, l->y0), zro_y(l->x0, l->y0),
		zro_x(l->x1, l->y1), zro_y(l->x1, l->y1) };
	return zro_real->line(c, s, &t);
}
static nserror zro_rect(const struct redraw_context *c, const plot_style_t *s,
		const struct rect *r)
{
	int p[8] = { r->x0, r->y0, r->x1, r->y0, r->x1, r->y1, r->x0, r->y1 };
	nserror e = NSERROR_OK;
	if (s->fill_type != PLOT_OP_TYPE_NONE)
		e = zro_poly(c, s, p, 4);
	if (e == NSERROR_OK && s->stroke_type != PLOT_OP_TYPE_NONE) {
		int k;
		for (k = 0; k < 4 && e == NSERROR_OK; k++) {
			struct rect l = { p[2 * k], p[2 * k + 1],
				p[(2 * k + 2) % 8], p[(2 * k + 3) % 8] };
			e = zro_line(c, s, &l);
		}
	}
	return e;
}
static nserror zro_arc(const struct redraw_context *c, const plot_style_t *s,
		int x, int y, int r, int a1, int a2)
{ return zro_real->arc(c, s, zro_x(x, y), zro_y(x, y), r, a1, a2); }
static nserror zro_disc(const struct redraw_context *c, const plot_style_t *s,
		int x, int y, int r)
{ return zro_real->disc(c, s, zro_x(x, y), zro_y(x, y), r); }
static nserror zro_path(const struct redraw_context *c, const plot_style_t *s,
		const float *p, unsigned int n, const float t[6])
{
	float u[6];
	u[0] = zro_cs * t[0] - zro_sn * t[1];
	u[1] = zro_sn * t[0] + zro_cs * t[1];
	u[2] = zro_cs * t[2] - zro_sn * t[3];
	u[3] = zro_sn * t[2] + zro_cs * t[3];
	u[4] = zro_cx + (t[4] - zro_cx) * zro_cs - (t[5] - zro_cy) * zro_sn;
	u[5] = zro_cy + (t[4] - zro_cx) * zro_sn + (t[5] - zro_cy) * zro_cs;
	return zro_real->path(c, s, p, n, u);
}
static nserror zro_bitmap(const struct redraw_context *c, struct bitmap *b,
		int x, int y, int w, int h, colour bg, bitmap_flags_t f)
{
	float mx = x + w / 2.0f, my = y + h / 2.0f;
	return zro_real->bitmap(c, b, zro_x(mx, my) - w / 2,
			zro_y(mx, my) - h / 2, w, h, bg, f);
}
bool plot_text_turns;
static int zro_deg;
static nserror zro_text(const struct redraw_context *c,
		const plot_font_style_t *fs, int x, int y, const char *t,
		size_t n)
{
	size_t i = 0;
	int w = 0;
	nserror e = NSERROR_OK;
	float h = plot_style_fixed_to_float(fs->size) * 0.47f;	/* (0.35 em in px) */
	if (plot_text_turns) {
		/* (patch 0032) one run, turned about its baseline's start */
		plot_font_style_t f2 = *fs;
		f2.flags = (plot_font_flags_t) (f2.flags | PLOT_FONT_TURNED |
				((unsigned) zro_deg << 16));
		return zro_real->text(c, &f2, zro_x(x, y), zro_y(x, y), t, n);
	}
	while (i < n && e == NSERROR_OK) {
		size_t j = utf8_next(t, n, i);
		int cw = 0;
		guit->layout->width(fs, t + i, j - i, &cw);
		if (t[i] != ' ') {
			/* (each glyph's middle on the turned line) */
			float mx = x + w + cw / 2.0f, my = y - h;
			e = zro_real->text(c, fs, zro_x(mx, my) - cw / 2,
					zro_y(mx, my) + (int) h, t + i, j - i);
		}
		w += cw;
		i = j;
	}
	return e;
}
static nserror zro_group_start(const struct redraw_context *c, const char *n)
{ return zro_real->group_start ? zro_real->group_start(c, n) : NSERROR_OK; }
static nserror zro_group_end(const struct redraw_context *c)
{ return zro_real->group_end ? zro_real->group_end(c) : NSERROR_OK; }
static nserror zro_flush(const struct redraw_context *c)
{ return zro_real->flush ? zro_real->flush(c) : NSERROR_OK; }
static const struct plotter_table zro_plot = {
	.clip = zro_clipf, .arc = zro_arc, .disc = zro_disc, .line = zro_line,
	.rectangle = zro_rect, .polygon = zro_poly, .path = zro_path,
	.bitmap = zro_bitmap, .text = zro_text, .group_start = zro_group_start,
	.group_end = zro_group_end, .flush = zro_flush, .option_knockout = false,
};

/* (Zenix patch 0025) box-shadow, cheaply: the first outer shadow as one fill of its colour (a blur widens it by half
 * and halves its opacity), rounded as the box; inset shadows are not drawn */
static float zs_num(const char **p)
{
	float v = 0, f = 0.1f;
	bool neg = false;
	while (**p == ' ' || **p == ',') (*p)++;
	if (**p == '-') { neg = true; (*p)++; }
	while (**p >= '0' && **p <= '9') v = v * 10 + (*(*p)++ - '0');
	if (**p == '.') for ((*p)++; **p >= '0' && **p <= '9'; f /= 10) v += (*(*p)++ - '0') * f;
	return neg ? -v : v;
}

/* (Zenix patch 0027) gradients: linear-gradient() drawn as bands across its
 * direction (an angle, "to" a side or corner, 180deg by default), its stops'
 * colours (#hex, rgb(), rgba(), a few names) mixed between their places
 * (given in % or px, else spread evenly; a see-through stop mixed with what is
 * under the box); radial and conic ones as their stops' mean colour */
static float zsin_deg(float d)		/* (degrees; Bhaskara's, 0.2 %) */
{
	float x, v;
	d -= 360 * (int) (d / 360);
	if (d < 0) d += 360;
	x = d > 180 ? d - 180 : d;
	v = x * (180 - x);
	v = 4 * v / (40500 - v);
	return d > 180 ? -v : v;
}
static bool zg_colour(const char **pp, unsigned *rgb, int *alpha)
{
	static const struct { const char *n; unsigned c; } nm[] = {
		{ "transparent", 0 }, { "white", 0xffffff }, { "black", 0 },
		{ "red", 0xff0000 }, { "green", 0x008000 }, { "blue", 0x0000ff },
		{ "gray", 0x808080 }, { "grey", 0x808080 }, { "silver", 0xc0c0c0 },
		{ "orange", 0xffa500 }, { "yellow", 0xffff00 }, { "purple", 0x800080 },
		{ "navy", 0x000080 }, { "teal", 0x008080 }, { "pink", 0xffc0cb } };
	const char *p = *pp;
	unsigned k;
	*alpha = 255;
	if (*p == '#') {
		unsigned v = 0, n = 0;
		for (p++; (*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'f'); p++, n++)
			v = v * 16 + (*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
		if (n == 3 || n == 4) {
			if (n == 4) { *alpha = (v & 15) * 17; v >>= 4; }
			*rgb = ((v >> 8) & 15) * 0x110000 | ((v >> 4) & 15) * 0x1100 | (v & 15) * 0x11;
		} else if (n == 6 || n == 8) {
			if (n == 8) { *alpha = v & 255; v >>= 8; }
			*rgb = v;
		} else
			return false;
		*pp = p;
		return true;
	}
	if (!strncasecmp(p, "rgb", 3)) {
		float c[4] = { 0, 0, 0, 1 };
		if ((p = strchr(p, '(')) == NULL)
			return false;
		p++;
		for (k = 0; k < 4 && *p && *p != ')'; k++) {
			while (*p == ' ' || *p == ',' || *p == '/') p++;
			c[k] = zs_num(&p);
			if (*p == '%') { c[k] = k < 3 ? c[k] * 2.55f : c[k] / 100; p++; }
		}
		if (*p == ')') p++;
		*rgb = (unsigned) c[0] << 16 | (unsigned) c[1] << 8 | (unsigned) c[2];
		*alpha = (int) (c[3] * 255 + 0.5f);
		*pp = p;
		return true;
	}
	for (k = 0; k < sizeof nm / sizeof nm[0]; k++)
		if (!strncasecmp(p, nm[k].n, strlen(nm[k].n))) {
			*rgb = nm[k].c;
			*alpha = k == 0 ? 0 : 255;
			*pp = p + strlen(nm[k].n);
			return true;
		}
	return false;
}
static colour zg_mix(unsigned rgb, int alpha, colour under)
{
	unsigned r = 0;
	int k;
	for (k = 0; k < 3; k++) {		/* (NetSurf's colour is 0xBBGGRR) */
		int c = (rgb >> (16 - 8 * k)) & 255, u = (under >> (8 * k)) & 255;
		r |= (unsigned) ((u + (c - u) * alpha / 255) & 255) << (8 * k);
	}
	return r;
}
#define ZG_STOPS 16
static int zgradient(const struct redraw_context *ctx, struct box *box,
		int x0, int y0, int x1, int y1, const struct rect *r,
		colour *bg)
{
	lwc_string *l = css_computed_zx(box->style, CSS_ZX_BACKGROUND_GRADIENT);
	const char *p = l ? lwc_string_data(l) : NULL, *g;
	float ang = 180, pos[ZG_STOPS], dx, dy, len, cx, cy, big;
	unsigned rgb[ZG_STOPS];
	int al[ZG_STOPS], n = 0, k, bands, i, depth = 0;
	bool linear;
	colour under = *bg, mid = under;
	struct rect cr;
	plot_style_t ps = { .fill_type = PLOT_OP_TYPE_SOLID };

	if (p == NULL || (g = strstr(p, "gradient(")) == NULL ||
			x1 <= x0 || y1 <= y0)
		return 0;
	linear = g - p >= 6 && !strncmp(g - 7, "linear-", 7);
	p = g + 9;
	while (*p == ' ') p++;
	if (linear && !strncmp(p, "to ", 3)) {
		bool t = strstr(p, "top") != NULL && strstr(p, "top") < strchr(p, ',');
		bool bo = strstr(p, "bottom") != NULL && strstr(p, "bottom") < strchr(p, ',');
		bool le = strstr(p, "left") != NULL && strstr(p, "left") < strchr(p, ',');
		bool ri = strstr(p, "right") != NULL && strstr(p, "right") < strchr(p, ',');
		ang = t ? (le ? 315 : ri ? 45 : 0) : bo ? (le ? 225 : ri ? 135 : 180) :
				le ? 270 : 90;
		p = strchr(p, ',');
	} else if (linear && ((*p >= '0' && *p <= '9') || *p == '-' || *p == '.')) {
		const char *q = p;
		float v = zs_num(&q);
		if (!strncmp(q, "deg", 3) || !strncmp(q, "turn", 4) || !strncmp(q, "rad", 3)) {
			ang = q[0] == 't' ? v * 360 : q[0] == 'r' ? v * 57.29578f : v;
			p = strchr(q, ',');
		}
	} else if (!linear) {
		/* (radial, conic: their shape and place skipped) */
		const char *q = p;
		unsigned c0;
		int a0;
		if (!zg_colour(&q, &c0, &a0))
			p = strchr(p, ',');
	}
	if (p != NULL && *p == ',')
		p++;
	/* the stops */
	while (p != NULL && *p && n < ZG_STOPS) {
		while (*p == ' ' || *p == ',') p++;
		if (*p == ')' || *p == 0)
			break;
		if (!zg_colour(&p, &rgb[n], &al[n])) {
			/* (a stop we cannot read: skip to the next) */
			for (depth = 0; *p && !(depth == 0 && (*p == ',' || *p == ')')); p++)
				depth += *p == '(' ? 1 : *p == ')' ? -1 : 0;
			continue;
		}
		pos[n] = -1;
		while (*p == ' ') p++;
		if ((*p >= '0' && *p <= '9') || *p == '-' || *p == '.') {
			float v = zs_num(&p);
			pos[n] = *p == '%' ? v / 100 : -2 - v;	/* (px: later) */
			while (*p && *p != ',' && *p != ')') p++;
		}
		n++;
	}
	if (n == 0)
		return 0;
	dx = zsin_deg(ang);
	dy = -zsin_deg(ang + 90 >= 360 ? ang - 270 : ang + 90);
	len = (x1 - x0) * (dx < 0 ? -dx : dx) + (y1 - y0) * (dy < 0 ? -dy : dy);
	if (len < 1)
		len = 1;
	for (k = 0; k < n; k++)			/* (px places, then the gaps) */
		if (pos[k] <= -2)
			pos[k] = (-2 - pos[k]) / len;
	if (pos[0] < 0) pos[0] = 0;
	if (pos[n - 1] < 0) pos[n - 1] = 1;
	for (k = 1; k < n; k++) {
		if (pos[k] >= 0) {
			if (pos[k] < pos[k - 1]) pos[k] = pos[k - 1];
			continue;
		}
		for (i = k; pos[i] < 0; i++)
			;
		for (; k < i; k++)
			pos[k] = pos[k - 1] + (pos[i] - pos[k - 1]) / (i - k + 1);
	}
	if (!linear || n == 1) {
		unsigned sr = 0, sg = 0, sb = 0, m = 0;
		for (k = 0; k < n; k++)
			if (al[k] >= 128) {
				sr += rgb[k] >> 16; sg += (rgb[k] >> 8) & 255; sb += rgb[k] & 255; m++;
			}
		if (m == 0)
			return 0;
		ps.fill_colour = zg_mix((sr / m) << 16 | (sg / m) << 8 | sb / m, 255, under);
		cr.x0 = x0; cr.y0 = y0; cr.x1 = x1; cr.y1 = y1;
		*bg = ps.fill_colour;
		if (cr.x0 < r->x0) cr.x0 = r->x0;
		if (cr.y0 < r->y0) cr.y0 = r->y0;
		if (cr.x1 > r->x1) cr.x1 = r->x1;
		if (cr.y1 > r->y1) cr.y1 = r->y1;
		if (cr.x1 <= cr.x0 || cr.y1 <= cr.y0)
			return 1;
		return ctx->plot->rectangle(ctx, &ps, &cr) == NSERROR_OK ? 1 : -1;
	}
	cr.x0 = x0 > r->x0 ? x0 : r->x0;
	cr.y0 = y0 > r->y0 ? y0 : r->y0;
	cr.x1 = x1 < r->x1 ? x1 : r->x1;
	cr.y1 = y1 < r->y1 ? y1 : r->y1;
	if (cr.x1 <= cr.x0 || cr.y1 <= cr.y0)
		return 1;
	if (ctx->plot->clip(ctx, &cr) != NSERROR_OK)
		return -1;
	cx = (x0 + x1) / 2.0f;
	cy = (y0 + y1) / 2.0f;
	big = (x1 - x0) + (y1 - y0);
	bands = (int) (len / 3);
	if (bands < 2) bands = 2;
	if (bands > 48) bands = 48;
	for (i = 0; i < bands; i++) {
		float t0 = (float) i / bands, t1 = (float) (i + 1) / bands + 1.5f / len;
		float tm = (i + 0.5f) / bands, f;
		int pt[8], c3 = 0, a;
		unsigned c = 0;
		for (k = 0; k + 1 < n && pos[k + 1] < tm; k++)
			;
		if (k + 1 >= n || tm <= pos[0]) {
			k = tm <= pos[0] ? 0 : n - 1;
			c = rgb[k];
			a = al[k];
		} else {
			f = pos[k + 1] > pos[k] ? (tm - pos[k]) / (pos[k + 1] - pos[k]) : 1;
			for (c3 = 16; c3 >= 0; c3 -= 8) {
				int u = (rgb[k] >> c3) & 255, v = (rgb[k + 1] >> c3) & 255;
				c |= (unsigned) (u + (v - u) * f) << c3;
			}
			a = (int) (al[k] + (al[k + 1] - al[k]) * f);
		}
		ps.fill_colour = zg_mix(c, a, under);
		if (i == bands / 2)
			mid = ps.fill_colour;
		{
			float ax = cx + dx * (t0 - 0.5f) * len, ay = cy + dy * (t0 - 0.5f) * len;
			float bx = cx + dx * (t1 - 0.5f) * len, by = cy + dy * (t1 - 0.5f) * len;
			pt[0] = (int) (ax - dy * big); pt[1] = (int) (ay + dx * big);
			pt[2] = (int) (ax + dy * big); pt[3] = (int) (ay - dx * big);
			pt[4] = (int) (bx + dy * big); pt[5] = (int) (by - dx * big);
			pt[6] = (int) (bx - dy * big); pt[7] = (int) (by + dx * big);
		}
		if (ctx->plot->polygon(ctx, &ps, pt, 4) != NSERROR_OK)
			return -1;
	}
	*bg = mid;
	return ctx->plot->clip(ctx, r) == NSERROR_OK ? 1 : -1;
}

static bool zshadow(const struct redraw_context *ctx, struct box *box, const css_unit_ctx *uc, float scale,
		int x0, int y0, int x1, int y1, colour under, const struct rect *clip)
{
	lwc_string *l = css_computed_zx(box->style, CSS_ZX_BOX_SHADOW);
	const char *p = l ? lwc_string_data(l) : NULL;
	float len[4] = { 0, 0, 0, 0 };
	int nl = 0, r[4];
	unsigned rgb = 0, alpha = 64;           /* (no colour: black at a quarter) */
	if (p == NULL || !strncmp(p, "none", 4) || strstr(p, "inset"))
		return true;
	while (*p && *p != ',') {
		while (*p == ' ') p++;
		if ((*p >= '0' && *p <= '9') || *p == '-' || *p == '.') {
			const char *q = p;
			float v = zs_num(&p);
			css_unit u = CSS_UNIT_PX;
			if (!strncmp(p, "rem", 3)) u = CSS_UNIT_REM;
			else if (!strncmp(p, "em", 2)) u = CSS_UNIT_EM;
			if (nl < 4)
				len[nl++] = u == CSS_UNIT_PX ? v : FIXTOFLT(css_unit_len2device_px(box->style, uc,
						FLTTOFIX(v), u));
			while ((*p >= 'a' && *p <= 'z')) p++;
			if (p == q) p++;
		} else if (*p == '#') {
			unsigned v = 0;
			int n = 0;
			for (p++; (*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'f'); p++, n++)
				v = v * 16 + (*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
			if (n == 3) rgb = ((v >> 8) & 15) * 0x110000 | ((v >> 4) & 15) * 0x1100 | (v & 15) * 0x11;
			else if (n == 6) rgb = v;
			else if (n == 8) { rgb = v >> 8; alpha = v & 255; }
			if (n != 8) alpha = 255;
		} else if (!strncmp(p, "rgb", 3)) {
			float c[4] = { 0, 0, 0, 1 };
			p = strchr(p, '(');
			if (p == NULL) break;
			p++;
			for (int k = 0; k < 4 && *p && *p != ')'; k++) {
				while (*p == ' ' || *p == ',' || *p == '/') p++;
				c[k] = zs_num(&p);
				if (*p == '%') { c[k] = k < 3 ? c[k] * 2.55f : c[k] / 100; p++; }
			}
			rgb = (unsigned)c[0] << 16 | (unsigned)c[1] << 8 | (unsigned)c[2];
			alpha = (unsigned)(c[3] * 255);
			if (*p == ')') p++;
		} else {
			if (!strncmp(p, "black", 5)) { rgb = 0; alpha = 255; }
			else if (!strncmp(p, "white", 5)) { rgb = 0xffffff; alpha = 255; }
			while (*p && *p != ' ' && *p != ',') p++;
		}
	}
	if (nl < 2 || alpha == 0)
		return true;
	float blur = nl > 2 ? len[2] : 0, spread = nl > 3 ? len[3] : 0;
	int dx = (int)(len[0] * scale), dy = (int)(len[1] * scale), e = (int)((spread + blur / 2) * scale);
	if (blur > 0) alpha /= 2;
	int w = box->padding[LEFT] + box->width + box->padding[RIGHT] +
		box->border[LEFT].width + box->border[RIGHT].width;
	for (int i = 0; i < 4; i++)
		r[i] = (int)(zr_len(box, uc, CSS_ZX_BORDER_TOP_LEFT_RADIUS + i, w) * scale) + e;
	/* (mixed with what is under the box, so no front end needs to blend: NetSurf's colours are 0x00BBGGRR) */
	unsigned ur = under & 0xff, ug = (under >> 8) & 0xff, ub = (under >> 16) & 0xff;
	unsigned sr = (rgb >> 16) & 0xff, sg = (rgb >> 8) & 0xff, sb = rgb & 0xff;
	colour c = ((sr * alpha + ur * (255 - alpha)) / 255) | ((sg * alpha + ug * (255 - alpha)) / 255) << 8 |
		((sb * alpha + ub * (255 - alpha)) / 255) << 16;
	{
		/* (Zenix patch 0032) a box without a background of its own
		 * shows no shadow through it: drawn outside its border box
		 * only, in four strips */
		css_color bc = 0;
		int sx0 = x0 + dx - e, sy0 = y0 + dy - e, sx1 = x1 + dx + e, sy1 = y1 + dy + e, k;
		if (css_computed_background_color(box->style, &bc) == CSS_BACKGROUND_COLOR_COLOR &&
				(bc >> 24) == 0xff && css_computed_zx(box->style,
				CSS_ZX_BACKGROUND_GRADIENT) == NULL)
			return zr_fill(ctx, sx0, sy0, sx1, sy1, r, c);
		{
			struct rect st[4] = { { sx0, sy0, sx1, y0 }, { sx0, y1, sx1, sy1 },
				{ sx0, y0, x0, y1 }, { x1, y0, sx1, y1 } };
			for (k = 0; k < 4; k++) {
				struct rect q = st[k];
				if (q.x0 < clip->x0) q.x0 = clip->x0;
				if (q.y0 < clip->y0) q.y0 = clip->y0;
				if (q.x1 > clip->x1) q.x1 = clip->x1;
				if (q.y1 > clip->y1) q.y1 = clip->y1;
				if (q.x1 <= q.x0 || q.y1 <= q.y0)
					continue;
				if (ctx->plot->clip(ctx, &q) != NSERROR_OK ||
						!zr_fill(ctx, sx0, sy0, sx1, sy1, r, c))
					return false;
			}
			return ctx->plot->clip(ctx, clip) == NSERROR_OK;
		}
	}
}

/* a box drawn with rounded corners: 1 its background drawn, 2 its borders, 0 none, -1 failure */
static int zround(const struct redraw_context *ctx, struct box *box, const css_unit_ctx *uc, float scale,
		int x0, int y0, int x1, int y1, const int bw[4], colour *bg)
{
	const struct box_border *bd = box->border;
	css_color c = 0;
	int r[4], any = 0;
	if (!box->parent || box->background || !(box->type == BOX_BLOCK || box->type == BOX_FLEX ||
			box->type == BOX_INLINE_BLOCK || box->type == BOX_INLINE_FLEX || box->type == BOX_TABLE_CELL))
		return 0;
	int w = box->padding[LEFT] + box->width + box->padding[RIGHT] + bd[LEFT].width + bd[RIGHT].width;
	for (int i = 0; i < 4; i++) {
		r[i] = (int)(zr_len(box, uc, CSS_ZX_BORDER_TOP_LEFT_RADIUS + i, w) * scale);
		any |= r[i] > 0;
	}
	if (!any)
		return 0;
	bool ring = bd && bw[0] > 0 && bw[0] == bw[1] && bw[0] == bw[2] && bw[0] == bw[3];
	for (int i = 0; ring && i < 4; i++)
		if (bd[i].style != CSS_BORDER_STYLE_SOLID || bd[i].c != bd[0].c)
			ring = false;
	css_computed_background_color(box->style, &c);
	if (!nscss_color_is_transparent(c)) {
		if (ring) {
			int ri[4];
			for (int i = 0; i < 4; i++) ri[i] = r[i] - bw[0];
			if (!zr_fill(ctx, x0, y0, x1, y1, r, nscss_color_to_ns(bd[0].c)) ||
					!zr_fill(ctx, x0 + bw[0], y0 + bw[0], x1 - bw[0], y1 - bw[0], ri,
					nscss_color_to_ns(c)))
				return -1;
		} else if (!zr_fill(ctx, x0, y0, x1, y1, r, nscss_color_to_ns(c)))
			return -1;
		*bg = nscss_color_to_ns(c);
		return ring ? 3 : 1;
	}
	if (ring)
		return zr_ring(ctx, x0, y0, x1, y1, r, bw[0], nscss_color_to_ns(bd[0].c)) ? 2 : -1;
	return 0;
}

/**
 * Determine if a box has a background that needs drawing
 *
 * \param box  Box to consider
 * \return True if box has a background, false otherwise.
 */
static bool html_redraw_box_has_background(struct box *box)
{
	if (box->background != NULL)
		return true;

	if (box->style != NULL) {
		css_color colour;

		css_computed_background_color(box->style, &colour);

		if (nscss_color_is_transparent(colour) == false)
			return true;
	}

	return false;
}

/**
 * Find the background box for a box
 *
 * \param box  Box to find background box for
 * \return Pointer to background box, or NULL if there is none
 */
static struct box *html_redraw_find_bg_box(struct box *box)
{
	/* Thanks to backwards compatibility, CSS defines the following:
	 *
	 * + If the box is for the root element and it has a background,
	 *   use that (and then process the body box with no special case)
	 * + If the box is for the root element and it has no background,
	 *   then use the background (if any) from the body element as if
	 *   it were specified on the root. Then, when the box for the body
	 *   element is processed, ignore the background.
	 * + For any other box, just use its own styling.
	 */
	if (box->parent == NULL) {
		/* Root box */
		if (html_redraw_box_has_background(box))
			return box;

		/* No background on root box: consider body box, if any */
		if (box->children != NULL) {
			if (html_redraw_box_has_background(box->children))
				return box->children;
		}
	} else if (box->parent != NULL && box->parent->parent == NULL) {
		/* Body box: only render background if root has its own */
		if (html_redraw_box_has_background(box) &&
				html_redraw_box_has_background(box->parent))
			return box;
	} else {
		/* Any other box */
		if (html_redraw_box_has_background(box))
			return box;
	}

	return NULL;
}

/**
 * Redraw a short text string, complete with highlighting
 * (for selection/search)
 *
 * \param utf8_text pointer to UTF-8 text string
 * \param utf8_len  length of string, in bytes
 * \param offset    byte offset within textual representation
 * \param space     width of space that follows string (0 = no space)
 * \param fstyle    text style to use (pass text size unscaled)
 * \param x         x ordinate at which to plot text
 * \param y         y ordinate at which to plot text
 * \param clip      pointer to current clip rectangle
 * \param height    height of text string
 * \param scale     current display scale (1.0 = 100%)
 * \param excluded  exclude this text string from the selection
 * \param c         Content being redrawn.
 * \param sel       Selection context
 * \param search    Search context
 * \param ctx	    current redraw context
 * \return true iff successful and redraw should proceed
 */

/**
 * (Zenix) Where a text's baseline is in a box of a height, in unscaled pixels
 * from its top: half the leading above the font's ascent, as CSS puts it, with
 * the Go family's ascent and descent (1935 and 432 of 2048) rounded up as
 * layout.c's normal line height has them; upstream put it at 0.75 of the
 * height, so text sat low in tall lines (a 40-pixel line of 14-pixel text:
 * 30, not 26).
 */
static int zbaseline(int height, const plot_font_style_t *fs)
{
	int32_t em = fs->size * 4 / 3;		/* (pixels, 10 bits of fraction) */
	int32_t a, d;
	if (em > INTTOFIX(1000) || em < 0)
		em = INTTOFIX(1000);
	a = ((em * 1935 / 32) + 512) / 1024;
	d = ((em * 432 / 32) + 512) / 1024;
	a = (a + 63) / 64;
	d = (d + 63) / 64;
	return (height - a - d) / 2 + a;
}

static bool
text_redraw(const char *utf8_text,
	    size_t utf8_len,
	    size_t offset,
	    int space,
	    const plot_font_style_t *fstyle,
	    int x,
	    int y,
	    const struct rect *clip,
	    int height,
	    float scale,
	    bool excluded,
	    struct content *c,
	    const struct selection *sel,
	    const struct redraw_context *ctx)
{
	bool highlighted = false;
	plot_font_style_t plot_fstyle = *fstyle;
	nserror res;

	/* Need scaled text size to pass to plotters */
	plot_fstyle.size *= scale;
	plot_fstyle.letter_spacing *= scale;	/* (Zenix patch 0025) */
	plot_fstyle.word_spacing *= scale;

	/* is this box part of a selection? */
	if (!excluded && ctx->interactive == true) {
		unsigned len = utf8_len + (space ? 1 : 0);
		unsigned start_idx;
		unsigned end_idx;

		/* first try the browser window's current selection */
		if (selection_highlighted(sel,
					  offset,
					  offset + len,
					  &start_idx,
					  &end_idx)) {
			highlighted = true;
		}

		/* what about the current search operation, if any? */
		if (!highlighted &&
		    (c->textsearch.context != NULL) &&
		    content_textsearch_ishighlighted(c->textsearch.context,
						     offset,
						     offset + len,
						     &start_idx,
						     &end_idx)) {
			highlighted = true;
		}

		/* \todo make search terms visible within selected text */
		if (highlighted) {
			struct rect r;
			unsigned endtxt_idx = end_idx;
			bool clip_changed = false;
			bool text_visible = true;
			int startx, endx;
			plot_style_t pstyle_fill_hback = *plot_style_fill_white;
			plot_font_style_t fstyle_hback = plot_fstyle;

			if (end_idx > utf8_len) {
				/* adjust for trailing space, not present in
				 * utf8_text */
				assert(end_idx == utf8_len + 1);
				endtxt_idx = utf8_len;
			}

			res = guit->layout->width(fstyle,
						  utf8_text, start_idx,
						  &startx);
			if (res != NSERROR_OK) {
				startx = 0;
			}

			res = guit->layout->width(fstyle,
						  utf8_text, endtxt_idx,
						  &endx);
			if (res != NSERROR_OK) {
				endx = 0;
			}

			/* is there a trailing space that should be highlighted
			 * as well? */
			if (end_idx > utf8_len) {
					endx += space;
			}

			if (scale != 1.0) {
				startx *= scale;
				endx *= scale;
			}

			/* draw any text preceding highlighted portion */
			if ((start_idx > 0) &&
			    (ctx->plot->text(ctx,
					     &plot_fstyle,
					     x,
					     y + (int)(zbaseline(height, fstyle) * scale),
					     utf8_text,
					     start_idx) != NSERROR_OK))
				return false;

			pstyle_fill_hback.fill_colour = fstyle->foreground;

			/* highlighted portion */
			r.x0 = x + startx;
			r.y0 = y;
			r.x1 = x + endx;
			r.y1 = y + height * scale;
			res = ctx->plot->rectangle(ctx, &pstyle_fill_hback, &r);
			if (res != NSERROR_OK) {
				return false;
			}

			if (start_idx > 0) {
				int px0 = max(x + startx, clip->x0);
				int px1 = min(x + endx, clip->x1);

				if (px0 < px1) {
					r.x0 = px0;
					r.y0 = clip->y0;
					r.x1 = px1;
					r.y1 = clip->y1;
					res = ctx->plot->clip(ctx, &r);
					if (res != NSERROR_OK) {
						return false;
					}

					clip_changed = true;
				} else {
					text_visible = false;
				}
			}

			fstyle_hback.background =
				pstyle_fill_hback.fill_colour;
			fstyle_hback.foreground = colour_to_bw_furthest(
				pstyle_fill_hback.fill_colour);

			if (text_visible &&
			    (ctx->plot->text(ctx,
					     &fstyle_hback,
					     x,
					     y + (int)(zbaseline(height, fstyle) * scale),
					     utf8_text,
					     endtxt_idx) != NSERROR_OK)) {
				return false;
			}

			/* draw any text succeeding highlighted portion */
			if (endtxt_idx < utf8_len) {
				int px0 = max(x + endx, clip->x0);
				if (px0 < clip->x1) {

					r.x0 = px0;
					r.y0 = clip->y0;
					r.x1 = clip->x1;
					r.y1 = clip->y1;
					res = ctx->plot->clip(ctx, &r);
					if (res != NSERROR_OK) {
						return false;
					}

					clip_changed = true;

					res = ctx->plot->text(ctx,
							      &plot_fstyle,
							      x,
							      y + (int)(zbaseline(height, fstyle) * scale),
							      utf8_text,
							      utf8_len);
					if (res != NSERROR_OK) {
						return false;
					}
				}
			}

			if (clip_changed &&
			    (ctx->plot->clip(ctx, clip) != NSERROR_OK)) {
				return false;
			}
		}
	}

	if (!highlighted) {
		res = ctx->plot->text(ctx,
				      &plot_fstyle,
				      x,
				      y + (int)(zbaseline(height, fstyle) * scale),
				      utf8_text,
				      utf8_len);
		if (res != NSERROR_OK) {
			return false;
		}
	}
	return true;
}


/**
 * Plot a checkbox.
 *
 * \param  x	     left coordinate
 * \param  y	     top coordinate
 * \param  width     dimensions of checkbox
 * \param  height    dimensions of checkbox
 * \param  selected  the checkbox is selected
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 */

static bool html_redraw_checkbox(int x, int y, int width, int height,
		bool selected, const struct redraw_context *ctx)
{
	double z;
	nserror res;
	struct rect rect;

	z = width * 0.15;
	if (z == 0) {
		z = 1;
	}

	rect.x0 = x;
	rect.y0 = y ;
	rect.x1 = x + width;
	rect.y1 = y + height;
	res = ctx->plot->rectangle(ctx, plot_style_fill_wbasec, &rect);
	if (res != NSERROR_OK) {
		return false;
	}

	/* dark line across top */
	rect.y1 = y;
	res = ctx->plot->line(ctx, plot_style_stroke_darkwbasec, &rect);
	if (res != NSERROR_OK) {
		return false;
	}

	/* dark line across left */
	rect.x1 = x;
	rect.y1 = y + height;
	res = ctx->plot->line(ctx, plot_style_stroke_darkwbasec, &rect);
	if (res != NSERROR_OK) {
		return false;
	}

	/* light line across right */
	rect.x0 = x + width;
	rect.x1 = x + width;
	res = ctx->plot->line(ctx, plot_style_stroke_lightwbasec, &rect);
	if (res != NSERROR_OK) {
		return false;
	}

	/* light line across bottom */
	rect.x0 = x;
	rect.y0 = y + height;
	res = ctx->plot->line(ctx, plot_style_stroke_lightwbasec, &rect);
	if (res != NSERROR_OK) {
		return false;
	}

	if (selected) {
		if (width < 12 || height < 12) {
			/* render a solid box instead of a tick */
			rect.x0 = x + z + z;
			rect.y0 = y + z + z;
			rect.x1 = x + width - z;
			rect.y1 = y + height - z;
			res = ctx->plot->rectangle(ctx, plot_style_fill_wblobc, &rect);
			if (res != NSERROR_OK) {
				return false;
			}
		} else {
			/* render a tick, as it'll fit comfortably */
			rect.x0 = x + width - z;
			rect.y0 = y + z;
			rect.x1 = x + (z * 3);
			rect.y1 = y + height - z;
			res = ctx->plot->line(ctx, plot_style_stroke_wblobc, &rect);
			if (res != NSERROR_OK) {
				return false;
			}

			rect.x0 = x + (z * 3);
			rect.y0 = y + height - z;
			rect.x1 = x + z + z;
			rect.y1 = y + (height / 2);
			res = ctx->plot->line(ctx, plot_style_stroke_wblobc, &rect);
			if (res != NSERROR_OK) {
				return false;
			}
		}
	}
	return true;
}


/**
 * Plot a radio icon.
 *
 * \param  x	     left coordinate
 * \param  y	     top coordinate
 * \param  width     dimensions of radio icon
 * \param  height    dimensions of radio icon
 * \param  selected  the radio icon is selected
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 */
static bool html_redraw_radio(int x, int y, int width, int height,
		bool selected, const struct redraw_context *ctx)
{
	nserror res;

	/* plot background of radio button */
	res = ctx->plot->disc(ctx,
			      plot_style_fill_wbasec,
			      x + width * 0.5,
			      y + height * 0.5,
			      width * 0.5 - 1);
	if (res != NSERROR_OK) {
		return false;
	}

	/* plot dark arc */
	res = ctx->plot->arc(ctx,
			     plot_style_fill_darkwbasec,
			     x + width * 0.5,
			     y + height * 0.5,
			     width * 0.5 - 1,
			     45,
			     225);
	if (res != NSERROR_OK) {
		return false;
	}

	/* plot light arc */
	res = ctx->plot->arc(ctx,
			     plot_style_fill_lightwbasec,
			     x + width * 0.5,
			     y + height * 0.5,
			     width * 0.5 - 1,
			     225,
			     45);
	if (res != NSERROR_OK) {
		return false;
	}

	if (selected) {
		/* plot selection blob */
		res = ctx->plot->disc(ctx,
				      plot_style_fill_wblobc,
				      x + width * 0.5,
				      y + height * 0.5,
				      width * 0.3 - 1);
		if (res != NSERROR_OK) {
			return false;
		}
	}

	return true;
}


/**
 * Plot a file upload input.
 *
 * \param  x	     left coordinate
 * \param  y	     top coordinate
 * \param  width     dimensions of input
 * \param  height    dimensions of input
 * \param  box	     box of input
 * \param  scale     scale for redraw
 * \param  background_colour  current background colour
 * \param  unit_len_ctx   Length conversion context
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 */

static bool html_redraw_file(int x, int y, int width, int height,
		struct box *box, float scale, colour background_colour,
		const css_unit_ctx *unit_len_ctx,
		const struct redraw_context *ctx)
{
	int text_width;
	const char *text;
	size_t length;
	plot_font_style_t fstyle;
	nserror res;

	font_plot_style_from_css(unit_len_ctx, box->style, &fstyle);
	fstyle.background = background_colour;

	if (box->gadget->value) {
		text = box->gadget->value;
	} else {
		text = messages_get("Form_Drop");
	}
	length = strlen(text);

	res = guit->layout->width(&fstyle, text, length, &text_width);
	if (res != NSERROR_OK) {
		return false;
	}
	text_width *= scale;
	if (width < text_width + 8) {
		x = x + width - text_width - 4;
	} else {
		x = x + 4;
	}

	res = ctx->plot->text(ctx, &fstyle, x, y + height * 0.75, text, length);
	if (res != NSERROR_OK) {
		return false;
	}
	return true;
}


/**
 * Plot background images.
 *
 * The reason for the presence of \a background is the backwards compatibility
 * mess that is backgrounds on &lt;body&gt;. The background will be drawn relative
 * to \a box, using the background information contained within \a background.
 *
 * \param  x	  coordinate of box
 * \param  y	  coordinate of box
 * \param  box	  box to draw background image of
 * \param  scale  scale for redraw
 * \param  clip   current clip rectangle
 * \param  background_colour  current background colour
 * \param  background  box containing background details (usually \a box)
 * \param  unit_len_ctx  Length conversion context
 * \param  ctx      current redraw context
 * \return true if successful, false otherwise
 */

/* (Zenix patch 0031) background-size: a picture's size (*iw, *ih, its own
 * on entry) for an area of aw x ah: cover, contain, one or two lengths or
 * percentages of the area, auto keeping the picture's ratio */
static float zbg_word(const char **p, const css_computed_style *st,
		const css_unit_ctx *uc, int base, bool *aut)
{
	const char *q;
	float v;
	*aut = false;
	while (**p == ' ') (*p)++;
	if (!strncmp(*p, "auto", 4)) {
		*aut = true;
		*p += 4;
		return 0;
	}
	q = *p;
	v = zs_num(p);
	if (*p == q) {
		*aut = true;
		while (**p && **p != ' ') (*p)++;
		return 0;
	}
	if (**p == '%') {
		(*p)++;
		return v * base / 100;
	}
	if (!strncmp(*p, "em", 2) || !strncmp(*p, "rem", 3)) {
		css_unit u = **p == 'r' ? CSS_UNIT_REM : CSS_UNIT_EM;
		v = FIXTOFLT(css_unit_len2device_px(st, uc, FLTTOFIX(v), u));
	}
	while (**p && **p != ' ') (*p)++;
	return v;
}
static void zbg_size(const css_computed_style *st, const css_unit_ctx *uc,
		int aw, int ah, int *iw, int *ih)
{
	lwc_string *l = css_computed_zx(st, CSS_ZX_BACKGROUND_SIZE);
	const char *p = l ? lwc_string_data(l) : NULL;
	float w, h, k;
	bool aw_, ah_;
	if (p == NULL || *iw <= 0 || *ih <= 0 || (!strncmp(p, "auto", 4) && p[4] == 0))
		return;
	if (!strncmp(p, "cover", 5) || !strncmp(p, "contain", 7)) {
		float kx = (float) aw / *iw, ky = (float) ah / *ih;
		k = p[1] == 'o' && p[2] == 'v' ? (kx > ky ? kx : ky) : (kx < ky ? kx : ky);
		*iw = (int) (*iw * k + 0.5f);
		*ih = (int) (*ih * k + 0.5f);
		return;
	}
	w = zbg_word(&p, st, uc, aw, &aw_);
	h = zbg_word(&p, st, uc, ah, &ah_);
	if (aw_ && ah_)
		return;
	if (ah_) h = w * *ih / *iw;
	else if (aw_) w = h * *iw / *ih;
	*iw = (int) (w + 0.5f) > 0 ? (int) (w + 0.5f) : 1;
	*ih = (int) (h + 0.5f) > 0 ? (int) (h + 0.5f) : 1;
}

static bool html_redraw_background(int x, int y, struct box *box, float scale,
		const struct rect *clip, colour *background_colour,
		struct box *background,
		const css_unit_ctx *unit_len_ctx,
		const struct redraw_context *ctx)
{
	bool repeat_x = false;
	bool repeat_y = false;
	bool plot_colour = true;
	bool plot_content;
	bool clip_to_children = false;
	struct box *clip_box = box;
	int ox = x, oy = y;
	int width, height, zbg_iw = 0, zbg_ih = 0;
	css_fixed hpos = 0, vpos = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;
	struct box *parent;
	struct rect r = *clip;
	css_color bgcol;
	plot_style_t pstyle_fill_bg = {
		.fill_type = PLOT_OP_TYPE_SOLID,
		.fill_colour = *background_colour,
	};
	nserror res;

	if (ctx->background_images == false)
		return true;

	plot_content = (background->background != NULL);

	if (plot_content) {
		if (!box->parent) {
			/* Root element, special case:
			 * background origin calc. is based on margin box */
			x -= box->margin[LEFT] * scale;
			y -= box->margin[TOP] * scale;
			width = box->margin[LEFT] + box->padding[LEFT] +
					box->width + box->padding[RIGHT] +
					box->margin[RIGHT];
			height = box->margin[TOP] + box->padding[TOP] +
					box->height + box->padding[BOTTOM] +
					box->margin[BOTTOM];
		} else {
			width = box->padding[LEFT] + box->width +
					box->padding[RIGHT];
			height = box->padding[TOP] + box->height +
					box->padding[BOTTOM];
		}
		/* handle background-repeat */
		switch (css_computed_background_repeat(background->style)) {
		case CSS_BACKGROUND_REPEAT_REPEAT:
			repeat_x = repeat_y = true;
			/* optimisation: only plot the colour if
			 * bitmap is not opaque */
			plot_colour = !content_get_opaque(background->background);
			break;

		case CSS_BACKGROUND_REPEAT_REPEAT_X:
			repeat_x = true;
			break;

		case CSS_BACKGROUND_REPEAT_REPEAT_Y:
			repeat_y = true;
			break;

		case CSS_BACKGROUND_REPEAT_NO_REPEAT:
			break;

		default:
			break;
		}

		/* (Zenix patch 0031) background-size */
		zbg_iw = content_get_width(background->background);
		zbg_ih = content_get_height(background->background);
		zbg_size(background->style, unit_len_ctx, width, height,
				&zbg_iw, &zbg_ih);

		/* handle background-position */
		css_computed_background_position(background->style,
				&hpos, &hunit, &vpos, &vunit);
		if (hunit == CSS_UNIT_PCT) {
			x += (width - zbg_iw) * scale * FIXTOFLT(hpos) / 100.;
		} else if (hunit == CSS_UNIT_CALC) {	/* (patch 0031) */
			x += (int) (FIXTOFLT(css_unit_calc2device_px(
					background->style, unit_len_ctx,
					hpos, width - zbg_iw)) * scale);
		} else {
			x += (int) (FIXTOFLT(css_unit_len2device_px(
					background->style, unit_len_ctx,
					hpos, hunit)) * scale);
		}

		if (vunit == CSS_UNIT_PCT) {
			y += (height - zbg_ih) * scale * FIXTOFLT(vpos) / 100.;
		} else if (vunit == CSS_UNIT_CALC) {
			y += (int) (FIXTOFLT(css_unit_calc2device_px(
					background->style, unit_len_ctx,
					vpos, height - zbg_ih)) * scale);
		} else {
			y += (int) (FIXTOFLT(css_unit_len2device_px(
					background->style, unit_len_ctx,
					vpos, vunit)) * scale);
		}
	}

	/* special case for table rows as their background needs
	 * to be clipped to all the cells */
	if (box->type == BOX_TABLE_ROW) {
		css_fixed h = 0, v = 0;
		css_unit hu = CSS_UNIT_PX, vu = CSS_UNIT_PX;

		for (parent = box->parent;
			((parent) && (parent->type != BOX_TABLE));
				parent = parent->parent);
		assert(parent && (parent->style));

		css_computed_border_spacing(parent->style, &h, &hu, &v, &vu);

		clip_to_children = (h > 0) || (v > 0);

		if (clip_to_children)
			clip_box = box->children;
	}

	for (; clip_box; clip_box = clip_box->next) {
		/* clip to child boxes if needed */
		if (clip_to_children) {
			assert(clip_box->type == BOX_TABLE_CELL);

			/* update clip.* to the child cell */
			r.x0 = ox + (clip_box->x * scale);
			r.y0 = oy + (clip_box->y * scale);
			r.x1 = r.x0 + (clip_box->padding[LEFT] +
					clip_box->width +
					clip_box->padding[RIGHT]) * scale;
			r.y1 = r.y0 + (clip_box->padding[TOP] +
					clip_box->height +
					clip_box->padding[BOTTOM]) * scale;

			if (r.x0 < clip->x0) r.x0 = clip->x0;
			if (r.y0 < clip->y0) r.y0 = clip->y0;
			if (r.x1 > clip->x1) r.x1 = clip->x1;
			if (r.y1 > clip->y1) r.y1 = clip->y1;

			css_computed_background_color(clip_box->style, &bgcol);

			/* <td> attributes override <tr> */
			/* if the background content is opaque there
			 * is no need to plot underneath it.
			 */
			if ((r.x0 >= r.x1) ||
			    (r.y0 >= r.y1) ||
			    (nscss_color_is_transparent(bgcol) == false) ||
			    ((clip_box->background != NULL) &&
			     content_get_opaque(clip_box->background)))
				continue;
		}

		/* plot the background colour */
		css_computed_background_color(background->style, &bgcol);

		if (nscss_color_is_transparent(bgcol) == false) {
			/* (Zenix patch 0027: a see-through colour mixed with
			 * what is under it) */
			*background_colour = zg_mix(bgcol & 0xffffff,
					(bgcol >> 24) & 255, *background_colour);
			pstyle_fill_bg.fill_colour = *background_colour;
			if (plot_colour) {
				res = ctx->plot->rectangle(ctx, &pstyle_fill_bg, &r);
				if (res != NSERROR_OK) {
					return false;
				}
			}
		}
		/* and plot the image */
		if (plot_content) {
			width = zbg_iw;
			height = zbg_ih;

			/* ensure clip area only as large as required */
			if (!repeat_x) {
				if (r.x0 < x)
					r.x0 = x;
				if (r.x1 > x + width * scale)
					r.x1 = x + width * scale;
			}
			if (!repeat_y) {
				if (r.y0 < y)
					r.y0 = y;
				if (r.y1 > y + height * scale)
					r.y1 = y + height * scale;
			}
			/* valid clipping rectangles only */
			if ((r.x0 < r.x1) && (r.y0 < r.y1)) {
				struct content_redraw_data bg_data;

				res = ctx->plot->clip(ctx, &r);
				if (res != NSERROR_OK) {
					return false;
				}

				bg_data.x = x;
				bg_data.y = y;
				bg_data.width = ceilf(width * scale);
				bg_data.height = ceilf(height * scale);
				bg_data.background_colour = *background_colour;
				bg_data.scale = scale;
				bg_data.repeat_x = repeat_x;
				bg_data.repeat_y = repeat_y;

				/* We just continue if redraw fails */
				content_redraw(background->background,
						&bg_data, &r, ctx);
			}
		}

		/* only <tr> rows being clipped to child boxes loop */
		if (!clip_to_children)
			return true;
	}
	return true;
}


/**
 * Plot an inline's background and/or background image.
 *
 * \param  x	  coordinate of box
 * \param  y	  coordinate of box
 * \param  box	  BOX_INLINE which created the background
 * \param  scale  scale for redraw
 * \param  clip	  coordinates of clip rectangle
 * \param  b	  coordinates of border edge rectangle
 * \param  first  true if this is the first rectangle associated with the inline
 * \param  last   true if this is the last rectangle associated with the inline
 * \param  background_colour  updated to current background colour if plotted
 * \param  unit_len_ctx  Length conversion context
 * \param  ctx      current redraw context
 * \return true if successful, false otherwise
 */

static bool html_redraw_inline_background(int x, int y, struct box *box,
		float scale, const struct rect *clip, struct rect b,
		bool first, bool last, colour *background_colour,
		const css_unit_ctx *unit_len_ctx,
		const struct redraw_context *ctx)
{
	struct rect r = *clip;
	bool repeat_x = false;
	bool repeat_y = false;
	bool plot_colour = true;
	bool plot_content;
	css_fixed hpos = 0, vpos = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;
	css_color bgcol;
	plot_style_t pstyle_fill_bg = {
		.fill_type = PLOT_OP_TYPE_SOLID,
		.fill_colour = *background_colour,
	};
	nserror res;

	plot_content = (box->background != NULL);

	if (html_redraw_printing && nsoption_bool(remove_backgrounds))
		return true;

	if (plot_content) {
		/* handle background-repeat */
		switch (css_computed_background_repeat(box->style)) {
		case CSS_BACKGROUND_REPEAT_REPEAT:
			repeat_x = repeat_y = true;
			/* optimisation: only plot the colour if
			 * bitmap is not opaque
			 */
			plot_colour = !content_get_opaque(box->background);
			break;

		case CSS_BACKGROUND_REPEAT_REPEAT_X:
			repeat_x = true;
			break;

		case CSS_BACKGROUND_REPEAT_REPEAT_Y:
			repeat_y = true;
			break;

		case CSS_BACKGROUND_REPEAT_NO_REPEAT:
			break;

		default:
			break;
		}

		/* handle background-position */
		css_computed_background_position(box->style,
				&hpos, &hunit, &vpos, &vunit);
		if (hunit == CSS_UNIT_PCT) {
			x += (b.x1 - b.x0 -
					content_get_width(box->background) *
					scale) * FIXTOFLT(hpos) / 100.;

			if (!repeat_x && ((hpos < 2 && !first) ||
					(hpos > 98 && !last))){
				plot_content = false;
			}
		} else {
			x += (int) (FIXTOFLT(css_unit_len2device_px(
					box->style, unit_len_ctx,
					hpos, hunit)) * scale);
		}

		if (vunit == CSS_UNIT_PCT) {
			y += (b.y1 - b.y0 -
					content_get_height(box->background) *
					scale) * FIXTOFLT(vpos) / 100.;
		} else {
			y += (int) (FIXTOFLT(css_unit_len2device_px(
					box->style, unit_len_ctx,
					vpos, vunit)) * scale);
		}
	}

	/* plot the background colour */
	css_computed_background_color(box->style, &bgcol);

	if (nscss_color_is_transparent(bgcol) == false) {
		*background_colour = zg_mix(bgcol & 0xffffff,
				(bgcol >> 24) & 255, *background_colour);
		pstyle_fill_bg.fill_colour = *background_colour;

		/* (Zenix patch 0025) rounded inline backgrounds (a badge):
		 * the first piece's left corners, the last one's right */
		int zr[4] = { 0, 0, 0, 0 };
		if (plot_colour && !plot_content && box->style &&
				(first || last)) {
			int w = b.x1 - b.x0;
			for (int i = 0; i < 4; i++)
				zr[i] = (int)(zr_len(box, unit_len_ctx,
						CSS_ZX_BORDER_TOP_LEFT_RADIUS + i,
						(int)(w / scale)) * scale);
			if (!first) zr[0] = zr[3] = 0;
			if (!last) zr[1] = zr[2] = 0;
		}
		if (plot_colour && (zr[0] | zr[1] | zr[2] | zr[3])) {
			if (!zr_fill(ctx, b.x0, b.y0, b.x1, b.y1, zr,
					*background_colour))
				return false;
		} else if (plot_colour) {
			res = ctx->plot->rectangle(ctx, &pstyle_fill_bg, &r);
			if (res != NSERROR_OK) {
				return false;
			}
		}
	}
	/* and plot the image */
	if (plot_content) {
		int width = content_get_width(box->background);
		int height = content_get_height(box->background);

		if (!repeat_x) {
			if (r.x0 < x)
				r.x0 = x;
			if (r.x1 > x + width * scale)
				r.x1 = x + width * scale;
		}
		if (!repeat_y) {
			if (r.y0 < y)
				r.y0 = y;
			if (r.y1 > y + height * scale)
				r.y1 = y + height * scale;
		}
		/* valid clipping rectangles only */
		if ((r.x0 < r.x1) && (r.y0 < r.y1)) {
			struct content_redraw_data bg_data;

			res = ctx->plot->clip(ctx, &r);
			if (res != NSERROR_OK) {
				return false;
			}

			bg_data.x = x;
			bg_data.y = y;
			bg_data.width = ceilf(width * scale);
			bg_data.height = ceilf(height * scale);
			bg_data.background_colour = *background_colour;
			bg_data.scale = scale;
			bg_data.repeat_x = repeat_x;
			bg_data.repeat_y = repeat_y;

			/* We just continue if redraw fails */
			content_redraw(box->background, &bg_data, &r, ctx);
		}
	}

	return true;
}


/**
 * Plot text decoration for an inline box.
 *
 * \param  box     box to plot decorations for, of type BOX_INLINE
 * \param  x       x coordinate of parent of box
 * \param  y       y coordinate of parent of box
 * \param  scale   scale for redraw
 * \param  colour  colour for decorations
 * \param  ratio   position of line as a ratio of line height
 * \param  ctx	   current redraw context
 * \return true if successful, false otherwise
 */

static bool
html_redraw_text_decoration_inline(struct box *box,
				   int x, int y,
				   float scale,
				   colour colour,
				   float ratio,
				   const struct redraw_context *ctx)
{
	struct box *c;
	plot_style_t plot_style_box = {
		.stroke_type = PLOT_OP_TYPE_SOLID,
		.stroke_colour = colour,
	};
	nserror res;
	struct rect rect;

	for (c = box->next;
	     c && c != box->inline_end;
	     c = c->next) {
		if (c->type != BOX_TEXT) {
			continue;
		}
		rect.x0 = (x + c->x) * scale;
		rect.y0 = (y + c->y + c->height * ratio) * scale;
		rect.x1 = (x + c->x + c->width) * scale;
		rect.y1 = (y + c->y + c->height * ratio) * scale;
		res = ctx->plot->line(ctx, &plot_style_box, &rect);
		if (res != NSERROR_OK) {
			return false;
		}
	}
	return true;
}


/**
 * Plot text decoration for an non-inline box.
 *
 * \param  box     box to plot decorations for, of type other than BOX_INLINE
 * \param  x       x coordinate of box
 * \param  y       y coordinate of box
 * \param  scale   scale for redraw
 * \param  colour  colour for decorations
 * \param  ratio   position of line as a ratio of line height
 * \param  ctx	   current redraw context
 * \return true if successful, false otherwise
 */

static bool
html_redraw_text_decoration_block(struct box *box,
				  int x, int y,
				  float scale,
				  colour colour,
				  float ratio,
				  const struct redraw_context *ctx)
{
	struct box *c;
	plot_style_t plot_style_box = {
		.stroke_type = PLOT_OP_TYPE_SOLID,
		.stroke_colour = colour,
	};
	nserror res;
	struct rect rect;

	/* draw through text descendants */
	for (c = box->children; c; c = c->next) {
		if (c->type == BOX_TEXT) {
			rect.x0 = (x + c->x) * scale;
			rect.y0 = (y + c->y + c->height * ratio) * scale;
			rect.x1 = (x + c->x + c->width) * scale;
			rect.y1 = (y + c->y + c->height * ratio) * scale;
			res = ctx->plot->line(ctx, &plot_style_box, &rect);
			if (res != NSERROR_OK) {
				return false;
			}
		} else if ((c->type == BOX_INLINE_CONTAINER) || (c->type == BOX_BLOCK)) {
			if (!html_redraw_text_decoration_block(c,
					x + c->x, y + c->y,
					scale, colour, ratio, ctx))
				return false;
		}
	}
	return true;
}


/**
 * Plot text decoration for a box.
 *
 * \param  box       box to plot decorations for
 * \param  x_parent  x coordinate of parent of box
 * \param  y_parent  y coordinate of parent of box
 * \param  scale     scale for redraw
 * \param  background_colour  current background colour
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 */

static bool html_redraw_text_decoration(struct box *box,
		int x_parent, int y_parent, float scale,
		colour background_colour, const struct redraw_context *ctx)
{
	static const enum css_text_decoration_e decoration[] = {
		CSS_TEXT_DECORATION_UNDERLINE, CSS_TEXT_DECORATION_OVERLINE,
		CSS_TEXT_DECORATION_LINE_THROUGH };
	static const float line_ratio[] = { 0.9, 0.1, 0.5 };
	colour fgcol;
	unsigned int i;
	css_color col;

	css_computed_color(box->style, &col);
	fgcol = nscss_color_to_ns(col);

	/* antialias colour for under/overline */
	if (html_redraw_printing == false)
		fgcol = blend_colour(background_colour, fgcol);

	if (box->type == BOX_INLINE) {
		if (!box->inline_end)
			return true;
		for (i = 0; i != NOF_ELEMENTS(decoration); i++)
			if (css_computed_text_decoration(box->style) &
					decoration[i])
				if (!html_redraw_text_decoration_inline(box,
						x_parent, y_parent, scale,
						fgcol, line_ratio[i], ctx))
					return false;
	} else {
		for (i = 0; i != NOF_ELEMENTS(decoration); i++)
			if (css_computed_text_decoration(box->style) &
					decoration[i])
				if (!html_redraw_text_decoration_block(box,
						x_parent + box->x,
						y_parent + box->y,
						scale,
						fgcol, line_ratio[i], ctx))
					return false;
	}

	return true;
}


/**
 * Redraw the text content of a box, possibly partially highlighted
 * because the text has been selected, or matches a search operation.
 *
 * \param html The html content to redraw text within.
 * \param  box      box with text content
 * \param  x        x co-ord of box
 * \param  y        y co-ord of box
 * \param  clip     current clip rectangle
 * \param  scale    current scale setting (1.0 = 100%)
 * \param  current_background_color
 * \param  ctx	    current redraw context
 * \return true iff successful and redraw should proceed
 */

static int zell_right = INT_MIN;		/* (Zenix patch 0025: html_redraw_box) */

static bool html_redraw_text_box(const html_content *html, struct box *box,
		int x, int y, const struct rect *clip, float scale,
		colour current_background_color,
		const struct redraw_context *ctx)
{
	bool excluded = (box->object != NULL);
	plot_font_style_t fstyle;

	font_plot_style_from_css(&html->unit_len_ctx, box->style, &fstyle);
	fstyle.background = current_background_color;

	/* (Zenix patch 0035) text-shadow: the first shadow drawn as the text
	 * again in its colour at its offset, under the text (a blur is not
	 * drawn; a see-through colour mixed with the background) */
	lwc_string *tsh = box->style ? css_computed_zx(box->style,
			CSS_ZX_TEXT_SHADOW) : NULL;
	if (tsh != NULL && strncasecmp(lwc_string_data(tsh), "none", 4) &&
			box->length > 0) {
		const char *p = lwc_string_data(tsh);
		float off[3] = { 0, 0, 0 };
		int nn = 0, alpha = 255;
		unsigned rgb = (unsigned) fstyle.foreground;    /* (BGR) */
		bool hascol = false;
		while (*p && *p != ',') {
			while (*p == ' ') p++;
			if (*p == 0 || *p == ',')
				break;
			if ((*p >= '0' && *p <= '9') || *p == '-' || *p == '.') {
				float v = zs_num(&p);
				if (!strncmp(p, "em", 2) || !strncmp(p, "rem", 3))
					v *= (float) fstyle.size / PLOT_STYLE_SCALE
							* 96 / 72;
				while (*p && *p != ' ' && *p != ',') p++;
				if (nn < 3) off[nn++] = v;
			} else {
				unsigned c;
				int a;
				const char *q = p;
				if (zg_colour(&q, &c, &a) && q > p) {
					rgb = (c >> 16 & 0xff) | (c & 0xff00) |
							(c & 0xff) << 16;
					alpha = a;
					hascol = true;
					p = q;
				} else
					while (*p && *p != ' ' && *p != ',') p++;
			}
		}
		(void) hascol;
		if (nn >= 2 && alpha > 0 && (off[0] != 0 || off[1] != 0)) {
			plot_font_style_t ss = fstyle;
			if (alpha < 255) {
				unsigned b = (unsigned) current_background_color;
				unsigned m = 0;
				for (int k = 0; k < 24; k += 8)
					m |= ((((rgb >> k) & 255) * alpha +
						((b >> k) & 255) * (255 - alpha)) /
						255) << k;
				rgb = m;
			}
			ss.foreground = (colour) rgb;
			if (!text_redraw(box->text, box->length,
					box->byte_offset, box->space, &ss,
					x + (int) (off[0] * scale),
					y + (int) (off[1] * scale), clip,
					box->height, scale, true,
					(struct content *)html, html->sel, ctx))
				return false;
		}
	}

	if (zell_right != INT_MIN) {
		/* (Zenix patch 0025) text-overflow: ellipsis: past the edge
		 * nothing; across it the characters that fit and "…" */
		int w = 0, ew = 0, ax = 0;
		size_t off = 0;
		if (x >= zell_right)
			return true;
		guit->layout->width(&fstyle, box->text, box->length, &w);
		if (x + (int)(w * scale) > zell_right) {
			char *t = malloc(box->length + 4);
			bool ok;
			if (t == NULL)
				return false;
			guit->layout->width(&fstyle, "\xe2\x80\xa6", 3, &ew);
			int room = (int)((zell_right - x) / scale) - ew;
			/* (the characters that fit, as Firefox cuts) */
			if (room > 0)
				guit->layout->position(&fstyle, box->text, box->length, room, &off, &ax);
			while (off > 0 && ax > room) {
				off--;
				while (off > 0 && (box->text[off] & 0xC0) == 0x80) off--;
				guit->layout->width(&fstyle, box->text, off, &ax);
			}
			memcpy(t, box->text, off);
			memcpy(t + off, "\xe2\x80\xa6", 3);
			ok = text_redraw(t, off + 3, box->byte_offset, 0, &fstyle, x, y, clip,
					box->height, scale, excluded, (struct content *)html, html->sel, ctx);
			free(t);
			return ok;
		}
	}

	const char *shy = box->length > 1 ? memchr(box->text + 1, 0xAD,
			box->length - 1) : NULL;
	if (shy != NULL && (unsigned char) shy[-1] == 0xC2) {
		/* (Zenix patch 0026) soft hyphens drawn as nothing, the
		 * one a line ends at as "-" */
		char *t = malloc(box->length + 1);
		size_t i, n = 0;
		bool ok;
		if (t == NULL)
			return false;
		for (i = 0; i < box->length; i++)
			if ((unsigned char) box->text[i] == 0xC2 &&
					i + 1 < box->length &&
					(unsigned char) box->text[i + 1] == 0xAD)
				i++;
			else
				t[n++] = box->text[i];
		if (box->text[box->length - 1] == '\xad' &&
				box->text[box->length - 2] == '\xc2') {
			/* (the line ends here: no later box on it; hubbub
			 * gives a &shy; a text node, so a box, of its own) */
			struct box *nx = box->next;
			while (nx != NULL && nx->type == BOX_INLINE_END)
				nx = nx->next;
			if (nx == NULL || nx->y != box->y)
				t[n++] = '-';
		}
		if (n == 0) {
			free(t);
			return true;
		}
		ok = text_redraw(t, n, box->byte_offset, box->space, &fstyle,
				x, y, clip, box->height, scale, excluded,
				(struct content *)html, html->sel, ctx);
		free(t);
		return ok;
	}

	if (!text_redraw(box->text,
			 box->length,
			 box->byte_offset,
			 box->space,
			 &fstyle,
			 x, y,
			 clip,
			 box->height,
			 scale,
			 excluded,
			 (struct content *)html,
			 html->sel,
			 ctx))
		return false;

	return true;
}

bool html_redraw_box(const html_content *html, struct box *box,
		int x_parent, int y_parent,
		const struct rect *clip, float scale,
		colour current_background_color,
		const struct redraw_context *ctx);

/**
 * Draw the various children of a box.
 *
 * \param  html	     html content
 * \param  box	     box to draw children of
 * \param  x_parent  coordinate of parent box
 * \param  y_parent  coordinate of parent box
 * \param  clip      clip rectangle
 * \param  scale     scale for redraw
 * \param  current_background_color  background colour under this box
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 */

/* (Zenix patch 0035) position: sticky with a top: while the page is scrolled
 * past it, the box is drawn moved down to stay that far below the view's top,
 * at most to its containing block's end, and after its siblings (over what
 * scrolls under it); a fixed box (laid out in the view at the page's top)
 * moves with the view. html_redraw_view_y is the view's top in the redraw's
 * coordinates, set by the front end before a redraw (INT_MIN: not known, the
 * box drawn where it is laid out). Only the drawing moves: a click finds the
 * box at its laid-out place */
int html_redraw_view_y = INT_MIN;
static struct rect zroot_clip;          /* (patch 0037: the whole redraw's clip) */
static int zsticky_sy = INT_MIN;        /* (the last redraw's scroll, page pixels) */
static int zsticky_dyv(const html_content *html, const struct box *b,
		int y_parent, int view);
static int zsticky_dy(const html_content *html, const struct box *b,
		int y_parent, float scale)
{
	if (html_redraw_view_y == INT_MIN)
		return 0;
	return zsticky_dyv(html, b, y_parent, (int) (html_redraw_view_y / scale));
}
/* a click at page x, y on a sticky box drawn moved: the place in its laid-out
 * box (interaction.c, html_mouse_action) */
static int zsticky_find(const html_content *html, struct box *b, int x, int y)
{
	for (; b != NULL; b = b->next) {
		if (b->style != NULL && b->type != BOX_TEXT && b->parent != NULL &&
				(css_computed_position(b->style) ==
				CSS_POSITION_STICKY ||
				css_computed_position(b->style) ==
				CSS_POSITION_FIXED)) {
			int px, py, bx, by;
			box_coords(b->parent, &px, &py);
			box_coords(b, &bx, &by);
			int dy = zsticky_dyv(html, b, py -
					scrollbar_get_offset(b->parent->scroll_y),
					zsticky_sy);
			if (dy > 0 && x >= bx && x < bx + b->padding[LEFT] +
					b->width + b->padding[RIGHT] &&
					y >= by + dy && y < by + dy +
					b->padding[TOP] + b->height +
					b->padding[BOTTOM])
				return dy;
		}
		int d = zsticky_find(html, b->children, x, y);
		if (d > 0)
			return d;
	}
	return 0;
}
int html_sticky_point(html_content *html, int x, int y);
int html_sticky_point(html_content *html, int x, int y)
{
	if (zsticky_sy == INT_MIN || html->layout == NULL)
		return y;
	return y - zsticky_find(html, html->layout, x, y);
}
/* (Zenix patch 0037) the nearest scroll container above b (overflow other
 * than visible), not the root's nor the body's (theirs is the view's) */
static const struct box *zscroller(const html_content *html,
		const struct box *b)
{
	for (const struct box *q = b->parent; q != NULL; q = q->parent) {
		if (q == html->layout || q->parent == html->layout ||
				q->style == NULL || q->type == BOX_INLINE ||
				q->type == BOX_INLINE_CONTAINER)
			continue;
		if (css_computed_overflow_y(q->style) != CSS_OVERFLOW_VISIBLE)
			return q;
	}
	return NULL;
}
static int zsticky_dyv(const html_content *html, const struct box *b,
		int y_parent, int view)
{
	css_fixed t = 0;
	css_unit u = CSS_UNIT_PX;
	const struct box *p = b->parent, *a;
	if (view != INT_MIN && b->style != NULL && b->type != BOX_TEXT &&
			css_computed_position(b->style) == CSS_POSITION_FIXED) {
		/* (fixed: with the view; patch 0037: not with the boxes
		 * scrolled above it) */
		int d = zsticky_sy > 0 ? zsticky_sy : 0;
		for (const struct box *q = p; q != NULL; q = q->parent)
			d += scrollbar_get_offset(q->scroll_y);
		return d;
	}
	if (view == INT_MIN || b->style == NULL || p == NULL ||
			b->type == BOX_TEXT ||
			css_computed_position(b->style) != CSS_POSITION_STICKY ||
			css_computed_top(b->style, &t, &u) != CSS_TOP_SET ||
			u == CSS_UNIT_PCT || u == CSS_UNIT_CALC)
		return 0;
	if ((a = zscroller(html, b)) != NULL) {
		/* (patch 0037) inside a scroll container: held below its
		 * inside's top as drawn, not the view's */
		int sum = 0;
		for (const struct box *q = p; q != NULL && q != a;
				q = q->parent)
			sum += q->y - scrollbar_get_offset(q->scroll_y);
		view = y_parent - sum + scrollbar_get_offset(a->scroll_y);
	}
	int top = FIXTOINT(css_unit_len2device_px(b->style,
			&html->unit_len_ctx, t, u));
	int mt = b->margin[TOP] == INT_MIN ? 0 : b->margin[TOP];
	int mb = b->margin[BOTTOM] == INT_MIN ? 0 : b->margin[BOTTOM];
	int edge = y_parent + b->y - (b->border ? b->border[TOP].width : 0) - mt;
	int dy = view + top - edge;
	if (dy <= 0)
		return 0;
	int bottom = y_parent + b->y + b->padding[TOP] + b->height +
			b->padding[BOTTOM] +
			(b->border ? b->border[BOTTOM].width : 0) + mb;
	int limit = y_parent + p->padding[TOP] + p->height - bottom;
	return dy < limit ? dy : limit > 0 ? limit : 0;
}

/* (Zenix patch 0035) negative z-index: a positioned box with a z-index below
 * zero is drawn by its stacking context (the root, a positioned box with a
 * z-index, a box with opacity below 1) before the context's other children,
 * as CSS paints it (Tailwind's "fixed inset-0 -z-10" page background was drawn
 * over the header before it); its place among its siblings is skipped */
static bool zneg_is(const struct box *b)
{
	int32_t z = 0;
	return b->style != NULL && b->type != BOX_TEXT &&
			css_computed_position(b->style) != CSS_POSITION_STATIC &&
			css_computed_z_index(b->style, &z) == CSS_Z_INDEX_SET &&
			z < 0;
}
static bool zctx_is(const struct box *b)
{
	int32_t z = 0;
	css_fixed op = INTTOFIX(1);
	if (b->parent == NULL)
		return true;
	if (b->style == NULL || b->type == BOX_TEXT)
		return false;
	if (css_computed_position(b->style) != CSS_POSITION_STATIC &&
			css_computed_z_index(b->style, &z) == CSS_Z_INDEX_SET)
		return true;
	{	/* (patch 0037) isolation: isolate, a filter, a transform
		 * (Tailwind's "relative isolate" tab with a "-z-10" pill in
		 * it: the pill was drawn under the whole page) */
		lwc_string *t = css_computed_zx(b->style, CSS_ZX_ISOLATION);
		if (t != NULL && lwc_string_length(t) == 7 &&
				strncasecmp(lwc_string_data(t), "isolate", 7) == 0)
			return true;
		t = css_computed_zx(b->style, CSS_ZX_FILTER);
		if (t != NULL && strncasecmp(lwc_string_data(t), "none", 4))
			return true;
		t = css_computed_zx(b->style, CSS_ZX_TRANSFORM);
		if (t != NULL && strncasecmp(lwc_string_data(t), "none", 4))
			return true;
	}
	return css_computed_opacity(b->style, &op) == CSS_OPACITY_SET &&
			op < INTTOFIX(1);
}
static bool zneg_in(const struct box *b)    /* b's context is drawn by html_redraw_box */
{
	if (!zneg_is(b))
		return false;
	for (const struct box *p = b->parent; p; p = p->parent)
		if (zctx_is(p))
			return true;
	return false;
}
static bool zneg_pass(const html_content *html, struct box *ctx_box,
		struct box *b, int x_parent, int y_parent,
		const struct rect *clip, float scale, colour bg,
		const struct redraw_context *ctx)
{
	for (struct box *c = b->children; c; c = c->next) {
		if (zneg_is(c)) {
			int ox = x_parent, oy = y_parent;
			for (struct box *q = c->parent; q != ctx_box; q = q->parent) {
				ox += q->x - scrollbar_get_offset(q->scroll_x);
				oy += q->y - scrollbar_get_offset(q->scroll_y);
			}
			ox += ctx_box->x - scrollbar_get_offset(ctx_box->scroll_x);
			oy += ctx_box->y - scrollbar_get_offset(ctx_box->scroll_y);
			oy += zsticky_dy(html, c, oy, scale);   /* (fixed: with the view) */
			if (!html_redraw_box(html, c, ox, oy, clip, scale, bg,
					ctx))
				return false;
			continue;
		}
		if (zctx_is(c))
			continue;       /* (its own context draws its own) */
		if (!zneg_pass(html, ctx_box, c, x_parent, y_parent, clip,
				scale, bg, ctx))
			return false;
	}
	return true;
}

static bool html_redraw_box_children(const html_content *html, struct box *box,
		int x_parent, int y_parent,
		const struct rect *clip, float scale,
		colour current_background_color,
		const struct redraw_context *ctx)
{
	struct box *c;

	if (zctx_is(box) && !zneg_pass(html, box, box, x_parent, y_parent,
			clip, scale, current_background_color, ctx))
		return false;

	bool stuck = false;
	for (c = box->children; c; c = c->next) {

		if (zneg_in(c))
			continue;
		if (html_redraw_view_y != INT_MIN && zsticky_dy(html, c,
				y_parent + box->y -
				scrollbar_get_offset(box->scroll_y), scale) > 0) {
			stuck = true;   /* (drawn after its siblings, below) */
			continue;
		}
		if (c->type != BOX_FLOAT_LEFT && c->type != BOX_FLOAT_RIGHT)
			if (!html_redraw_box(html, c,
					x_parent + box->x -
					scrollbar_get_offset(box->scroll_x),
					y_parent + box->y -
					scrollbar_get_offset(box->scroll_y),
					clip, scale, current_background_color,
					ctx))
				return false;
	}
	for (c = box->float_children; c; c = c->next_float)
		if (!html_redraw_box(html, c,
				x_parent + box->x -
				scrollbar_get_offset(box->scroll_x),
				y_parent + box->y -
				scrollbar_get_offset(box->scroll_y),
				clip, scale, current_background_color,
				ctx))
			return false;
	for (c = stuck ? box->children : NULL; c; c = c->next) {
		int yp = y_parent + box->y - scrollbar_get_offset(box->scroll_y);
		int dy = zneg_in(c) ? 0 : zsticky_dy(html, c, yp, scale);
		if (dy > 0 && !html_redraw_box(html, c, x_parent + box->x -
				scrollbar_get_offset(box->scroll_x), yp + dy,
				clip, scale, current_background_color, ctx))
			return false;
	}

	return true;
}

/**
 * Recursively draw a box.
 *
 * \param  html	     html content
 * \param  box	     box to draw
 * \param  x_parent  coordinate of parent box
 * \param  y_parent  coordinate of parent box
 * \param  clip      clip rectangle
 * \param  scale     scale for redraw
 * \param  current_background_color  background colour under this box
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 *
 * x, y, clip_[xy][01] are in target coordinates.
 */

bool html_redraw_box(const html_content *html, struct box *box,
		int x_parent, int y_parent,
		const struct rect *clip, const float scale,
		colour current_background_color,
		const struct redraw_context *ctx)
{
	const struct plotter_table *plot = ctx->plot;
	int x, y;
	int width, height;
	int padding_left, padding_top, padding_width, padding_height;
	int border_left, border_top, border_right, border_bottom;
	struct rect r;
	struct rect rect;
	int x_scrolled, y_scrolled;
	struct box *bg_box = NULL;
	css_computed_clip_rect css_rect;
	enum css_overflow_e overflow_x = CSS_OVERFLOW_VISIBLE;
	enum css_overflow_e overflow_y = CSS_OVERFLOW_VISIBLE;
	dom_exception exc;
	dom_html_element_type tag_type;


	if (html_redraw_printing && (box->flags & PRINTED))
		return true;

	/* (Zenix patch 0037) a fixed box is not cut by the boxes it sits in
	 * (a scrolled box's overflow): the redraw's own clip */
	if (box->style != NULL && box->type != BOX_TEXT && zroot_clip.x1 >
			zroot_clip.x0 && css_computed_position(box->style) ==
			CSS_POSITION_FIXED)
		clip = &zroot_clip;

	if (box_anim_hook != NULL && box != zan_box && box->style != NULL &&
			box->type != BOX_TEXT && box->type != BOX_INLINE_END &&
			box->type != BOX_INLINE && box->node != NULL) {
		/* (an inline's text is its siblings', not its children's: an
		 * inline element is not animated; display: inline-block is) */
		/* (Zenix patch 0032) a running CSS animation: the box drawn
		 * at its state now (its opacity, offset and transform) */
		struct box_anim an = { -1, 0, 0, NULL };
		if (box_anim_hook(html, box, &an)) {
			struct box *was = zan_box;
			const struct box *ob = box_transform_ovr_box;
			const char *ot = box_transform_ovr;
			float wop = zan_op;
			bool ok;
			zan_box = box;
			zan_op = an.opacity;
			if (an.transform != NULL) {
				box_transform_ovr_box = box;
				box_transform_ovr = an.transform;
			}
			ok = html_redraw_box(html, box, x_parent + (int) an.dx,
					y_parent + (int) an.dy, clip, scale,
					current_background_color, ctx);
			zan_box = was;
			zan_op = wop;
			box_transform_ovr_box = ob;
			box_transform_ovr = ot;
			return ok;
		}
	}

	if (box->style != NULL && box != zro_box && zro_real == NULL &&
			box->type != BOX_TEXT && box->type != BOX_INLINE_END &&
			box->type != BOX_INLINE && box->parent != NULL) {
		/* (Zenix patch 0027) transform's rotate(): the box and what
		 * it holds drawn through zro_plot, turned about its centre */
		float cs, sn;
		if (box_transform_rotation(box, &cs, &sn)) {
			struct redraw_context c2 = *ctx;
			struct box *was = zro_box;
			bool ok;
			float k = box_transform_scale(box);
			zro_cx = (x_parent + box->x - box->border[LEFT].width +
				(box->border[LEFT].width + box->padding[LEFT] +
				box->width + box->padding[RIGHT] +
				box->border[RIGHT].width) / 2.0f) * scale;
			zro_cy = (y_parent + box->y - box->border[TOP].width +
				(box->border[TOP].width + box->padding[TOP] +
				box->height + box->padding[BOTTOM] +
				box->border[BOTTOM].width) / 2.0f) * scale;
			(void) k;
			zro_cs = cs;
			zro_sn = sn;
			zro_deg = box_transform_degrees;
			zro_clip = *clip;
			zro_real = ctx->plot;
			c2.plot = &zro_plot;
			zro_box = box;
			ok = html_redraw_box(html, box, x_parent, y_parent, clip,
					scale, current_background_color, &c2);
			zro_box = was;
			zro_real = NULL;
			return ok;
		}
	}

	if (box->style != NULL && box != zsc_box && box->type != BOX_TEXT &&
			box->type != BOX_INLINE_END) {
		/* (Zenix patch 0026) transform's scale(): the box and what
		 * it holds drawn at that scale about its centre */
		float k = box_transform_scale(box);
		if (k != 1) {
			struct box *was = zsc_box;
			int cx = box->x - box->border[LEFT].width +
				(box->border[LEFT].width + box->padding[LEFT] +
				box->width + box->padding[RIGHT] +
				box->border[RIGHT].width) / 2;
			int cy = box->y - box->border[TOP].width +
				(box->border[TOP].width + box->padding[TOP] +
				box->height + box->padding[BOTTOM] +
				box->border[BOTTOM].width) / 2;
			bool ok;
			zsc_box = box;
			ok = html_redraw_box(html, box,
				(int) ((x_parent + cx) / k) - cx,
				(int) ((y_parent + cy) / k) - cy,
				clip, scale * k, current_background_color, ctx);
			zsc_box = was;
			return ok;
		}
	}

	if (box->style != NULL && box != zfl_box && box->type != BOX_TEXT &&
			box->type != BOX_INLINE_END &&
			css_computed_zx(box->style, CSS_ZX_FILTER) != NULL) {
		/* (Zenix patch 0037) filter: the box and what it holds drawn
		 * through zop_plot with the filter's matrix after any outer
		 * one's, its opacity() as opacity */
		int m[12];
		float fo, fb;
		bool mat;
		struct zsh_spec sh;
		css_color cc = 0;
		lwc_string *t = css_computed_zx(box->style, CSS_ZX_FILTER);
		css_computed_color(box->style, &cc);
		if (zfl_parse(lwc_string_data(t), m, &fo, &mat, &fb, &sh,
				nscss_color_to_ns(cc) & 0xffffff)) {
			const struct plotter_table *real = zop_real;
			unsigned int a = zop_a;
			colour under = zop_under;
			struct box *was = zfl_box;
			bool on = zfl_on;
			int keep[12];
			struct redraw_context c2 = *ctx;
			bool ok;
			if (fo <= 0)
				return true;
			int blur_was = zbl_cur;
			memcpy(keep, zfl, sizeof keep);
			if (!mat)	/* (patch 0038: no colour function) */
				memcpy(m, keep, sizeof m);
			else if (zfl_on) {	/* (the outer filter after this one) */
				float f[12];
				int i;
				for (i = 0; i < 12; i++)
					f[i] = (i & 3) == 3 ? keep[i] / 4096.0f /
						255 : keep[i] / 4096.0f;
				zfl_mul(m, f);
			}
			memcpy(zfl, m, sizeof m);
			zfl_on = on || mat;
			if (zop_real == NULL) {
				zop_real = ctx->plot;
				zop_under = current_background_color;
			}
			c2.plot = &zop_plot;
			zfl_box = box;
			if (sh.on && !zsh_on) {
				/* (patch 0038) the drop-shadow first: the box
				 * in its colour, moved, blurred */
				zsh_on = true;
				zsh_col = sh.c & 0xffffff;
				zop_a = a * fo * sh.a;
				zbl_cur = (int) (sh.r * scale + 0.5f);
				html_redraw_box(html, box,
					x_parent + (int) (sh.dx * scale),
					y_parent + (int) (sh.dy * scale), clip,
					scale, current_background_color, &c2);
				zsh_on = false;
			}
			zop_a = a * fo;
			zbl_cur = fb > 0 ? (int) (fb * scale + 0.5f) : blur_was;
			ok = html_redraw_box(html, box, x_parent, y_parent, clip,
					scale, current_background_color, &c2);
			zbl_cur = blur_was;
			zfl_box = was;
			memcpy(zfl, keep, sizeof keep);
			zfl_on = on;
			zop_real = real;
			zop_a = a;
			zop_under = under;
			return ok;
		}
	}

	if (box->style != NULL && box != zop_box && box->type != BOX_TEXT &&
			box->type != BOX_INLINE_END) {
		/* (Zenix patch 0026) opacity: the box and what it holds
		 * drawn through zop_plot, mixed with the colour under it */
		css_fixed op = 0;
		if (box == zan_box && zan_op >= 0 ? (op = FLTTOFIX(zan_op),
				op < INTTOFIX(1)) :
				css_computed_opacity(box->style, &op) ==
				CSS_OPACITY_SET && op < INTTOFIX(1)) {
			const struct plotter_table *real = zop_real;
			unsigned int a = zop_a;
			colour under = zop_under;
			struct box *was = zop_box;
			struct redraw_context c2 = *ctx;
			bool ok;
			if (op <= 0)
				return true;	/* (Zenix patch 0027: hidden) */
			if (zop_real == NULL) {
				zop_real = ctx->plot;
				zop_under = current_background_color;
			}
			zop_a = a * FIXTOFLT(op);
			c2.plot = &zop_plot;
			zop_box = box;
			ok = html_redraw_box(html, box, x_parent, y_parent, clip,
					scale, current_background_color, &c2);
			zop_box = was;
			zop_real = real;
			zop_a = a;
			zop_under = under;
			return ok;
		}
	}

	if (box->style != NULL) {
		overflow_x = css_computed_overflow_x(box->style);
		overflow_y = css_computed_overflow_y(box->style);
	}

	/* avoid trivial FP maths */
	if (scale == 1.0) {
		x = x_parent + box->x;
		y = y_parent + box->y;
		width = box->width;
		height = box->height;
		padding_left = box->padding[LEFT];
		padding_top = box->padding[TOP];
		padding_width = padding_left + box->width + box->padding[RIGHT];
		padding_height = padding_top + box->height +
				box->padding[BOTTOM];
		border_left = box->border[LEFT].width;
		border_top = box->border[TOP].width;
		border_right = box->border[RIGHT].width;
		border_bottom = box->border[BOTTOM].width;
	} else {
		x = (x_parent + box->x) * scale;
		y = (y_parent + box->y) * scale;
		width = box->width * scale;
		height = box->height * scale;
		/* left and top padding values are normally zero,
		 * so avoid trivial FP maths */
		padding_left = box->padding[LEFT] ? box->padding[LEFT] * scale
				: 0;
		padding_top = box->padding[TOP] ? box->padding[TOP] * scale
				: 0;
		padding_width = (box->padding[LEFT] + box->width +
				box->padding[RIGHT]) * scale;
		padding_height = (box->padding[TOP] + box->height +
				box->padding[BOTTOM]) * scale;
		border_left = box->border[LEFT].width * scale;
		border_top = box->border[TOP].width * scale;
		border_right = box->border[RIGHT].width * scale;
		border_bottom = box->border[BOTTOM].width * scale;
	}

	/* calculate rectangle covering this box and descendants */
	if (box->style && overflow_x != CSS_OVERFLOW_VISIBLE &&
			box->parent != NULL) {
		/* box contents clipped to box size */
		r.x0 = x - border_left;
		r.x1 = x + padding_width + border_right;
	} else {
		/* box contents can hang out of the box; use descendant box */
		if (scale == 1.0) {
			r.x0 = x + box->descendant_x0;
			r.x1 = x + box->descendant_x1 + 1;
		} else {
			r.x0 = x + box->descendant_x0 * scale;
			r.x1 = x + box->descendant_x1 * scale + 1;
		}
		if (!box->parent) {
			/* root element */
			int margin_left, margin_right;
			if (scale == 1.0) {
				margin_left = box->margin[LEFT];
				margin_right = box->margin[RIGHT];
			} else {
				margin_left = box->margin[LEFT] * scale;
				margin_right = box->margin[RIGHT] * scale;
			}
			r.x0 = x - border_left - margin_left < r.x0 ?
					x - border_left - margin_left : r.x0;
			r.x1 = x + padding_width + border_right +
					margin_right > r.x1 ?
					x + padding_width + border_right +
					margin_right : r.x1;
		}
	}

	/* calculate rectangle covering this box and descendants */
	if (box->style && overflow_y != CSS_OVERFLOW_VISIBLE &&
			box->parent != NULL) {
		/* box contents clipped to box size */
		r.y0 = y - border_top;
		r.y1 = y + padding_height + border_bottom;
	} else {
		/* box contents can hang out of the box; use descendant box */
		if (scale == 1.0) {
			r.y0 = y + box->descendant_y0;
			r.y1 = y + box->descendant_y1 + 1;
		} else {
			r.y0 = y + box->descendant_y0 * scale;
			r.y1 = y + box->descendant_y1 * scale + 1;
		}
		if (!box->parent) {
			/* root element */
			int margin_top, margin_bottom;
			if (scale == 1.0) {
				margin_top = box->margin[TOP];
				margin_bottom = box->margin[BOTTOM];
			} else {
				margin_top = box->margin[TOP] * scale;
				margin_bottom = box->margin[BOTTOM] * scale;
			}
			r.y0 = y - border_top - margin_top < r.y0 ?
					y - border_top - margin_top : r.y0;
			r.y1 = y + padding_height + border_bottom +
					margin_bottom > r.y1 ?
					y + padding_height + border_bottom +
					margin_bottom : r.y1;
		}
	}

	/* return if the rectangle is completely outside the clip rectangle */
	if (clip->y1 < r.y0 || r.y1 < clip->y0 ||
			clip->x1 < r.x0 || r.x1 < clip->x0)
		return true;

	/*if the rectangle is under the page bottom but it can fit in a page,
	don't print it now*/
	if (html_redraw_printing) {
		if (r.y1 > html_redraw_printing_border) {
			if (r.y1 - r.y0 <= html_redraw_printing_border &&
					(box->type == BOX_TEXT ||
					box->type == BOX_TABLE_CELL
					|| box->object || box->gadget)) {
				/*remember the highest of all points from the
				not printed elements*/
				if (r.y0 < html_redraw_printing_top_cropped)
					html_redraw_printing_top_cropped = r.y0;
				return true;
			}
		}
		else box->flags |= PRINTED; /*it won't be printed anymore*/
	}

	/* if visibility is hidden render children only */
	if (box->style && css_computed_visibility(box->style) ==
			CSS_VISIBILITY_HIDDEN) {
		if ((ctx->plot->group_start) &&
		    (ctx->plot->group_start(ctx, "hidden box") != NSERROR_OK))
			return false;
		if (!html_redraw_box_children(html, box, x_parent, y_parent,
				&r, scale, current_background_color, ctx))
			return false;
		return ((!ctx->plot->group_end) || (ctx->plot->group_end(ctx) == NSERROR_OK));
	}

	if ((ctx->plot->group_start) &&
	    (ctx->plot->group_start(ctx,"vis box") != NSERROR_OK)) {
		return false;
	}

	if (box->style != NULL &&
			css_computed_position(box->style) ==
					CSS_POSITION_ABSOLUTE &&
			css_computed_clip(box->style, &css_rect) ==
					CSS_CLIP_RECT) {
		/* We have an absolutly positioned box with a clip rect */
		if (css_rect.left_auto == false)
			r.x0 = x - border_left + FIXTOINT(css_unit_len2device_px(
					box->style, &html->unit_len_ctx,
					css_rect.left, css_rect.lunit));

		if (css_rect.top_auto == false)
			r.y0 = y - border_top + FIXTOINT(css_unit_len2device_px(
					box->style, &html->unit_len_ctx,
					css_rect.top, css_rect.tunit));

		if (css_rect.right_auto == false)
			r.x1 = x - border_left + FIXTOINT(css_unit_len2device_px(
					box->style, &html->unit_len_ctx,
					css_rect.right, css_rect.runit));

		if (css_rect.bottom_auto == false)
			r.y1 = y - border_top + FIXTOINT(css_unit_len2device_px(
					box->style, &html->unit_len_ctx,
					css_rect.bottom, css_rect.bunit));

		/* find intersection of clip rectangle and box */
		if (r.x0 < clip->x0) r.x0 = clip->x0;
		if (r.y0 < clip->y0) r.y0 = clip->y0;
		if (clip->x1 < r.x1) r.x1 = clip->x1;
		if (clip->y1 < r.y1) r.y1 = clip->y1;
		/* Nothing to do for invalid rectangles */
		if (r.x0 >= r.x1 || r.y0 >= r.y1)
			/* not an error */
			return ((!ctx->plot->group_end) ||
				(ctx->plot->group_end(ctx) == NSERROR_OK));
		/* clip to it */
		if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;

	} else if (box->type == BOX_BLOCK || box->type == BOX_INLINE_BLOCK ||
			box->type == BOX_TABLE_CELL || box->object) {
		/* find intersection of clip rectangle and box */
		if (r.x0 < clip->x0) r.x0 = clip->x0;
		if (r.y0 < clip->y0) r.y0 = clip->y0;
		if (clip->x1 < r.x1) r.x1 = clip->x1;
		if (clip->y1 < r.y1) r.y1 = clip->y1;
		/* no point trying to draw 0-width/height boxes */
		if (r.x0 == r.x1 || r.y0 == r.y1)
			/* not an error */
			return ((!ctx->plot->group_end) ||
				(ctx->plot->group_end(ctx) == NSERROR_OK));
		/* clip to it */
		if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;
	} else {
		/* clip box is fine, clip to it */
		r = *clip;
		if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;
	}

	/* background colour and image for block level content and replaced
	 * inlines */

	bg_box = html_redraw_find_bg_box(box);

	/* bg_box == NULL implies that this box should not have
	* its background rendered. Otherwise filter out linebreaks,
	* optimize away non-differing inlines, only plot background
	* for BOX_TEXT it's in an inline */
	/* (patch 0023) rounded corners: a background and/or border drawn here instead */
	int zrd = 0, zrd_grad = 0;
	if (box->style != NULL && box->parent != NULL && box->type != BOX_TEXT && box->type != BOX_INLINE &&
			box->type != BOX_INLINE_END && !zshadow(ctx, box, &html->unit_len_ctx, scale,
			x - border_left, y - border_top, x + padding_width + border_right,
			y + padding_height + border_bottom, current_background_color & 0xffffff, clip))
		return false;
	{
		/* (Zenix patch 0027) a gradient background */
		int zgr = 0;
		if (box->style != NULL && box->type != BOX_TEXT &&
				box->type != BOX_INLINE_END && box->type != BOX_INLINE)
			zgr = zgradient(ctx, box, x - border_left, y - border_top,
				x + padding_width + border_right,
				y + padding_height + border_bottom, &r,
				&current_background_color);
		if (zgr < 0)
			return false;
		zrd_grad = zgr;
	}
	if (box->style != NULL && zrd == 0) {
		const int zbw[4] = { border_top, border_right, border_bottom, border_left };
		zrd = zround(ctx, box, &html->unit_len_ctx, scale, x - border_left, y - border_top,
				x + padding_width + border_right, y + padding_height + border_bottom, zbw,
				&current_background_color);
		if (zrd < 0)
			return false;
		if (zrd & 2)
			border_top = border_right = border_bottom = border_left = 0;
	}
	zrd |= zrd_grad;

	if (!(zrd & 1) && bg_box && bg_box->type != BOX_BR &&
			bg_box->type != BOX_TEXT &&
			bg_box->type != BOX_INLINE_END &&
			(bg_box->type != BOX_INLINE || bg_box->object ||
			bg_box->flags & IFRAME || box->flags & REPLACE_DIM ||
			(bg_box->gadget != NULL &&
			(bg_box->gadget->type == GADGET_TEXTAREA ||
			bg_box->gadget->type == GADGET_TEXTBOX ||
			bg_box->gadget->type == GADGET_PASSWORD)))) {
		/* find intersection of clip box and border edge */
		struct rect p;
		p.x0 = x - border_left < r.x0 ? r.x0 : x - border_left;
		p.y0 = y - border_top < r.y0 ? r.y0 : y - border_top;
		p.x1 = x + padding_width + border_right < r.x1 ?
				x + padding_width + border_right : r.x1;
		p.y1 = y + padding_height + border_bottom < r.y1 ?
				y + padding_height + border_bottom : r.y1;
		if (!box->parent) {
			/* Root element, special case:
			 * background covers margins too */
			int m_left, m_top, m_right, m_bottom;
			if (scale == 1.0) {
				m_left = box->margin[LEFT];
				m_top = box->margin[TOP];
				m_right = box->margin[RIGHT];
				m_bottom = box->margin[BOTTOM];
			} else {
				m_left = box->margin[LEFT] * scale;
				m_top = box->margin[TOP] * scale;
				m_right = box->margin[RIGHT] * scale;
				m_bottom = box->margin[BOTTOM] * scale;
			}
			p.x0 = p.x0 - m_left < r.x0 ? r.x0 : p.x0 - m_left;
			p.y0 = p.y0 - m_top < r.y0 ? r.y0 : p.y0 - m_top;
			p.x1 = p.x1 + m_right < r.x1 ? p.x1 + m_right : r.x1;
			p.y1 = p.y1 + m_bottom < r.y1 ? p.y1 + m_bottom : r.y1;
		}
		/* valid clipping rectangles only */
		if ((p.x0 < p.x1) && (p.y0 < p.y1)) {
			/* plot background */
			if (!html_redraw_background(x, y, box, scale, &p,
					&current_background_color, bg_box,
					&html->unit_len_ctx, ctx))
				return false;
			/* restore previous graphics window */
			if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
				return false;
		}
	}

	/* borders for block level content and replaced inlines */
	if (box->style &&
	    box->type != BOX_TEXT &&
	    box->type != BOX_INLINE_END &&
	    (box->type != BOX_INLINE || box->object ||
	     box->flags & IFRAME || box->flags & REPLACE_DIM ||
	     (box->gadget != NULL &&
	      (box->gadget->type == GADGET_TEXTAREA ||
	       box->gadget->type == GADGET_TEXTBOX ||
	       box->gadget->type == GADGET_PASSWORD))) &&
	    (border_top || border_right || border_bottom || border_left)) {
		if (!html_redraw_borders(box, x_parent, y_parent,
				padding_width, padding_height, &r,
				scale, ctx))
			return false;
	}

	if (box->parent == NULL)
		zol_clip = *clip;	/* (the page's: outlines reach past boxes) */

	/* (Zenix patch 0027) a drop-down list's arrow, in its right padding
	 * (default.css gives it 24 pixels, as Firefox's) */
	if (box->gadget != NULL && box->gadget->type == GADGET_SELECT &&
			!box->gadget->data.select.multiple && box->style) {
		css_color fc = 0;
		int ax = x + padding_width - (int) (14 * scale);
		int ay = y + padding_height / 2;
		int k = (int) (4 * scale) > 2 ? (int) (4 * scale) : 2;
		int pt[6] = { ax - k, ay - k / 2, ax + k, ay - k / 2, ax, ay + k / 2 + 1 };
		plot_style_t ps = { .fill_type = PLOT_OP_TYPE_SOLID };
		css_computed_color(box->style, &fc);
		ps.fill_colour = nscss_color_to_ns(fc);
		if (ctx->plot->polygon(ctx, &ps, pt, 3) != NSERROR_OK)
			return false;
	}

	/* (Zenix patch 0027) outline: a ring of its width outside the
	 * border box (outline-offset 0), past the box's own clip; NetSurf
	 * 3.11 drew none (focus rings, highlighted cards) */
	if (box->style && box->type != BOX_TEXT &&
			box->type != BOX_INLINE_END && box->type != BOX_INLINE) {
		css_fixed ow = 0;
		css_unit ou = CSS_UNIT_PX;
		css_color oc = 0;
		uint8_t os = css_computed_outline_style(box->style);
		if (os != CSS_OUTLINE_STYLE_NONE && os != CSS_OUTLINE_STYLE_INHERIT &&
				css_computed_outline_width(box->style, &ow, &ou) ==
				CSS_OUTLINE_WIDTH_WIDTH) {
			int w = FIXTOINT(css_unit_len2device_px(box->style,
					&html->unit_len_ctx, ow, ou)) * scale;
			int x0 = x - border_left - w, y0 = y - border_top - w;
			int x1 = x + padding_width + border_right + w;
			int y1 = y + padding_height + border_bottom + w;
			if (css_computed_outline_color(box->style, &oc) !=
					CSS_OUTLINE_COLOR_COLOR)
				css_computed_color(box->style, &oc);
			if (w > 0 && !nscss_color_is_transparent(oc)) {
				plot_style_t ps = { .fill_type = PLOT_OP_TYPE_SOLID,
					.fill_colour = nscss_color_to_ns(oc) };
				struct rect o[4] = { { x0, y0, x1, y0 + w },
					{ x0, y1 - w, x1, y1 }, { x0, y0 + w, x0 + w, y1 - w },
					{ x1 - w, y0 + w, x1, y1 - w } };
				int k;
				if (ctx->plot->clip(ctx, &zol_clip) != NSERROR_OK)
					return false;
				for (k = 0; k < 4; k++) {
					/* (patch 0031: dashed and dotted as the
					 * borders draw them: 3-width dashes or
					 * width-long dots, gaps as long) */
					int d = os == CSS_OUTLINE_STYLE_DASHED ? 3 * w :
						os == CSS_OUTLINE_STYLE_DOTTED ? w : 0;
					bool across = k < 2;
					int a0 = across ? o[k].x0 : o[k].y0;
					int a1 = across ? o[k].x1 : o[k].y1;
					int n = d > 0 ? (a1 - a0 + d) / (2 * d) : 0, j;
					if (d == 0 || n < 1) {
						if (ctx->plot->rectangle(ctx, &ps, &o[k]) !=
								NSERROR_OK)
							return false;
						continue;
					}
					for (j = 0; j < n; j++) {
						struct rect q = o[k];
						int s0 = n > 1 ? a0 + (a1 - a0 - d) * j /
							(n - 1) : a0;
						if (across) { q.x0 = s0; q.x1 = s0 + d; }
						else { q.y0 = s0; q.y1 = s0 + d; }
						if (ctx->plot->rectangle(ctx, &ps, &q) !=
								NSERROR_OK)
							return false;
					}
				}
				if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
					return false;
			}
		}
	}

	/* backgrounds and borders for non-replaced inlines */
	if (box->style && box->type == BOX_INLINE && box->inline_end &&
			(html_redraw_box_has_background(box) ||
			border_top || border_right ||
			border_bottom || border_left)) {
		/* inline backgrounds and borders span other boxes and may
		 * wrap onto separate lines */
		struct box *ib;
		struct rect b; /* border edge rectangle */
		struct rect p; /* clipped rect */
		bool first = true;
		int ib_x;
		int ib_y = y;
		int ib_p_width;
		int ib_b_left, ib_b_right;

		b.x0 = x - border_left;
		b.x1 = x + padding_width + border_right;
		b.y0 = y - border_top;
		b.y1 = y + padding_height + border_bottom;

		p.x0 = b.x0 < r.x0 ? r.x0 : b.x0;
		p.x1 = b.x1 < r.x1 ? b.x1 : r.x1;
		p.y0 = b.y0 < r.y0 ? r.y0 : b.y0;
		p.y1 = b.y1 < r.y1 ? b.y1 : r.y1;
		for (ib = box; ib; ib = ib->next) {
			/* to get extents of rectangle(s) associated with
			 * inline, cycle though all boxes in inline, skipping
			 * over floats */
			if (ib->type == BOX_FLOAT_LEFT ||
					ib->type == BOX_FLOAT_RIGHT)
				continue;
			if (scale == 1.0) {
				ib_x = x_parent + ib->x;
				ib_y = y_parent + ib->y;
				ib_p_width = ib->padding[LEFT] + ib->width +
						ib->padding[RIGHT];
				ib_b_left = ib->border[LEFT].width;
				ib_b_right = ib->border[RIGHT].width;
			} else {
				ib_x = (x_parent + ib->x) * scale;
				ib_y = (y_parent + ib->y) * scale;
				ib_p_width = (ib->padding[LEFT] + ib->width +
						ib->padding[RIGHT]) * scale;
				ib_b_left = ib->border[LEFT].width * scale;
				ib_b_right = ib->border[RIGHT].width * scale;
			}

			if ((ib->flags & NEW_LINE) && ib != box) {
				/* inline element has wrapped, plot background
				 * and borders */
				if (!html_redraw_inline_background(
						x, y, box, scale, &p, b,
						first, false,
						&current_background_color,
						&html->unit_len_ctx, ctx))
					return false;
				/* restore previous graphics window */
				if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
					return false;
				if (!html_redraw_inline_borders(box, b, &r,
						scale, first, false, ctx))
					return false;
				/* reset coords */
				b.x0 = ib_x - ib_b_left;
				b.y0 = ib_y - border_top - padding_top;
				b.y1 = ib_y + padding_height - padding_top +
						border_bottom;

				p.x0 = b.x0 < r.x0 ? r.x0 : b.x0;
				p.y0 = b.y0 < r.y0 ? r.y0 : b.y0;
				p.y1 = b.y1 < r.y1 ? b.y1 : r.y1;

				first = false;
			}

			/* increase width for current box */
			b.x1 = ib_x + ib_p_width + ib_b_right;
			p.x1 = b.x1 < r.x1 ? b.x1 : r.x1;

			if (ib == box->inline_end)
				/* reached end of BOX_INLINE span */
				break;
		}
		/* plot background and borders for last rectangle of
		 * the inline */
		if (!html_redraw_inline_background(x, ib_y, box, scale, &p, b,
				first, true, &current_background_color,
				&html->unit_len_ctx, ctx))
			return false;
		/* restore previous graphics window */
		if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;
		if (!html_redraw_inline_borders(box, b, &r, scale, first, true,
				ctx))
			return false;

	}

	/* Debug outlines */
	if (html_redraw_debug) {
		int margin_left, margin_right;
		int margin_top, margin_bottom;
		if (scale == 1.0) {
			/* avoid trivial fp maths */
			margin_left = box->margin[LEFT];
			margin_top = box->margin[TOP];
			margin_right = box->margin[RIGHT];
			margin_bottom = box->margin[BOTTOM];
		} else {
			margin_left = box->margin[LEFT] * scale;
			margin_top = box->margin[TOP] * scale;
			margin_right = box->margin[RIGHT] * scale;
			margin_bottom = box->margin[BOTTOM] * scale;
		}
		/* Content edge -- blue */
		rect.x0 = x + padding_left;
		rect.y0 = y + padding_top;
		rect.x1 = x + padding_left + width;
		rect.y1 = y + padding_top + height;
		if (ctx->plot->rectangle(ctx, plot_style_content_edge, &rect) != NSERROR_OK)
			return false;

		/* Padding edge -- red */
		rect.x0 = x;
		rect.y0 = y;
		rect.x1 = x + padding_width;
		rect.y1 = y + padding_height;
		if (ctx->plot->rectangle(ctx, plot_style_padding_edge, &rect) != NSERROR_OK)
			return false;

		/* Margin edge -- yellow */
		rect.x0 = x - border_left - margin_left;
		rect.y0 = y - border_top - margin_top;
		rect.x1 = x + padding_width + border_right + margin_right;
		rect.y1 = y + padding_height + border_bottom + margin_bottom;
		if (ctx->plot->rectangle(ctx, plot_style_margin_edge, &rect) != NSERROR_OK)
			return false;
	}

	/* clip to the padding edge for objects, or boxes with overflow hidden
	 * or scroll, unless it's the root element */
	if (box->parent != NULL) {
		bool need_clip = false;
		if (box->object || box->flags & IFRAME ||
				(overflow_x != CSS_OVERFLOW_VISIBLE &&
				 overflow_y != CSS_OVERFLOW_VISIBLE)) {
			r.x0 = x;
			r.y0 = y;
			r.x1 = x + padding_width;
			r.y1 = y + padding_height;
			if (r.x0 < clip->x0) r.x0 = clip->x0;
			if (r.y0 < clip->y0) r.y0 = clip->y0;
			if (clip->x1 < r.x1) r.x1 = clip->x1;
			if (clip->y1 < r.y1) r.y1 = clip->y1;
			if (r.x1 <= r.x0 || r.y1 <= r.y0) {
				return (!ctx->plot->group_end ||
					(ctx->plot->group_end(ctx) == NSERROR_OK));
			}
			need_clip = true;

		} else if (overflow_x != CSS_OVERFLOW_VISIBLE) {
			r.x0 = x;
			r.y0 = clip->y0;
			r.x1 = x + padding_width;
			r.y1 = clip->y1;
			if (r.x0 < clip->x0) r.x0 = clip->x0;
			if (clip->x1 < r.x1) r.x1 = clip->x1;
			if (r.x1 <= r.x0) {
				return (!ctx->plot->group_end ||
					(ctx->plot->group_end(ctx) == NSERROR_OK));
			}
			need_clip = true;

		} else if (overflow_y != CSS_OVERFLOW_VISIBLE) {
			r.x0 = clip->x0;
			r.y0 = y;
			r.x1 = clip->x1;
			r.y1 = y + padding_height;
			if (r.y0 < clip->y0) r.y0 = clip->y0;
			if (clip->y1 < r.y1) r.y1 = clip->y1;
			if (r.y1 <= r.y0) {
				return (!ctx->plot->group_end ||
					(ctx->plot->group_end(ctx) == NSERROR_OK));
			}
			need_clip = true;
		}

		if (need_clip &&
		    (box->type == BOX_BLOCK ||
		     box->type == BOX_INLINE_BLOCK ||
		     box->type == BOX_TABLE_CELL || box->object)) {
			if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
				return false;
		}
	}

	/* text decoration */
	if ((box->type != BOX_TEXT) &&
	    box->style &&
	    css_computed_text_decoration(box->style) !=	CSS_TEXT_DECORATION_NONE) {
		if (!html_redraw_text_decoration(box, x_parent, y_parent,
				scale, current_background_color, ctx))
			return false;
	}

	if (box->node != NULL) {
		exc = dom_html_element_get_tag_type(box->node, &tag_type);
		if (exc != DOM_NO_ERR) {
			tag_type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
		}
	} else {
		tag_type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
	}

	if (box->object && width != 0 && height != 0) {
		struct content_redraw_data obj_data;

		x_scrolled = x - scrollbar_get_offset(box->scroll_x) * scale;
		y_scrolled = y - scrollbar_get_offset(box->scroll_y) * scale;

		obj_data.x = x_scrolled + padding_left;
		obj_data.y = y_scrolled + padding_top;
		obj_data.width = width;
		obj_data.height = height;
		obj_data.background_colour = current_background_color;
		obj_data.scale = scale;
		obj_data.repeat_x = false;
		obj_data.repeat_y = false;

		if (content_get_type(box->object) == CONTENT_HTML) {
			obj_data.x /= scale;
			obj_data.y /= scale;
		}

		/* (Zenix patch 0035) object-fit and object-position: a
		 * picture contained, covering (cut to its box), at its own
		 * size or scaled down, placed by object-position (default
		 * centred) */
		struct rect zr = r;
		bool zclip = false;
		lwc_string *of = box->style != NULL &&
				content_get_type(box->object) == CONTENT_IMAGE ?
				css_computed_zx(box->style, CSS_ZX_OBJECT_FIT) :
				NULL;
		int iw = of ? content_get_width(box->object) : 0;
		int ih = of ? content_get_height(box->object) : 0;
		if (of != NULL && iw > 0 && ih > 0) {
			const char *f = lwc_string_data(of);
			float sx = (float) width / iw, sy = (float) height / ih;
			float k = -1;
			if (!strncasecmp(f, "contain", 7))
				k = sx < sy ? sx : sy;
			else if (!strncasecmp(f, "cover", 5))
				k = sx > sy ? sx : sy;
			else if (!strncasecmp(f, "none", 4))
				k = scale;
			else if (!strncasecmp(f, "scale-down", 10)) {
				k = sx < sy ? sx : sy;
				if (k > scale)
					k = scale;
			}
			if (k > 0) {
				int dw = (int) (iw * k + 0.5f), dh = (int) (ih * k + 0.5f);
				float px = 0.5f, py = 0.5f;
				int ox = -1, oy = -1;
				lwc_string *op = css_computed_zx(box->style,
						CSS_ZX_OBJECT_POSITION);
				if (op != NULL) {
					const char *p = lwc_string_data(op);
					for (int axis = 0; axis < 2 && *p; axis++) {
						while (*p == ' ') p++;
						if (!strncasecmp(p, "left", 4)) { px = 0; p += 4; }
						else if (!strncasecmp(p, "right", 5)) { px = 1; p += 5; }
						else if (!strncasecmp(p, "top", 3)) { py = 0; p += 3; }
						else if (!strncasecmp(p, "bottom", 6)) { py = 1; p += 6; }
						else if (!strncasecmp(p, "center", 6)) p += 6;
						else if ((*p >= '0' && *p <= '9') || *p == '-' || *p == '.') {
							float v = zs_num(&p);
							if (*p == '%') {
								if (axis == 0) px = v / 100; else py = v / 100;
								p++;
							} else {
								if (axis == 0) ox = (int) (v * scale);
								else oy = (int) (v * scale);
								while (*p && *p != ' ') p++;
							}
						} else
							break;
					}
				}
				obj_data.x = x_scrolled + padding_left + (ox >= 0 ?
						ox : (int) ((width - dw) * px));
				obj_data.y = y_scrolled + padding_top + (oy >= 0 ?
						oy : (int) ((height - dh) * py));
				obj_data.width = dw;
				obj_data.height = dh;
				if (dw > width || dh > height) {
					struct rect cb = { x_scrolled + padding_left,
						y_scrolled + padding_top,
						x_scrolled + padding_left + width,
						y_scrolled + padding_top + height };
					if (zr.x0 < cb.x0) zr.x0 = cb.x0;
					if (zr.y0 < cb.y0) zr.y0 = cb.y0;
					if (zr.x1 > cb.x1) zr.x1 = cb.x1;
					if (zr.y1 > cb.y1) zr.y1 = cb.y1;
					zclip = true;
					if (zr.x1 <= zr.x0 || zr.y1 <= zr.y0)
						goto zfit_done;
					if (ctx->plot->clip(ctx, &zr) != NSERROR_OK)
						return false;
				}
			}
		}

		if (!content_redraw(box->object, &obj_data, &zr, ctx)) {
			/* Show image fail */
			/* Unicode (U+FFFC) 'OBJECT REPLACEMENT CHARACTER' */
			const char *obj = "\xef\xbf\xbc";
			int obj_width;
			int obj_x = x + padding_left;
			nserror res;

			rect.x0 = x + padding_left;
			rect.y0 = y + padding_top;
			rect.x1 = x + padding_left + width - 1;
			rect.y1 = y + padding_top + height - 1;
			res = ctx->plot->rectangle(ctx, plot_style_broken_object, &rect);
			if (res != NSERROR_OK) {
				return false;
			}

			res = guit->layout->width(plot_fstyle_broken_object,
						  obj,
						  sizeof(obj) - 1,
						  &obj_width);
			if (res != NSERROR_OK) {
				obj_x += 1;
			} else {
				obj_x += width / 2 - obj_width / 2;
			}

			if (ctx->plot->text(ctx,
					    plot_fstyle_broken_object,
					    obj_x, y + padding_top + (int)(height * 0.75),
					    obj, sizeof(obj) - 1) != NSERROR_OK)
				return false;
		}
		if (zclip && ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;
zfit_done:
		;
	} else if (tag_type == DOM_HTML_ELEMENT_TYPE_CANVAS &&
		   box->node != NULL &&
		   box->flags & REPLACE_DIM) {
		/* Canvas to draw */
		struct bitmap *bitmap = NULL;
		exc = dom_node_get_user_data(box->node,
					     corestring_dom___ns_key_canvas_node_data,
					     &bitmap);
		if (exc != DOM_NO_ERR) {
			bitmap = NULL;
		}
		if (bitmap != NULL &&
		    ctx->plot->bitmap(ctx, bitmap, x + padding_left, y + padding_top,
				      width, height, current_background_color,
				      BITMAPF_NONE) != NSERROR_OK)
			return false;
	} else if (box->iframe) {
		/* Offset is passed to browser window redraw unscaled */
		browser_window_redraw(box->iframe,
				x + padding_left,
				y + padding_top, &r, ctx);

	} else if (box->gadget && box->gadget->type == GADGET_CHECKBOX) {
		if (!html_redraw_checkbox(x + padding_left, y + padding_top,
				width, height, box->gadget->selected, ctx))
			return false;

	} else if (box->gadget && box->gadget->type == GADGET_RADIO) {
		if (!html_redraw_radio(x + padding_left, y + padding_top,
				width, height, box->gadget->selected, ctx))
			return false;

	} else if (box->gadget && box->gadget->type == GADGET_FILE) {
		if (!html_redraw_file(x + padding_left, y + padding_top,
				width, height, box, scale,
				current_background_color, &html->unit_len_ctx, ctx))
			return false;

	} else if (box->gadget &&
			(box->gadget->type == GADGET_TEXTAREA ||
			box->gadget->type == GADGET_PASSWORD ||
			box->gadget->type == GADGET_TEXTBOX)) {
		textarea_redraw(box->gadget->data.text.ta, x, y,
				current_background_color, scale, &r, ctx);
		/* (Zenix) an empty field's placeholder, in grey */
		if (box->gadget->placeholder != NULL &&
				textarea_get_text(box->gadget->data.text.ta,
					NULL, 0) == 1) {
			plot_font_style_t fs;
			int base;
			font_plot_style_from_css(&html->unit_len_ctx,
					box->style, &fs);
			base = box->padding[TOP] + zbaseline(box->height, &fs);
			fs.foreground = 0x757575;
			fs.background = current_background_color;
			fs.size *= scale;
			ctx->plot->text(ctx, &fs,
				x + (int)(box->padding[LEFT] * scale),
				y + (int)(base * scale),
				box->gadget->placeholder,
				strlen(box->gadget->placeholder));
		}

	} else if (box->text) {
		if (!html_redraw_text_box(html, box, x, y, &r, scale,
				current_background_color, ctx))
			return false;

	} else {
		/* (Zenix patch 0025) text-overflow: ellipsis on a box that
		 * clips: its text runs cut at its content's right edge */
		int zell_was = zell_right;
		lwc_string *to = box->style ? css_computed_zx(box->style,
				CSS_ZX_TEXT_OVERFLOW) : NULL;
		if (to && !strncmp(lwc_string_data(to), "ellipsis", 8) &&
				css_computed_overflow_x(box->style) !=
				CSS_OVERFLOW_VISIBLE)
			zell_right = x + padding_width -
				(int)(box->padding[RIGHT] * scale);
		bool ok = html_redraw_box_children(html, box, x_parent,
				y_parent, &r, scale, current_background_color,
				ctx);
		zell_right = zell_was;
		if (!ok)
			return false;
	}

	if (box->type == BOX_BLOCK || box->type == BOX_INLINE_BLOCK ||
			box->type == BOX_TABLE_CELL || box->type == BOX_INLINE)
		if (ctx->plot->clip(ctx, clip) != NSERROR_OK)
			return false;

	/* list marker */
	if (box->list_marker) {
		if (!html_redraw_box(html, box->list_marker,
				x_parent + box->x -
				scrollbar_get_offset(box->scroll_x),
				y_parent + box->y -
				scrollbar_get_offset(box->scroll_y),
				clip, scale, current_background_color, ctx))
			return false;
	}

	/* scrollbars */
	if (((box->style && box->type != BOX_BR &&
	      box->type != BOX_TABLE && box->type != BOX_INLINE &&
	      (box->gadget == NULL || box->gadget->type != GADGET_TEXTAREA) &&
	      (overflow_x == CSS_OVERFLOW_SCROLL ||
	       overflow_x == CSS_OVERFLOW_AUTO ||
	       overflow_y == CSS_OVERFLOW_SCROLL ||
	       overflow_y == CSS_OVERFLOW_AUTO)) ||
	     (box->object && content_get_type(box->object) ==
	      CONTENT_HTML)) && box->parent != NULL) {
		nserror res;
		bool has_x_scroll = (overflow_x == CSS_OVERFLOW_SCROLL);
		bool has_y_scroll = (overflow_y == CSS_OVERFLOW_SCROLL);

		has_x_scroll |= (overflow_x == CSS_OVERFLOW_AUTO) &&
				box_hscrollbar_present(box);
		has_y_scroll |= (overflow_y == CSS_OVERFLOW_AUTO) &&
				box_vscrollbar_present(box);

		res = box_handle_scrollbars((struct content *)html,
					    box, has_x_scroll, has_y_scroll);
		if (res != NSERROR_OK) {
			NSLOG(netsurf, INFO, "%s", messages_get_errorcode(res));
			return false;
		}

		if (box->scroll_x != NULL)
			scrollbar_redraw(box->scroll_x,
					x_parent + box->x,
					y_parent + box->y + box->padding[TOP] +
					box->height + box->padding[BOTTOM] -
					SCROLLBAR_WIDTH, clip, scale, ctx);
		if (box->scroll_y != NULL)
			scrollbar_redraw(box->scroll_y,
					x_parent + box->x + box->padding[LEFT] +
					box->width + box->padding[RIGHT] -
					SCROLLBAR_WIDTH,
					y_parent + box->y, clip, scale, ctx);
	}

	if (box->type == BOX_BLOCK || box->type == BOX_INLINE_BLOCK ||
	    box->type == BOX_TABLE_CELL || box->type == BOX_INLINE) {
		if (ctx->plot->clip(ctx, clip) != NSERROR_OK)
			return false;
	}

	return ((!plot->group_end) || (ctx->plot->group_end(ctx) == NSERROR_OK));
}

/**
 * Draw a CONTENT_HTML using the current set of plotters (plot).
 *
 * \param  c	 content of type CONTENT_HTML
 * \param  data	 redraw data for this content redraw
 * \param  clip	 current clip region
 * \param  ctx	 current redraw context
 * \return true if successful, false otherwise
 *
 * x, y, clip_[xy][01] are in target coordinates.
 */

bool html_redraw(struct content *c, struct content_redraw_data *data,
		const struct rect *clip, const struct redraw_context *ctx)
{
	html_content *html = (html_content *) c;
	struct box *box;
	bool result = true;
	bool select, select_only;
	plot_style_t pstyle_fill_bg = {
		.fill_type = PLOT_OP_TYPE_SOLID,
		.fill_colour = data->background_colour,
	};

	box = html->layout;
	assert(box);
	zroot_clip = *clip;		/* (patch 0037) */

	/* The select menu needs special treating because, when opened, it
	 * reaches beyond its layout box.
	 */
	select = false;
	select_only = false;
	if (ctx->interactive && html->visible_select_menu != NULL) {
		struct form_control *control = html->visible_select_menu;
		select = true;
		/* check if the redraw rectangle is completely inside of the
		   select menu */
		select_only = form_clip_inside_select_menu(control,
				data->scale, clip);
	}

	if (!select_only) {
		/* clear to background colour */
		result = (ctx->plot->clip(ctx, clip) == NSERROR_OK);

		if (html->background_colour != NS_TRANSPARENT)
			pstyle_fill_bg.fill_colour = html->background_colour;

		result &= (ctx->plot->rectangle(ctx, &pstyle_fill_bg, clip) == NSERROR_OK);

		/* (patch 0035) the scroll, for a click on a sticky box */
		zsticky_sy = html_redraw_view_y == INT_MIN ? INT_MIN :
				(int) (html_redraw_view_y / data->scale) - data->y;
		result &= html_redraw_box(html, box, data->x, data->y, clip,
				data->scale, pstyle_fill_bg.fill_colour, ctx);
	}

	if (select) {
		int menu_x, menu_y;
		box = html->visible_select_menu->box;
		box_coords(box, &menu_x, &menu_y);

		menu_x -= box->border[LEFT].width;
		menu_y += box->height + box->border[BOTTOM].width +
				box->padding[BOTTOM] + box->padding[TOP];
		result &= form_redraw_select_menu(html->visible_select_menu,
				data->x + menu_x, data->y + menu_y,
				data->scale, clip, ctx);
	}

	return result;

}
