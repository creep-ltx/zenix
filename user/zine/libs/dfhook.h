/* SPDX-License-Identifier: GPL-2.0-only */
/* What take-over's font code (user/zine/bfont.c) reaches, for the guest's diskfont.library (DESIGN D57,
 * docs/d57-zine-guest.md 15.5): the files through dos, the fonts onto graphics' list through its base. diskfont.c
 * holds the functions. */
#pragma once
#include "zlib.h"
#include "../zcore.h"
#include "../amigaofs.h"
struct znode { struct znode *succ, *pred; zu8 type; int8_t pri; char *name; };
struct zlist { struct znode *head, *tail, *tailpred; zu8 type, pad; };
struct df_z { u8 *lib[2]; };
struct df_z *df_get(void);              /* lib[1]: graphics' base (opened at the first use), as take-over's Z.lib[1] */
#define Z (*df_get())
u32 c_TypeOfMem(u32 a);
u32 c_OpenFont(const u8 *ta);
void c_CloseFont(u8 *tf);
u32 c_LoadSeg(const char *name, u32 a, u32 b);
void zb_font_add(u8 *tf);
void zb_say(const char *s);
int zb_file_bytes(const char *name, const u8 **f, u32 *size);
void zb_file_done(const u8 *f);
int zf_font_next(u32 *it, const char **name, u32 *nl, const u8 **d, u32 *sz);
extern const char *df_prog;
#define ZF_PROG df_prog
#define zmemcpy(d, s, n) zl_copy((d), (s), (n))
static inline u32 zx_AllocMem(u32 n, u32 f) { return AllocVec(n, f); }
static inline void zx_FreeMem(u32 p, u32 n) { (void)n; FreeVec((void *)p); }
