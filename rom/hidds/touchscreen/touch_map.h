/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/*
 * Where a raw contact is in the picture, independent of AROS.
 *
 * Two things lie between them and are kept apart.  The calibration says how
 * the controller's axes lie on the panel; it belongs to the hardware.  The
 * rotation says how the picture is turned on the panel; it belongs to the
 * display and may change at runtime without a new calibration.
 */
#ifndef TOUCHSCREEN_MAP_H
#define TOUCHSCREEN_MAP_H

#include <stdint.h>

#include "touch_prefs.h"

/* The picture is turned clockwise by this many quarter turns; same values
   as vHidd_TouchRotation_* in <hidd/touchscreen.h>. */
enum TouchRotation
{
    TOUCH_ROTATE_0,
    TOUCH_ROTATE_90,
    TOUCH_ROTATE_180,
    TOUCH_ROTATE_270
};

struct TouchGeometry
{
    uint32_t width, height;         /* of the picture, in pixels */
    unsigned int rotation;          /* enum TouchRotation */
};

/* One axis: the inclusive raw bounds map to 0..size-1, outliers saturate.
   Bounds of at most 65535 and a size of at most 32768 keep the rounded
   product within uint32_t; anything else gives 0. */
int16_t touch_coordinate(uint32_t raw, uint32_t low, uint32_t high,
                         uint32_t size, unsigned int mirror);

void touch_map(const struct TouchCal *cal, const struct TouchGeometry *geo,
               uint32_t raw_x, uint32_t raw_y, int16_t *x, int16_t *y);

/* The scale for touch_policy_set_scale() from the panel's size in
   millimetres (unrotated); one to one if it is not known. */
unsigned int touch_density_scale(const struct TouchGeometry *geo,
                                 uint32_t panel_width_mm,
                                 uint32_t panel_height_mm);

#endif
