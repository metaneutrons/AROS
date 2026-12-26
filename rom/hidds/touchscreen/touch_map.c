/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/* Raw contact to picture; see touch_map.h. */

#include "touch_map.h"

int16_t touch_coordinate(uint32_t raw, uint32_t low, uint32_t high,
                         uint32_t size, unsigned int mirror)
{
    uint32_t span, value;

    if (high <= low || high > 65535U || !size || size > 32768U)
        return 0;
    if (raw < low)
        raw = low;
    if (raw > high)
        raw = high;
    span = high - low;
    value = ((raw - low) * (size - 1U) + span / 2U) / span;
    return (int16_t)(mirror ? size - 1U - value : value);
}

void touch_map(const struct TouchCal *cal, const struct TouchGeometry *geo,
               uint32_t raw_x, uint32_t raw_y, int16_t *x, int16_t *y)
{
    /* Along the panel's width and height, as the calibration has them. */
    uint32_t across = (cal->flags & TOUCH_PREFS_SWAP_XY) ? raw_y : raw_x;
    uint32_t down = (cal->flags & TOUCH_PREFS_SWAP_XY) ? raw_x : raw_y;
    unsigned int mirror_a = (cal->flags & TOUCH_PREFS_MIRROR_X) != 0;
    unsigned int mirror_d = (cal->flags & TOUCH_PREFS_MIRROR_Y) != 0;

    switch (geo->rotation)
    {
    case TOUCH_ROTATE_90:
        /* The picture's top is at the panel's right edge. */
        *x = touch_coordinate(down, cal->y_min, cal->y_max, geo->width,
                              mirror_d);
        *y = touch_coordinate(across, cal->x_min, cal->x_max, geo->height,
                              !mirror_a);
        break;
    case TOUCH_ROTATE_180:
        *x = touch_coordinate(across, cal->x_min, cal->x_max, geo->width,
                              !mirror_a);
        *y = touch_coordinate(down, cal->y_min, cal->y_max, geo->height,
                              !mirror_d);
        break;
    case TOUCH_ROTATE_270:
        *x = touch_coordinate(down, cal->y_min, cal->y_max, geo->width,
                              !mirror_d);
        *y = touch_coordinate(across, cal->x_min, cal->x_max, geo->height,
                              mirror_a);
        break;
    default:
        *x = touch_coordinate(across, cal->x_min, cal->x_max, geo->width,
                              mirror_a);
        *y = touch_coordinate(down, cal->y_min, cal->y_max, geo->height,
                              mirror_d);
        break;
    }
}

unsigned int touch_density_scale(const struct TouchGeometry *geo,
                                 uint32_t panel_width_mm,
                                 uint32_t panel_height_mm)
{
    /* The picture's width runs along the panel's height if it is turned. */
    uint32_t mm = geo->rotation & 1U ? panel_height_mm : panel_width_mm;
    uint32_t scale;

    if (!mm || mm > 10000U || !geo->width || geo->width > 32768U)
        return TOUCH_SCALE_ONE;
    /* dpi = width * 25.4 / mm; the parameters are for 160 dpi. */
    scale = geo->width * 254U * (TOUCH_SCALE_ONE / 16U) / (mm * 100U);
    if (scale < TOUCH_SCALE_ONE / 4U)
        return TOUCH_SCALE_ONE / 4U;
    if (scale > TOUCH_SCALE_ONE * 8U)
        return TOUCH_SCALE_ONE * 8U;
    return scale;
}
