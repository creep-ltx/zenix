/* SPDX-License-Identifier: GPL-2.0-only */
/* (DESIGN D120, docs/d120-js-module.md 3.2) zenith-web's JavaScript part, /lib/zenith-web/js (its FPU build
 * /usr/lib/fpu/zenith-web/js): a ZPT1 part (tools/mkpart.py, zpart.c) whose entry (zjspart.c) gives this table.
 * The program's side is zjsmod.c: NetSurf's js.h functions as stand-ins that pass each call here once the part is
 * loaded. Package-internal: the part and the program are built together; a table of another version or size is
 * refused. No function here takes or returns a float or a double (the FPU part returns them in FP0, the program
 * expects D0/D1: section 3.3), and the build checks it. */
#ifndef ZJSMOD_H
#define ZJSMOD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "utils/errors.h"

#define ZJSP_VER 1
#define ZJS_PART "/lib/zenith-web/js"
#define ZJS_PART_FPU "/usr/lib/fpu/zenith-web/js"
#define ZJS_PARTMAX (3u << 20)          /* the part file at most (it is about 1 MB) */

struct jsheap;
struct jsthread;
struct dom_document;
struct dom_node;
struct dom_element;
struct dom_event;
struct html_content;
struct box;
struct box_anim;

struct zjs_part {
    uint32_t ver, size;                 /* ZJSP_VER, sizeof (struct zjs_part) */
    uint32_t fpu;                       /* 1: the FPU build */
    /* NetSurf's js.h (content/handlers/javascript/js.h), the back end's */
    void (*initialise)(void);
    void (*finalise)(void);
    nserror (*newheap)(int timeout, struct jsheap **heap);
    void (*destroyheap)(struct jsheap *heap);
    nserror (*newthread)(struct jsheap *heap, void *win_priv, void *doc_priv, struct jsthread **thread);
    nserror (*closethread)(struct jsthread *thread);
    void (*destroythread)(struct jsthread *thread);
    bool (*exec)(struct jsthread *thread, const uint8_t *txt, size_t txtlen, const char *name);
    bool (*exec_module)(struct jsthread *thread, const uint8_t *txt, size_t txtlen, const char *url);
    void (*set_importmap)(struct jsthread *thread, const uint8_t *txt, size_t txtlen, const char *base);
    bool (*fire_event)(struct jsthread *thread, const char *type, struct dom_document *doc, struct dom_node *target);
    void (*handle_new_element)(struct jsthread *thread, struct dom_element *node);
    void (*event_cleanup)(struct jsthread *thread, struct dom_event *evt);
    /* zjs.c: the hold on scripts */
    void (*stop)(void *heap);
    void (*page_new)(void *heap);
    int (*stopped)(void *heap);
    int (*event)(void);
    size_t (*bytes)(void);
    size_t (*peak)(void);
    /* the part's own variables, set from the settings by the program (zjs_push) and read for -v */
    size_t *cap, *stack, *source_max;
    unsigned *limit, *start_kb;
    unsigned long long *canvas_us, *gc_us;
    unsigned *gc_n;
    /* the running CSS animations (zanim.c): css.c's record hook, the box redraw's two hooks */
    void (*anim_record)(const char *data, size_t len);
    bool (*anim_hook)(const struct html_content *html, struct box *box, struct box_anim *out);
    void (*anim_forget)(const struct html_content *html);
};

/* the program's side (zjsmod.c) */
extern size_t zjs_cap, zjs_stack, zjs_source_max;  /* the limits the settings set (pushed into the part) */
extern unsigned zjs_limit, zjs_start_kb;
extern int zjs_force;                   /* -j 1, -J -1 (every site for this run), 0 the settings and the site rules */
bool zjs_loaded(void);                  /* the part is in memory */
int zjs_fpu_part(void);                 /* the part loaded is the FPU build */
bool zjs_wanted(const char *url);       /* scripts on for this address (the settings, the site rules, zjs_force) */
const char *zjs_missing(void);          /* why the part could not be loaded (once said), 0 none */
void zjs_push(void);                    /* the limits above into the part (when loaded) */
void zjs_counters(unsigned long long *canvas_us, unsigned long long *gc_us, unsigned *gc_n);
void zjs_install(void);                 /* the page hook set (html_scripting_hook): called once at the start */
bool zjs_available(void);               /* a part file is installed (the menu, the options window) */

#endif
