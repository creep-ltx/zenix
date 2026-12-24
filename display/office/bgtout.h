/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Budget: a month or a year as a sheet (DESIGN D127 6.2, docs/d127-office.md 18). The maker is a part
 * (tools/mkpart.py's ZPT1, /usr/lib/zenith-office/budget), loaded for a report and given back after: it holds Sheet's
 * core (cells, formulas, the native file) and builds a book of the report; Sheet's own parts write that book as
 * .xlsx or .ods (`files`) or print it (`pdf`). Its entry answers this function. */
#pragma once
#include "bgt.h"
enum { BGO_ZSHEET, BGO_XLSX, BGO_ODS, BGO_PDF };
struct bgjob {
    const struct budget *b;
    const char *path;                   /* written as PATH.new, then renamed */
    int kind;                           /* BGO_* */
    int year, month;                    /* month 0: the whole year */
    int today;
    void (*step)(const char *what);     /* told now and then (0: nobody) */
    int pages;                          /* out: a PDF's */
    char why[120];                      /* out: what went wrong */
};
typedef int (*bgout_fn)(struct bgjob *j);       /* 0, -errno (why says it) */
#define BUDGET_PART "/usr/lib/zenith-office/budget"
