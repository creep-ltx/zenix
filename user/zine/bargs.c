/* SPDX-License-Identifier: GPL-2.0-only */
/* dos's ReadArgs and FreeArgs, Fault and PrintFault, shared by the take-over blob and the guest runtime (DESIGN D29
 * 16.12, D57 13.3; moved out of bmore.c and bnext.c unchanged but for the two calls each build provides: zs_ioerr()
 * sets IoErr, zs_args() gives the program's argument line). Written from the RKRM autodocs; never from AmigaOS code. */
#ifdef ZINE_BLOB                        /* the take-over build (Makefile: zb-bargs.o): its session's fields at once */
#include "blob.h"
#define zs_ioerr(e) (Z.ioerr = (e))
u32 c_Input(void), c_FGets(u32 fh, char *b, u32 n);
#define zargs_line(b, n) c_FGets(c_Input(), b, n)
static u32 cur_proc(void)               /* (bmore.c's: the calling process, else the first) */
{
    u32 t = EB(ZO_ExecBase_ThisTask, u32);
    return ((struct znode *)t)->type == NT_PROCESS ? t : Z.proc;
}
#define zs_args() ((const u8 *)*(volatile u32 *)(cur_proc() + ZO_Process_pr_Arguments))
#else
#include "bshare.h"
typedef zu8 u8;
typedef zu16 u16;
typedef zu32 u32;
typedef int32_t s32;
u32 g_Input(void), g_FGets(u32 fh, char *b, u32 n);
#define zargs_line(b, n) g_FGets(g_Input(), b, n)
#endif
#define up1 zu_up1
#ifndef DOSTRUE
#define DOSTRUE ((u32)-1)
#endif
u32 c_Write(u32 fh, const char *buf, s32 n);    /* each build's dos */
u32 c_Output(void);
static u32 len0(const char *s)
{
    u32 n = 0;
    while (s && s[n])
        n++;
    return n;
}

/* ReadArgs(template d1, array d2, rdargs d3) (-798) and FreeArgs(d1) (-858). The rules are the autodoc's; what it leaves
 * open was measured, the same on 3.1 and 3.2 (docs/d57-zine-guest.md 29.10). The template's items are separated by
 * commas, each one or more names (NAME=ALIAS) and modifiers: /A required, /K only with its keyword, /S a switch, /T a
 * switch with YES/NO/ON/OFF, /N a number (a pointer to a LONG), /M many (a 0-ended array), /F the rest of the line. A
 * word that is no keyword goes to the first item not yet given that takes one; a /M item takes all that come to it, and
 * a /A item after it that got none has the last of them, as long as one is left. The array is not cleared: items not
 * given keep the caller's defaults (a /M item gets a 0). The source: the RDArgs' CSource if it has a buffer, else the
 * program's arguments. One block (AllocVec) holds the strings, the numbers and the list; its address in RDA_DAList (the
 * field AmigaOS keeps private for this); an RDArgs ReadArgs made itself is freed with it. IoErr: 103 no memory, 114 two
 * /M items, 115 a bad number, 116 a required argument missing, 117 a keyword without its value, 118 too many
 * arguments, 120 a quote without its end or a '=' without its keyword. ---- */
#define RA_A 1
#define RA_K 2
#define RA_S 4
#define RA_N 8
#define RA_M 16
#define RA_F 32
#define RA_T 64
struct ra_item { const char *name; u32 nlen, f, set; };     /* name: all its aliases */

/* the template's items into it: as many as its commas and one */
static void ra_template(const char *t, struct ra_item *x)
{
    for (;; x++, t++) {
        x->name = t;
        while (*t && *t != '/' && *t != ',')
            t++;
        x->nlen = (u32)(t - x->name);
        for (; *t && *t != ','; t++)
            if (*t == '/') {
                u32 c = up1((u8)t[1]);
                x->f |= c == 'A' ? RA_A : c == 'K' ? RA_K : c == 'S' ? RA_S : c == 'N' ? RA_N : c == 'M' ? RA_M :
                        c == 'F' ? RA_F : c == 'T' ? RA_T : 0;
            }
        if (!*t)
            return;
    }
}

