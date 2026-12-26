/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
*/

#include "mathieeedoubtrans_intern.h"

/*****************************************************************************

    NAME */

        AROS_LHDOUBLE1(double, IEEEDPTanh,

/*  SYNOPSIS */
        AROS_LHA2(double, input_y, D0, D1),

/*  LOCATION */
        struct MathIeeeDoubTransBase *, MathIeeeDoubTransBase, 12, MathIeeeDoubTrans)

/*  FUNCTION
        Calculate hyperbolic tangens of the IEEE double precision number

    INPUTS

    RESULT
        IEEE double precision floating point number

        flags:
        zero     : result is zero
        negative : result is negative
        overflow : (not possible)

    BUGS

    INTERNALS
                   ( e^x - e^(-x) )
        tanh(x) =  ----------------
                   ( e^x + e^(-x) )

        tanh( |x| >= 18 ) = 1

*****************************************************************************/
{
    AROS_LIBFUNC_INIT
    QUAD y = dp_bits(input_y);
    
    QUAD Res;
    QUAD y2;
    /* y2 = y & (IEEESPMantisse_Mask + IEEESPExponent_Mask ); */
    Set_Value64(y2, y);
    AND64QC
    (
        y2,
        (IEEEDPMantisse_Mask_Hi + IEEEDPExponent_Mask_Hi),
        (IEEEDPMantisse_Mask_Lo + IEEEDPExponent_Mask_Lo)
    );
    
    if ( is_geqC(y2, 0x40320000, 0x0) )
    {
        /*
            tanh( x > 18 ) =  1
            tanh( x <-18 ) = -1
        */
        if ( is_lessSC(y, 0x0, 0x0))
        {
            SetSR(Negative_Bit, Zero_Bit | Negative_Bit | Overflow_Bit);
            Set_Value64C(Res, 0xbfefffff, 0xffffffff);
        }
        else
        {
            Set_Value64C(Res, 0x3fefffff, 0xffffffff);
        }
        return dp_value(Res);
    }
    /* tanh(-x) = -tanh(x) */
    {
        QUAD One, tmp1, tmp2;
        Set_Value64C(One, 0x3ff00000, 0x0);
        
        Res = dp_exp(y2);
        tmp1 = dp_div(One, Res);
        Set_Value64(tmp2, tmp1);
        OR64QC(tmp2, IEEEDPSign_Mask_Hi, IEEEDPSign_Mask_Lo);
        Res = dp_div
        (
            dp_add(Res, tmp2),
            dp_add(Res, tmp1)
        );
    }
    /* Result is zero */
    if (is_eqC(Res, 0x0, 0x0) )
    {
        if (is_lessSC(y, 0x0, 0x0))
        {
            SetSR
            (
                  Zero_Bit | Negative_Bit,
                  Zero_Bit | Negative_Bit | Overflow_Bit
            );
        }
        else
        {
            SetSR(Zero_Bit, Zero_Bit | Negative_Bit | Overflow_Bit);
        }
        return dp_value(Res);
    }
    
    /* Argument is negative -> result is negative */
    if ( is_lessSC(y, 0x0, 0x0))
    {
        SetSR(Negative_Bit, Zero_Bit | Negative_Bit | Overflow_Bit);
        OR64QC(Res, IEEEDPSign_Mask_Hi, IEEEDPSign_Mask_Lo);
        return dp_value(Res);
    }
    
    return dp_value(Res);
    
    AROS_LIBFUNC_EXIT
}
