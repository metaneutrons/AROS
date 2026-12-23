/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/* Names for monitors; see touch_monitor.h. */

#include <aros/asmcall.h>
#include <graphics/modeid.h>
#include <intuition/extensions.h>
#include <intuition/monitorclass.h>
#include <proto/intuition.h>
#include <utility/hooks.h>
#include <utility/tagitem.h>

#include "touch_monitor.h"

/* Room for "#" and three digits. */
#define NAME_CHARS (TOUCH_MONITOR_MAX - 5)

static const char *monitor_driver(struct IntuitionBase *IntuitionBase,
                                  Object *monitor)
{
    IPTR name = 0;

    GetAttr(MA_DriverName, monitor, &name);
    if (!name || !*(const char *)name)
        GetAttr(MA_MonitorName, monitor, &name);
    return name && *(const char *)name ? (const char *)name : "display";
}

static BOOL monitor_same(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        ++a;
        ++b;
    }
    return *a == *b;
}

ULONG touch_monitor_count(Object *const *list)
{
    ULONG n = 0;

    while (list && list[n])
        ++n;
    return n;
}

void touch_monitor_name(struct IntuitionBase *IntuitionBase,
                        Object *const *list, ULONG index,
                        char name[TOUCH_MONITOR_MAX])
{
    const char *driver = monitor_driver(IntuitionBase, list[index]);
    ULONG n = 1, i, length;

    for (i = 0; i < index; ++i)
        if (monitor_same(driver, monitor_driver(IntuitionBase, list[i])))
            ++n;
    for (length = 0; length < NAME_CHARS && driver[length]; ++length)
        name[length] = driver[length];
    if (n > 1)
    {
        name[length++] = '#';
        if (n >= 100)
            name[length++] = '0' + n / 100 % 10;
        if (n >= 10)
            name[length++] = '0' + n / 10 % 10;
        name[length++] = '0' + n % 10;
    }
    name[length] = 0;
}

Object *touch_monitor_find(struct IntuitionBase *IntuitionBase,
                           Object *const *list, const char *name)
{
    char candidate[TOUCH_MONITOR_MAX];
    ULONG i;

    for (i = 0; list && list[i]; ++i)
    {
        touch_monitor_name(IntuitionBase, list, i, candidate);
        if (monitor_same(candidate, name))
            return list[i];
    }
    return NULL;
}

Object *touch_monitor_of_mode(struct IntuitionBase *IntuitionBase,
                              ULONG mode)
{
    struct TagItem tags[] =
    {
        {GMLA_DisplayID, mode},
        {TAG_DONE, 0}
    };
    Object **list, *monitor = NULL;

    /* Without a mode the list would be that of all monitors. */
    if (mode == (ULONG)INVALID_ID)
        return NULL;
    list = GetMonitorList(tags);
    if (list)
    {
        monitor = list[0];
        FreeMonitorList(list);
    }
    return monitor;
}

IPTR touch_monitor_do(Object *monitor, APTR msg)
{
    return CALLHOOKPKT((struct Hook *)OCLASS(monitor), monitor, msg);
}