/* is word w one of item x's names (without case)? */
static int ra_is(const struct ra_item *x, const char *w)
{
    const char *p = x->name, *e = x->name + x->nlen;
    while (p < e) {
        const char *v = w;
        while (p < e && *p != '=' && up1((u8)*p) == up1((u8)*v))
            p++, v++;
        if (!*v && (p == e || *p == '='))
            return 1;
        while (p < e && *p++ != '=')
            ;
    }
    return 0;
}

struct ra_src { const u8 *s; u32 n, pos; char *out; u32 err; };     /* out: where the next string goes (always room) */
static u32 ra_ch(const struct ra_src *r) { return r->pos < r->n && r->s[r->pos] != '\n' ? r->s[r->pos] : 0; }
static void ra_blanks(struct ra_src *r, int eq)     /* eq: and one '=' among them */
{
    for (u32 c; (c = ra_ch(r)) == ' ' || c == '\t' || (eq && c == '='); r->pos++)
        if (c == '=')
            eq = 0;
}

/* the next argument: its string (0-ended) or 0 at the line's end or an error; *quoted: it was in quotes; val: a keyword's
 * value. The blank or '=' that ends it is taken too; a ';' ends the line */
static char *ra_next(struct ra_src *r, int *quoted, int val)
{
    ra_blanks(r, val);
    u32 c = ra_ch(r);
    char *o = r->out, *d = o;
    if (!c || c == ';')
        return 0;
    if (c == '=') {
        r->err = 120;
        return 0;
    }
    *quoted = c == '"';
    if (*quoted) {
        while (r->pos++, (c = ra_ch(r)) != '"') {
            if (c == '*') {
                r->pos++;
                c = up1(ra_ch(r));
                c = c == 'N' ? '\n' : c == 'E' ? 0x1B : c == '*' || c == '"' ? c : ra_ch(r);
            }
            if (!c) {
                r->err = 120;
                return 0;
            }
            *d++ = (char)c;
        }
        r->pos++;
        c = ra_ch(r);
        if (c == ' ' || c == '\t')
            r->pos++;
    } else {
        for (; c && c != ' ' && c != '\t' && c != '=' && c != ';'; r->pos++, c = ra_ch(r))
            *d++ = (char)c;
        if (c && c != ';')
            r->pos++;
    }
    *d++ = 0;
    r->out = d;
    return o;
}

/* the rest of the line as it is behind the string that begins at from, blanks at its end off */
static void ra_rest(struct ra_src *r, char *from)
{
    char *o = r->out;
    for (u32 c; (c = ra_ch(r)); r->pos++)
        *o++ = (char)c;
    while (o > from && (o[-1] == ' ' || o[-1] == '\t'))
        o--;
    *o++ = 0;
    r->out = o;
}

/* digits, perhaps after a '-', of at most 32 bits */
static int ra_num(const char *s, s32 *v)
{
    int neg = *s == '-';
    s += neg;
    if (!*s)
        return 0;
    u32 x = 0;
    for (; *s; s++) {
        u32 d = (u32)(u8)*s - '0';
        if (d > 9 || x > 0xFFFFFFFFu / 10 || x * 10 > 0xFFFFFFFFu - d)
            return 0;
        x = x * 10 + d;
    }
    *v = (s32)(neg ? 0 - x : x);
    return 1;
}

static int ra_eq(const char *a, const char *b)
{
    while (*a && up1((u8)*a) == up1((u8)*b))
        a++, b++;
    return !*a && !*b;
}

#define RDA_DAList 12
#define RDA_ExtHelp 24
#define RDA_Flags 28
#define RDAF_NOPROMPT 4
#define RA_OURS 0x80000000u             /* in the block's first longword: ReadArgs made the RDArgs itself */

