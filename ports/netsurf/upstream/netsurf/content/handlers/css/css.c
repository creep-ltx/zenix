/*
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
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

#include <string.h>
#include <strings.h>
#include <assert.h>
#include <libwapcaplet/libwapcaplet.h>
#include <dom/dom.h>

#include "utils/errors.h"
#include "utils/corestrings.h"
#include "utils/utils.h"
#include "utils/http.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "content/content_protected.h"
#include "content/content_factory.h"
#include "content/fetch.h"
#include "content/hlcache.h"
#include "desktop/system_colour.h"

#include "css/css.h"
#include "css/hints.h"
#include "css/internal.h"

/* Define to trace import fetches */
#undef NSCSS_IMPORT_TRACE

/** Screen DPI in fixed point units: defaults to 90, which RISC OS uses */
css_fixed nscss_screen_dpi = F_90;

struct content_css_data;

/**
 * Type of callback called when a CSS object has finished
 *
 * \param css  CSS object that has completed
 * \param pw   Client-specific data
 */
typedef void (*nscss_done_callback)(struct content_css_data *css, void *pw);

/**
 * CSS content data
 */
struct content_css_data
{
	css_stylesheet *sheet;		/**< Stylesheet object */
	char *charset;			/**< Character set of stylesheet */
	struct nscss_import *imports;	/**< Array of imported sheets */
	uint32_t import_count;		/**< Number of sheets imported */
	uint32_t next_to_register;	/**< Index of next import to register */
	nscss_done_callback done;	/**< Completion callback */
	void *pw;			/**< Client data */
	char *zbuf;			/**< the text kept for the rewrite hook (Zenix patch 0010; 0031: both browsers) */
	size_t zlen, zcap;
};

/* Zenix patch 0010: the front end's rewrite of a style sheet's whole text
 * before libcss reads it (CSS custom properties, var()), or NULL. It returns
 * a new text (malloc) or NULL for no change. Both browsers (patch 0034: it
 * was zenith-web-js's copy of this file only). */
char *(*nscss_rewrite_hook)(const char *data, size_t len, size_t *outlen) = NULL;

/**
 * CSS content data
 */
typedef struct nscss_content
{
	struct content base;		/**< Underlying content object */

	struct content_css_data data;	/**< CSS data */
} nscss_content;

/**
 * Context for import fetches
 */
typedef struct {
	struct content_css_data *css;		/**< Object containing import */
	uint32_t index;				/**< Index into parent sheet's
						 *   imports array */
} nscss_import_ctx;

static bool nscss_convert(struct content *c);
static void nscss_destroy(struct content *c);
static nserror nscss_clone(const struct content *old, struct content **newc);
static bool nscss_matches_quirks(const struct content *c, bool quirks);
static content_type nscss_content_type(void);

static nserror nscss_create_css_data(struct content_css_data *c,
		const char *url, const char *charset, bool quirks,
		nscss_done_callback done, void *pw);
static css_error nscss_process_css_data(struct content_css_data *c, const char *data,
		unsigned int size);
static css_error nscss_convert_css_data(struct content_css_data *c);
char *nscss_animation_ends(const char *data, size_t len, size_t *outlen);
static void nscss_destroy_css_data(struct content_css_data *c);

static void nscss_content_done(struct content_css_data *css, void *pw);
static css_error nscss_handle_import(void *pw, css_stylesheet *parent,
		lwc_string *url);
static nserror nscss_import(hlcache_handle *handle,
		const hlcache_event *event, void *pw);
static css_error nscss_import_complete(nscss_import_ctx *ctx);

static css_error nscss_register_imports(struct content_css_data *c);
static css_error nscss_register_import(struct content_css_data *c,
		const hlcache_handle *import);


static css_stylesheet *blank_import;


/**
 * Initialise a CSS content
 *
 * \param handler content handler
 * \param imime_type mime-type
 * \param params Content-Type parameters
 * \param llcache handle to content
 * \param fallback_charset The character set to fallback to.
 * \param quirks allow quirks
 * \param c Content to initialise
 * \return NSERROR_OK or error cod eon faliure
 */
static nserror
nscss_create(const content_handler *handler,
	     lwc_string *imime_type,
	     const http_parameter *params,
	     llcache_handle *llcache,
	     const char *fallback_charset,
	     bool quirks,
	     struct content **c)
{
	nscss_content *result;
	const char *charset = NULL;
	const char *xnsbase = NULL;
	lwc_string *charset_value = NULL;
	nserror error;

	result = calloc(1, sizeof(nscss_content));
	if (result == NULL)
		return NSERROR_NOMEM;

	error = content__init(&result->base, handler, imime_type,
			params, llcache, fallback_charset, quirks);
	if (error != NSERROR_OK) {
		free(result);
		return error;
	}

