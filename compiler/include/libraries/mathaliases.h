/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/* Intentionally re-evaluated for each precision. Do not remove PI or E
 * if they belonged to the caller before any math header was included. */
#if defined(__AROS_MATH_ALIASES)
# ifdef __AROS_MATH_OWNS_PI
#  undef PI
# endif
# undef TWO_PI
# undef PI2
# undef PI4
# ifdef __AROS_MATH_OWNS_E
#  undef E
# endif
# undef LOG10
# undef FPTEN
# undef FPONE
# undef FPHALF
# undef FPZERO
# undef trunc
# undef round
# undef itof
# undef fabs
# undef floor
# undef ceil
# undef cos
# undef acos
# undef cosh
# undef sin
# undef asin
# undef sinh
# undef tan
# undef atan
# undef tanh
# undef exp
# undef pow
# undef log
# undef log10
# undef sqrt
#else
# define __AROS_MATH_ALIASES
# if defined(LIBRARIES_MATHFFP_H)
#  define __AROS_MATH_NAME(name) MATHFFP_ ## name
# elif defined(LIBRARIES_MATHIEEEDP_H)
#  define __AROS_MATH_NAME(name) MATHIEEEDP_ ## name
# else
#  define __AROS_MATH_NAME(name) MATHIEEESP_ ## name
# endif
# ifndef PI
#  define __AROS_MATH_OWNS_PI
# define PI __AROS_MATH_NAME(PI)
# endif
# define TWO_PI __AROS_MATH_NAME(TWO_PI)
# define PI2 __AROS_MATH_NAME(PI2)
# define PI4 __AROS_MATH_NAME(PI4)
# ifndef E
#  define __AROS_MATH_OWNS_E
# define E __AROS_MATH_NAME(E)
# endif
# define LOG10 __AROS_MATH_NAME(LOG10)
# define FPTEN __AROS_MATH_NAME(FPTEN)
# define FPONE __AROS_MATH_NAME(FPONE)
# define FPHALF __AROS_MATH_NAME(FPHALF)
# define FPZERO __AROS_MATH_NAME(FPZERO)
# define trunc(x) __AROS_MATH_NAME(trunc)(x)
# define round(x) __AROS_MATH_NAME(round)(x)
# define itof(i) __AROS_MATH_NAME(itof)(i)
# define fabs __AROS_MATH_NAME(fabs)
# define floor __AROS_MATH_NAME(floor)
# define ceil __AROS_MATH_NAME(ceil)
# define cos __AROS_MATH_NAME(cos)
# define acos __AROS_MATH_NAME(acos)
# define cosh __AROS_MATH_NAME(cosh)
# define sin __AROS_MATH_NAME(sin)
# define asin __AROS_MATH_NAME(asin)
# define sinh __AROS_MATH_NAME(sinh)
# define tan __AROS_MATH_NAME(tan)
# define atan __AROS_MATH_NAME(atan)
# define tanh __AROS_MATH_NAME(tanh)
# define exp __AROS_MATH_NAME(exp)
# define pow(a,b) __AROS_MATH_NAME(pow)(a,b)
# define log __AROS_MATH_NAME(log)
# define log10 __AROS_MATH_NAME(log10)
# define sqrt __AROS_MATH_NAME(sqrt)
#endif
