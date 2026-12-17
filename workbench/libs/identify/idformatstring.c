/*
 * Copyright (c) 2010-2011 Matthias Rustler
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 *   
 * $Id$
 */

#include <aros/debug.h>
#include <aros/text.h>

#include <string.h>

#include "identify_intern.h"

static CONST_STRPTR commands[] =
{
    AROS_CONST_STRPTR("SYSTEM$"),
    AROS_CONST_STRPTR("CPU$"),
    AROS_CONST_STRPTR("FPU$"),
    AROS_CONST_STRPTR("MMU$"),
    AROS_CONST_STRPTR("OSVER$"),
    AROS_CONST_STRPTR("EXECVER$"),
    AROS_CONST_STRPTR("WBVER$"),
    AROS_CONST_STRPTR("ROMSIZE$"),
    AROS_CONST_STRPTR("CHIPSET$"),
    AROS_CONST_STRPTR("GFXSYS$"),
    AROS_CONST_STRPTR("CHIPRAM$"),
    AROS_CONST_STRPTR("FASTRAM$"),
    AROS_CONST_STRPTR("RAM$"),
    AROS_CONST_STRPTR("SETPATCHVER$"),
    AROS_CONST_STRPTR("AUDIOSYS$"),
    AROS_CONST_STRPTR("OSNR$"),
    AROS_CONST_STRPTR("VMMCHIPRAM$"),
    AROS_CONST_STRPTR("VMMFASTRAM$"),
    AROS_CONST_STRPTR("VMMRAM$"),
    AROS_CONST_STRPTR("PLNCHIPRAM$"),
    AROS_CONST_STRPTR("PLNFASTRAM$"),
    AROS_CONST_STRPTR("PLNRAM$"),
    AROS_CONST_STRPTR("VBR$"),
    AROS_CONST_STRPTR("LASTALERT$"),
    AROS_CONST_STRPTR("VBLANKFREQ$"),
    AROS_CONST_STRPTR("POWERFREQ$"),
    AROS_CONST_STRPTR("ECLOCK$"),
    AROS_CONST_STRPTR("SLOWRAM$"),
    AROS_CONST_STRPTR("GARY$"),
    AROS_CONST_STRPTR("RAMSEY$"),
    AROS_CONST_STRPTR("BATTCLOCK$"),
    AROS_CONST_STRPTR("CHUNKYPLANAR$"),
    AROS_CONST_STRPTR("POWERPC$"),
    AROS_CONST_STRPTR("PPCCLOCK$"),
    AROS_CONST_STRPTR("CPUREV$"),
    AROS_CONST_STRPTR("CPUCLOCK$"),
    AROS_CONST_STRPTR("FPUCLOCK$"),
    AROS_CONST_STRPTR("RAMACCESS$"),
    AROS_CONST_STRPTR("RAMWIDTH$"),
    AROS_CONST_STRPTR("RAMCAS$"),
    AROS_CONST_STRPTR("RAMBANDWIDTH$"),
    AROS_CONST_STRPTR("TCPIP$"),
    AROS_CONST_STRPTR("PPCOS$"),
    AROS_CONST_STRPTR("AGNUS$"),
    AROS_CONST_STRPTR("AGNUSMODE$"),
    AROS_CONST_STRPTR("DENISE$"),
    AROS_CONST_STRPTR("DENISEREV$"),
    AROS_CONST_STRPTR("BOINGBAG$"),
    AROS_CONST_STRPTR("EMULATED$"),
    AROS_CONST_STRPTR("XLVERSION$"),
    AROS_CONST_STRPTR("HOSTOS$"),
    AROS_CONST_STRPTR("HOSTVERS$"),
    AROS_CONST_STRPTR("HOSTMACHINE$"),
    AROS_CONST_STRPTR("HOSTCPU$"),
    AROS_CONST_STRPTR("HOSTSPEED$")
};

static LONG findcommand(TEXT *);

/*****************************************************************************

    NAME */
#include <proto/identify.h>

        AROS_LH4(ULONG, IdFormatString,

/*  SYNOPSIS */
        AROS_LHA(STRPTR          , string, A0),
        AROS_LHA(STRPTR          , buffer, A1),
        AROS_LHA(ULONG           , len   , D0),
        AROS_LHA(struct TagItem *, tags  , A2),

/*  LOCATION */
        struct IdentifyBaseIntern *, IdentifyBase, 11, Identify)

