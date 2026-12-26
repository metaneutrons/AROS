/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/*
 * Names for the monitors of a system, shared by touchscreen.hidd and the
 * Touchscreen preferences editor.  The name a monitor has itself is that of
 * its driver's display class and often the same for all of them, so it is
 * called after the graphics driver, with "#2" and so on for the further
 * monitors of the same driver.
 */
#ifndef TOUCHSCREEN_MONITOR_H
#define TOUCHSCREEN_MONITOR_H

#include <exec/types.h>
#include <intuition/classes.h>
#include <intuition/screens.h>

#include "touch_prefs.h"

struct IntuitionBase;
struct GfxBase;

ULONG touch_monitor_count(Object *const *list);

/* The name of list[index]; list is what GetMonitorList(NULL) returned. */
void touch_monitor_name(struct IntuitionBase *IntuitionBase,
                        Object *const *list, ULONG index,
                        char name[TOUCH_MONITOR_MAX]);

/* The monitor called so, or NULL. */
Object *touch_monitor_find(struct IntuitionBase *IntuitionBase,
                           Object *const *list, const char *name);

/* The one that shows this mode, or NULL. */
Object *touch_monitor_of_mode(struct IntuitionBase *IntuitionBase,
                              ULONG mode);

/* A method call that needs no link library. */
IPTR touch_monitor_do(Object *monitor, APTR msg);

#endif
