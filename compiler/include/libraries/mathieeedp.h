#ifndef LIBRARIES_MATHIEEEDP_H
#define LIBRARIES_MATHIEEEDP_H

/*
    Copyright © 1995-2001, The AROS Development Team. All rights reserved.
    $Id$

    Desc: Definitions for mathieeedpbas.library and
                          mathieeedptrans.library
    Lang: english
*/

/* Precision-specific names remain valid when libraries are combined. */
#define MATHIEEEDP_PI ((double)3.141592653589793)
#define MATHIEEEDP_TWO_PI (((double) 2) * MATHIEEEDP_PI)
#define MATHIEEEDP_PI2 (MATHIEEEDP_PI/((double)2))
#define MATHIEEEDP_PI4 (MATHIEEEDP_PI/((double)4))
#define MATHIEEEDP_E ((double)2.718281828459045)
#define MATHIEEEDP_LOG10 ((double)2.302585092994046)
#define MATHIEEEDP_FPTEN ((double)10.0)
#define MATHIEEEDP_FPONE ((double)1.0)
#define MATHIEEEDP_FPHALF ((double)0.5)
#define MATHIEEEDP_FPZERO ((double)0.0)
#define MATHIEEEDP_trunc(x) ((int)(x))
#define MATHIEEEDP_round(x) ((int)((x) + 0.5))
#define MATHIEEEDP_itof(i) ((double)(i))
#define MATHIEEEDP_fabs IEEEDPAbs
#define MATHIEEEDP_floor IEEEDPFloor
#define MATHIEEEDP_ceil IEEEDPCeil
#define MATHIEEEDP_cos IEEEDPCos
#define MATHIEEEDP_acos IEEEDPAcos
#define MATHIEEEDP_cosh IEEEDPCosh
#define MATHIEEEDP_sin IEEEDPSin
#define MATHIEEEDP_asin IEEEDPAsin
#define MATHIEEEDP_sinh IEEEDPSinh
#define MATHIEEEDP_tan IEEEDPTan
#define MATHIEEEDP_atan IEEEDPAtan
#define MATHIEEEDP_tanh IEEEDPTanh
#define MATHIEEEDP_exp IEEEDPExp
#define MATHIEEEDP_pow(a,b) IEEEDPPow((b),(a))
#define MATHIEEEDP_log IEEEDPLog
#define MATHIEEEDP_log10 IEEEDPLog10
#define MATHIEEEDP_sqrt IEEEDPSqrt

#include <libraries/mathaliases.h>

/* I also include the function prototypes here! */

#ifndef PROTO_MATHIEEEDOUBBAS_H
#include <proto/mathieeedoubbas.h>
#endif

#ifndef PROTO_MATHIEEEDOUBTRANS_H
#include <proto/mathieeedoubtrans.h>
#endif

#endif  /* LIBRARIES_MATHIEEEDP_H */
