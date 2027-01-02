/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/*
 * Which contact is which, from one report to the next, independent of AROS.
 *
 * Some controllers give a finger one ID for as long as it stays down, others
 * number the contacts anew in every report.  The tracker uses the IDs where
 * they can be trusted and otherwise pairs each contact with the nearest one
 * of the previous report.
 *
 * The first contact leads: the pointer follows it.  If it lifts while others
 * stay, nothing leads until all are gone, so lifting two fingers one after
 * the other does not throw the pointer from one to the other.
 */
#ifndef TOUCHSCREEN_TRACK_H
#define TOUCHSCREEN_TRACK_H

#include <stdint.h>

#define TOUCH_TRACK_MAX 10U

struct TouchPoint
{
    uint32_t id;                    /* as the controller numbers it */
    uint32_t x, y;                  /* raw, at most 65535 */
};

struct TouchTracker
{
    unsigned int count;
    struct TouchPoint point[TOUCH_TRACK_MAX];
    unsigned int leads[TOUCH_TRACK_MAX];
};

void touch_track_reset(struct TouchTracker *tracker);

/*
 * Takes the next report; count must not exceed TOUCH_TRACK_MAX.  An empty
 * one changes nothing, because it may be a gap in a noisy contact: reset
 * the tracker when the gesture is over.  Returns the index of the leading
 * contact, or -1 if there is none.  *restart is set if none of the contacts
 * was there before although others were: all fingers were replaced between
 * two reports, and the old gesture is over.
 */
int touch_track_update(struct TouchTracker *tracker, int stable_ids,
                       const struct TouchPoint *points, unsigned int count,
                       int *restart);

#endif
