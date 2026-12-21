/* SPDX-License-Identifier: GPL-2.0-only */
/* (DESIGN D120) the running CSS animations of the JavaScript part (zanim.c): what its entry hands to the program */
#ifndef ZANIM_H
#define ZANIM_H
#include <stdbool.h>
#include <stddef.h>
struct html_content;
struct box;
struct box_anim;
void zak_record(const char *data, size_t len);
bool zak_hook(const struct html_content *html, struct box *box, struct box_anim *out);
void zak_forget(const struct html_content *html);
#endif