/* the line's words to their items; r->err: what is wrong. lst, *nl: the /M item's */
static void ra_words(struct ra_src *r, struct ra_item *it, u32 n, u32 *array, u32 *lst, u32 *nl)
{
    int q;
    char *w;
    while (!r->err && (w = ra_next(r, &q, 0))) {
        u32 k = n, i;
        for (i = 0; i < n && !q && k == n; i++)
            if (ra_is(&it[i], w))
                k = i;
        if (k < n) {                    /* a keyword */
            struct ra_item *x = &it[k];
            if (x->f & RA_S) {
                x->set = 1, array[k] = DOSTRUE;
                continue;
            }
            if (x->set && !(x->f & RA_M)) {
                r->err = ra_next(r, &q, 1) ? 118 : 117;
                return;
            }
            if (x->f & RA_F) {
                ra_blanks(r, 0);
                x->set = 1, array[k] = (u32)r->out;
                ra_rest(r, r->out);
                continue;
            }
            if (!(w = ra_next(r, &q, 1))) {
                r->err = r->err ? r->err : 117;
                return;
            }
            if (x->f & RA_T) {
                int on = ra_eq(w, "YES") || ra_eq(w, "ON");
                if (!on && !ra_eq(w, "NO") && !ra_eq(w, "OFF"))
                    r->err = 117;
                x->set = 1, array[k] = on ? DOSTRUE : 0;
                continue;
            }
        } else {
            for (k = 0; k < n; k++)
                if ((it[k].f & RA_M) || (!it[k].set && !(it[k].f & (RA_S | RA_T | RA_K))))
                    break;
            if (k == n) {
                r->err = 118;
                return;
            }
        }
        it[k].set = 1;
        if (it[k].f & RA_M)
            lst[(*nl)++] = (u32)w;
        else {
            array[k] = (u32)w;
            if (it[k].f & RA_F) {       /* the word, a blank and the rest as it is */
                r->out[-1] = ' ';
                ra_rest(r, w);
            }
        }
    }
}

u32 c_ReadArgs(const char *tmpl, u32 *array, u8 *rda)
{
    if (!tmpl || !array) {
        zs_ioerr(114);
        return 0;
    }
    const u8 *src;
    u32 slen, spos = 0;
    char line[256];
    if (rda && *(u32 *)rda) {           /* RDA_Source: CS_Buffer, CS_Length, CS_CurChr */
        src = *(const u8 **)rda;
        slen = *(u32 *)(rda + 4);
        spos = *(u32 *)(rda + 8);
        if (spos > slen)
            spos = slen;
    } else {
        src = zs_args();
        if (!src)
            src = (const u8 *)"";
        slen = len0((const char *)src);
    }
    struct ra_src r = { src, slen, spos, 0, 0 };
    /* a '?' alone: the template is shown and the line asked for (then the RDArgs' further help, if it has one) */
    const char *help = tmpl;
    while (!(rda && (*(u32 *)(rda + RDA_Flags) & RDAF_NOPROMPT)) && (ra_blanks(&r, 0), ra_ch(&r) == '?')) {
        r.pos++, ra_blanks(&r, 0);
        if (ra_ch(&r)) {
            r.pos = r.s == src ? spos : 0;
            break;
        }
        c_Write(c_Output(), help, (s32)len0(help));
        c_Write(c_Output(), ": ", 2);
        if (rda && *(u32 *)(rda + RDA_ExtHelp))
            help = *(const char **)(rda + RDA_ExtHelp);
        u32 k = zargs_line(line, sizeof line);
        r.s = (const u8 *)line, r.pos = 0, r.n = k ? len0(line) : 0;
    }
    /* room for the template's items and the line's words, however many they are (Visage's template has 57 items) */
    u32 n = 1, left = r.n - r.pos, words = left / 2 + 2, nl = 0, m;
    for (const char *t = tmpl; *t; t++)
        n += *t == ',';
    struct ra_item *it = (struct ra_item *)c_AllocVec(n * sizeof *it, MEMF_PUBLIC | MEMF_CLEAR);
    /* the block: a header (is the RDArgs ours), the numbers (an item's, the list's), the list, the strings (each with its
     * 0: at most twice the line) */
    u8 *blk = (u8 *)c_AllocVec(8 + 4 * (n + words) + 4 * (words + 1) + 2 * left + 4, MEMF_PUBLIC | MEMF_CLEAR);
    int ours = !rda;
    if (ours)
        rda = (u8 *)c_AllocVec(32, MEMF_PUBLIC | MEMF_CLEAR);
    if (!it || !blk || !rda) {
        r.err = 103;
        goto out;
    }
    s32 *nums = (s32 *)(blk + 8);
    u32 *lst = (u32 *)nums + n + words;
    r.out = (char *)(lst + words + 1);
    *(u32 *)blk = ours ? RA_OURS : 0;
    ra_template(tmpl, it);
    m = n;                              /* the /M item */
    for (u32 i = 0; i < n; i++)
        if (it[i].f & RA_M)
            m = m == n ? i : (r.err = 114, m);
    ra_words(&r, it, n, array, lst, &nl);
    for (u32 i = 0; i < n && !r.err; i++) {
        if (i == m) {
            if ((it[i].f & RA_A) && !nl)
                r.err = 116;
            continue;
        }
        if ((it[i].f & RA_A) && !it[i].set) {
            if (i < m || m == n || nl < 2 || (it[i].f & (RA_S | RA_T | RA_K | RA_F))) {
                r.err = 116;
                break;
            }
            array[i] = lst[--nl], it[i].set = 1;
        }
        if (it[i].set && (it[i].f & (RA_N | RA_S | RA_T)) == RA_N) {
            if (!ra_num((const char *)array[i], &nums[i]))
                r.err = 115;
            array[i] = (u32)&nums[i];
        }
    }
    if (m < n && !r.err) {
        lst[nl] = 0;
        for (u32 j = 0; j < nl && (it[m].f & RA_N); j++) {
            if (!ra_num((const char *)lst[j], &nums[n + j]))
                r.err = 115;
            lst[j] = (u32)&nums[n + j];
        }
        array[m] = nl ? (u32)lst : 0;
    }
    if (*(u32 *)rda && r.s == src)      /* CS_CurChr: behind this line, for the next call */
        *(u32 *)(rda + 8) = r.pos + (r.pos < r.n && r.s[r.pos] == '\n');
out:
    if (it)
        c_FreeVec((u32)it);
    if (r.err) {
        if (blk)
            c_FreeVec((u32)blk);
        if (ours && rda)
            c_FreeVec((u32)rda);
        zs_ioerr(r.err);
        return 0;
    }
    *(u32 *)(rda + RDA_DAList) = (u32)blk;
    return (u32)rda;                    /* (IoErr as it was) */
}

