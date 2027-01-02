/*
    Copyright (C) 2002-2026, The AROS Development Team.
    All rights reserved.
    
*/

#include <stdio.h>

#include <proto/exec.h>
#include <proto/graphics.h>

#include <clib/alib_protos.h>

#include "muimaster_intern.h"
#include "penspec.h"

#include <aros/symbolsets.h>

#include LC_LIBDEFS_FILE

//#define ZUNE_FORCE_SYSPENS

struct Library *MUIMasterBase;
struct Library *MUIScreenBase;

static UBYTE defaultFontName[] = "topaz.font";
static struct TextAttr topaz8Attr =
    { defaultFontName, 8, FS_NORMAL, FPF_ROMFONT, };


static int MUIMasterInit(LIBBASETYPEPTR lh)
{
    MUIMasterBase = (struct Library *)lh;

    InitSemaphore(&MUIMB(lh)->ZuneSemaphore);

    NewList((struct List *)&MUIMB(lh)->BuiltinClasses);
    NewList((struct List *)&MUIMB(lh)->Applications);

    /* Unspecified half tones are calculated by the window class. */
    static const LONG systemPens[MPEN_COUNT] = {
        [MPEN_SHINE] = SHINEPEN,
        [MPEN_BACKGROUND] = BACKGROUNDPEN,
        [MPEN_SHADOW] = SHADOWPEN,
        [MPEN_TEXT] = TEXTPEN,
        [MPEN_FILL] = FILLPEN,
        [MPEN_MARK] = HIGHLIGHTTEXTPEN,
#if !defined(ZUNE_FORCE_SYSPENS)
        [MPEN_HALFSHINE] = -1,
        [MPEN_HALFSHADOW] = -1,
#elif MAXPENS > 8
        [MPEN_HALFSHINE] = BARBLOCKPEN,
        [MPEN_HALFSHADOW] = BARTRIMPEN,
#else
        [MPEN_HALFSHINE] = SHINEPEN,
        [MPEN_HALFSHADOW] = SHADOWPEN,
#endif
    };
    struct MUI_PenSpec *pens = AllocMem(sizeof(*pens) * MPEN_COUNT, MEMF_CLEAR);
    if (!pens)
        return FALSE;
    MUIMB(lh)->defaultPens = pens;
    for (int i = 0; i < MPEN_COUNT; ++i)
    {
        if (systemPens[i] >= 0)
            zune_pen_intern_to_spec(&(struct MUI_PenSpec_intern){
                .p_type = PST_SYS, .p_sys = systemPens[i]
            }, &pens[i]);
    }

    MUIMB(lh)->topaz8font = OpenFont(&topaz8Attr);

    /* Attempt to allocate memory locations corresponding to Notify class's
     * special values (to avoid clashes) */
    MUIMB(lh)->SpecialMemory = AllocAbs(4, (APTR)MUIV_TriggerValue);

    MUIScreenBase = OpenLibrary("muiscreen.library", 0);

    return TRUE;
}

static int MUIMasterExpunge(LIBBASETYPEPTR lh)
{
    MUIMasterBase = (struct Library *)lh;

    if (MUIScreenBase)
        CloseLibrary(MUIScreenBase);

    if (MUIMB(lh)->defaultPens != NULL)
        FreeMem(MUIMB(lh)->defaultPens, sizeof(struct MUI_PenSpec) * MPEN_COUNT);

    if (MUIMB(lh)->SpecialMemory != NULL)
        FreeMem(MUIMB(lh)->SpecialMemory, 4);

    if (MUIMB(lh)->topaz8font != NULL)
        CloseFont(MUIMB(lh)->topaz8font);

    return TRUE;
}

ADD2INITLIB(MUIMasterInit, 0)
ADD2EXPUNGELIB(MUIMasterExpunge, 0)
