/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: autoinit library - support function for showing errors to the user
*/

#include <exec/rawfmt.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <aros/autoinit.h>
#include <aros/debug.h>

#include <stdarg.h>

const int __forceerrorrequester __attribute__((weak)) = 0;

void ___showerror(struct ExecBase *SysBase, const char *format, ...)
{
    struct IntuitionBase *IntuitionBase;
    struct DosLibrary *DOSBase = NULL;
    CONST_STRPTR name = (CONST_STRPTR)FindTask(NULL)->tc_Node.ln_Name;

    CONST_STRPTR fmt = (CONST_STRPTR)format;
    AROS_SLOWSTACKFORMAT_PRE_USING(format, fmt);

    if
    (
        !__forceerrorrequester                                                 &&
        (DOSBase = (struct DosLibrary *)OpenLibrary((CONST_STRPTR)"dos.library", 0)) != NULL &&
        Cli() != NULL &&
        Output() != BNULL
    )
    {
        if (name)
        {
            PutStr(name);
            PutStr((CONST_STRPTR)": ");
        }

        VPrintf(fmt, AROS_SLOWSTACKFORMAT_ARG(format));

        PutStr((CONST_STRPTR)"\n");

    }
    else
    if ((IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 0)))
    {
        struct EasyStruct es =
        {
            sizeof(struct EasyStruct),
            0,
            name,
            fmt,
            (CONST_STRPTR)"Exit"
        };

        EasyRequestArgs(NULL, &es, NULL, AROS_SLOWSTACKFORMAT_ARG(format));

        CloseLibrary((struct Library *)IntuitionBase);
    }
    else
    {
        if (name) {
            RawDoFmt((CONST_STRPTR)"%s: ", (RAWARG)&name, RAWFMTFUNC_SERIAL, NULL);
        }

        RawDoFmt(fmt, AROS_SLOWSTACKFORMAT_ARG(format), RAWFMTFUNC_SERIAL, NULL);
        RawPutChar('\n');
    }

    AROS_SLOWSTACKFORMAT_POST(format);

    CloseLibrary((struct Library *)DOSBase);
}
