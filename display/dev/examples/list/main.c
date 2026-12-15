/* SPDX-License-Identifier: GPL-2.0-only */
/* list: a list with a field and Add and Remove buttons (DESIGN D74). The kit asks for the rows it shows (item) and
 * draws only what changed; the program keeps the strings. */
#include "libz.h"
#include "zt.h"

#define MAXN 200
static char *names[MAXN];
static int n;
static char typed[64];
static struct zt_w *list, *field, *status;
static char stext[64];

static const char *item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < n ? names[i] : 0; }
static void say_count(void)
{
    snprintf(stext, sizeof stext, "%d name%s", n, n == 1 ? "" : "s");
    zt_settext(status, stext);
}
static void add(struct zt_w *w)
{
    (void)w;
    if (!typed[0] || n == MAXN)
        return;
    char *s = strdup(typed);
    if (!s)
        return;
    names[n++] = s;
    zt_setcount(list, n);
    zt_set(list, n - 1);                /* the new row chosen */
    typed[0] = 0;
    field->len = field->cur = 0;        /* the field emptied */
    zt_draw(field);
    say_count();
}
static void removeit(struct zt_w *w)
{
    (void)w;
    int i = list->value;
    if (i < 0 || i >= n)
        return;
    free(names[i]);
    memmove(names + i, names + i + 1, (u32)(n - i - 1) * sizeof *names);
    n--;
    zt_setcount(list, n);
    zt_set(list, i < n ? i : n - 1);
    say_count();
}
static void chosen(struct zt_w *w)      /* Return or a double click on a row */
{
    if (w->value >= 0 && w->value < n) {
        snprintf(stext, sizeof stext, "Chosen: %s", names[w->value]);
        zt_settext(status, stext);
    }
}

int main(void)
{
    if (zt_open("list-example") < 0) {
        dprintf(2, "list: %s\n", zwhy("no desktop"));
        return 1;
    }
    static const char *const start[] = { "Amiga 500", "Amiga 1200", "Amiga 3000", "Amiga 4000" };
    for (int i = 0; i < 4; i++)
        names[n++] = strdup(start[i]);
    struct zt_w *box = zt_vbox();
    list = zt_add(box, zt_list(n, item, chosen));
    list->flags |= ZWF_GROW | ZWF_FILL;
    list->sw = (short)zt_px(60);        /* at least 60 grid units wide */
    struct zt_w *row = zt_add(box, zt_hbox());
    row->flags |= ZWF_FILL;
    field = zt_add(row, zt_field(typed, sizeof typed, add));   /* Return in the field adds */
    field->flags |= ZWF_GROW;
    zt_add(row, zt_button("Add", add))->flags |= ZWF_DEFAULT;
    zt_add(row, zt_button("Remove", removeit));
    status = zt_add(box, zt_label(""));
    status->flags |= ZWF_DIM | ZWF_FILL;
    say_count();
    if (!zt_window("List", box, 0, 0)) {
        zt_end();
        return 1;
    }
    zt_run();
    zt_end();
    return 0;
}
