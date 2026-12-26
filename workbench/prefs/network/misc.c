/*
    Copyright (C) 2009-2026, The AROS Development Team. All rights reserved.
*/

#include <exec/types.h>
#include <aros/text.h>
#include <proto/dos.h>

void ShowError(CONST_STRPTR message)
{
    Printf(AROS_CONST_STRPTR("ERROR: %s\n"), message);
}
