/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's gzip and deflate bodies (zinflate.c; docs/d82-browser.md section 12). No system calls: the PC's test
 * (tools/browser-host-test.sh) builds it with miniz's inflater. */
#pragma once
#include <stdbool.h>
#include <stddef.h>

struct zinflate;
enum { ZINF_OK = 0, ZINF_BAD = -1, ZINF_NOMEM = -2, ZINF_STOP = -3 };
/* enc 1 gzip, 2 deflate (zlib's wrapping, or raw as some servers send it): the bytes in[0..n) of the body (more:
 * others follow; the last call has more false, n may be 0), inflated and handed to out(u, bytes, n) (-> nonzero: stop,
 * ZINF_STOP). *z is made at the first call (32 KB window and the inflater's tables) and freed by zinflate_free.
 * -> ZINF_OK (also once the stream is done: what follows it is ignored), ZINF_BAD (damaged, or cut short at the end),
 * ZINF_NOMEM */
int zinflate(struct zinflate **z, int enc, const unsigned char *in, size_t n, bool more,
             int (*out)(void *u, const unsigned char *p, size_t n), void *u);
void zinflate_free(struct zinflate **z);