	/* Find charset specified on HTTP layer, if any */
	error = http_parameter_list_find_item(params, corestring_lwc_charset,
			&charset_value);
	if (error != NSERROR_OK || lwc_string_length(charset_value) == 0) {
		/* No charset specified, use fallback, if any */
		/** \todo libcss will take this as gospel, which is wrong */
		charset = fallback_charset;
	} else {
		charset = lwc_string_data(charset_value);
	}

	/* Compute base URL for stylesheet */
	xnsbase = llcache_handle_get_header(llcache, "X-NS-Base");
	if (xnsbase == NULL) {
		xnsbase = nsurl_access(content_get_url(&result->base));
	}

	error = nscss_create_css_data(&result->data,
			xnsbase, charset, result->base.quirks,
			nscss_content_done, result);
	if (error != NSERROR_OK) {
		content_broadcast_error(&result->base, NSERROR_NOMEM, NULL);
		if (charset_value != NULL)
			lwc_string_unref(charset_value);
		free(result);
		return error;
	}

	if (charset_value != NULL)
		lwc_string_unref(charset_value);

	*c = (struct content *) result;

	return NSERROR_OK;
}

/**
 * Create a struct content_css_data, creating a stylesheet object
 *
 * \param c        Struct to populate
 * \param url      URL of stylesheet
 * \param charset  Stylesheet charset
 * \param quirks   Stylesheet quirks mode
 * \param done     Callback to call when content has completed
 * \param pw       Client data for \a done
 * \return NSERROR_OK on success, NSERROR_NOMEM on memory exhaustion
 */
static nserror nscss_create_css_data(struct content_css_data *c,
		const char *url, const char *charset, bool quirks,
		nscss_done_callback done, void *pw)
{
	css_error error;
	css_stylesheet_params params;

	c->pw = pw;
	c->done = done;
	c->next_to_register = (uint32_t) -1;
	c->import_count = 0;
	c->imports = NULL;
	c->zbuf = NULL;
	c->zlen = c->zcap = 0;
	if (charset != NULL)
		c->charset = strdup(charset);
	else
		c->charset = NULL;

	params.params_version = CSS_STYLESHEET_PARAMS_VERSION_1;
	params.level = CSS_LEVEL_DEFAULT;
	params.charset = charset;
	params.url = url;
	params.title = NULL;
	params.allow_quirks = quirks;
	params.inline_style = false;
	params.resolve = nscss_resolve_url;
	params.resolve_pw = NULL;
	params.import = nscss_handle_import;
	params.import_pw = c;
	params.color = ns_system_colour;
	params.color_pw = NULL;
	params.font = NULL;
	params.font_pw = NULL;

	error = css_stylesheet_create(&params, &c->sheet);
	if (error != CSS_OK) {
		return NSERROR_NOMEM;
	}

	return NSERROR_OK;
}

/**
 * Process CSS source data
 *
 * \param c     Content structure
 * \param data  Data to process
 * \param size  Number of bytes to process
 * \return true on success, false on failure
 */
static bool
nscss_process_data(struct content *c, const char *data, unsigned int size)
{
	nscss_content *css = (nscss_content *) c;
	css_error error;

	error = nscss_process_css_data(&css->data, data, size);
	if (error != CSS_OK && error != CSS_NEEDDATA) {
		content_broadcast_error(c, NSERROR_CSS, NULL);
	}

	return (error == CSS_OK || error == CSS_NEEDDATA);
}

/**
 * Process CSS data
 *
 * \param c     CSS content object
 * \param data  Data to process
 * \param size  Number of bytes to process
 * \return CSS_OK on success, appropriate error otherwise
 */
static css_error nscss_process_css_data(struct content_css_data *c,
		const char *data, unsigned int size)
{
	{
		/* (kept whole for the rewrites, read at the conversion) */
		if (c->zlen + size > c->zcap) {
			size_t cap = c->zcap ? c->zcap : 4096;
			char *b;
			while (cap < c->zlen + size)
				cap *= 2;
			b = realloc(c->zbuf, cap);
			if (b == NULL)
				return CSS_NOMEM;
			c->zbuf = b;
			c->zcap = cap;
		}
		memcpy(c->zbuf + c->zlen, data, size);
		c->zlen += size;
		return CSS_NEEDDATA;
	}
}

/**
 * Convert a CSS content ready for use
 *
 * \param c  Content to convert
 * \return true on success, false on failure
 */
bool nscss_convert(struct content *c)
{
	nscss_content *css = (nscss_content *) c;
	css_error error;

	error = nscss_convert_css_data(&css->data);
	if (error != CSS_OK) {
		content_broadcast_error(c, NSERROR_CSS, NULL);
		return false;
	}

	return true;
}


/* (Zenix patch 0031) CSS animations are not run: an element an animation
 * would leave at its last keyframe (animation-fill-mode forwards or both, a
 * finite count) gets that keyframe's declarations at the end of its own
 * rule, so a fade-in from opacity 0 is not hidden for good; without a fill
 * the end state is the element's own style already. @keyframes and the
 * rules naming them in the same sheet. A new text (malloc) or NULL. */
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
#define ZAN_MAX 32
struct zan_kf { const char *name; size_t nl; const char *decl; size_t dl; };
static int zan_isname(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
			(c >= '0' && c <= '9') || c == '-' || c == '_';
}
/* the animation's name and whether it ends held (forwards/both, finite)
 * from a declaration block */
