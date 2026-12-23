/* SPDX-License-Identifier: GPL-2.0-only */
/* The office programs' files: IFF, the Amiga's own container (DESIGN D127 5.3): FORM, a kind, then chunks, each a
 * name of four letters, its length (big-endian) and its bytes, padded to an even place. A reader passes over chunks
 * it does not know, so a later version only adds. In memory whole: written to a new file that replaces the old one
 * only when it is complete. */
#pragma once
#include "libz.h"
typedef unsigned char u8;

struct iffw { u8 *p; unsigned n, cap; int err; unsigned at; };  /* writing: err -ENOMEM; at: the open chunk */
#define IFF_ID(a, b, c, d) ((unsigned)(a) << 24 | (unsigned)(b) << 16 | (unsigned)(c) << 8 | (unsigned)(d))
void iw_begin(struct iffw *w, unsigned kind);
void iw_chunk(struct iffw *w, unsigned id);     /* the last one ends, a new one begins */
int iw_end(struct iffw *w);             /* -> the length of w->p (malloc's), or -ENOMEM (freed) */
void iw_put(struct iffw *w, const void *p, unsigned n);
void iw_8(struct iffw *w, unsigned v);
void iw_16(struct iffw *w, unsigned v);
void iw_32(struct iffw *w, unsigned v);

struct iffr { const u8 *p, *end; int err; };    /* reading, a file or one chunk of it: past the end gives 0 and err 1 */
int ir_begin(struct iffr *r, const u8 *p, unsigned n, unsigned kind);  /* 0, or -EINVAL: no such file */
unsigned ir_next(struct iffr *r, struct iffr *chunk);   /* -> the next chunk's id, 0 the end (r->err: it was cut) */
unsigned ir_8(struct iffr *r);
unsigned ir_16(struct iffr *r);
unsigned ir_32(struct iffr *r);
const u8 *ir_get(struct iffr *r, unsigned n);   /* n bytes in place (0: not there) */
/* a file saved whole: PATH.new written, then renamed over PATH -> 0, -errno (PATH untouched) */
int iff_save(const char *path, const void *p, unsigned n);
