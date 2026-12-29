/*
    Copyright © 2015-2026, The AROS Development	Team. All rights reserved.
    $Id$
*/

#ifndef DEBUG
#   define DEBUG 0
#endif
#include <aros/debug.h>
#include <aros/text.h>

static UBYTE textClassesDatatypesAnimationPrefs[] = "Classes/DataTypes/animation.prefs";


/* amigaos prototypes */
#include <proto/exec.h>
#include <proto/dos.h>

/* ansi includes */
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "animationclass.h"

/*****************************************************************************/
/* local prototypes */
static STRPTR GetPrefsVar(STRPTR);
static BOOL  matchstr(STRPTR, STRPTR);
/*****************************************************************************/


/****** animation.datatype/preferences *****************************************
*
*   NAME
*       preferences
*
*   DESCRIPTION
*       The ENV:Classes/DataTypes/animation.prefs environment variable
*       provides settings for the datatype. Its value contains
*       newline-separated preference entries.
*
*       MATCHPROJECT restricts an entry to matching projects.
*       Lines beginning with a '#' or ';' chars are treated as comments.
*       Lines are limitted to 256 chars.
*
*   TEMPLATE
*       MATCHCLASS/K,MATCHPROJECT/K,STACK/K/N,BUFFERTIME/K/N,BUFFERSTEP/K/N,NOSKIP/S
*
*       MATCHCLASS -- accepted by the parser but currently ignored.
*
*       MATCHPROJECT -- settings in this line will only affect matching
*           projects, e.g. if the case-insensitive pattern does not match,
*           this line is ignored.
*           The maximum length of the pattern is 128 chars.
*           Defaults to #?, which matches any project.
*
*       STACK -- The amount of stack memory to use for the playback/buffering
*           child processes.
*
*       BUFFERTIME -- specify the number of seconds of playback to buffer.
*
*       BUFFERSTEP -- specify the number of frames to buffer at one time.
*
*      NOSKIP - dont skip frames to keep up with the FPS.
*
*   NOTE
*
*   BUGS
*
*******************************************************************************/

static STRPTR GetPrefsVar(STRPTR name)
{
    STRPTR buff;
    const ULONG  buffsize = 16UL;

    if ((buff = (STRPTR)AllocVec( (buffsize + 2UL), (MEMF_PUBLIC | MEMF_CLEAR) ) ) != NULL)
    {
        if( GetVar( name, buff, buffsize, GVF_BINARY_VAR ) != (-1L) )
        {
            ULONG varsize = IoErr();

            varsize += 2UL;

            if( varsize > buffsize )
            {
                FreeVec( buff );

                if ((buff = (STRPTR)AllocVec( (varsize + 2UL), (MEMF_PUBLIC | MEMF_CLEAR) ) ) != NULL)
                {
                    if( GetVar( name, buff, varsize, GVF_BINARY_VAR ) != (-1L) )
                    {
                        return( buff );
                    }
                }
            }
            else
            {
                return( buff );
            }
        }

        FreeVec( buff );
    }

    return( NULL );
}

static BOOL matchstr(STRPTR pat, STRPTR s)
{
    TEXT buff[ 512 ];

    if( pat && s )
    {
        if( ParsePatternNoCase( pat, buff, (sizeof( buff ) - 1) ) != (-1L) )
        {
            if( MatchPatternNoCase( buff, s ) )
            {
                return( TRUE );
            }
        }
    }

    return( FALSE );
}

