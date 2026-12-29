/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
*/
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */

#include "mathieeedoubtrans_intern.h"

/*****************************************************************************

    NAME */

        AROS_LHDOUBLE1(double, IEEEDPAcos,

/*  SYNOPSIS */
        AROS_LHA2(double, input_x, D0, D1),

/*  LOCATION */
        struct MathIeeeDoubTransBase *, MathIeeeDoubTransBase, 20, MathIeeeDoubTrans)

/*  FUNCTION
        Calculate the arcus cosine of the IEEE double precision number

    INPUTS

    RESULT
     IEEE double precision floating point number

      flags:
        zero     : result is zero
        negative : result is negative
        overflow : argument is out of range

    BUGS

    INTERNALS

*****************************************************************************/
{
    AROS_LIBFUNC_INIT
    QUAD x = dp_bits(input_x);

    int hx,ix;
    
#   if defined AROS_64BIT_TYPE || defined __GNUC__
#   else
#       undef two_64
#       undef pio2_lo_64
#       undef one_64
        const QUAD two_64     = two,
                   pio2_lo_64 = pio2_lo,
                   one_64     = oneC;
#   endif
    
    hx = Get_High32of64(x);
    ix = hx & 0x7fffffff;
    if (ix >= 0x3ff00000)
    {    /* |x| >= 1 */
        if (((ix-0x3ff00000) | Get_Low32of64(x)) == 0)
        {  /* |x|==1 */
            if(hx>0)
            {
                /*
                    if this is a 32bit-compiler we need to define some
                    variables, otherwise these are available as 64bit
                    constants
                */
#               if defined AROS_64BIT_TYPE || defined __GNUC__
#               else
#                   undef zero_64
                    QUAD zero_64 = zero;
#               endif
    
                return dp_value(zero_64);
            }   /* acos(1) = 0  */
            else
            {
                /*
                    if this is a 32bit-compiler we need to define some
                    variables, otherwise these are available as 64bit constants
                */
#               if defined AROS_64BIT_TYPE || defined __GNUC__
#               else
#                   undef pi_64
                    QUAD pi_64 = pi;
#               endif
                
                return dp_value(pi_64);     /* acos(-1)= pi */
            }
        }
        {
            /*
                if this is a 32bit -compiler we need to define some variables,
                otherwise these are available as 64bit constants
            */
#           if defined AROS_64BIT_TYPE || defined __GNUC__
#           else
#               undef IEEEDPNAN_64
                QUAD IEEEDPNAN_64;
                Set_Value64C(IEEEDPNAN_64, IEEEDPNAN_Hi, IEEEDPNAN_Lo);
#           endif
            
            return dp_value(IEEEDPNAN_64); /* acos(|x|>1) is NaN */
        }
    }
    {
        /*
            if this is a 32bit -compiler we need to define some variables,
            otherwise these are available as 64bit constants
        */
#       if defined AROS_64BIT_TYPE || defined __GNUC__
#       else
#           undef pio2_hi_64
            const QUAD pio2_hi_64 = pio2_hi;
#       endif
        
        if(ix < 0x3fe00000)
        {         /* |x| < 0.5 */
            QUAD z, r, tmp;

            if(ix <= 0x3c600000) /* if|x|<2**-57 */
                return dp_value(pio2_hi_64);
    
            Set_Value64(z, dp_mul(x, x));
            Set_Value64(r, dp_asin_ratio(z));
            
            Set_Value64
            (
                tmp,
                dp_sub(pio2_hi_64,
                dp_sub(x,
                dp_sub(pio2_lo_64, dp_mul(x, r))))
            );
            return dp_value(tmp);
        }
        else
        {
            /*
                if this is a 32bit -compiler we need to define some variables,
                otherwise these are available as 64bit constants
            */
#           if defined AROS_64BIT_TYPE || defined __GNUC__
#           else
#               undef onehalf_64
                const QUAD onehalf_64 = onehalf;
#           endif
            
            if (hx < 0)
            {       /* x < -0.5 */
                QUAD z, s, r, w;

                /*
                    if this is a 32bit-compiler we need to define some
                    variables, otherwise these are available as 64bit constants
                */
#               if defined AROS_64BIT_TYPE || defined __GNUC__
#               else
#                   undef pi_64
                    const QUAD pi_64 = pi;
#               endif
                
                Set_Value64(z, dp_mul(dp_add(one_64,x),onehalf_64));
                Set_Value64(s, dp_sqrt(z));
                Set_Value64(r, dp_asin_ratio(z));
                Set_Value64(w, dp_sub(dp_mul(r,s),pio2_lo_64));
                return dp_value(dp_sub(pi_64, dp_mul(two_64, dp_add(s,w))));
            }
            else
            {  /* x > 0.5 */
                QUAD z, s, df, c, r, w;

                Set_Value64(z, dp_mul(dp_sub(one_64,x),onehalf_64));
                Set_Value64(s, dp_sqrt(z));
                Set_Value64(df,s);
                AND64QC(df,0xffffffff, 0x0);
                Set_Value64(c, dp_div(dp_sub(z,dp_mul(df,df)),dp_add(s,df)));
                Set_Value64(r, dp_asin_ratio(z));
                Set_Value64(w, dp_add(dp_mul(r,s),c));
                return dp_value(dp_mul(two_64,dp_add(df,w)));
            }
        }
    }

    AROS_LIBFUNC_EXIT
}
