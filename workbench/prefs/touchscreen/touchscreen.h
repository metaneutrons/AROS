/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#ifndef TOUCHSCREEN_EDITOR_H
#define TOUCHSCREEN_EDITOR_H

#include <exec/types.h>
#include <hidd/touchscreen.h>
#include <intuition/screens.h>

#include "../../../rom/hidds/touchscreen/touch_calib.h"
#include "../../../rom/hidds/touchscreen/touch_monitor.h"
#include "../../../rom/hidds/touchscreen/touch_prefs.h"

/* Returned by Touch_Calibrate() besides the TOUCH_CAL_* codes. */
#define CALIBRATE_CANCELLED (-1)
/* A press that did not come from this touchscreen. */
#define CALIBRATE_NO_TOUCH  (-2)
/* The touchscreen's monitor shows no screen, or none could be opened. */
#define CALIBRATE_NO_SCREEN (-3)

/* A driver may go away at any time, so it is known by its name and looked
   up for every access (driver.c). FALSE: it is not there any more. */
BOOL driver_get(const char *name, ULONG attr, APTR storage);
BOOL driver_set(const char *name, ULONG attr, IPTR value);

/* The names of the installed touchscreens, at most max; returns how many. */
#define DRIVER_NAME_MAX 32
ULONG driver_names(char (*names)[DRIVER_NAME_MAX], ULONG max);

BOOL driver_open(void);
void driver_close(void);

/*
 * Full-screen four-target calibration of the named touchscreen, on screen
 * or, if its monitor is another one, on a screen opened there.
 * Returns TOUCH_CAL_OK with *result filled, another TOUCH_CAL_* code if the
 * touches do not fit, or one of the CALIBRATE_* codes.
 */
int Touch_Calibrate(struct Screen *screen, const char *name,
                    struct TouchCal *result);

#endif
