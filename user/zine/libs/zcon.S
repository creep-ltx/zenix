/* SPDX-License-Identifier: GPL-2.0-only */
/* zcon.library's start and vector (DESIGN D57, docs/d57-zine-guest.md 19.4): a private library of the guest runtime,
 * its one function zc_setup (-30: the runtime's half in a0, the answer its struct zc_ops); the console's calls go
 * through that struct, never through the library's vectors */
#include "zlib.i"
    LIBRARY zcon.library, 40, 1, "zcon 40.1 (8.12.2026) Zenix guest"
    VEC zc_setup                    /* -30 private */
    ENDLIB
    CF  zc_setup, c_zc_setup, 1, %a0
