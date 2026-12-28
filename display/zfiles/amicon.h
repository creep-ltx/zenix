/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
typedef unsigned char u8;
typedef unsigned int u32;
/* the colour picture of an Amiga .info of n bytes: ARGB, from get (freed with put); 0: it has none, or it is damaged */
u32 *amicon(const u8 *f, u32 n, u32 *w, u32 *h, void *(*get)(unsigned long), void (*put)(void *));
u32 *amicon_form(const u8 *f, u32 n, u32 *w, u32 *h, void *(*get)(unsigned long), void (*put)(void *));
void amicon_fit(const u32 *px, u32 w, u32 h, u32 *to, u32 tw, u32 th);