/*  FUNCTION
        The buffer will be filled with the format string until
        the format string terminates or the buffer size is reached.

        The format string may contain format tags, which are
        surrounded by dollar signs. Doing so, the printf formattings
        are kept for a following printf.

        Format tags are case sensitive!

        If you want to write a dollar sign, then double it: '$$'.

        These format tags are known:

                $SYSTEM$
                $CPU$
                $FPU$
                $MMU$
                $OSVER$
                $EXECVER$
                $WBVER$
                $ROMSIZE$
                $CHIPSET$
                $GFXSYS$
                $CHIPRAM$
                $FASTRAM$
                $RAM$
                $SETPATCHVER$
                $AUDIOSYS$
                $OSNR$
                $VMMCHIPRAM$
                $VMMFASTRAM$
                $VMMRAM$
                $PLNCHIPRAM$
                $PLNFASTRAM$
                $PLNRAM$
                $VBR$
                $LASTALERT$
                $VBLANKFREQ$
                $POWERFREQ$
                $ECLOCK$
                $SLOWRAM$
                $GARY$
                $RAMSEY$
                $BATTCLOCK$
                $CHUNKYPLANAR$
                $POWERPC$
                $PPCCLOCK$
                $CPUREV$
                $CPUCLOCK$
                $FPUCLOCK$
                $RAMACCESS$
                $RAMWIDTH$
                $RAMCAS$
                $RAMBANDWIDTH$
                $TCPIP$
                $PPCOS$
                $AGNUS$
                $AGNUSMODE$
                $DENISE$
                $DENISEREV$
                $EMULATED$
                $XLVERSION$
                $HOSTOS$
                $HOSTVERS$
                $HOSTMACHINE$
                $HOSTCPU$
                $HOSTSPEED$

        For their meanings, see the include file.

    INPUTS
        String  -- (STRPTR) Format string

        Buffer  -- (STRPTR) Buffer to be filled with the result
                   until the format string terminates or the buffer
                   size is reached.

        Length  -- (ULONG) Length of the buffer, including the
                   null termination.

        Tags    -- (struct TagItem *) For future compatibility.
                   You must provide NULL or a pointer to TAG_DONE.

    TAGS

    RESULT
        Length  -- (ULONG) Length of the buffer that really
                   has been used.

    NOTES
        Remember that, unlike RawDoFmt(), the format tags must be
        surrounded, i.e. started and ended, by a dollar sign '$'.

    EXAMPLE
        "Your CPU is a $CPU$ with $CPUCLOCK$ MHz"

    BUGS

    SEE ALSO
        IdHardware(), IdEstimateFormatSize()

    INTERNALS

    HISTORY


*****************************************************************************/
{
    AROS_LIBFUNC_INIT

    // no tags

    TEXT *from = string;
    TEXT *to = buffer;
    ULONG size = len;
    LONG commandindex;
    CONST_STRPTR toinsert;
    ULONG cpycnt;

    if (from == NULL || to == NULL || len < 1)
    {
        return 0;
    }

    len--; // for '\0'

	while (len > 0 && *from)
	{
	    if (*from == '$')
	    {
	        from++;
	        if (*from == '$')
	        {
	            *to++ = '$';
	            from++;
	            len--;
	        }
	        else if ((commandindex = findcommand(from)) != -1)
	        {
                toinsert = IdHardware(commandindex, NULL);
                cpycnt = strlen(AROS_CSTR(toinsert));
                if (cpycnt > len)
                {
                    cpycnt = len;
                }
                memcpy(to, toinsert, cpycnt);
                from += strlen(AROS_CSTR(commands[commandindex]));
                to += cpycnt;
                len -= cpycnt;
	        }
	    }
	    else
	    {
	        *to++ = *from++;
	        len--;
	    }
	}
	*to = '\0';

    return size - len;

    AROS_LIBFUNC_EXIT
} /* IdFormatString */


static LONG findcommand(TEXT *t)
{
    size_t i;

    for (i = 0; i < sizeof commands / sizeof (STRPTR); i++)
    {
        if (strncmp(AROS_CSTR(t), AROS_CSTR(commands[i]), strlen(AROS_CSTR(commands[i]))) == 0)
        {
            return i;
        }
    }
    return -1;
}