static bool zan_find(const char *b, const char *e, const char **name,
		size_t *nl)
{
	bool fill = false, inf = false;
	*name = NULL;
	for (const char *p = b; p < e; ) {
		const char *s = p, *v, *ve;
		size_t pl;
		while (p < e && *p != ';') p++;
		v = memchr(s, ':', p - s);
		if (v != NULL) {
			while (s < v && (*s == ' ' || *s == '\n' || *s == '\t' || *s == '\r')) s++;
			pl = v - s;
			while (pl > 0 && (s[pl - 1] == ' ' || s[pl - 1] == '\t')) pl--;
			v++;
			ve = p;
			if ((pl == 9 && !strncasecmp(s, "animation", 9)) ||
					(pl == 14 && !strncasecmp(s, "animation-name", 14)) ||
					(pl == 19 && !strncasecmp(s, "animation-fill-mode", 19)) ||
					(pl == 25 && !strncasecmp(s, "animation-iteration-count", 25))) {
				/* each word of the value */
				for (const char *w = v; w < ve; ) {
					const char *ws;
					size_t wl;
					while (w < ve && !zan_isname(*w)) {
						if (*w == '(') {
							while (w < ve && *w != ')') w++;
						}
						if (w < ve) w++;
					}
					ws = w;
					while (w < ve && zan_isname(*w)) w++;
					wl = w - ws;
					if (wl == 0) continue;
					if ((wl == 8 && !strncasecmp(ws, "forwards", 8)) ||
							(wl == 4 && !strncasecmp(ws, "both", 4)))
						fill = true;
					else if (wl == 8 && !strncasecmp(ws, "infinite", 8))
						inf = true;
					else if (pl != 19 && pl != 25 &&
							!(ws[0] >= '0' && ws[0] <= '9') &&
							!(ws[0] == '-' && wl > 1 && ws[1] >= '0' && ws[1] <= '9') &&
							!(wl > 1 && ws[0] == '.') &&
							strncasecmp(ws, "ease", 4) &&
							strncasecmp(ws, "linear", 6) &&
							strncasecmp(ws, "step", 4) &&
							strncasecmp(ws, "cubic-bezier", 12) &&
							strncasecmp(ws, "normal", wl) &&
							strncasecmp(ws, "reverse", wl) &&
							strncasecmp(ws, "alternate", 9) &&
							strncasecmp(ws, "backwards", wl) &&
							strncasecmp(ws, "none", wl) &&
							strncasecmp(ws, "running", wl) &&
							strncasecmp(ws, "paused", wl) &&
							strncasecmp(ws, "initial", wl) &&
							strncasecmp(ws, "inherit", wl)) {
						*name = ws;
						*nl = wl;
					}
				}
			}
		}
		if (p < e) p++;
	}
	return fill && !inf && *name != NULL;
}
static bool zan_add(char **o, size_t *n, size_t *cap, const char *s,
		size_t l)
{
	if (*n + l + 1 > *cap) {
		size_t c = (*n + l + 1) * 2 + 256;
		char *t = realloc(*o, c);
		if (t == NULL)
			return false;
		*o = t;
		*cap = c;
	}
	memcpy(*o + *n, s, l);
	*n += l;
	return true;
}
/* a position's side keyword: 1 left, 2 right, 3 top, 4 bottom, 5 center */
static int zbg_side(const char *w, size_t l)
{
	return (l == 4 && !strncasecmp(w, "left", 4)) ? 1 :
		(l == 5 && !strncasecmp(w, "right", 5)) ? 2 :
		(l == 3 && !strncasecmp(w, "top", 3)) ? 3 :
		(l == 6 && !strncasecmp(w, "bottom", 6)) ? 4 :
		(l == 6 && !strncasecmp(w, "center", 6)) ? 5 : 0;
}
static bool zbg_len(const char *w, size_t l)
{
	return l > 0 && ((w[0] >= '0' && w[0] <= '9') || w[0] == '.' ||
			w[0] == '-' || w[0] == '+' || !strncasecmp(w, "calc(", 5));
}
/* (Zenix patch 0031) a background declaration libcss 0.9.2 cannot read:
 * "background: … position / size …" (the size as background-size) and a
 * position with offsets from its sides ("right 10px top 5px": as
 * calc(100% - 10px) 5px); its new text in rw, its length, or 0 */
