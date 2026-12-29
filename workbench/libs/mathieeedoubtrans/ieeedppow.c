/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
*/

#include "mathieeedoubtrans_intern.h"

/*****************************************************************************

    NAME */

        AROS_LHDOUBLE2(double, IEEEDPPow,

/*  SYNOPSIS */
        AROS_LHA2(double, input_x, D2, D3),
        AROS_LHA2(double, input_y, D0, D1),

/*  LOCATION */
        struct MathIeeeDoubTransBase *, MathIeeeDoubTransBase, 15, MathIeeeDoubTrans)

/*  FUNCTION
        Calculate y raised to the x power (y^x)

    INPUTS

    RESULT
        IEEE double precision floating point number

        flags:
        zero     : result is zero
        negative : result is negative
        overflow : result is too big

    BUGS

    INTERNALS

*****************************************************************************/
{
    AROS_LIBFUNC_INIT
    QUAD y = dp_bits(input_y);
    QUAD x = dp_bits(input_x);
    
    /*
        a ^ b  = e^(b * ln a)
        y ^ x  = e^(x * ln y)
    */
    QUAD Res, tmp;
    
    /* y^x is illegal if y<0 and x is not an integer-value */
    if (is_lessSC(y, 0x0, 0x0) && is_neq(x, dp_ceil(x)))
    {
        Set_Value64C(Res, 0x0, 0x0);
        return dp_value(Res);
    }
    
    if (is_eqC(y, 0x0, 0x0))
    {
        Set_Value64C(Res, 0x3ff00000, 0x0);
        return dp_value(Res);
    }
    Set_Value64(tmp, y);
    AND64QC
    (
        tmp,
        (IEEEDPMantisse_Mask_Hi + IEEEDPExponent_Mask_Hi),
        (IEEEDPMantisse_Mask_Lo + IEEEDPExponent_Mask_Lo)
    );
    
    Res = dp_log(tmp);
    Res = dp_mul(Res, x);
    Res = dp_exp(Res);
    
    /*
        if y < 0 and x was and even integer, the result is positive, otherwise
        it is negative.
    */
    if
    (
           is_lessSC(y, 0x0, 0x0)
        && TRUE == intern_IEEEDPisodd(x)
    )
    {
        OR64QC(Res, IEEEDPSign_Mask_Hi, IEEEDPSign_Mask_Lo);
    }
    
    if (is_eqC(Res, 0x0, 0x0))
    {
        SetSR(Zero_Bit, Zero_Bit | Negative_Bit | Overflow_Bit);
        Set_Value64C(Res, 0x0, 0x0);
        return dp_value(Res);
    }
    
    SetSR(0, Zero_Bit | Negative_Bit | Overflow_Bit);
    
    if (is_lessSC(Res, 0x0, 0x0))
    {
        SetSR(Negative_Bit, Zero_Bit | Negative_Bit | Overflow_Bit);
    }
    
    Set_Value64(tmp, Res);
    AND64QC
    (
        tmp,
        (IEEEDPMantisse_Mask_Hi + IEEEDPExponent_Mask_Hi),
        (IEEEDPMantisse_Mask_Lo + IEEEDPExponent_Mask_Lo)
    );
    
    if (is_eqC(Res, IEEEDPPInfty_Hi, IEEEDPPInfty_Lo))
    {
        /* don`t touch the Negative_Bit now!*/
        SetSR(Overflow_Bit, Zero_Bit | Overflow_Bit);
    }
    
    return dp_value(Res);

    AROS_LIBFUNC_EXIT
}
