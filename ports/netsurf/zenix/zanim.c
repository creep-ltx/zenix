/* SPDX-License-Identifier: GPL-2.0-only */
/* (DESIGN D120, docs/d120-js-module.md 5.4) CSS animations that run, Zenix patch 0032's code moved out of NetSurf's
 * css.c as it was (its ZWEB_JS block): compiled into the JavaScript part (/lib/zenith-web/js), whose entry (zjspart.c)
 * sets css.c's record hook and the box redraw's two hooks, so a browser that never loads the part carries none of
 * it. Patch 0041 leaves css.c calling nscss_anim_record when it is set. */
#include <string.h>
#include <strings.h>
#include <libwapcaplet/libwapcaplet.h>
#include <dom/dom.h>
#include "utils/errors.h"
#include "utils/corestrings.h"
#include "utils/utils.h"
#include "utils/log.h"
#include "content/content_protected.h"
#include "content/hlcache.h"
#include "css/css.h"
#include "css/internal.h"
#include "zanim.h"
#include "netsurf/types.h"

static const char *zan_skip_block(const char *p, const char *e)
{
	int d = 0;
	for (; p < e; p++) {
		if (*p == '{') d++;
		else if (*p == '}' && --d == 0) return p + 1;
		else if (*p == '"' || *p == '\'') {
			char q = *p;
			for (p++; p < e && *p != q; p++)
				if (*p == '\\') p++;
		} else if (*p == '/' && p + 1 < e && p[1] == '*') {
			const char *c = p + 2;
			while (c + 1 < e && !(c[0] == '*' && c[1] == '/')) c++;
			p = c + 1;
		}
	}
	return e;
}
/* (css.c's zan_skip_block above and this, patch 0031) */
static int zan_isname(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
			(c >= '0' && c <= '9') || c == '-' || c == '_';
}
/* (Zenix patch 0032) CSS animations run, zenith-web-js only: opacity and
 * transform (translate, scale, rotate) between an @keyframes' frames, at the
 * time since the element was first drawn, through box_anim_hook at each
 * redraw (no restyle, no layout: the box is drawn faded, offset, scaled or
 * turned), and its area drawn again every ZAK_MS while one runs. Other
 * properties of a keyframe are not animated (patch 0031 gives the end).
 * ZWEB_ANIM=0 in the environment: none run. */
