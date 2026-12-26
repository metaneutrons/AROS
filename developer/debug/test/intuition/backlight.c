/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Checks the backlight attributes of monitorclass on every monitor.
          The level is put back at the end.
*/

#include <intuition/monitorclass.h>

#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

static ULONG failed;

static void check(BOOL ok, CONST_STRPTR what)
{
    if (ok)
        return;
    Printf("  FAILED: %s\n", what);
    ++failed;
}

static IPTR get(Object *monitor, ULONG attr)
{
    IPTR value = 0x5A5A5A5A;

    check(GetAttr(attr, monitor, &value) != 0, "the attribute is known");
    return value;
}

static void set(Object *monitor, IPTR level)
{
    SetAttrs(monitor, MA_BacklightLevel, level, TAG_DONE);
}

static void test_monitor(Object *monitor)
{
    IPTR steps = get(monitor, MA_BacklightLevelSteps);
    IPTR start = get(monitor, MA_BacklightLevel);
    IPTR level;
    BOOL kept = TRUE;

    check(get(monitor, MA_BacklightControl) == (steps ? TRUE : FALSE),
          "control is reported exactly when there are levels");
    if (!steps)
    {
        check(start == 0, "the level is 0 without control");
        set(monitor, 1);
        check(get(monitor, MA_BacklightLevel) == 0,
              "a level is ignored without control");
        Printf("  no backlight control\n");
        return;
    }

    Printf("  %lu levels, now %lu\n", (ULONG)steps,
           (ULONG)start);
    check(steps >= 2, "there are at least two levels");
    check(start < steps, "the level is in range");
    for (level = steps; level-- > 0; )
    {
        set(monitor, level);
        if (get(monitor, MA_BacklightLevel) != level)
            kept = FALSE;
        if (steps < 200)
            Delay(1);
    }
    check(kept, "every level reads back");
    set(monitor, steps);
    check(get(monitor, MA_BacklightLevel) == steps - 1,
          "a level above the range is the highest");
    set(monitor, ~(IPTR)0);
    check(get(monitor, MA_BacklightLevel) == steps - 1,
          "so is the largest value");
    set(monitor, start);
    check(get(monitor, MA_BacklightLevel) == start, "the level is back");
}

int main(void)
{
    Object **monitors;
    ULONG i;

    /* A boot mode driver has no monitor until a mode is looked for. */
    BestModeID(TAG_DONE);
    monitors = GetMonitorList(NULL);
    if (!monitors || !monitors[0])
    {
        Printf("No monitors\n");
        return RETURN_FAIL;
    }
    for (i = 0; monitors[i]; ++i)
    {
        STRPTR name = NULL;

        GetAttr(MA_MonitorName, monitors[i], (IPTR *)&name);
        Printf("Monitor %lu: %s\n", (ULONG)i + 1,
               name ? name : (STRPTR)"?");
        test_monitor(monitors[i]);
    }
    FreeMonitorList(monitors);
    Printf("Backlight test: %s\n", failed ? "FAILED" : "passed");
    return failed ? RETURN_ERROR : RETURN_OK;
}
