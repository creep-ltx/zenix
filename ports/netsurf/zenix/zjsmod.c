/* SPDX-License-Identifier: GPL-2.0-only */
/* (DESIGN D120, docs/d120-js-module.md 3) zenith-web's side of its JavaScript part: NetSurf's js.h as stand-ins, in
 * place of upstream's javascript/none (which they behave as until the part is loaded), the rule whether a page runs
 * scripts, and the part's loading.
 *  - The rule (html_scripting_hook, Zenix patch 0041) is asked when a page's HTML content is made: -j/-J for this run,
 *    else the site's line in script-sites (zset.c), else the setting javascript. A page that may run scripts
 *    loads the part first; a part that cannot be loaded (not installed, made for another build, too little memory)
 *    is said once in the bar and the page goes on without scripts.
 *  - The part: /usr/lib/fpu/zenith-web/js where the kernel keeps an FPU for processes (fpu(FPU_INFO), not
 *    ZENIX_NOFPU, the file there, and fpu(FPU_ON) answering yes), else /lib/zenith-web/js. Loaded once, kept.
 *  - A window's heap: NetSurf makes one with each window; here it is a small record (the timeout, the part's heap),
 *    the part's own heap made at the window's first page with scripts.
 *  - zjs_stop and the rest (zweb.c's) pass the record's real heap to the part's zjs.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifndef ZJSMOD_HOST
#define ZENIX_LIBC 1
#include "usys.h"
#endif
#include "utils/nsurl.h"
#include "javascript/js.h"
#include "html/html.h"
#include "netsurf/browser_window.h"
#include "zjsmod.h"
#ifndef ZJSMOD_HOST
#include "fpupart.h"
#endif
#include "../../../display/lib/zpart.h"
#include "zweb.h"
#include "zt.h"

size_t zjs_cap = 8192u << 10, zjs_stack = 72u << 10, zjs_source_max = 256;  /* (section 6: the stack 128 KB) */
unsigned zjs_limit = 10000, zjs_start_kb = 1536;
int zjs_force;

extern const unsigned long zjsimp_n, zjsimp_hash;
extern char *const zjsimp_tab[];
extern void (*nscss_anim_record)(const char *data, size_t len);     /* (css.c, patch 0041) */
extern bool (*box_anim_hook)(const struct html_content *, struct box *, struct box_anim *);  /* (box_inspect.c) */
extern void (*box_anim_forget)(const struct html_content *);

static const struct zjs_part *P;
static const char *missing;             /* why not, once said */
static bool initialised;                /* NetSurf's js_initialise came (the part's is called at its load) */

struct zjsh { int timeout; struct jsheap *real; };

bool zjs_loaded(void) { return P != 0; }
int zjs_fpu_part(void) { return P && P->fpu; }
const char *zjs_missing(void) { return missing; }
bool zjs_available(void) { return access(ZJS_PART, R_OK) == 0 || access(ZJS_PART_FPU, R_OK) == 0; }

void zjs_push(void)
{
    if (!P) return;
    *P->cap = zjs_cap, *P->stack = zjs_stack, *P->source_max = zjs_source_max;
    *P->limit = zjs_limit, *P->start_kb = zjs_start_kb;
}

void zjs_counters(unsigned long long *canvas_us, unsigned long long *gc_us, unsigned *gc_n)
{
    *canvas_us = P ? *P->canvas_us : 0;
    *gc_us = P ? *P->gc_us : 0;
    *gc_n = P ? *P->gc_n : 0;
}

bool zjs_wanted(const char *url)
{
    if (zjs_force)
        return zjs_force > 0;
    int r = url ? zset_script_site(url) : -1;     /* (the site's line in script-sites wins over the setting) */
    return r >= 0 ? r : zweb_set.javascript;
}

/* the FPU build where this process may use the FPU (D105 9: the chooser zweb.c had) */
static int fpu_usable(void)
{
#ifdef ZJSMOD_HOST
    return 0;
#else
    if (getenv("ZENIX_NOFPU") || access(ZJS_PART_FPU, R_OK) != 0)
        return 0;
    int i = sys3(104, 0, 0, 0);         /* fpu(FPU_INFO) */
    return i > 0 && (i & 0x300);
#endif
}

static const struct zjs_part *try_load(const char *path, const char **why)
{
    static const struct zpart_imports imp = { &zjsimp_n, &zjsimp_hash, zjsimp_tab, ZJS_PARTMAX };
    const struct zjs_part *(*start)(void) = (const struct zjs_part *(*)(void))zpart_load(path, &imp, why);
    if (!start)
        return 0;
    const struct zjs_part *p = start();
    if (!p || p->ver != ZJSP_VER || p->size != sizeof *p) {
        *why = "was made for another build of zenith-web";
        return 0;                       /* (its memory stays: code that ran) */
    }
    return p;
}

static void say(const char *why)
{
    if (missing == why)
        return;
    missing = why;
    zweb_log("js: %s", why);
    zweb_info(ZTI_WARN, 0, 0, 0, "%s", why);
}

