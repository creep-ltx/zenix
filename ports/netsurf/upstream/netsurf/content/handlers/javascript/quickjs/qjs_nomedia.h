/*
 * Zenix patch 0004: the QuickJS back end on NetSurf 3.11 without <audio> and
 * <video> (netsurf-switch's html/media.c plays them through ffmpeg; Zenix has
 * no media in the page yet, docs/d82-browser.md section 14). The same names as
 * netsurf-switch's html/media.h: an element has no media state, so the back
 * end's HTMLMediaElement answers as an element whose source cannot play.
 *
 * This file is part of NetSurf's Zenix port; GPL-2.0-only, as NetSurf.
 */

#ifndef NETSURF_JS_QJS_NOMEDIA_H
#define NETSURF_JS_QJS_NOMEDIA_H

#include <stdbool.h>
#include <stddef.h>

struct html_content;
struct html_media;
struct dom_node;

struct html_media_state {
	bool paused, ended, muted, loop, error;
	float volume;
	double current_time;
	double duration;
	int video_width, video_height;
	int ready_state, network_state;
	const char *src;
};

static inline struct html_media *html_media_for_node(struct html_content *c,
		struct dom_node *n, bool create)
{
	(void)c; (void)n; (void)create;
	return NULL;
}
static inline void html_media_play(struct html_media *m) { (void)m; }
static inline void html_media_pause(struct html_media *m) { (void)m; }
static inline void html_media_seek(struct html_media *m, double t) { (void)m; (void)t; }
static inline void html_media_load(struct html_media *m) { (void)m; }
static inline void html_media_set_volume(struct html_media *m, float v, bool muted) { (void)m; (void)v; (void)muted; }
static inline void html_media_set_loop(struct html_media *m, bool loop) { (void)m; (void)loop; }
static inline void html_media_get_state(struct html_media *m, struct html_media_state *s)
{
	(void)m;
	*s = (struct html_media_state){ .paused = true, .error = true };
}

#endif
