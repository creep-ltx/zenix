/* SPDX-License-Identifier: GPL-2.0-only */
/* dos's ReadArgs and FreeArgs, Fault and PrintFault, shared by the take-over blob and the guest runtime (DESIGN D29
 * 16.12, D57 13.3; moved out of bmore.c and bnext.c unchanged but for the two calls each build provides: zs_ioerr()
 * sets IoErr, zs_args() gives the program's argument line). Written from the RKRM autodocs; never from AmigaOS code. */
#ifdef ZINE_BLOB                        /* the take-over build (Makefile: zb-bargs.o): its session's fields at once */
#include "blob.h"
#define zs_ioerr(e) (Z.ioerr = (e))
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

/* ReadArgs(template d1, array d2, rdargs d3) (-798) and FreeArgs(d1) (-858), as the autodoc describes them: the
 * template's items are separated by commas, each one or more names (NAME=ALIAS) and modifiers /A (required), /K (only
 * with its keyword), /S (a switch: the keyword alone), /T (a toggle: the keyword then YES/NO/ON/OFF), /N (a number:
 * the array gets a pointer to a LONG), /M (many: a NULL-ended array of strings), /F (the rest of the line). An
 * argument given as KEY VALUE or KEY=VALUE fills its item; the others fill the items not yet filled that take
 * positional arguments, in order (a /M item takes all of them, giving back the last ones to /A items after it). Quotes
 * keep blanks, *" *N *E ** inside them stand for ", a newline, ESC and *. The source: the RDArgs' CSource if it has a
 * buffer, else the program's arguments. The array is not cleared: items not given keep the caller's defaults. One
 * block (AllocVec) holds the strings, numbers and lists; its address in RDA_DAList (the field AmigaOS keeps private
 * for this); an RDArgs ReadArgs made itself is freed with it. Errors in IoErr: 116 a required argument missing,
 * 118 too many arguments, 115 a bad number, 114 a keyword without its value, 103 no memory. ---- */
#define RA_MAX 32
#define RA_A 1
#define RA_K 2
#define RA_S 4
#define RA_N 8
#define RA_M 16
#define RA_F 32
#define RA_T 64
struct ra_item { const char *name; u32 nlen; u8 f, set; u16 nm; u32 val; u32 first; };   /* name: all its aliases */

/* the template's items: 0 and *n, or 1 when it is longer than RA_MAX items */
static int ra_template(const char *t, struct ra_item *it, u32 *n)
{
    u32 k = 0;
    while (*t) {
        if (k == RA_MAX)
            return 1;
        struct ra_item *x = &it[k++];
        zmemset(x, 0, sizeof *x);
        x->name = t;
        while (*t && *t != '/' && *t != ',')
            t++;
        x->nlen = (u32)(t - x->name);
        while (*t == '/') {
            u32 c = up1((u8)t[1]);
            x->f |= c == 'A' ? RA_A : c == 'K' ? RA_K : c == 'S' ? RA_S : c == 'N' ? RA_N : c == 'M' ? RA_M :
                    c == 'F' ? RA_F : c == 'T' ? RA_T : 0;
            t += t[1] ? 2 : 1;
        }
        while (*t && *t != ',')
            t++;
        if (*t == ',')
            t++;
    }
    *n = k;
    return 0;
}

/* is word (n bytes) one of item x's names (without case)? */
static int ra_is(const struct ra_item *x, const char *w, u32 n)
{
    const char *p = x->name, *e = x->name + x->nlen;
    while (p < e) {
        const char *q = p;
        while (q < e && *q != '=')
            q++;
        if ((u32)(q - p) == n) {
            u32 i = 0;
            while (i < n && up1((u8)p[i]) == up1((u8)w[i]))
                i++;
            if (i == n)
                return 1;
        }
        p = q < e ? q + 1 : q;
    }
    return 0;
}

struct ra_src { const u8 *s; u32 n, pos; char *out; u32 used, cap; };

/* the next argument into the block: its string (0-ended) or 0 at the line's end; *quoted when it was in quotes;
 * stop_eq: an unquoted '=' ends it (KEY=VALUE) */
