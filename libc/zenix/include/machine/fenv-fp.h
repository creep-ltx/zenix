/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D105 (docs/d105-fpu.md 8.2-8.3): <fenv.h> on the FPU (picolibc's m68k fenv.h includes this with
 * __HAVE_68881__; Zenix's own, written for the FPU build). The exception flags are FPSR's accrued byte (FE_* as the
 * m68k fenv.h gives them, bits 3-7), the rounding mode FPCR's bits 4-5 (FE_TONEAREST 0 ... FE_UPWARD 3, the 68881's
 * own order), the enabled traps FPCR's exception byte (bits 8-15). fenv_t holds the FPCR in bits 0-15 and the
 * accrued flags in bits 16-23. FE_DFL_ENV is Zenix's default for an FPU program: rounding precision double (FPCR bits
 * 6-7 = 2), round to nearest, no traps (crt0's value, FENV_FPCR_DFL); a trap enabled with feenableexcept ends the
 * program (an FPU exception is a fault, D105 5.5). */
#ifndef _ZENIX_FENV_FP_H
#define _ZENIX_FENV_FP_H

#define FENV_FPCR_DFL 0x0080u   /* PREC double, RND nearest, no traps */

#define __fe_getcr() ({ unsigned __v; __asm__ volatile("fmove.l %%fpcr,%0" : "=d"(__v)); __v; })
#define __fe_setcr(v) ({ unsigned __w = (v); __asm__ volatile("fmove.l %0,%%fpcr" : : "d"(__w)); })
#define __fe_getsr() ({ unsigned __v; __asm__ volatile("fmove.l %%fpsr,%0" : "=d"(__v)); __v; })
#define __fe_setsr(v) ({ unsigned __w = (v); __asm__ volatile("fmove.l %0,%%fpsr" : : "d"(__w)); })
extern fenv_t _fe_dfl_env;      /* (FE_DFL_ENV is &_fe_dfl_env; fenv.h defines the macro after this file) */

__declare_fenv_inline(int)
feclearexcept(int excepts)
{
    __fe_setsr(__fe_getsr() & ~(unsigned)(excepts & FE_ALL_EXCEPT));
    return 0;
}

__declare_fenv_inline(int)
fegetexceptflag(fexcept_t *flagp, int excepts)
{
    *flagp = (fexcept_t)(__fe_getsr() & (unsigned)(excepts & FE_ALL_EXCEPT));
    return 0;
}

__declare_fenv_inline(int)
fesetexceptflag(const fexcept_t *flagp, int excepts)
{
    unsigned m = (unsigned)(excepts & FE_ALL_EXCEPT);
    __fe_setsr((__fe_getsr() & ~m) | ((unsigned)*flagp & m));
    return 0;
}

__declare_fenv_inline(int)
fesetexcept(int excepts)
{
    __fe_setsr(__fe_getsr() | (unsigned)(excepts & FE_ALL_EXCEPT));
    return 0;
}

__declare_fenv_inline(int)
feraiseexcept(int excepts)
{
    return fesetexcept(excepts);        /* the flags, without a trap (an enabled trap is a fault in Zenix) */
}

__declare_fenv_inline(int)
fetestexcept(int excepts)
{
    return (int)(__fe_getsr() & (unsigned)(excepts & FE_ALL_EXCEPT));
}

__declare_fenv_inline(int)
fegetround(void)
{
    return (int)((__fe_getcr() >> 4) & 3);
}

__declare_fenv_inline(int)
fesetround(int rounding_mode)
{
    if (rounding_mode & ~3)
        return 1;
    __fe_setcr((__fe_getcr() & ~0x30u) | (unsigned)rounding_mode << 4);
    return 0;
}

__declare_fenv_inline(int)
fegetenv(fenv_t *envp)
{
    *envp = (fenv_t)((__fe_getcr() & 0xFFFFu) | (__fe_getsr() & FE_ALL_EXCEPT) << 16);
    return 0;
}

__declare_fenv_inline(int)
fesetenv(const fenv_t *envp)
{
    unsigned e = envp == &_fe_dfl_env ? FENV_FPCR_DFL : (unsigned)*envp;
    __fe_setcr(e & 0xFFFFu);
    __fe_setsr((__fe_getsr() & ~(unsigned)FE_ALL_EXCEPT) | ((e >> 16) & FE_ALL_EXCEPT));
    return 0;
}

__declare_fenv_inline(int)
feholdexcept(fenv_t *envp)
{
    fegetenv(envp);
    __fe_setcr(__fe_getcr() & 0x00FFu);         /* every trap off */
    __fe_setsr(__fe_getsr() & ~(unsigned)FE_ALL_EXCEPT);
    return 0;
}

__declare_fenv_inline(int)
feupdateenv(const fenv_t *envp)
{
    unsigned raised = __fe_getsr() & FE_ALL_EXCEPT;
    fesetenv(envp);
    __fe_setsr(__fe_getsr() | raised);
    return 0;
}

#if __BSD_VISIBLE
/* the trap enables: FPCR's exception byte (bits 8-15), whose OPERR, OVFL, UNFL, DZ, INEX2 bits are 13-9: the FE_*
 * bit n (3-7) is FPCR bit n + 6 (INEX 3 -> 9, DZ 4 -> 10, UNFL 5 -> 11, OVFL 6 -> 12, INVALID 7 -> 13) */
__declare_fenv_inline(int)
feenableexcept(int mask)
{
    unsigned cr = __fe_getcr(), old = (cr >> 6) & FE_ALL_EXCEPT;
    __fe_setcr(cr | (unsigned)(mask & FE_ALL_EXCEPT) << 6);
    return (int)old;
}

__declare_fenv_inline(int)
fedisableexcept(int mask)
{
    unsigned cr = __fe_getcr(), old = (cr >> 6) & FE_ALL_EXCEPT;
    __fe_setcr(cr & ~((unsigned)(mask & FE_ALL_EXCEPT) << 6));
    return (int)old;
}

__declare_fenv_inline(int)
fegetexcept(void)
{
    return (int)((__fe_getcr() >> 6) & FE_ALL_EXCEPT);
}
#endif

#endif