static size_t zbg_rewrite(const char *d, const char *colon, const char *de,
		char *rw, size_t cap)
{
	const char *n = d, *v = colon + 1, *w[16], *slash = NULL;
	size_t nl, wl[16], o = 0;
	int nw = 0, k, depth = 0, pos0 = -1, sides = 0;
	bool shorthand, imp = false;
	char posbuf[200];
	posbuf[0] = 0;
	while (n < colon && (*n == ' ' || *n == '\n' || *n == '\t' || *n == '\r'))
		n++;
	nl = colon - n;
	while (nl > 0 && (n[nl - 1] == ' ' || n[nl - 1] == '\t'))
		nl--;
	shorthand = nl == 10 && !strncasecmp(n, "background", 10);
	if (!shorthand && !(nl == 19 && !strncasecmp(n, "background-position", 19)))
		return 0;
	/* its words, functions whole */
	for (const char *p = v; p < de && nw < 16; ) {
		while (p < de && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r' || *p == ','))
			p++;
		if (p >= de)
			break;
		if (*p == '/') {
			slash = p;
			w[nw] = p;
			wl[nw++] = 1;
			p++;
			continue;
		}
		if (*p == '!') {
			imp = true;
			break;
		}
		w[nw] = p;
		depth = 0;
		while (p < de && (depth > 0 || (*p != ' ' && *p != '\n' && *p != '\t' && *p != '/' && *p != ','))) {
			if (*p == '(') depth++;
			else if (*p == ')') depth--;
			p++;
		}
		wl[nw] = p - w[nw];
		nw++;
	}
	/* a run of side keywords and lengths with an offset after a side */
	for (k = 0; k < nw; k++)
		if (zbg_side(w[k], wl[k]) && k + 1 < nw && zbg_len(w[k + 1], wl[k + 1]) &&
				zbg_side(w[k], wl[k]) != 5) {
			pos0 = k;
			break;
		}
	if (pos0 >= 0)
		for (k = pos0; k < nw && (zbg_side(w[k], wl[k]) || zbg_len(w[k], wl[k])); k++)
			sides++;
	if (slash == NULL && pos0 < 0)
		return 0;
#define ZB_PUT(s, l) do { size_t _l = (l); if (o + _l + 1 >= cap) return 0; memcpy(rw + o, (s), _l); o += _l; } while (0)
	ZB_PUT(n, nl);
	ZB_PUT(":", 1);
	for (k = 0; k < nw; k++) {
		if (k == pos0) {
			/* side [offset] side [offset] -> x y */
			char xs[96] = "0%", ys[96] = "0%";
			int j = pos0;
			while (j < pos0 + sides) {
				int sd = zbg_side(w[j], wl[j]);
				const char *off = "0px";
				size_t offl = 3;
				char *dst;
				if (sd == 0) { j++; continue; }
				if (j + 1 < pos0 + sides && zbg_len(w[j + 1], wl[j + 1])) {
					off = w[j + 1];
					offl = wl[j + 1] < 60 ? wl[j + 1] : 60;
					j++;
				}
				j++;
				dst = sd == 1 || sd == 2 ? xs : ys;
				if (sd == 5)
					snprintf(dst, 96, "50%%");
				else if (sd == 2 || sd == 4)
					snprintf(dst, 96, "calc(100%% - %.*s)", (int) offl, off);
				else
					snprintf(dst, 96, "%.*s", (int) offl, off);
			}
			if (shorthand) {
				/* (the shorthand does not read calc():
				 * its own declaration after it) */
				snprintf(posbuf, sizeof posbuf, "%s %s", xs, ys);
			} else {
				ZB_PUT(" ", 1);
				ZB_PUT(xs, strlen(xs));
				ZB_PUT(" ", 1);
				ZB_PUT(ys, strlen(ys));
			}
			k = pos0 + sides - 1;
			continue;
		}
		if (w[k] == slash) {
			/* the size: up to two words after it, to background-size */
			int m = k + 1, cnt = 0;
			while (m < nw && cnt < 2 && (zbg_len(w[m], wl[m]) ||
					(wl[m] == 4 && !strncasecmp(w[m], "auto", 4)) ||
					(wl[m] == 5 && !strncasecmp(w[m], "cover", 5)) ||
					(wl[m] == 7 && !strncasecmp(w[m], "contain", 7)))) {
				m++;
				cnt++;
			}
			k = m - 1;
			continue;
		}
		ZB_PUT(" ", 1);
		ZB_PUT(w[k], wl[k]);
	}
	if (imp)
		ZB_PUT(" !important", 11);
	if (posbuf[0] != 0) {
		ZB_PUT(";background-position:", 21);
		ZB_PUT(posbuf, strlen(posbuf));
		if (imp)
			ZB_PUT(" !important", 11);
	}
	if (slash != NULL && shorthand) {
		int m;
		for (m = 0; m < nw && w[m] != slash; m++)
			;
		ZB_PUT(";background-size:", 17);
		for (k = m + 1; k < nw && k <= m + 2; k++) {
			if (!(zbg_len(w[k], wl[k]) || (wl[k] == 4 && !strncasecmp(w[k], "auto", 4)) ||
					(wl[k] == 5 && !strncasecmp(w[k], "cover", 5)) ||
					(wl[k] == 7 && !strncasecmp(w[k], "contain", 7))))
				break;
			ZB_PUT(" ", 1);
			ZB_PUT(w[k], wl[k]);
		}
		if (imp)
			ZB_PUT(" !important", 11);
	}
#undef ZB_PUT
	return o;
}
char *nscss_animation_ends(const char *data, size_t len, size_t *outlen);
char *nscss_animation_ends(const char *data, size_t len, size_t *outlen)
{
	struct zan_kf kf[ZAN_MAX];
	int nk = 0, i;
	const char *e = data + len, *p;
	char *out = NULL;
	size_t on = 0, cap = 0, from = 0;

	/* the @keyframes: each one's last (100% / to) keyframe */
	for (p = data; p + 10 < e && nk < ZAN_MAX; p++) {
		const char *n, *b, *be, *q;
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
		if (b == NULL || q == n)
			continue;
		be = zan_skip_block(b, e);
		kf[nk].name = n;
		kf[nk].nl = q - n;
		kf[nk].decl = NULL;
		kf[nk].dl = 0;
		for (const char *f = b + 1; f < be - 1; ) {
			const char *fb = memchr(f, '{', (be - 1) - f), *fe;
			if (fb == NULL)
				break;
			fe = zan_skip_block(fb, be);
			/* (its selector names 100% or to) */
			for (const char *c = f; c < fb; c++)
				if ((c + 4 <= fb && !strncmp(c, "100%", 4)) ||
						(c + 2 <= fb && !strncasecmp(c, "to", 2) &&
						!zan_isname(c > f ? c[-1] : ' ') &&
						(c + 2 == fb || !zan_isname(c[2])))) {
					kf[nk].decl = fb + 1;
					kf[nk].dl = (fe - 1) - (fb + 1);
					break;
				}
			f = fe;
		}
		if (kf[nk].decl != NULL)
			nk++;
		p = be - 1;
	}
	/* the rules: an animation's end added; backgrounds libcss 0.9.2
	 * cannot read written so it can */
	for (p = data; p < e; p++) {
		const char *b, *be, *name, *d;
		size_t nl;
		int ki = -1;
		bool changed = false;
		char *blk = NULL;
		size_t bn = 0, bcap = 0;
		if (*p == '@') {
			const char *q = p + 1;
			if (!strncasecmp(q, "-webkit-", 8)) q += 8;
			if (!strncasecmp(q, "keyframes", 9)) {
				b = memchr(q, '{', e - q);
				if (b == NULL)
					break;
				p = zan_skip_block(b, e) - 1;
			}
			continue;
		}
		if (*p != '{')
			continue;
		be = zan_skip_block(p, e);
		b = p + 1;
		if (memchr(b, '{', (be - 1) - b) != NULL)
			continue;	/* (an @media block: its rules come next) */
		if (nk > 0 && zan_find(b, be - 1, &name, &nl))
			for (i = 0; i < nk; i++)
				if (kf[i].nl == nl && !strncmp(kf[i].name, name, nl)) {
					ki = i;
					break;
				}
		/* each declaration, rewritten where it needs it */
		for (d = b; d < be - 1; ) {
			const char *de = d, *c;
			char rw[512];
			size_t rl = 0;
			int depth = 0;
			while (de < be - 1 && !(depth == 0 && *de == ';')) {
				if (*de == '(') depth++;
				else if (*de == ')') depth--;
				de++;
			}
			c = memchr(d, ':', de - d);
			if (c != NULL)
				rl = zbg_rewrite(d, c, de, rw, sizeof rw);
			if (rl > 0)
				changed = true;
			if (!zan_add(&blk, &bn, &bcap, rl > 0 ? rw : d,
					rl > 0 ? rl : (size_t) (de - d)) ||
					(de < be - 1 && !zan_add(&blk, &bn, &bcap, ";", 1))) {
				free(blk);
				free(out);
				return NULL;
			}
			d = de < be - 1 ? de + 1 : de;
		}
		if (ki >= 0 && (!zan_add(&blk, &bn, &bcap, ";", 1) ||
				!zan_add(&blk, &bn, &bcap, kf[ki].decl, kf[ki].dl) ||
				!zan_add(&blk, &bn, &bcap, ";", 1))) {
			free(blk);
			free(out);
			return NULL;
		}
		if (changed || ki >= 0) {
			size_t keep = b - (data + from);
			if (!zan_add(&out, &on, &cap, data + from, keep) ||
					!zan_add(&out, &on, &cap, blk, bn)) {
				free(blk);
				free(out);
				return NULL;
			}
			from = (be - 1) - data;
		}
		free(blk);
		p = be - 1;
	}
	if (out == NULL)
		return NULL;
	if (!zan_add(&out, &on, &cap, data + from, len - from)) {
		free(out);
		return NULL;
	}
	*outlen = on;
	return out;
}

/* (Zenix patch 0032, D120 patch 0041) running CSS animations live in the
 * JavaScript part (zenix/zanim.c): it sets this hook, which is given every
 * style sheet's text, and box_anim_hook / box_anim_forget, when it loads */
void (*nscss_anim_record)(const char *data, size_t len);

/**
 * Convert CSS data ready for use
 *
 * \param c  CSS data to convert
 * \return CSS error
 */
static css_error nscss_convert_css_data(struct content_css_data *c)
{
	css_error error;

	if (c->zbuf != NULL) {
		size_t n = 0, kn = 0;
		/* (Zenix patch 0031) animations' end states first */
		if (nscss_anim_record != NULL)	/* (patch 0032: run; 0041) */
			nscss_anim_record(c->zbuf, c->zlen);
		char *k = nscss_animation_ends(c->zbuf, c->zlen, &kn);
		const char *src = k != NULL ? k : c->zbuf;
		size_t sn = k != NULL ? kn : c->zlen;
		char *r = NULL;
		r = nscss_rewrite_hook != NULL ?
			nscss_rewrite_hook(src, sn, &n) : NULL;
		error = r != NULL ?
			css_stylesheet_append_data(c->sheet, (uint8_t *)r, n) :
			css_stylesheet_append_data(c->sheet,
					(const uint8_t *)src, sn);
		free(r);
		free(k);
		free(c->zbuf);
		c->zbuf = NULL;
		c->zlen = c->zcap = 0;
		if (error != CSS_OK && error != CSS_NEEDDATA)
			return error;
	}

	error = css_stylesheet_data_done(c->sheet);

	/* Process pending imports */
	if (error == CSS_IMPORTS_PENDING) {
		/* We must not have registered any imports yet */
		assert(c->next_to_register == (uint32_t) -1);

		/* Start registering, until we find one that
		 * hasn't finished fetching */
		c->next_to_register = 0;
		error = nscss_register_imports(c);
	} else if (error == CSS_OK) {
		/* No imports, and no errors, so complete conversion */
		c->done(c, c->pw);
	} else {
		const char *url;

		if (css_stylesheet_get_url(c->sheet, &url) == CSS_OK) {
			NSLOG(netsurf, INFO, "Failed converting %p %s (%d)",
			      c, url, error);
		} else {
			NSLOG(netsurf, INFO, "Failed converting %p (%d)", c,
			      error);
		}
	}

	return error;
}

/**
 * Clean up a CSS content
 *
 * \param c  Content to clean up
 */
void nscss_destroy(struct content *c)
{
	nscss_content *css = (nscss_content *) c;

	nscss_destroy_css_data(&css->data);
}

/**
 * Clean up CSS data
 *
 * \param c  CSS data to clean up
 */
static void nscss_destroy_css_data(struct content_css_data *c)
{
	uint32_t i;

	for (i = 0; i < c->import_count; i++) {
		if (c->imports[i].c != NULL) {
			hlcache_handle_release(c->imports[i].c);
		}
		c->imports[i].c = NULL;
	}

	free(c->imports);
	free(c->zbuf);
	c->zbuf = NULL;

	if (c->sheet != NULL) {
		css_stylesheet_destroy(c->sheet);
		c->sheet = NULL;
	}

	free(c->charset);
}

nserror nscss_clone(const struct content *old, struct content **newc)
{
	const nscss_content *old_css = (const nscss_content *) old;
	nscss_content *new_css;
	const uint8_t *data;
	size_t size;
	nserror error;

	new_css = calloc(1, sizeof(nscss_content));
	if (new_css == NULL)
		return NSERROR_NOMEM;

	/* Clone content */
	error = content__clone(old, &new_css->base);
	if (error != NSERROR_OK) {
		content_destroy(&new_css->base);
		return error;
	}

	/* Simply replay create/process/convert */
	error = nscss_create_css_data(&new_css->data,
			nsurl_access(content_get_url(&new_css->base)),
			old_css->data.charset,
			new_css->base.quirks,
			nscss_content_done, new_css);
	if (error != NSERROR_OK) {
		content_destroy(&new_css->base);
		return error;
	}

	data = content__get_source_data(&new_css->base, &size);
	if (size > 0) {
		if (nscss_process_data(&new_css->base,
				       (char *)data,
				       (unsigned int)size) == false) {
			content_destroy(&new_css->base);
			return NSERROR_CLONE_FAILED;
		}
	}

	if (old->status == CONTENT_STATUS_READY ||
			old->status == CONTENT_STATUS_DONE) {
		if (nscss_convert(&new_css->base) == false) {
			content_destroy(&new_css->base);
			return NSERROR_CLONE_FAILED;
		}
	}

	*newc = (struct content *) new_css;

	return NSERROR_OK;
}

bool nscss_matches_quirks(const struct content *c, bool quirks)
{
	return c->quirks == quirks;
}

/* exported interface documented in netsurf/css.h */
css_stylesheet *nscss_get_stylesheet(struct hlcache_handle *h)
{
	nscss_content *c = (nscss_content *) hlcache_handle_get_content(h);

	assert(c != NULL);

	return c->data.sheet;
}

/* exported interface documented in netsurf/css.h */
struct nscss_import *nscss_get_imports(hlcache_handle *h, uint32_t *n)
{
	nscss_content *c = (nscss_content *) hlcache_handle_get_content(h);

	assert(c != NULL);
	assert(n != NULL);

	*n = c->data.import_count;

	return c->data.imports;
}

/**
 * Compute the type of a content
 *
 * \return CONTENT_CSS
 */
content_type nscss_content_type(void)
{
	return CONTENT_CSS;
}

/*****************************************************************************
 * Object completion                                                         *
 *****************************************************************************/

/**
 * Handle notification that a CSS object is done
 *
 * \param css  CSS object
 * \param pw   Private data
 */
void nscss_content_done(struct content_css_data *css, void *pw)
{
	struct content *c = pw;
	uint32_t i;
	size_t size;
	css_error error;

	/* Retrieve the size of this sheet */
	error = css_stylesheet_size(css->sheet, &size);
	if (error != CSS_OK) {
		content_broadcast_error(c, NSERROR_CSS, NULL);
		content_set_error(c);
		return;
	}
	c->size += size;

	/* Add on the size of the imported sheets */
	for (i = 0; i < css->import_count; i++) {
		if (css->imports[i].c != NULL) {
			struct content *import = hlcache_handle_get_content(
					css->imports[i].c);

			if (import != NULL) {
				c->size += import->size;
			}
		}
	}

	/* Finally, catch the content's users up with reality */
	content_set_ready(c);
	content_set_done(c);
}

/*****************************************************************************
 * Import handling                                                           *
 *****************************************************************************/

/**
 * Handle notification of the need for an imported stylesheet
 *
 * \param pw      CSS object requesting the import
 * \param parent  Stylesheet requesting the import
 * \param url     URL of the imported sheet
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error nscss_handle_import(void *pw, css_stylesheet *parent,
		lwc_string *url)
{
	content_type accept = CONTENT_CSS;
	struct content_css_data *c = pw;
	nscss_import_ctx *ctx;
	hlcache_child_context child;
	struct nscss_import *imports;
	const char *referer;
	css_error error;
	nserror nerror;

	nsurl *ns_url;
	nsurl *ns_ref;

	assert(parent == c->sheet);

	error = css_stylesheet_get_url(c->sheet, &referer);
	if (error != CSS_OK) {
		return error;
	}

	ctx = malloc(sizeof(*ctx));
	if (ctx == NULL)
		return CSS_NOMEM;

	ctx->css = c;
	ctx->index = c->import_count;

	/* Increase space in table */
	imports = realloc(c->imports, (c->import_count + 1) *
			sizeof(struct nscss_import));
	if (imports == NULL) {
		free(ctx);
		return CSS_NOMEM;
	}
	c->imports = imports;

	/** \todo fallback charset */
	child.charset = NULL;
	error = css_stylesheet_quirks_allowed(c->sheet, &child.quirks);
	if (error != CSS_OK) {
		free(ctx);
		return error;
	}

	/* Create content */

	/** \todo Why aren't we getting a relative url part, to join? */
	nerror = nsurl_create(lwc_string_data(url), &ns_url);
	if (nerror != NSERROR_OK) {
		free(ctx);
		return CSS_NOMEM;
	}

	/** \todo Constructing nsurl for referer here is silly, avoid */
	nerror = nsurl_create(referer, &ns_ref);
	if (nerror != NSERROR_OK) {
		nsurl_unref(ns_url);
		free(ctx);
		return CSS_NOMEM;
	}

	/* Avoid importing ourself */
	if (nsurl_compare(ns_url, ns_ref, NSURL_COMPLETE)) {
		c->imports[c->import_count].c = NULL;
		/* No longer require context as we're not fetching anything */
		free(ctx);
		ctx = NULL;
	} else {
		nerror = hlcache_handle_retrieve(ns_url,
				0, ns_ref, NULL, nscss_import, ctx,
				&child, accept,
				&c->imports[c->import_count].c);
		if (nerror != NSERROR_OK) {
			free(ctx);
			return CSS_NOMEM;
		}
	}

	nsurl_unref(ns_url);
	nsurl_unref(ns_ref);

#ifdef NSCSS_IMPORT_TRACE
	NSLOG(netsurf, INFO, "Import %d '%s' -> (handle: %p ctx: %p)",
	      c->import_count, lwc_string_data(url),
	      c->imports[c->import_count].c, ctx);
#endif

	c->import_count++;

	return CSS_OK;
}