void ReadENVPrefs(Object *o, struct Animation_Data *animd)
{
    struct RDArgs envvarrda =
    {
        { NULL, 256L, 0L},
        0L,
        NULL,
        0L,
        NULL,
        RDAF_NOPROMPT
    };

    struct
    {
        STRPTR  matchclass;
        STRPTR  matchproject;
        IPTR    *stack;
        IPTR    *bufftime;
        IPTR    *buffstep;
        IPTR    noskip;
    } animationargs;

    TEXT   varbuff[ 258 ];
    STRPTR var;

    D(bug("[animation.datatype]: %s()\n", __func__);)

    if ((var = GetPrefsVar(textClassesDatatypesAnimationPrefs ) ) != NULL)
    {
        STRPTR    prefsline      = var,
                  nextprefsline;
#if DEBUG
        ULONG     linecount      = 1UL;
#endif

        /* Be sure that "var" contains at least one break-char */
        strcat( AROS_CHAR_BUFFER(var), "\n" );

        while ((nextprefsline = AROS_STRPTR_BUFFER(strpbrk( AROS_CSTR(prefsline), "\n" )) ) != NULL)
        {
            stccpy(AROS_CHAR_BUFFER(varbuff), AROS_CSTR(prefsline), (int)MIN((sizeof(varbuff) - 2UL), (((ULONG)(nextprefsline - prefsline)) + 1UL)));

            /* be sure that this line isn't a comment line or an empty line */
            if ((varbuff[ 0 ] != '#') && (varbuff[ 0 ] != ';') && (varbuff[ 0 ] != '\n') && (strlen( AROS_CSTR(varbuff) ) > 2UL))
            {
                /* Prepare ReadArgs processing */
                strcat( AROS_CHAR_BUFFER(varbuff), "\n" );                                        /* Add NEWLINE-char            */
                envvarrda . RDA_Source . CS_Buffer = varbuff;                   /* Buffer                      */
                envvarrda . RDA_Source . CS_Length = strlen( AROS_CSTR(varbuff) ) + 1UL;   /* Set up input buffer length  */
                envvarrda . RDA_Source . CS_CurChr = 0L;
                envvarrda . RDA_Buffer = NULL;
                envvarrda . RDA_BufSiz = 0L;
                memset((void *)(&animationargs), 0, sizeof( animationargs ));   /* Clear result array          */

                if (ReadArgs("MATCHCLASS/K,"
                        "MATCHPROJECT/K,"
                        "STACK/K/N,"
                        "BUFFERTIME/K/N,"
                        "BUFFERSTEP/K/N,"
                        "NOSKIP/S", (SIPTR *)(&animationargs), (&envvarrda)))
                {
                    BOOL noignore = TRUE;

                    if (animationargs.matchclass)
                    {
#if (0)
                        noignore = matchstr((animationargs.matchclass), (animd->ad_BaseName));
#endif
                        D(bug("[animation.datatype] %s: matched class\n", __func__);)
                    }

                    if ((animationargs.matchproject) && (animd->ad_BaseName))
                    {
                        noignore = matchstr((animationargs.matchproject), AROS_STRPTR_BUFFER((animd->ad_BaseName)));
                        D(bug("[animation.datatype] %s: matched project\n", __func__);)
                    }

                    if (noignore)
                    {
                        if (animationargs.stack)
                        {
                            animd->ad_ProcStack = *(animationargs.stack);
                            D(bug("[animation.datatype] %s:   using %d bytes for playback stack (%d for buffering)\n", __func__, animd->ad_ProcStack, (1 << animd->ad_ProcStack));)
                        }
                        if (animationargs.bufftime)
                        {
                            animd->ad_BufferTime = (ULONG)*(animationargs.bufftime);
                            D(bug("[animation.datatype] %s:   buffering %d seconds of frames\n", __func__, animd->ad_BufferTime);)
                        }
                        if (animationargs.buffstep)
                        {
                            animd->ad_BufferStep = (ULONG)*(animationargs.buffstep);
                            D(bug("[animation.datatype] %s:   buffering %d frames at a time\n", __func__, animd->ad_BufferStep);)
                        }
                        if (animationargs.noskip)
                        {
                            D(bug("[animation.datatype] %s:   turning frame-skip off\n", __func__);)
                            animd->ad_Flags &= ~ANIMDF_FRAMESKIP;
                        }
                    }

                    FreeArgs(&envvarrda);
                }
                else
                {
                    LONG ioerr = IoErr();
                    TEXT errbuff[ 256 ];

                    Fault(ioerr, "Classes/DataTypes/animation.prefs", errbuff, (LONG)sizeof(errbuff));

                    D(bug("[animation.datatype] preferences \"%s\" line %lu\n", errbuff, linecount);)
                }
            }
            prefsline = ++nextprefsline;
#if DEBUG
            linecount++;
#endif
        }
        FreeVec( var );
    }
}