/* the part in memory -> true; else said why (once) */
static bool load(void)
{
    if (P)
        return true;
    static char said[120];
    const char *why = 0, *path = 0;
    int fpu = fpu_usable();
    for (int pass = 0; pass < 2 && !P; pass++) {
        if (pass == 0 && !fpu)
            continue;
        path = pass == 0 ? ZJS_PART_FPU : ZJS_PART;
        unsigned long mem = zpart_mem(path, &(struct zpart_imports){ &zjsimp_n, &zjsimp_hash, zjsimp_tab, ZJS_PARTMAX },
                                      &why);
        if (!mem) {
            zweb_log("js: %s %s", path, why);
            continue;
        }
        unsigned need = (unsigned)(mem >> 10) + zjs_start_kb, have = zweb_free_kb();
        if (have < need) {
            snprintf(said, sizeof said, "JavaScript needs about %u KB of memory; %u KB are free", need, have);
            say(said);
            return false;               /* (not kept as missing for good: memory may come back) */
        }
#ifndef ZJSMOD_HOST
        if (pass == 0) {
            fpu_part_load();            /* (a real 68040/060: what its FPU lacks) */
            int r = sys3(104, 1, 0, 0); /* fpu(FPU_ON): before any FPU instruction */
            if (r < 0) {
                zweb_log("js: the FPU cannot be used (%d): the standard build", r);
                continue;
            }
        }
#endif
        unsigned long long t0 = zweb_clock_us();
        P = try_load(path, &why);
        if (P)
            zweb_log("js: %s read and placed in %llu ms", path, (zweb_clock_us() - t0) / 1000);
        if (!P)
            zweb_log("js: %s %s", path, why);
    }
    if (!P) {
        if (why && strstr(why, "another build"))
            say("JavaScript was made for another version of zenith-web: zpkg install zenith-web-js");
        else
            say("JavaScript needs the package zenith-web-js (zpkg install zenith-web-js)");
        return false;
    }
    missing = 0;
    zweb_log("js: the %s part loaded (%s)", P->fpu ? "FPU" : "standard", path);
    zjs_push();
    nscss_anim_record = P->anim_record;
    box_anim_hook = P->anim_hook;
    box_anim_forget = P->anim_forget;
    if (initialised)
        P->initialise();
    return true;
}

static bool page_rule(struct nsurl *url)
{
    const char *u = url ? nsurl_access(url) : "";
    return zjs_wanted(u) && load();
}

void zjs_install(void)
{
    html_scripting_hook = page_rule;
}

uint32_t zweb_bw_scale_bits(struct browser_window *bw);
uint32_t zweb_bw_scale_bits(struct browser_window *bw)    /* (zjsabi.c, section 3.3) */
{
    float f = browser_window_get_scale(bw);
    uint32_t b;
    memcpy(&b, &f, sizeof b);
    return b;
}

/* ---- NetSurf's js.h ---- */
void js_initialise(void)
{
    initialised = true;
    if (P) P->initialise();
}
void js_finalise(void)
{
    if (P) P->finalise();
}
nserror js_newheap(int timeout, jsheap **heap)
{
    struct zjsh *h = calloc(1, sizeof *h);
    if (!h)
        return NSERROR_NOMEM;
    h->timeout = timeout;
    *heap = (jsheap *)h;
    return NSERROR_OK;
}
void js_destroyheap(jsheap *heap)
{
    struct zjsh *h = (struct zjsh *)heap;
    if (!h) return;
    if (h->real) P->destroyheap(h->real);
    free(h);
}
nserror js_newthread(jsheap *heap, void *win_priv, void *doc_priv, jsthread **thread)
{
    struct zjsh *h = (struct zjsh *)heap;
    if (!P || !h)
        return NSERROR_NOT_IMPLEMENTED;
    if (!h->real) {
        nserror e = P->newheap(h->timeout, &h->real);
        if (e != NSERROR_OK) return e;
    }
    return P->newthread(h->real, win_priv, doc_priv, thread);
}
/* (a thread exists only once the part is loaded) */
nserror js_closethread(jsthread *thread) { return P && thread ? P->closethread(thread) : NSERROR_OK; }
void js_destroythread(jsthread *thread) { if (P && thread) P->destroythread(thread); }
bool js_exec(jsthread *thread, const uint8_t *txt, size_t txtlen, const char *name)
{
    return P && thread ? P->exec(thread, txt, txtlen, name) : true;
}
bool js_exec_module(jsthread *thread, const uint8_t *txt, size_t txtlen, const char *url)
{
    return P && thread ? P->exec_module(thread, txt, txtlen, url) : false;
}
void js_set_importmap(jsthread *thread, const uint8_t *txt, size_t txtlen, const char *base)
{
    if (P && thread) P->set_importmap(thread, txt, txtlen, base);
}
bool js_fire_event(jsthread *thread, const char *type, struct dom_document *doc, struct dom_node *target)
{
    return P && thread ? P->fire_event(thread, type, doc, target) : true;
}
void js_handle_new_element(jsthread *thread, struct dom_element *node)
{
    if (P && thread) P->handle_new_element(thread, node);
}
void js_event_cleanup(jsthread *thread, struct dom_event *evt)
{
    if (P && thread) P->event_cleanup(thread, evt);
}

/* ---- zjs.c's, for zweb.c (bw->jsheap is the record above) ---- */
static struct jsheap *real(void *heap) { return heap ? ((struct zjsh *)heap)->real : 0; }
void zjs_stop(void *heap) { if (P && real(heap)) P->stop(real(heap)); }
void zjs_page_new(void *heap) { if (P && real(heap)) P->page_new(real(heap)); }
int zjs_stopped(void *heap) { return P && real(heap) ? P->stopped(real(heap)) : 0; }
int zjs_event(void) { return P ? P->event() : 0; }
size_t zjs_bytes(void) { return P ? P->bytes() : 0; }
size_t zjs_peak(void) { return P ? P->peak() : 0; }