/**
 * Handler for imported stylesheet events
 *
 * \param handle  Handle for stylesheet
 * \param event   Event object
 * \param pw      Callback context
 * \return NSERROR_OK on success, appropriate error otherwise
 */
nserror nscss_import(hlcache_handle *handle,
		const hlcache_event *event, void *pw)
{
	nscss_import_ctx *ctx = pw;
	css_error error = CSS_OK;

#ifdef NSCSS_IMPORT_TRACE
	NSLOG(netsurf, INFO, "Event %d for %p (%p)", event->type, handle, ctx);
#endif

	assert(ctx->css->imports[ctx->index].c == handle);

	switch (event->type) {
	case CONTENT_MSG_DONE:
		error = nscss_import_complete(ctx);
		break;

	case CONTENT_MSG_ERROR:
		hlcache_handle_release(handle);
		ctx->css->imports[ctx->index].c = NULL;

		error = nscss_import_complete(ctx);
		/* Already released handle */
		break;
	default:
		break;
	}

	/* Preserve out-of-memory. Anything else is OK */
	return error == CSS_NOMEM ? NSERROR_NOMEM : NSERROR_OK;
}

/**
 * Handle an imported stylesheet completing
 *
 * \param ctx  Import context
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error nscss_import_complete(nscss_import_ctx *ctx)
{
	css_error error = CSS_OK;

	/* If this import is the next to be registered, do so */
	if (ctx->css->next_to_register == ctx->index)
		error = nscss_register_imports(ctx->css);

