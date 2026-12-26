/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Backlight preferences: the brightness of each monitor whose
          backlight can be controlled.
*/

/*********************************************************************************************/

#include "global.h"

#include <aros/macros.h>
#include <intuition/monitorclass.h>
#include <prefs/prefhdr.h>
#include <prefs/backlight.h>

#include <string.h>

#define DEBUG 0
#include <aros/debug.h>

/*********************************************************************************************/

static LONG stopchunks[] =
{
    ID_PREF, ID_BKLT
};

/*********************************************************************************************/

/*
    A boot mode driver (VESA, for instance) has no monitor until a mode is
    looked for the first time. That may not have happened yet at boot.
*/
static Object **ListMonitors(void)
{
    Object **monitors = GetMonitorList(NULL);

    if (monitors && !monitors[0])
    {
        FreeMonitorList(monitors);
        BestModeID(TAG_DONE);
        monitors = GetMonitorList(NULL);
    }
    return monitors;
}

/*********************************************************************************************/

static Object *FindMonitor(Object **monitors, const struct BacklightPrefs *prefs)
{
    UWORD unit = AROS_BE2WORD(prefs->bp_Unit);

    for (; *monitors; monitors++)
    {
        STRPTR name = NULL;

        GetAttr(MA_DriverName, *monitors, (IPTR *)&name);
        if (name && !strncmp(name, prefs->bp_Driver, BACKLIGHT_NAMESIZE - 1)
            && unit-- == 0)
            return *monitors;
    }
    return NULL;
}

/*********************************************************************************************/

static void SetBacklight(Object **monitors, const struct BacklightPrefs *prefs)
{
    Object *monitor = FindMonitor(monitors, prefs);
    ULONG percent = AROS_BE2WORD(prefs->bp_Level);
    IPTR steps = 0;
    ULONG level;

    if (!monitor)
        return;
    GetAttr(MA_BacklightLevelSteps, monitor, &steps);
    if (steps < 2)
        return;

    if (percent < BACKLIGHT_MIN_PERCENT)
        percent = BACKLIGHT_MIN_PERCENT;
    if (percent > 100)
        percent = 100;
    level = (percent * (steps - 1) + 50) / 100;
    if (level == 0)
        level = 1;
    SetAttrs(monitor, MA_BacklightLevel, level, TAG_DONE);

    D(bug("[IPrefs] backlight of %s: %u%%\n", prefs->bp_Driver, percent));
}

/*********************************************************************************************/

void BacklightPrefs_Handler(STRPTR filename)
{
    struct IFFHandle *iff;
    Object **monitors = NULL;

    D(bug("In IPrefs:BacklightPrefs_Handler\n"));

    if ((iff = CreateIFF(filename, stopchunks, 1)))
    {
        while (ParseIFF(iff, IFFPARSE_SCAN) == 0)
        {
            const struct ContextNode *cn = CurrentChunk(iff);
            struct BacklightPrefs *prefs;

            if (cn->cn_ID != ID_BKLT)
                continue;
            prefs = LoadChunk(iff, sizeof(struct BacklightPrefs), MEMF_ANY);
            if (prefs)
            {
                if (!monitors)
                    monitors = ListMonitors();
                if (monitors)
                    SetBacklight(monitors, prefs);
                FreeVec(prefs);
            }
        }
        KillIFF(iff);
    }
    if (monitors)
        FreeMonitorList(monitors);
}

/*********************************************************************************************/
