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

        AROS_LHDOUBLE1(double, IEEEDPAsin,

/*  SYNOPSIS */
        AROS_LHA2(double, input_x, D0, D1),

/*  LOCATION */
        struct MathIeeeDoubTransBase *, MathIeeeDoubTransBase, 19, MathIeeeDoubTrans)

/*  FUNCTION
        Calculate the arcus sine of the IEEE double precision number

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
    
    hx = Get_High32of64(x);
    ix = hx & 0x7fffffff;
    if(ix >= 0x3ff00000)
    {    /* |x| >= 1 */
        if(( (ix-0x3ff00000) | Get_Low32of64(x) ) == 0)
        {  /* |x|==1 -> asin(1) = pi/2 */
            /*
                if this is a 32bit -compiler we need to define some variables, otherwise
                these are available as 64bit constants
            */
            if (hx > 0)
            {
#               if defined AROS_64BIT_TYPE || defined __GNUC__
#               else
#                   undef pio2_hi_64
                    QUAD pio2_hi_64 = pio2_hi;
#               endif
                
                return dp_value(pio2_hi_64);
            }
            else
            {
#               if defined AROS_64BIT_TYPE || defined __GNUC__
#               else
#                   undef neg_pio2_hi_64
                    QUAD neg_pio2_hi_64 = neg_pio2_hi;
#               endif
                
                return dp_value(neg_pio2_hi_64);
            }
        }
        else  /* asin(>1) = NAN  */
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
            
            return dp_value(IEEEDPNAN_64);         /* acos(>1)= NAN */
        } /* else */
    } /* if */
    
    {
        if(ix < 0x3fe00000)
        {         /* |x| < 0.5 */
            QUAD t, w;

            if(ix <= 0x3e400000) /*  if|x|<2**-27 -> asin(x)=x  */
                return dp_value(x);
            
            Set_Value64(t, dp_mul(x, x));
            Set_Value64(w, dp_asin_ratio(t));
            Set_Value64(t, dp_add(x, dp_mul(x, w)));
            
            return dp_value(t);
        } /* if */
        {
            /*
                if this is a 32bit -compiler we need to define some variables,
                otherwise these are available as 64bit constants
            */
#           if defined AROS_64BIT_TYPE || defined __GNUC__
#           else
#               undef one_64
#               undef onehalf_64
#               undef two_64
#               undef pio2_hi_64
#               undef pio2_lo_64
#               undef pio4_hi_64
                const QUAD one_64     = oneC,
                           onehalf_64 = onehalf,
                           two_64     = two,
                           pio2_hi_64 = pio2_hi,
                           pio2_lo_64 = pio2_lo,
                           pio4_hi_64 = pio4_hi;
#           endif
            /* 1 > |x| >= 0.5 */
            QUAD s, t, w;
            AND64QC
            (
                x,
                (IEEEDPMantisse_Mask_Hi | IEEEDPExponent_Mask_Hi),
                (IEEEDPMantisse_Mask_Lo | IEEEDPExponent_Mask_Lo)
            );
            Set_Value64(w, dp_sub(one_64, x));
            Set_Value64(t, dp_mul(w, onehalf_64));
            Set_Value64(s, dp_sqrt(t));
            
            if(ix >= 0x3fef3333) /* if |x| > 0.975 */
            {
                Set_Value64(w, dp_asin_ratio(t));
                Set_Value64
                (
                    t,
                    dp_sub
                    (
                        pio2_hi_64, dp_sub
                        (
                            dp_mul
                            (
                                two_64, dp_add
                                (
                                    s, dp_mul(s,w)
                                )
                            ),
                            pio2_lo_64
                        )
                    )
                );
            }
            else
            {
                QUAD c, r, p, q;

                Set_Value64(w,s);
                AND64QC(w,0xffffffff,0x0);
                Set_Value64
                (
                    c, dp_div(dp_sub(t, dp_mul(w, w)), dp_add(s,w))
                );
                Set_Value64(r, dp_asin_ratio(t));
                Set_Value64
                (
                    p,
                    dp_sub
                    (
                        dp_mul(dp_mul(two_64, s), r),
                        dp_sub(pio2_lo_64, dp_mul(two_64, c))
                    )
                );
                Set_Value64(q, dp_sub(pio4_hi_64,dp_mul(two_64,w)));
                Set_Value64(t, dp_sub(pio4_hi_64,dp_sub(p,q)));
            } /* else */
            if (hx > 0)
            {
                return dp_value(t);
            }
            else
            {
                OR64QC(t, IEEEDPSign_Mask_Hi, IEEEDPSign_Mask_Lo);
                return dp_value(t);
            } /* else */
        }
    }

    AROS_LIBFUNC_EXIT
}