#ifdef NSCSS_IMPORT_TRACE
	NSLOG(netsurf, INFO, "Destroying import context %p for %d", ctx,
	      ctx->index);
#endif

	/* No longer need import context */
	free(ctx);

	return error;
}

/*****************************************************************************
 * Import registration                                                       *
 *****************************************************************************/

/**
 * Register imports with a stylesheet
 *
 * \param c  CSS object containing the imports
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error nscss_register_imports(struct content_css_data *c)
{
	uint32_t index;
	css_error error;

	assert(c->next_to_register != (uint32_t) -1);
	assert(c->next_to_register < c->import_count);

	/* Register imported sheets */
	for (index = c->next_to_register; index < c->import_count; index++) {
		/* Stop registering if we encounter one whose fetch hasn't
		 * completed yet. We'll resume at this point when it has
		 * completed.
		 */
		if (c->imports[index].c != NULL &&
			content_get_status(c->imports[index].c) !=
				CONTENT_STATUS_DONE) {
			break;
		}

		error = nscss_register_import(c, c->imports[index].c);
		if (error != CSS_OK)
			return error;
	}

	/* Record identity of the next import to register */
	c->next_to_register = (uint32_t) index;

	if (c->next_to_register == c->import_count) {
		/* No more imports: notify parent that we're DONE */
		c->done(c, c->pw);
	}

	return CSS_OK;
}


