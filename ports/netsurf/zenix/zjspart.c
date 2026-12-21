/* SPDX-License-Identifier: GPL-2.0-only */
/* (DESIGN D120, docs/d120-js-module.md 3.2) the JavaScript part's entry: the table the program's stand-ins call
 * (zjsmod.h). Linked with this function as the part's entry (netsurf.mk); it registers nothing itself: the program
 * calls initialise when it has checked the table. In the FPU build the program has made this process an FPU one
 * (fpu(FPU_ON)) before the call; the FPU's control register is set here as crt0-zl's FPU start does: every operation
 * rounded to double, round to nearest, no traps. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "javascript/js.h"
#include "zjsmod.h"
#include "zanim.h"
#include "zweb.h"

extern size_t zqjs_source_max;          /* (quickjs.c, Zenix patches 0037/0038) */
extern unsigned long long zqjs_gc_us, zweb_canvas_us;   /* (quickjs.c D118, qjs_canvas.c D109) */
extern unsigned zqjs_gc_n;

static const struct zjs_part T = {
    ZJSP_VER, sizeof (struct zjs_part),
#ifdef __HAVE_68881__
    1,
#else
    0,
#endif
    js_initialise, js_finalise, js_newheap, js_destroyheap, js_newthread, js_closethread, js_destroythread,
    js_exec, js_exec_module, js_set_importmap, js_fire_event, js_handle_new_element, js_event_cleanup,
    zjs_stop, zjs_page_new, zjs_stopped, zjs_event, zjs_bytes, zjs_peak,
    &zjs_cap, &zjs_stack, &zqjs_source_max, &zjs_limit, &zjs_start_kb, &zweb_canvas_us, &zqjs_gc_us, &zqjs_gc_n,
    zak_record, zak_hook, zak_forget,
};

const struct zjs_part *zjspart_start(void);
const struct zjs_part *zjspart_start(void)
{
#ifdef __HAVE_68881__
    __asm__ volatile ("fmove.l %0,%%fpcr" : : "d" (0x80));
#endif
    return &T;
}
