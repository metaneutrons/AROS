/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: Make a directory
*/

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/rexxsyslib.h>
#include <exec/types.h>
#include <exec/memory.h>
#include <rexx/storage.h>
#include <rexx/errors.h>

#include <ctype.h>
#include <stdlib.h>

#include "rexxsupport_intern.h"
#include "rxfunctions.h"

/*****************************************************************************

    NAME
        MAKEDIR

    SYNOPSIS
    result = MAKEDIR(path)

    FUNCTION
    Creates a directory using DOS CreateDir().

    INPUTS
    path - Path of the directory to create.

    RESULT
    The string "1" if CreateDir() succeeds, or "0" otherwise.

    NOTES
    The temporary directory lock is released before the function returns.

    SEE ALSO
    DELETE, RENAME

*****************************************************************************/

LONG rxsupp_makedir(struct Library *RexxSupportBase, struct RexxMsg *msg, UBYTE **argstring)
{
    BPTR lock;

    lock = CreateDir(ARG1(msg));
    if (lock == (BPTR)NULL)
        *argstring = CreateArgstring(AROS_CONST_STRPTR("0"), 1);
    else
    {
        UnLock(lock);
        *argstring = CreateArgstring(AROS_CONST_STRPTR("1"), 1);
    }
    
    return RC_OK;
}
