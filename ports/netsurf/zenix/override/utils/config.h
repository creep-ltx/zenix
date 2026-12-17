/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenix's settings over upstream's utils/config.h (found first: this folder is ahead of upstream's in the include
 * path, docs/d82-browser.md section 3): upstream's tests, then what Zenix's C library has not */
#pragma once
#include "../../../upstream/netsurf/utils/config.h"
#undef HAVE_MMAP                        /* no mmap: the file fetcher reads */
#undef WITH_MMAP
#undef HAVE_DIRFD                       /* no fstatat, unlinkat: paths */
#undef HAVE_UNLINKAT
#undef HAVE_FSTATAT
#undef HAVE_SCANDIR                     /* upstream's own scandir (utils/utils.c) */
#undef HAVE_EXECINFO
#ifndef NO_IPV6
#define NO_IPV6                         /* Zenix's network is IPv4 (D19) */
#endif
