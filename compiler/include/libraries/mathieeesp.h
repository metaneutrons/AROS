#ifndef LIBRARIES_MATHIEEESP_H
#define LIBRARIES_MATHIEEESP_H

/*
    Copyright © 1995-2026, The AROS Development Team. All rights reserved.
    $Id$

    Desc: Definitions for mathieeespbas.library and
                          mathieeesptrans.library
    Lang: english
*/

/* Precision-specific names remain valid when libraries are combined. */
#define MATHIEEESP_PI ((float)3.141592653589793)
#define MATHIEEESP_TWO_PI (((float) 2) * MATHIEEESP_PI)
#define MATHIEEESP_PI2 (MATHIEEESP_PI/((float)2))
#define MATHIEEESP_PI4 (MATHIEEESP_PI/((float)4))
#define MATHIEEESP_E ((float)2.718281828459045)
#define MATHIEEESP_LOG10 ((float)2.302585092994046)
#define MATHIEEESP_FPTEN ((float)10.0)
#define MATHIEEESP_FPONE ((float)1.0)
#define MATHIEEESP_FPHALF ((float)0.5)
#define MATHIEEESP_FPZERO ((float)0.0)
#define MATHIEEESP_trunc(x) ((int)(x))
#define MATHIEEESP_round(x) ((int)((x) + 0.5))
#define MATHIEEESP_itof(i) ((float)(i))
#define MATHIEEESP_fabs IEEESPAbs
#define MATHIEEESP_floor IEEESPFloor
#define MATHIEEESP_ceil IEEESPCeil
#define MATHIEEESP_cos IEEESPCos
#define MATHIEEESP_acos IEEESPAcos
#define MATHIEEESP_cosh IEEESPCosh
#define MATHIEEESP_sin IEEESPSin
#define MATHIEEESP_asin IEEESPAsin
#define MATHIEEESP_sinh IEEESPSinh
#define MATHIEEESP_tan IEEESPTan
#define MATHIEEESP_atan IEEESPAtan
#define MATHIEEESP_tanh IEEESPTanh
#define MATHIEEESP_exp IEEESPExp
#define MATHIEEESP_pow(a,b) IEEESPPow((b),(a))
#define MATHIEEESP_log IEEESPLog
#define MATHIEEESP_log10 IEEESPLog10
#define MATHIEEESP_sqrt IEEESPSqrt

#include <libraries/mathaliases.h>

/* I also include the function prototypes here! */
#if 0
#ifndef PROTO_MATHIEEESINGBAS_H
#include <proto/mathieeesingbas.h>
#endif

#ifndef PROTO_MATHIEEESINGTRANS_H
#include <proto/mathieeesingtrans.h>
#endif
#endif
#endif  /* LIBRARIES_MATHIEEESP_H */