static char *ra_next(struct ra_src *r, int *quoted, int stop_eq)
{
    while (r->pos < r->n && (r->s[r->pos] == ' ' || r->s[r->pos] == '\t' || r->s[r->pos] == '='))
        r->pos++;
    if (r->pos >= r->n || r->s[r->pos] == '\n' || r->s[r->pos] == 0)
        return 0;
    char *o = r->out + r->used;
    u32 k = 0;
    *quoted = r->s[r->pos] == '"';
    if (*quoted) {
        r->pos++;
        while (r->pos < r->n && r->s[r->pos] != '"' && r->s[r->pos] != '\n' && r->s[r->pos]) {
            u8 c = r->s[r->pos++];
            if (c == '*' && r->pos < r->n) {
                u8 d = (u8)up1(r->s[r->pos++]);
                c = d == 'N' ? '\n' : d == 'E' ? 0x1B : d;
            }
            if (r->used + k + 1 < r->cap)
                o[k++] = (char)c;
        }
        if (r->pos < r->n && r->s[r->pos] == '"')
            r->pos++;
    } else
        while (r->pos < r->n && r->s[r->pos] != ' ' && r->s[r->pos] != '\t' && r->s[r->pos] != '\n' &&
               r->s[r->pos] && !(stop_eq && r->s[r->pos] == '=')) {
            if (r->used + k + 1 < r->cap)
                o[k++] = (char)r->s[r->pos];
            r->pos++;
        }
    o[k] = 0;
    r->used += k + 1;
    return o;
}

/* the rest of the line (a /F item), blanks at both ends off */
static char *ra_rest(struct ra_src *r)
{
    while (r->pos < r->n && (r->s[r->pos] == ' ' || r->s[r->pos] == '\t'))
        r->pos++;
    u32 e = r->pos;
    while (e < r->n && r->s[e] != '\n' && r->s[e])
        e++;
    u32 b = r->pos;
    r->pos = e;
    while (e > b && (r->s[e - 1] == ' ' || r->s[e - 1] == '\t'))
        e--;
    if (e > b && r->s[b] == '"' && r->s[e - 1] == '"' && e - b >= 2)
        b++, e--;
    char *o = r->out + r->used;
    u32 k = e - b < r->cap - r->used - 1 ? e - b : r->cap - r->used - 1;
    zmemcpy(o, r->s + b, k);
    o[k] = 0;
    r->used += k + 1;
    return o;
}

static int ra_num(const char *s, s32 *v)
{
    int neg = *s == '-';
    if (*s == '-' || *s == '+')
        s++;
    if (!*s)
        return 0;
    u32 x = 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9')
            return 0;
        x = x * 10 + (u32)(*s - '0');
    }
    *v = neg ? -(s32)x : (s32)x;
    return 1;
}

static int ra_eq(const char *a, const char *b)
{
    while (*a && up1((u8)*a) == up1((u8)*b))
        a++, b++;
    return !*a && !*b;
}

#define RDA_DAList 12
#define RDA_Flags 28
#define RA_OURS 0x80000000u             /* in the block's first longword: ReadArgs made the RDArgs itself */

