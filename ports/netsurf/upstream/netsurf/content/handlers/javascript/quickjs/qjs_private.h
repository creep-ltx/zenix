/*
 * Copyright 2026 NetSurf Switch port contributors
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
 */

/**
 * \file
 * QuickJS backend internals shared between the engine glue (quickjs.c)
 * and the DOM binding layer (qjs_dom.c).
 */

#ifndef NETSURF_JS_QJS_PRIVATE_H
#define NETSURF_JS_QJS_PRIVATE_H

#include <stdbool.h>
#include <stdint.h>

#include <quickjs/quickjs.h>

#include "utils/errors.h"

struct browser_window;
struct html_content;
struct dom_document;
struct dom_node;
struct dom_element;
struct dom_event;

struct qjs_timer;

struct jsheap {
	JSRuntime *rt;
	int timeout_s;        /* script timeout in seconds */
	uint64_t deadline_ms; /* monotonic deadline while executing */

	/* JSClass ids are runtime scoped in quickjs-ng */
	JSClassID node_class;
	JSClassID event_class;
	bool classes_ready;

	int nthreads;  /* live contexts */
	bool dying;    /* destroy requested while contexts were live */

	/* (Zenix patch 0004: the front end's hold on scripts) */
	uint64_t start_ms; /* when the running script began */
	int stopped;       /* the page's scripts were stopped (the front end's reason) */
};

/* (Zenix patch 0004) the front end's part, ports/netsurf/zenix/zjs.c: a runtime
 * made with its allocator, memory limit and stack limit; asked at every
 * interrupt while a script runs (-> 1: stop it, heap->stopped set); told when
 * a heap goes */
JSRuntime *qjs_platform_runtime(struct jsheap *heap);
int qjs_platform_interrupt(struct jsheap *heap, uint64_t ran_ms);
void qjs_platform_heap_gone(struct jsheap *heap);
/* a script's console.log/warn/error text (Zenix patch 0008: said with -v) */
void qjs_platform_console(const char *text);
/* -> 1 a page's scripts may start (enough memory is free), 0 not (heap->stopped set) */
int qjs_platform_thread_ok(struct jsheap *heap, struct browser_window *bw);
/* compiled bytecode kept by the front end (NAME and KEY, the source's hash, name it): a copy (malloc) or NULL; put
 * keeps one (the caller's buffer stays the caller's) */
/* (Zenix patch 0010) a CSS custom property's value as the front end's CSS
 * rewrite keeps it (zcssvar.c), or NULL */
const char *qjs_platform_css_var(const char *name);
/* (Zenix patch 0011) the front end's own natives for a page (zwebaudio.c: Web
 * Audio's sound), and its part when a page's scripts go */
struct jsthread;
void qjs_platform_natives(struct jsthread *thread, JSValue ns);
void qjs_platform_closethread(struct jsthread *thread);
uint8_t *qjs_platform_cache_get(const char *name, uint32_t key, size_t *len);
void qjs_platform_cache_put(const char *name, uint32_t key, const uint8_t *bc, size_t len);

struct jsthread {
	struct jsheap *heap;
	JSContext *ctx;
	struct browser_window *bw;
	struct html_content *htmlc;
	bool closed;

	/* dom_node* / dom_event* pointer-keyed wrapper caches */
	JSValue node_map;
	JSValue event_map;

	/* prototypes for wrapped objects */
	JSValue node_proto;
	JSValue element_proto;
	JSValue media_proto;    /* <audio>/<video>, extends element */
	JSValue document_proto;
	JSValue text_proto;
	JSValue event_proto;

	/* the document "document" wraps: a new one after the parser started
	 * again for a <meta charset> found late (Zenix patch 0011) */
	struct dom_document *doc;

	/* document.readyState: 0 loading, 1 interactive, 2 complete */
	int ready_state;

	/* active setTimeout/setInterval entries */
	struct qjs_timer *timers;
	uint32_t next_timer_id;
	uint32_t ntimers;	/* (Zenix patch 0053: at most QJS_TIMERS) */

	/* ES module loader state (qjs_module.c) */
	struct qjs_modules *modules;
};

/* set a script-runtime deadline, run fn-ish work, then clear it */
void qjs_deadline_start(struct jsthread *thread);
void qjs_deadline_stop(struct jsthread *thread);
bool qjs_out_of_time(struct jsthread *thread);	/* (Zenix patch 0047) */

/* log and consume the current exception */
void qjs_dump_error(JSContext *ctx);

/* run queued promise jobs (microtasks) */
void qjs_run_jobs(JSContext *ctx);

/* native primitives for runtime.js (qjs_native.c) */
void qjs_native_setup(struct jsthread *thread);
void qjs_native_closethread(struct jsthread *thread);
/* (Zenix patch 0048) the page's origin, "https://host[:port]" (malloc'd;
 * "null" for a page without one, a file too) and its address (borrowed) */
struct nsurl;
char *qjs_page_origin(JSContext *ctx, struct nsurl **url);

/* ES modules (qjs_module.c) */
void qjs_modules_setup(JSRuntime *rt);
void qjs_modules_closethread(struct jsthread *thread);
void qjs_modules_install(struct jsthread *thread, JSValue ns);

/* DOM binding layer (qjs_dom.c) */
nserror qjs_dom_setup(struct jsthread *thread);
void qjs_dom_teardown(struct jsthread *thread);
void qjs_dom_closethread(struct jsthread *thread);

JSValue qjs_dom_wrap_node(struct jsthread *thread, struct dom_node *node);

/** the DOM node wrapped by a JS value, or NULL */
struct dom_node *qjs_dom_node_of(JSContext *ctx, JSValueConst v);

/* <canvas> 2D context (qjs_canvas.c) */
void qjs_canvas_install(struct jsthread *thread, JSValue ns);
JSValue qjs_dom_wrap_event(struct jsthread *thread, struct dom_event *evt);

bool qjs_dom_fire_event(struct jsthread *thread, const char *type,
			struct dom_document *doc, struct dom_node *target);
void qjs_dom_new_element(struct jsthread *thread, struct dom_element *element);
void qjs_dom_event_cleanup(struct jsthread *thread, struct dom_event *evt);

#endif
