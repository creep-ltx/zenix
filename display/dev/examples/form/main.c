/* SPDX-License-Identifier: GPL-2.0-only */
/* form: a settings page as Zenith's own programs make them (DESIGN D74): a group of controls, Apply and Revert, the
 * values in ~/.config/form-example/settings as "setting value" lines. */
#include "libz.h"
#include "zt.h"

static struct zt_w *sound, *big, *rad[3], *vol, *name, *note;
static char nbuf[64];
static const char *const sizes[3] = { "Small", "Medium", "Large" };

static char *path(void)
{
    const char *h = getenv("HOME");
    return path_join(h && *h ? h : "/", ".config/form-example/settings");
}
static void load(void)                  /* the file's values into the controls (missing: the defaults) */
{
    int s = 1, b = 0, sz = 1, v = 50;
    strcpy(nbuf, "Amiga");
    char *p = path(), *f = p ? zslurp(p, 4096, 0) : 0;
    for (char *l = f, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        char *v2 = strchr(l, ' ');
        if (!v2 || *l == '#') continue;
        *v2++ = 0;
        if (!strcmp(l, "sound")) s = !strcmp(v2, "yes");
        else if (!strcmp(l, "big-icons")) b = !strcmp(v2, "yes");
        else if (!strcmp(l, "size")) sz = atoi(v2) % 3;
        else if (!strcmp(l, "volume")) v = atoi(v2);
        else if (!strcmp(l, "name")) snprintf(nbuf, sizeof nbuf, "%s", v2);
    }
    free(f);
    free(p);
    zt_set(sound, s);
    zt_set(big, b);
    for (int i = 0; i < 3; i++) zt_set(rad[i], i == sz);
    zt_set(vol, v);
    name->len = name->cur = (unsigned short)strlen(nbuf);
    zt_draw(name);
}
static void apply(struct zt_w *w)
{
    (void)w;
    char *p = path();
    if (!p) return;
    char *dir = strdup(p);
    if (dir) { char *sl = strrchr(dir, '/'); if (sl) { *sl = 0; char *s2 = strrchr(dir, '/'); if (s2) { *s2 = 0; sys_mkdir(dir); *s2 = '/'; } sys_mkdir(dir); } free(dir); }
    int sz = 0;
    for (int i = 0; i < 3; i++) if (rad[i]->value) sz = i;
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        zt_settext(note, zwhy("cannot be written"));
    } else {
        dprintf(fd, "# form-example's settings\nsound %s\nbig-icons %s\nsize %d\nvolume %d\nname %s\n",
                sound->value ? "yes" : "no", big->value ? "yes" : "no", sz, vol->value, nbuf);
        sys_close(fd);
        zt_settext(note, "Saved");
    }
    free(p);
}
static void revert(struct zt_w *w)
{
    (void)w;
    load();
    zt_settext(note, "Reverted");
}

int main(void)
{
    if (zt_open("form-example") < 0) {
        dprintf(2, "form: %s\n", zwhy("no desktop"));
        return 1;
    }
    struct zt_w *box = zt_vbox(), *g = zt_add(box, zt_group());
    g->flags |= ZWF_FILL;
    zt_add(g, zt_head("Example settings"));
    sound = zt_add(g, zt_check("Play sounds", 1, 0));
    big = zt_add(g, zt_check("Big icons", 0, 0));
    zt_add(g, zt_label("Window size"));
    struct zt_w *r = zt_add(g, zt_hbox());
    for (int i = 0; i < 3; i++) rad[i] = zt_add(r, zt_radio(sizes[i], 1, i == 1, 0));
    zt_add(g, zt_label("Volume"));
    vol = zt_add(g, zt_slider(0, 100, 50, 0));
    vol->flags |= ZWF_FILL;
    zt_add(g, zt_label("Name"));
    name = zt_add(g, zt_field(nbuf, sizeof nbuf, 0));
    name->flags |= ZWF_FILL;
    struct zt_w *row = zt_add(box, zt_hbox());
    row->flags |= ZWF_FILL;
    note = zt_add(row, zt_label(""));
    note->flags |= ZWF_GROW | ZWF_DIM;
    zt_add(row, zt_button("Revert", revert));
    zt_add(row, zt_button("Apply", apply))->flags |= ZWF_DEFAULT;
    load();
    if (!zt_window("Form", box, 0, 0)) {
        zt_end();
        return 1;
    }
    zt_run();
    zt_end();
    return 0;
}