#include <stdio.h>
#include <stdlib.h>
#include <nsutils/time.h>
#include "desktop/gui_internal.h"
#include "netsurf/misc.h"
#include "html/box.h"
#include "html/box_inspect.h"
#define ZAK_MS 80			/* (12.5 frames a second at most) */
#define ZAK_N 48			/* @keyframes kept (the newest win) */
#define ZAK_F 8				/* frames of one */
struct zak_f { short at; short op; char tf[64]; };	/* at 0-1000, op 0-1000 or -1 */
struct zak { char name[32]; int n; struct zak_f f[ZAK_F]; };
static struct zak *zak_tab[ZAK_N];
static int zak_next;
static void zak_cpy(char *d, size_t dn, const char *s, size_t n)
{
	while (n > 0 && (*s == ' ' || *s == '\n' || *s == '\t')) s++, n--;
	while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\n' || s[n - 1] == '\t' ||
			s[n - 1] == '}')) n--;
	if (n >= dn) n = dn - 1;
	memcpy(d, s, n);
	d[n] = 0;
}
/* a declaration's value in a block's text (opacity, transform), or NULL */
static const char *zak_decl(const char *b, const char *e, const char *prop, size_t *vn)
{
	size_t pl = strlen(prop);
	for (const char *p = b; p + pl < e; p++) {
		const char *v, *ve;
		if (strncasecmp(p, prop, pl) || (p > b && (zan_isname(p[-1]) || p[-1] == '-')))
			continue;
		for (v = p + pl; v < e && (*v == ' ' || *v == '\t'); v++)
			;
		if (v >= e || *v != ':')
			continue;
		for (ve = ++v; ve < e && *ve != ';' && *ve != '}'; ve++)
			;
		*vn = ve - v;
		return v;
	}
	return NULL;
}
void zak_record(const char *data, size_t len)
{
	const char *e = data + len;
	for (const char *p = data; p + 10 < e; p++) {
		const char *n, *q, *b, *be;
		struct zak *z;
		if (*p != '@')
			continue;
		q = p + 1;
		if (!strncasecmp(q, "-webkit-", 8)) q += 8;
		if (strncasecmp(q, "keyframes", 9))
			continue;
		n = q + 9;
		while (n < e && (*n == ' ' || *n == '\n' || *n == '\t')) n++;
		if (n < e && (*n == '"' || *n == '\'')) n++;
		q = n;
		while (q < e && zan_isname(*q)) q++;
		b = memchr(q, '{', e - q);
		if (b == NULL || q == n || q - n >= 32)
			continue;
		be = zan_skip_block(b, e);
		z = calloc(1, sizeof *z);
		if (z == NULL)
			return;
		memcpy(z->name, n, q - n);
		for (const char *f = b + 1; f < be - 1 && z->n < ZAK_F; ) {
			const char *fb = memchr(f, '{', (be - 1) - f), *fe, *v, *s;
			size_t vn;
			short op = -1;
			char tf[64] = "";
			if (fb == NULL)
				break;
			fe = zan_skip_block(fb, be);
			if ((v = zak_decl(fb + 1, fe, "opacity", &vn)) != NULL) {
				float o = 0, k = 0.1f;
				const char *c = v;
				while (c < v + vn && *c == ' ') c++;
				while (c < v + vn && *c >= '0' && *c <= '9') o = o * 10 + (*c++ - '0');
				if (c < v + vn && *c == '.')
					for (c++; c < v + vn && *c >= '0' && *c <= '9'; k /= 10)
						o += (*c++ - '0') * k;
				op = (short) (o > 1 ? 1000 : o * 1000);
			}
			if ((v = zak_decl(fb + 1, fe, "transform", &vn)) != NULL)
				zak_cpy(tf, sizeof tf, v, vn);
			/* each selector of the frame: from, to, N% */
			for (s = f; s < fb && z->n < ZAK_F; ) {
				int at = -1;
				while (s < fb && (*s == ' ' || *s == ',' || *s == '\n' || *s == '\t')) s++;
				if (s + 4 <= fb && !strncasecmp(s, "from", 4))
					at = 0, s += 4;
				else if (s + 2 <= fb && !strncasecmp(s, "to", 2))
					at = 1000, s += 2;
				else if (s < fb && *s >= '0' && *s <= '9') {
					float a = 0, k = 0.1f;
					while (s < fb && *s >= '0' && *s <= '9') a = a * 10 + (*s++ - '0');
					if (s < fb && *s == '.')
						for (s++; s < fb && *s >= '0' && *s <= '9'; k /= 10)
							a += (*s++ - '0') * k;
					at = a > 100 ? 1000 : (int) (a * 10);
					if (s < fb && *s == '%') s++;
				} else
					s++;
				if (at >= 0 && (op >= 0 || tf[0])) {
					struct zak_f *zf = &z->f[z->n++];
					zf->at = (short) at;
					zf->op = op;
					memcpy(zf->tf, tf, sizeof tf);
				}
			}
			f = fe;
		}
		if (z->n == 0) {
			free(z);
		} else {
			int i, k = -1;
			for (i = 1; i < z->n; i++) {	/* (by their place) */
				struct zak_f t = z->f[i];
				int j = i;
				while (j > 0 && z->f[j - 1].at > t.at) { z->f[j] = z->f[j - 1]; j--; }
				z->f[j] = t;
			}
			for (i = 0; i < ZAK_N; i++)
				if (zak_tab[i] && !strcmp(zak_tab[i]->name, z->name)) k = i;
			if (k < 0) {
				k = zak_next;
				zak_next = (zak_next + 1) % ZAK_N;
			}
			free(zak_tab[k]);
			zak_tab[k] = z;
		}
		p = be - 1;
	}
}

/* a transform text's translate (px, or % of the box's size: w, h), scale and
 * rotation (degrees) */