/**
 * Register an import with a stylesheet
 *
 * \param c       CSS object that requested the import
 * \param import  Cache handle of import, or NULL for blank
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error nscss_register_import(struct content_css_data *c,
		const hlcache_handle *import)
{
	css_stylesheet *sheet;
	css_error error;

	if (import != NULL) {
		nscss_content *s =
			(nscss_content *) hlcache_handle_get_content(import);
		sheet = s->data.sheet;
	} else {
		/* Create a blank sheet if needed. */
		if (blank_import == NULL) {
			css_stylesheet_params params;

			params.params_version = CSS_STYLESHEET_PARAMS_VERSION_1;
			params.level = CSS_LEVEL_DEFAULT;
			params.charset = NULL;
			params.url = "";
			params.title = NULL;
			params.allow_quirks = false;
			params.inline_style = false;
			params.resolve = nscss_resolve_url;
			params.resolve_pw = NULL;
			params.import = NULL;
			params.import_pw = NULL;
			params.color = ns_system_colour;
			params.color_pw = NULL;
			params.font = NULL;
			params.font_pw = NULL;

			error = css_stylesheet_create(&params, &blank_import);
			if (error != CSS_OK) {
				return error;
			}

			error = css_stylesheet_data_done(blank_import);
			if (error != CSS_OK) {
				css_stylesheet_destroy(blank_import);
				return error;
			}
		}

		sheet = blank_import;
	}

	error = css_stylesheet_register_import(c->sheet, sheet);
	if (error != CSS_OK) {
		return error;
	}

	return error;
}

/**
 * Clean up after the CSS content handler
 */
static void nscss_fini(void)
{
	if (blank_import != NULL) {
		css_stylesheet_destroy(blank_import);
		blank_import = NULL;
	}
	css_hint_fini();
}

static const content_handler css_content_handler = {
	.fini = nscss_fini,
	.create = nscss_create,
	.process_data = nscss_process_data,
	.data_complete = nscss_convert,
	.destroy = nscss_destroy,
	.clone = nscss_clone,
	.matches_quirks = nscss_matches_quirks,
	.type = nscss_content_type,
	.no_share = false,
};

/* exported interface documented in netsurf/css.h */
nserror nscss_init(void)
{
	nserror error;

	error = content_factory_register_handler("text/css",
			&css_content_handler);
	if (error != NSERROR_OK)
		goto error;

	error = css_hint_init();
	if (error != NSERROR_OK)
		goto error;

	return NSERROR_OK;

error:
	nscss_fini();

	return error;
}