void c_FreeArgs(u8 *rda)
{
    if (!rda)
        return;
    u8 *blk = *(u8 **)(rda + RDA_DAList);
    *(u32 *)(rda + RDA_DAList) = 0;
    int ours = blk && (*(u32 *)blk & RA_OURS);
    if (blk)
        c_FreeVec((u32)blk);
    if (ours)
        c_FreeVec((u32)rda);
}

/* Fault(code d1, header d2, buffer d3, len d4) (-468): "header: text" for the code (the commonest ones' texts, else
 * "error N"), its length; PrintFault(code d1, header d2) (-474): that line to Output() */
static const struct { u16 code; const char *t; } faults[] = {
    { 103, "not enough memory available" }, { 120, "argument line invalid or too long" },
    { 202, "object is in use" }, { 205, "object not found" }, { 212, "object is not of required type" },
    { 213, "disk not validated" }, { 214, "disk is write-protected" }, { 218, "device (or volume) is not mounted" },
    { 221, "disk is full" }, { 232, "no more entries in directory" } };
u32 c_Fault(u32 code, const char *hdr, char *buf, s32 len)
{
    if (!buf || len < 1)
        return 0;
    char t[80];
    u32 n = 0;
    for (const char *h = hdr && c_TypeOfMem((u32)hdr) ? hdr : ""; *h && n < 40; h++)
        t[n++] = *h;
    if (n)
        t[n++] = ':', t[n++] = ' ';
    const char *m = 0;
    for (u32 i = 0; i < sizeof faults / sizeof faults[0]; i++)
        if (faults[i].code == code)
            m = faults[i].t;
    if (m)
        while (*m && n < sizeof t - 1)
            t[n++] = *m++;
    else {
        const char *e = "error ";
        while (*e)
            t[n++] = *e++;
        char d[12], *p = d + sizeof d;
        u32 v = code;
        do
            *--p = (char)('0' + v % 10);
        while ((v /= 10) && p > d);
        while (p < d + sizeof d)
            t[n++] = *p++;
    }
    if (n > (u32)len - 1)
        n = (u32)len - 1;
    zmemcpy(buf, t, n);
    buf[n] = 0;
    return n;
}
u32 c_PrintFault(u32 code, const char *hdr)
{
    char t[84];
    u32 n = c_Fault(code, hdr, t, 82);
    t[n++] = '\n';
    c_Write(c_Output(), t, (s32)n);
    return (u32)-1;
}
