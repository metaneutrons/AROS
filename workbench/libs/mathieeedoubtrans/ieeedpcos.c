/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
*/

#include "mathieeedoubtrans_intern.h"

/*****************************************************************************

    NAME */

        AROS_LHDOUBLE1(double, IEEEDPCos,

/*  SYNOPSIS */
        AROS_LHA2(double, input_y, D0, D1),

/*  LOCATION */
        struct MathIeeeDoubTransBase *, MathIeeeDoubTransBase, 7, MathIeeeDoubTrans)

/*  FUNCTION
        Calculate the cosine of a given IEEE double precision number in radians

    INPUTS

    RESULT
        IEEE double precision floating point number

        flags:
        zero     : result is zero
        negative : result is negative
        overflow : 0

    BUGS

    INTERNALS
        cos (x) = sin (x+ pi/2);

*****************************************************************************/
{
    AROS_LIBFUNC_INIT
    QUAD y = dp_bits(input_y);
    
    LONG tmp;
    QUAD z,Res, ysquared, yabs, Qtmp;
    AND64C
    (
        yabs, y,
        (IEEEDPMantisse_Mask_Hi | IEEEDPExponent_Mask_Hi),
        (IEEEDPMantisse_Mask_Lo | IEEEDPExponent_Mask_Lo)
    );
    
    if (is_eqC(yabs, IEEEDPPInfty_Hi, IEEEDPPInfty_Lo))
    {
        SetSR(Overflow_Bit, Zero_Bit | Negative_Bit | Overflow_Bit);
        Set_Value64C(Res, IEEEDPNAN_Hi, IEEEDPNAN_Lo);
        return dp_value(Res);
    }
    
    z = dp_floor(dp_div(yabs, pi));
    Qtmp  = dp_mul(z,pi);
    OR64QC(Qtmp, IEEEDPSign_Mask_Hi, IEEEDPSign_Mask_Lo) /* Qtmp=-Qtmp */
    yabs = dp_add(yabs, Qtmp);
    if (is_greaterC(yabs, pio2_Hi, pio2_Lo))
    {
        OR64QC(yabs, IEEEDPSign_Mask_Hi, IEEEDPSign_Mask_Lo) /* yabs=-yabs */
        yabs  =dp_add(pi, yabs);
        tmp = TRUE;
    }
    else
    {
        tmp = FALSE;
    }
    
    ysquared = dp_mul(yabs,yabs);
    static const QUAD coefficients[] = {
        cosf1, cosf2, cosf3, cosf4, cosf5, cosf6, cosf7, cosf8
    };
    Res = DP_POLYNOMIAL(ysquared, coefficients);
    
    if (is_eqC(Res, 0x0, 0x0))
    {
        SetSR(Zero_Bit, Zero_Bit | Negative_Bit | Overflow_Bit);
        Set_Value64C(Res, 0x0, 0x0);
        return dp_value(Res);
    }
    
    if (TRUE == intern_IEEEDPisodd(z))
    {
        XOR64QC(Res, IEEEDPSign_Mask_Hi, IEEEDPSign_Mask_Lo);
    }
    
    if (TRUE == tmp)
    {
        XOR64QC(Res, IEEEDPSign_Mask_Hi, IEEEDPSign_Mask_Lo);
    }
    
    if (is_lessSC(Res, 0x0, 0x0))
    {
        SetSR(Negative_Bit, Zero_Bit | Negative_Bit | Overflow_Bit);
    }
    
    return dp_value(Res);

    AROS_LIBFUNC_EXIT
}
