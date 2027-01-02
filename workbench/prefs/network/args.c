/*
    Copyright (C) 2009-2026, The AROS Development Team. All rights reserved.
*/

#include <dos/rdargs.h>
#include <aros/text.h>
#include <proto/dos.h>

#include "args.h"

/*** Global Variables *******************************************************/
STATIC CONST_STRPTR TEMPLATE = AROS_CONST_STRPTR("FROM,USE/S,SAVE/S,PUBSCREEN/K");
STATIC SIPTR args[COUNT];
STATIC struct RDArgs *rdargs;

/*** Functions **************************************************************/
BOOL ReadArguments(int argc, char **argv)
{
    if (argc != 0) // started from Shell
    {
        rdargs = ReadArgs(TEMPLATE, args, NULL);
        return rdargs != NULL;
    }
    return TRUE;
}

VOID FreeArguments(VOID)
{
    FreeArgs(rdargs); // safe to use with NULL.
}

IPTR GetArgument(enum Argument id)
{
    if (id >= 0 && id < COUNT) return args[id];
    else return 0;
}
