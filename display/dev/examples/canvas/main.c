/* SPDX-License-Identifier: GPL-2.0-only */
/* canvas: a program's own drawing in a kit window (DESIGN D74). paint draws only the part it is given (the kit clips
 * to it); a click puts a dot and asks for just that dot's square again (zt_draw_part), never the whole canvas. The
 * colours are the theme's, so all three themes look right. */
#include "libz.h"
#include "zt.h"

#define MAXDOTS 256
static short dx[MAXDOTS], dy[MAXDOTS];  /* dots, canvas-relative */
static int ndots;
static struct zt_w *canvas, *label;
static char ltext[48];

static void paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    int win = w->win->id, r = zt_px(1);
    zt_fill(win, x, y, ww, hh, zt_th.col[ZC_FIELD]);            /* the background of the asked-for part */
    for (int gx = w->x; gx < w->x + w->w; gx += zt_px(8))       /* a grid every 8 units */
        if (gx >= x && gx < x + ww) zt_fill(win, gx, y, 1, hh, zt_th.col[ZC_BORDER]);
    for (int gy = w->y; gy < w->y + w->h; gy += zt_px(8))
        if (gy >= y && gy < y + hh) zt_fill(win, x, gy, ww, 1, zt_th.col[ZC_BORDER]);
    for (int i = 0; i < ndots; i++) {
        int px = w->x + dx[i] - r, py = w->y + dy[i] - r;
        if (px + 2 * r > x && px < x + ww && py + 2 * r > y && py < y + hh)
            zt_fill(win, px, py, 2 * r, 2 * r, zt_th.col[ZC_ACCENT]);
    }
}
static int input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type != EV_BUTTON || (e->code & 0x80) || ndots == MAXDOTS)
        return 0;
    int r = zt_px(1);
    dx[ndots] = (short)(e->x - w->x);
    dy[ndots] = (short)(e->y - w->y);
    ndots++;
    zt_draw_part(w, e->x - r, e->y - r, 2 * r, 2 * r);           /* only the new dot */
    snprintf(ltext, sizeof ltext, "%d dot%s", ndots, ndots == 1 ? "" : "s");
    zt_settext(label, ltext);
    return 1;
}
static void clear(struct zt_w *b)
{
    (void)b;
    ndots = 0;
    zt_draw(canvas);
    zt_settext(label, "Click to draw");
}

int main(void)
{
    if (zt_open("canvas-example") < 0) {
        dprintf(2, "canvas: %s\n", zwhy("no desktop"));
        return 1;
    }
    struct zt_w *box = zt_vbox();
    canvas = zt_add(box, zt_canvas(zt_px(80), zt_px(50), paint, input));
    struct zt_w *row = zt_add(box, zt_hbox());
    row->flags |= ZWF_FILL;
    label = zt_add(row, zt_label("Click to draw"));
    label->flags |= ZWF_GROW;
    zt_add(row, zt_button("Clear", clear));
    if (!zt_window("Canvas", box, 0, 0)) {
        zt_end();
        return 1;
    }
    zt_run();
    zt_end();
    return 0;
}
