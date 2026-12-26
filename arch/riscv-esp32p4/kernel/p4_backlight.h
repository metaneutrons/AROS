#ifndef P4_BACKLIGHT_H
#define P4_BACKLIGHT_H

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: The panel's backlight, between kernel.resource and the ESP32-P4
          display driver only. Programs use MA_BacklightLevel of Intuition's
          monitorclass.
*/

#include <exec/types.h>
#include <utility/tagitem.h>

/* For KrnGetSystemAttr(). Private: outside the range of <aros/kernel.h>. */
#define KATTR_P4Backlight (TAG_USER + 0x03F80000)

struct P4BacklightOps
{
    ULONG steps;                    /* levels are 0 (off) to steps - 1 */
    ULONG (*get_level)(void);       /* the level last set or at power-on */
    /* One caller at a time. Before the panel is lit the level is stored and
       applied when the backlight comes on. */
    void (*set_level)(ULONG level);
};

#endif /* P4_BACKLIGHT_H */