struct zak_t { float tx, ty, sc, rot; };
static float zak_num(const char **pp, const char **unit)
{
	const char *p = *pp;
	float v = 0, k = 0.1f;
	bool neg = false;
	while (*p == ' ' || *p == ',') p++;
	if (*p == '-') { neg = true; p++; } else if (*p == '+') p++;
	while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
	if (*p == '.')
		for (p++; *p >= '0' && *p <= '9'; k /= 10)
			v += (*p++ - '0') * k;
	*unit = p;
	while ((*p >= 'a' && *p <= 'z') || *p == '%') p++;
	*pp = p;
	return neg ? -v : v;
}
static void zak_parse(const char *t, float w, float h, float em, struct zak_t *o)
{
	o->tx = o->ty = o->rot = 0;
	o->sc = 1;
	while (t != NULL && *t) {
		const char *f = t, *u;
		while (*t && *t != '(') t++;
		if (!*t)
			break;
		t++;
		if (!strncasecmp(f, "translate", 9)) {
			int ax = (f[9] | 32) == 'x' ? 1 : (f[9] | 32) == 'y' ? 2 : 0;
			float v = zak_num(&t, &u);
			float d = *u == '%' ? v * (ax == 2 ? h : w) / 100 :
				!strncmp(u, "em", 2) || !strncmp(u, "rem", 3) ? v * em : v;
			if (ax == 2)
				o->ty = d;
			else {
				o->tx = d;
				if (ax == 0 && *t != ')') {
					v = zak_num(&t, &u);
					o->ty = *u == '%' ? v * h / 100 :
						!strncmp(u, "em", 2) ? v * em : v;
				}
			}
		} else if (!strncasecmp(f, "scale", 5)) {
			float v = zak_num(&t, &u);
			o->sc *= *u == '%' ? v / 100 : v;
		} else if (!strncasecmp(f, "rotate", 6)) {
			float v = zak_num(&t, &u);
			o->rot = !strncmp(u, "turn", 4) ? v * 360 :
				!strncmp(u, "rad", 3) ? v * 57.29578f : v;
		}
		while (*t && *t != ')') t++;
		if (*t) t++;
		while (*t == ' ') t++;
	}
}

/* the timing functions: cubic-bezier(x1, y1, x2, y2) at x, solved by halving */
static float zak_bez(float x1, float y1, float x2, float y2, float x)
{
	float lo = 0, hi = 1, t = x;
	for (int i = 0; i < 12; i++) {
		float u = 1 - t, bx = 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t;
		if (bx < x) lo = t; else hi = t;
		t = (lo + hi) / 2;
	}
	{
		float u = 1 - t;
		return 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t;
	}
}
static float zak_ease(const char *tf, float p)
{
	if (tf == NULL || !strncmp(tf, "ease-in-out", 11))
		return tf == NULL ? zak_bez(0.25f, 0.1f, 0.25f, 1, p) : zak_bez(0.42f, 0, 0.58f, 1, p);
	if (!strncmp(tf, "linear", 6)) return p;
	if (!strncmp(tf, "ease-in", 7)) return zak_bez(0.42f, 0, 1, 1, p);
	if (!strncmp(tf, "ease-out", 8)) return zak_bez(0, 0, 0.58f, 1, p);
	if (!strncmp(tf, "step-end", 8) || !strncmp(tf, "steps", 5)) return p < 1 ? 0 : 1;
	if (!strncmp(tf, "step-start", 10)) return p > 0 ? 1 : 0;
	if (!strncmp(tf, "cubic-bezier(", 13)) {
		const char *t = tf + 13, *u;
		float a = zak_num(&t, &u), b = zak_num(&t, &u), c = zak_num(&t, &u), d = zak_num(&t, &u);
		return zak_bez(a, b, c, d, p);
	}
	return zak_bez(0.25f, 0.1f, 0.25f, 1, p);	/* ease */
}

