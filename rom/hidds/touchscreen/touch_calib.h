/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/*
 * Touch calibration from four touched targets, independent of AROS so the
 * host tests can run it.
 *
 * The editor shows four targets and takes the raw contact for each from the
 * driver; the fit does not depend on the calibration in effect. Axis swap
 * and mirroring follow from the direction in which the raw values grow, so
 * a panel that is mounted the other way round calibrates without editing
 * flags.
 */
#ifndef TOUCHSCREEN_CALIB_H
#define TOUCHSCREEN_CALIB_H

#include <stdint.h>

#include "touch_prefs.h"

struct TouchCalPoint
{
    int32_t sx, sy;         /* target centre, in pixels */
    uint32_t rx, ry;        /* raw contact, controller axes */
};

enum
{
    TOUCH_CAL_OK,
    TOUCH_CAL_SPREAD,    /* touches too close together */
    TOUCH_CAL_AXES,      /* touches do not form a rectangle */
    TOUCH_CAL_RANGE      /* fitted bounds outside 0..65535 */
};

/* Fewer raw units than this between opposite targets is no measurement. */
#define TOUCH_CAL_MIN_SPREAD 16

/*
 * The fit describes the panel, but the targets are shown in a picture that
 * may be turned on it (enum TouchRotation in touch_map.h). Turns the points
 * into panel coordinates and panel order, and width and height with them.
 */
void touch_cal_unrotate(struct TouchCalPoint points[4], uint32_t *width,
                          uint32_t *height, unsigned int rotation);

/*
 * Fit from points[0..3]: top left, top right, bottom right, bottom left.
 * Returns TOUCH_CAL_OK and fills *out, otherwise leaves *out alone.
 */
int touch_cal_fit(const struct TouchCalPoint points[4], uint32_t width,
                    uint32_t height, struct TouchCal *out);

#endif