u32 c_ReadArgs(const char *tmpl, u32 *array, u8 *rda)
{
    struct ra_item it[RA_MAX];
    u32 n;
    if (!tmpl || !array || ra_template(tmpl, it, &n)) {
        zs_ioerr(114);
        return 0;
    }
    const u8 *src;
    u32 slen, spos = 0;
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
    /* the block: a header (whether the RDArgs is ours, the block's size), the strings (at most the line's bytes
     * twice, every string 0-ended), the numbers and the lists' pointers */
    u32 cap = (slen - spos) * 2 + 2 * RA_MAX + 16;
    u32 lists = ((slen - spos) / 2 + 2) * 4 + 4 * RA_MAX;
    u32 total = 8 + cap + 4 * RA_MAX + lists + 4;
    u8 *blk = (u8 *)c_AllocVec(total, MEMF_PUBLIC | MEMF_CLEAR);
    int ours = !rda;
    if (ours)
        rda = (u8 *)c_AllocVec(32, MEMF_PUBLIC | MEMF_CLEAR);
    if (!blk || !rda) {
        if (blk)
            c_FreeVec((u32)blk);
        if (ours && rda)
            c_FreeVec((u32)rda);
        zs_ioerr(103);
        return 0;
    }
    *(u32 *)blk = ours ? RA_OURS : 0;
    struct ra_src r = { src, slen, spos, (char *)blk + 8, 0, cap };
    s32 *nums = (s32 *)(blk + 8 + ((cap + 3) & ~3u));
    u32 *lst = (u32 *)((u8 *)nums + 4 * RA_MAX), nl = 0;
    u32 err = 0, mitem = n;             /* the /M item that takes positional arguments, if any */
    u32 pos[RA_MAX], npos = 0;          /* the positional values in order (string pointers) */
    for (;;) {
        int q;
        u32 save = r.pos;
        char *w = ra_next(&r, &q, 1);
        if (!w)
            break;
        u32 k = n;
        if (!q)
            for (u32 i = 0; i < n; i++)
                if (ra_is(&it[i], w, len0(w))) {
                    k = i;
                    break;
                }
        if (k < n) {                    /* a keyword */
            struct ra_item *x = &it[k];
            if (x->f & RA_S) {
                x->set = 1, x->val = DOSTRUE;
                continue;
            }
            if (x->f & RA_F) {
                x->set = 1, x->val = (u32)ra_rest(&r);
                continue;
            }
            char *v = ra_next(&r, &q, 0);
            if (!v) {
                err = 114;
                break;
            }
            if (x->f & RA_T) {
                x->set = 1;
                x->val = ra_eq(v, "YES") || ra_eq(v, "ON") ? DOSTRUE : 0;
                continue;
            }
            if (x->f & RA_M) {          /* a keyword /M: this one and what follows go to it */
                if (!x->set)
                    x->first = nl, x->set = 1;
                if (nl < lists / 4 - 1)
                    lst[nl++] = (u32)v, x->nm++;
                continue;
            }
            x->set = 1, x->val = (u32)v;
            continue;
        }
        (void)save;
        if (npos == RA_MAX) {
            err = 118;
            break;
        }
        pos[npos++] = (u32)w;
    }
    /* the positional values: to the items that take them (not /S, /T, /K), in order; a /M item takes the rest,
     * minus what the /A items after it need */
    u32 p = 0;
    for (u32 i = 0; i < n && !err; i++) {
        struct ra_item *x = &it[i];
        if (x->set || (x->f & (RA_S | RA_T | RA_K)))
            continue;
        if (x->f & RA_F) {              /* the rest of the line was taken word by word: joined by one blank */
            if (p < npos) {
                char *o = r.out + r.used, *d = o;
                for (; p < npos; p++) {
                    const char *s = (const char *)pos[p];
                    while (*s && r.used + (u32)(d - o) + 2 < r.cap)
                        *d++ = *s++;
                    if (p + 1 < npos)
                        *d++ = ' ';
                }
                *d = 0;
                r.used += (u32)(d - o) + 1;
                x->set = 1, x->val = (u32)o;
            }
            continue;
        }
        if (x->f & RA_M) {
            u32 need = 0;
            for (u32 j = i + 1; j < n; j++)
                if ((it[j].f & RA_A) && !it[j].set && !(it[j].f & (RA_S | RA_T | RA_K)))
                    need++;
            if (!x->set)
                x->first = nl, x->set = 1;
            while (p < npos && npos - p > need && nl < lists / 4 - 1)
                lst[nl++] = pos[p++], x->nm++;
            mitem = i;
            continue;
        }
        if (p < npos)
            x->set = 1, x->val = pos[p++];
    }
    if (!err && p < npos)
        err = 118;
    (void)mitem;
    for (u32 i = 0; i < n && !err; i++) {
        struct ra_item *x = &it[i];
        if ((x->f & RA_A) && (!x->set || ((x->f & RA_M) && !x->nm)))
            err = 116;
        if (!err && x->set && (x->f & RA_N) && !(x->f & RA_M)) {
            if (!ra_num((const char *)x->val, &nums[i]))
                err = 115;
            else
                x->val = (u32)&nums[i];
        }
    }
    if (err) {
        c_FreeVec((u32)blk);
        if (ours)
            c_FreeVec((u32)rda);
        zs_ioerr(err);
        return 0;
    }
    /* the /M lists: each its own NULL-ended run (a list is built in place: the items' entries are consecutive) */
    u32 *ml = lst + nl + 1;             /* after the shared run, a 0 between */
    for (u32 i = 0; i < n; i++) {
        struct ra_item *x = &it[i];
        if (!x->set)
            continue;
        if (x->f & RA_M) {
            u32 *start = ml;
            for (u32 j = 0; j < x->nm && (u8 *)(ml + 1) <= blk + total - 4; j++)
                *ml++ = lst[x->first + j];
            *ml++ = 0;
            array[i] = (u32)start;
        } else
            array[i] = x->val;
    }
    *(u32 *)(rda + RDA_DAList) = (u32)blk;
    if (rda && !ours)                   /* CS_CurChr: where the parse stopped */
        if (*(u32 *)rda)
            *(u32 *)(rda + 8) = r.pos;
    zs_ioerr(0);
    return (u32)rda;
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