/* an animation's parts: from its shorthand, then its longhands */
struct zak_spec { char name[32]; float dur, delay, count; int fill, alt; char tf[40]; };
static float zak_time(const char *t, const char **end)
{
	const char *u;
	float v = zak_num(&t, &u);
	*end = t;
	return !strncmp(u, "ms", 2) ? v : v * 1000;
}
static void zak_spec(const css_computed_style *st, struct zak_spec *s)
{
	lwc_string *l;
	const char *t;
	int times = 0;
	memset(s, 0, sizeof *s);
	s->count = 1;
	if ((l = css_computed_zx(st, CSS_ZX_ANIMATION)) != NULL) {
		for (t = lwc_string_data(l); *t && *t != ',';) {
			const char *w = t;
			while (*t == ' ') t++;
			w = t;
			if ((*t >= '0' && *t <= '9') || *t == '.' || *t == '-') {
				const char *e, *u = t;
				while ((*u >= '0' && *u <= '9') || *u == '.' || *u == '-') u++;
				if (*u == 's' || (u[0] == 'm' && u[1] == 's')) {
					float v = zak_time(t, &e);
					if (times++ == 0) s->dur = v; else s->delay = v;
				} else {
					const char *uu;
					s->count = zak_num(&t, &uu);
					e = t;
				}
				t = e;
			} else {
				while (*t && *t != ' ' && *t != ',') {
					if (*t == '(') { while (*t && *t != ')') t++; if (*t) t++; break; }
					t++;
				}
				if (!strncmp(w, "infinite", 8)) s->count = 1e9f;
				else if (!strncmp(w, "forwards", 8)) s->fill |= 1;
				else if (!strncmp(w, "backwards", 9)) s->fill |= 2;
				else if (!strncmp(w, "both", 4)) s->fill = 3;
				else if (!strncmp(w, "alternate", 9)) s->alt = 1;
				else if (!strncmp(w, "reverse", 7)) s->alt = 2;
				else if (!strncmp(w, "linear", 6) || !strncmp(w, "ease", 4) ||
						!strncmp(w, "cubic-bezier", 12) || !strncmp(w, "step", 4))
					zak_cpy(s->tf, sizeof s->tf, w, t - w);
				else if (strncmp(w, "normal", 6) && strncmp(w, "none", 4) &&
						strncmp(w, "running", 7) && strncmp(w, "paused", 6) && t > w)
					zak_cpy(s->name, sizeof s->name, w, t - w);
			}
			while (*t == ' ') t++;
		}
	}
	if ((l = css_computed_zx(st, CSS_ZX_ANIMATION_NAME)) != NULL)
		zak_cpy(s->name, sizeof s->name, lwc_string_data(l), lwc_string_length(l));
	if ((l = css_computed_zx(st, CSS_ZX_ANIMATION_DURATION)) != NULL)
		s->dur = zak_time(lwc_string_data(l), &t);
	if ((l = css_computed_zx(st, CSS_ZX_ANIMATION_DELAY)) != NULL)
		s->delay = zak_time(lwc_string_data(l), &t);
	if ((l = css_computed_zx(st, CSS_ZX_ANIMATION_ITERATION_COUNT)) != NULL) {
		const char *u;
		t = lwc_string_data(l);
		s->count = !strncmp(t, "infinite", 8) ? 1e9f : zak_num(&t, &u);
	}
	if ((l = css_computed_zx(st, CSS_ZX_ANIMATION_FILL_MODE)) != NULL) {
		t = lwc_string_data(l);
		s->fill = !strncmp(t, "both", 4) ? 3 : !strncmp(t, "forwards", 8) ? 1 :
			!strncmp(t, "backwards", 9) ? 2 : 0;
	}
	if ((l = css_computed_zx(st, CSS_ZX_ANIMATION_TIMING_FUNCTION)) != NULL)
		zak_cpy(s->tf, sizeof s->tf, lwc_string_data(l), lwc_string_length(l));
	{
		size_t k = strcspn(s->name, ", ");
		s->name[k] = 0;
	}
}

