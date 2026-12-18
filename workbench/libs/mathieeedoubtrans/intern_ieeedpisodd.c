/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/

#include <aros/libcall.h>
#include <proto/mathieeedoubbas.h>
#include <proto/mathieeedoubtrans.h>
#include <proto/exec.h>
#include <exec/types.h>
#include "mathieeedoubtrans_intern.h"


LONG intern_IEEEDPisodd(QUAD fnum)
{
  LONG Exponent = ((Get_High32of64(fnum) & IEEEDPExponent_Mask_Hi) >> 20) - 0x3ff;
  QUAD Mask;
  /* Above 2^53 all representable integers are even. Below 1 the
     integer part is zero. Neither case has a units bit to shift to. */
  if (Exponent < 0 || Exponent > 52)
    return FALSE;
  Set_Value64C(Mask, 0x00100000, 0x0 );
  SHRU64(Mask, Mask, Exponent); /* Mask = Mask >> Exponent*/

  AND64Q(fnum, Mask);
  if (is_neqC(fnum, 0x0, 0x0))
    return TRUE;
  else
    return FALSE;
} /* intern_IEEEDPisodd  */
