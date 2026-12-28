/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest prefix (DESIGN D57, docs/d57-zine-guest.md 5.2, 12.4, 15.2): where it is and its folders, one rule for the
 * guest runtime (/lib/zine/guest) and the prefix tool (/lib/zine/prefix). */
#pragma once
#define ZP_MAX 256
/* the prefix's folder ($ZINE_PREFIX, or ~/.zine/default; ~/.zine made) into out: 0, or -ENAMETOOLONG */
int zp_where(char *out, unsigned max);
/* the prefix's folders made (SYS and its C S L Libs Devs Fonts Prefs Envarc Locale Locale/Catalogs, ENV ENV/Sys, Work) and
 * its assigns file with its first comment when it is missing */
void zp_make(const char *prefix);
/* the user's own folder for temporary files (T:, RAM:, the install lock) into out: 0, or -1 */
int zp_tmp(char *out, unsigned max);