/* when each animated element was first drawn, and the areas to draw again */
#define ZAK_E 64
static struct { const void *node; const void *html; uint64_t t0; } zak_el[ZAK_E];
static int zak_eln;
#define ZAK_R 16
static struct rect zak_area[ZAK_R];
static int zak_nr, zak_on = -1;
static const struct html_content *zak_html;	/* (the page the tick draws) */
static bool zak_sched;
static int zak_delay = ZAK_MS;
static void zak_tick(void *p)
{
	int i, n = zak_nr;
	struct rect a[ZAK_R];
	static int log = -1;
	static unsigned frames;
	static uint64_t spent, since;
	uint64_t t0 = 0, t1;
	zak_sched = false;
	if (p != zak_html)
		return;
	memcpy(a, zak_area, sizeof a);
	zak_nr = 0;
	if (log < 0)
		log = getenv("ZWEB_ANIMLOG") != NULL;
	nsu_getmonotonic_ms(&t0);
	for (i = 0; i < n; i++)
		content__request_redraw((struct content *) p, a[i].x0, a[i].y0,
				a[i].x1 - a[i].x0, a[i].y1 - a[i].y0);
	{
		/* (the 68020: a frame that took d ms is followed by a pause
		 * of at least d, so animations take at most half the CPU) */
		uint64_t d;
		nsu_getmonotonic_ms(&d);
		d -= t0;
		zak_delay = d > ZAK_MS ? (int) (d > 2000 ? 2000 : d) : ZAK_MS;
	}
	if (log) {		/* (ZWEB_ANIMLOG: the frames' cost, every 5 s) */
		nsu_getmonotonic_ms(&t1);
		frames++;
		spent += t1 - t0;
		if (since == 0)
			since = t0;
		if (t1 - since >= 5000) {
			fprintf(stderr, "zenith-web-js: animations: %u frames in %u ms, "
					"%u ms drawing them\n", frames,
					(unsigned) (t1 - since), (unsigned) spent);
			frames = 0;
			spent = 0;
			since = t1;
		}
	}
}
void zak_forget(const struct html_content *html)
{
	int i, k = 0;
	if (zak_html == html) {
		guit->misc->schedule(-1, zak_tick, (void *) html);
		zak_sched = false;
		zak_html = NULL;
		zak_nr = 0;
	}
	for (i = 0; i < zak_eln; i++)
		if (zak_el[i].html != html)
			zak_el[k++] = zak_el[i];
	zak_eln = k;
}
static void zak_want(const struct html_content *html, const struct rect *r)
{
	int i;
	if (zak_html != html) {
		if (zak_sched && zak_html != NULL)
			guit->misc->schedule(-1, zak_tick, (void *) zak_html);
		zak_sched = false;
		zak_html = html;
		zak_nr = 0;
	}
	(void) i;
	if (zak_nr == 0)		/* (one area holding them all: every
					 * box drawn at the same moment, no
					 * seams where two areas meet) */
		zak_area[zak_nr++] = *r;
	else {
		struct rect *u = &zak_area[0];
		if (r->x0 < u->x0) u->x0 = r->x0;
		if (r->y0 < u->y0) u->y0 = r->y0;
		if (r->x1 > u->x1) u->x1 = r->x1;
		if (r->y1 > u->y1) u->y1 = r->y1;
	}
	if (!zak_sched) {
		zak_sched = true;
		guit->misc->schedule(zak_delay, zak_tick, (void *) html);
	}
}
bool zak_hook(const struct html_content *html, struct box *box, struct box_anim *out)
{
	struct zak_spec sp;
	struct zak *z = NULL;
	struct zak_t ta, tb, base;
	uint64_t now;
	float t, p, w, h, em, op0 = 1;
	int i, e, it;
	const struct zak_f *fa = NULL, *fb = NULL;
	lwc_string *l;
	css_fixed opf;

	if (zak_on < 0) {
		const char *v = getenv("ZWEB_ANIM");
		zak_on = !(v != NULL && *v == '0');
	}
	if (!zak_on || (css_computed_zx(box->style, CSS_ZX_ANIMATION) == NULL &&
			css_computed_zx(box->style, CSS_ZX_ANIMATION_NAME) == NULL))
		return false;
	zak_spec(box->style, &sp);
	if (!sp.name[0] || sp.dur <= 0)
		return false;
	for (i = 0; i < ZAK_N; i++)
		if (zak_tab[i] && !strcmp(zak_tab[i]->name, sp.name)) { z = zak_tab[i]; break; }
	if (z == NULL)
		return false;
	nsu_getmonotonic_ms(&now);
	for (e = 0; e < zak_eln; e++)
		if (zak_el[e].node == box->node && zak_el[e].html == html)
			break;
	if (e == zak_eln) {
		if (zak_eln == ZAK_E)		/* (full: the oldest goes) */
			memmove(zak_el, zak_el + 1, --zak_eln * sizeof zak_el[0]);
		e = zak_eln++;
		zak_el[e].node = box->node;
		zak_el[e].html = html;
		zak_el[e].t0 = now;
	}
	t = (float) (now - zak_el[e].t0) - sp.delay;
	if (t >= sp.dur * sp.count)
		return false;		/* (over: its own style, patch 0031's end) */
	w = box->padding[LEFT] + box->width + box->padding[RIGHT];
	h = box->padding[TOP] + box->height + box->padding[BOTTOM];
	{
		int x, y, m = 0;
		struct rect r;
		box_coords(box, &x, &y);
		for (i = 0; i < z->n; i++)	/* (room for the largest move) */
			if (z->f[i].tf[0]) {
				struct zak_t q;
				int d;
				zak_parse(z->f[i].tf, w, h, 16, &q);
				d = (int) ((q.tx < 0 ? -q.tx : q.tx) + (q.ty < 0 ? -q.ty : q.ty)) + 2;
				if (q.sc != 1 || q.rot != 0)
					d += (int) ((w + h) * (q.sc > 1 ? q.sc : 1));
				if (d > m) m = d;
			}
		r.x0 = x + box->descendant_x0 - m;
		r.y0 = y + box->descendant_y0 - m;
		r.x1 = x + box->descendant_x1 + m;
		r.y1 = y + box->descendant_y1 + m;
		zak_want(html, &r);
	}
	if (t < 0) {
		if (!(sp.fill & 2))
			return false;	/* (waiting: its own style) */
		t = 0;
	}
	it = (int) (t / sp.dur);
	p = (t - it * sp.dur) / sp.dur;
	if ((sp.alt == 1 && (it & 1)) || sp.alt == 2)
		p = 1 - p;
	p = zak_ease(sp.tf[0] ? sp.tf : NULL, p);
	/* the frames either side (a missing 0 % or 100 %: its own style) */
	for (i = 0; i < z->n; i++) {
		if (z->f[i].at <= p * 1000) fa = &z->f[i];
		if (z->f[i].at >= p * 1000 && fb == NULL) fb = &z->f[i];
	}
	if (css_computed_opacity(box->style, &opf) == CSS_OPACITY_SET)
		op0 = FIXTOFLT(opf);
	{
		css_fixed fsz = 0;
		css_unit fu = CSS_UNIT_PX;
		css_computed_font_size(box->style, &fsz, &fu);
		em = fu == CSS_UNIT_PX && fsz > 0 ? FIXTOFLT(fsz) : 16;
	}
	l = css_computed_zx(box->style, CSS_ZX_TRANSFORM);
	zak_parse(l != NULL ? lwc_string_data(l) : NULL, w, h, em, &base);
	{
		float a0 = fa ? fa->at / 1000.0f : 0, a1 = fb ? fb->at / 1000.0f : 1;
		float k = a1 > a0 ? (p - a0) / (a1 - a0) : 0;
		float oa = fa && fa->op >= 0 ? fa->op / 1000.0f : op0;
		float ob = fb && fb->op >= 0 ? fb->op / 1000.0f : op0;
		bool any_tf = (fa && fa->tf[0]) || (fb && fb->tf[0]);
		static char tx[64];
		if (fa && fa->tf[0]) zak_parse(fa->tf, w, h, em, &ta); else ta = base;
		if (fb && fb->tf[0]) zak_parse(fb->tf, w, h, em, &tb); else tb = base;
		out->opacity = ((fa && fa->op >= 0) || (fb && fb->op >= 0)) ?
			oa + (ob - oa) * k : -1;
		if (out->opacity > 1) out->opacity = 1;
		if (any_tf) {
			float sc = ta.sc + (tb.sc - ta.sc) * k, rot = ta.rot + (tb.rot - ta.rot) * k;
			out->dx = ta.tx + (tb.tx - ta.tx) * k - base.tx;
			out->dy = ta.ty + (tb.ty - ta.ty) * k - base.ty;
			snprintf(tx, sizeof tx, "scale(%d.%03d) rotate(%ddeg)", (int) sc,
					(int) ((sc - (int) sc) * 1000), (int) (rot < 0 ? rot - 0.5f : rot + 0.5f));
			out->transform = tx;
		}
	}
	return true;
}
