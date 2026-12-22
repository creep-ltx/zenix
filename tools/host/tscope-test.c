/* SPDX-License-Identifier: GPL-2.0-only */
/* D123 on the PC (run by tools/themes-host-test.sh): display/zt/tscope.h's rules for the settings lines that belong
 * to a theme: which keys, the "[NAME]" scope, the key match, the theme line, and the writer's rewrite (an older
 * file's lines filed under the theme it was using, new lines under the theme in use or the one being set, the
 * Defaults of one theme, a program's own lines untouched). Built with AddressSanitizer and UBSan. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../display/zt/tscope.h"

static int fails, checks;
static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}
static void rw(const char *old, const char *told, const char *const *k, int nk, const char *const *l, int nl,
               const char *want, const char *what)
{
    unsigned n = 0;
    char *t = ts_rewrite(old, told, k, nk, l, nl, &n);
    int ok = t && n == strlen(want) && !strcmp(t, want);
    if (!ok)
        printf("--- %s\ngot:\n%s---\nwant:\n%s---\n", what, t ? t : "(null)", want);
    check(ok, what);
    free(t);
}
int main(void)
{
    /* the keys */
    const char *yes[] = { "font-ui go 18", "font-mono", "colour-text #000000", "background-window #FFFFFF",
                          "accent #FF8800", "wallpaper colour #000000", "frame-list none", "button-style flat",
                          "title-height 20", "window-gadgets close|depth", "scroll-arrows yes", "gadgets left", 0 };
    const char *no[] = { "theme wb13", "spacing 1", "row-spacing 2", "scrollbar 12", "panel-height 20",
                         "panel-menus held", "start zterm", "font-", "accents x", "fonts", "scale 1", "drag auto",
                         "panel-title Zenith", "list-stripes yes", 0 };
    for (int i = 0; yes[i]; i++) check(ts_themed(yes[i]), yes[i]);
    for (int i = 0; no[i]; i++) check(!ts_themed(no[i]), no[i]);
    /* the scope */
    const char *nm, *rest;
    check(ts_scope("[wb13] font-ui classic 8", &nm, &rest) == 4 && !strncmp(nm, "wb13", 4) &&
          !strcmp(rest, "font-ui classic 8"), "scope [wb13]");
    check(ts_scope("[daylight]\tfont-ui go 18", &nm, &rest) == 8 && !strcmp(rest, "font-ui go 18"), "scope with a tab");
    check(!ts_scope("[wb13]font-ui x", &nm, &rest), "no space after ] is no scope");
    check(!ts_scope("[] font-ui x", &nm, &rest), "an empty name is no scope");
    check(!ts_scope("[a/b] font-ui x", &nm, &rest), "a / in the name is no scope");
    check(!ts_scope("[abcdefghijklmnopqrstuvwxyz] font-ui x", &nm, &rest), "a name of 26 is no scope");
    check(ts_scope("[abcdefghijklmnopqrstuvw] font-ui x", &nm, &rest) == 23, "a name of 23 is a scope");
    /* the key match */
    check(ts_keymatch("font-ui go 18", "font-ui"), "match font-ui");
    check(!ts_keymatch("font-uix go 18", "font-ui"), "no match font-uix");
    check(!ts_keymatch("font-ui", "font-ui"), "no match without a value");
    check(ts_keymatch("  [wb13]   font-ui go 18\nnext", "[wb13] font-ui"), "match a scoped key, spaces");
    check(!ts_keymatch("[wb13] font-ui go", "[wb3] font-ui"), "no match another theme");
    check(!ts_keymatch("[wb13]\nfont-ui go", "[wb13] font-ui"), "no match across lines");
    check(ts_keymatch("@zenith-mail spacing 2", "@zenith-mail spacing"), "match a program's key");
    /* the theme line */
    char th[24] = "x";
    check(ts_theme_of("# c\ntheme daylight\nfont-ui go 18\ntheme wb13\n", th) && !strcmp(th, "wb13"), "the last theme line");
    strcpy(th, "x");
    check(!ts_theme_of("themes wb13\n@p theme x\n[t] theme y\n", th) && !strcmp(th, "x"), "no theme line");
    check(!ts_theme_of("theme a/b\n", th), "a theme with a / is refused");
    /* the rewrite: the partner's case, a theme chosen with Go 18 set under Daylight */
    const char *kt[] = { "theme" }, *lt[] = { "theme wb13" };
    rw("# mine\ntheme daylight\nfont-ui go 18\nfont-mono go-mono 18\nspacing 1\n", "daylight", kt, 1, lt, 1,
       "# mine\ntheme wb13\n[daylight] font-ui go 18\n[daylight] font-mono go-mono 18\nspacing 1\n",
       "the theme set: the old fonts filed under daylight");
    /* a font set under wb13: filed under wb13, daylight's kept */
    const char *kf[] = { "font-ui" }, *lf[] = { "font-ui classic 9" };
    rw("theme wb13\n[daylight] font-ui go 18\n", "wb13", kf, 1, lf, 1,
       "theme wb13\n[daylight] font-ui go 18\n[wb13] font-ui classic 9\n", "a font set under wb13");
    /* replaced in place */
    const char *lf2[] = { "font-ui go 12" };
    rw("theme daylight\n[daylight] font-ui go 18\nspacing 1\n", "daylight", kf, 1, lf2, 1,
       "theme daylight\n[daylight] font-ui go 12\nspacing 1\n", "replaced in its place");
    /* Defaults of one theme: removed for it only */
    const char *kd[] = { "font-ui", "colour-text", "spacing" };
    rw("theme wb13\n[daylight] font-ui go 18\n[wb13] font-ui classic 9\n[wb13] colour-text #000000\nspacing 2\n",
       "wb13", kd, 3, 0, 0, "theme wb13\n[daylight] font-ui go 18\n", "defaults for wb13 only");
    /* an old unscoped line and a scoped one for the same theme: the scoped one wins, the old one goes */
    const char *ks[] = { "spacing" }, *ls[] = { "spacing 1" };
    rw("theme daylight\nfont-ui go 18\n[daylight] font-ui go 12\n", "daylight", ks, 1, ls, 1,
       "theme daylight\n[daylight] font-ui go 12\nspacing 1\n", "the scoped line wins over the old one");
    /* a program's own lines and comments untouched; a file without an LF at its end */
    rw("@zenith-mail font-ui go 11\n# font-ui x 1\nfont-ui go 18", "daylight", ks, 1, ls, 1,
       "@zenith-mail font-ui go 11\n# font-ui x 1\n[daylight] font-ui go 18\nspacing 1\n", "program lines kept, last line");
    /* the theme and a font in one write: the font under the new theme */
    const char *k2[] = { "theme", "font-ui" }, *l2[] = { "theme wb3", "font-ui classic 8" };
    rw("theme daylight\nfont-ui go 18\n", "daylight", k2, 2, l2, 2,
       "theme wb3\n[wb3] font-ui classic 8\n[daylight] font-ui go 18\n", "theme and font: the font under wb3, in the first key's place");
    /* no file */
    rw(0, "daylight", kf, 1, lf2, 1, "[daylight] font-ui go 12\n", "no file");
    /* a line already scoped is written as it is */
    const char *kx[] = { "[wb4] accent" }, *lx[] = { "[wb4] accent #112233" };
    rw("theme daylight\n", "daylight", kx, 1, lx, 1, "theme daylight\n[wb4] accent #112233\n", "an explicit scope");
    /* a removal (Settings: the theme's font again) */
    rw("theme wb13\n[wb13] font-ui go 18\n[daylight] font-ui go 18\n", "wb13", kf, 1, 0, 0,
       "theme wb13\n[daylight] font-ui go 18\n", "the theme's font again");
    printf("%s tscope: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
