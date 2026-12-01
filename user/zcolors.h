/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D64: the names of the colours and their built-in defaults, the one list (docs/d64-colour.md section 3;
 * rootfs/etc/colors lists the same, commented out: tools/colourtools-test.sh compares them). Each is "NAME", "VALUE",
 * the first two arguments of libz's zcolor: zcolor(ZC_HEADING, out). Names only grow (frozen). */
#ifndef ZCOLORS_H
#define ZCOLORS_H
#define ZC_ERROR    "error", "01;31"
#define ZC_WARNING  "warning", "01;35"
#define ZC_OK       "ok", "01;32"
#define ZC_NAME     "name", "01;37"
#define ZC_HEADING  "heading", "01;33"
#define ZC_OPTION   "option", "32"
#define ZC_REF      "ref", "36"
#define ZC_SUBSYS   "subsys", "33"
#define ZC_HEADER   "header", "1"
#define ZC_ADDED    "added", "32"
#define ZC_REMOVED  "removed", "31"
#define ZC_HUNK     "hunk", "36"
#define ZC_MATCH    "match", "01;31"
#define ZC_FNAME    "fname", "35"
#define ZC_LINENO   "lineno", "32"
#define ZC_SEP      "sep", "36"
#define ZC_DIR      "dir", "01;34"
#define ZC_LINK     "link", "01;36"
#define ZC_EXEC     "exec", "01;32"
#define ZC_COMMENT  "comment", "36"
#define ZC_STRING   "string", "32"
#define ZC_NUMBER   "number", "35"
#define ZC_KEYWORD  "keyword", "01;33"
#define ZC_PREPROC  "preproc", "01;35"
#endif
