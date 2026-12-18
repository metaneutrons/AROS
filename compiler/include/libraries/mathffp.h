#ifndef LIBRARIES_MATHFFP_H
#define LIBRARIES_MATHFFP_H 1

/*
    Copyright © 1995-2001, The AROS Development Team. All rights reserved.
    $Id$

    Desc: Definitions for mathffp.library
    Lang: english
*/

/* Precision-specific names remain valid when libraries are combined. */
#define MATHFFP_FPTEN ((float) 10.0)
#define MATHFFP_FPONE ((float) 1.0)
#define MATHFFP_FPHALF ((float) 0.5)
#define MATHFFP_FPZERO ((float) 0.0)
#define MATHFFP_E ((float) 2.718281828459045)
#define MATHFFP_LOG10 ((float) 2.302585092994046)
#define MATHFFP_PI ((float) 3.141592653589793)
#define MATHFFP_TWO_PI (((float) 2) * MATHFFP_PI)
#define MATHFFP_PI2 (MATHFFP_PI / ((float) 2))
#define MATHFFP_PI4 (MATHFFP_PI / ((float) 4))
#define MATHFFP_trunc(x) ((int) (x))
#define MATHFFP_round(x) ((int) ((x) + 0.5))
#define MATHFFP_itof(i) ((float) (i))
#define MATHFFP_fabs SPAbs
#define MATHFFP_floor SPFloor
#define MATHFFP_ceil SPCeil
#define MATHFFP_tan SPTan
#define MATHFFP_atan SPAtan
#define MATHFFP_cos SPCos
#define MATHFFP_acos SPAcos
#define MATHFFP_sin SPSin
#define MATHFFP_asin SPAsin
#define MATHFFP_exp SPExp
#define MATHFFP_pow(a,b) SPPow((b),(a))
#define MATHFFP_log SPLog
#define MATHFFP_log10 SPLog10
#define MATHFFP_sqrt SPSqrt
#define MATHFFP_sinh SPSinh
#define MATHFFP_cosh SPCosh
#define MATHFFP_tanh SPTanh

#include <libraries/mathaliases.h>

/* FIXME: Should these really be included here. It will generate
 * include dependencies that are hard to handle
 */
#if 0
/* I also include the function prototypes here! */

#ifndef PROTO_MATHFFP_H
#include <proto/mathieeedoubbas.h>
#endif

#ifndef PROTO_MATHFFP_H
#include <proto/mathieeedoubtrans.h>
#endif
#endif

#endif /* LIBRARIES_MATHFFP_H */
