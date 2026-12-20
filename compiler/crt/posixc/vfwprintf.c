/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    C99 function vfwprintf() for posixc streams.
*/

#include <errno.h>
#include <stdarg.h>

#include "__wstdio.h"

static wint_t vfwprintf_outwc(wchar_t wc, void *stream)
{
    return fputwc((wint_t)wc, stream);
}

/*****************************************************************************

    NAME */
#include <wchar.h>

        int vfwprintf(

/*  SYNOPSIS */
        FILE * restrict stream,
        const wchar_t * restrict format,
        va_list arg)

/*  FUNCTION
        Formats wide output to a stream.

    INPUTS

    RESULT
        The number of wide characters written.

    NOTES
        Wide character I/O on posixc streams. The first wide operation makes
        the stream wide-oriented and binds the encoding of the current
        LC_CTYPE; see stdcio.library/fgetwc().

    EXAMPLE

    BUGS

    SEE ALSO
        stdcio.library/vfwprintf()

    INTERNALS

******************************************************************************/
{
    return __vwformat(stream, vfwprintf_outwc, format, arg);
}
