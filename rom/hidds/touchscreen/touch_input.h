/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/*
 * From controller reports to pointer events, independent of AROS: the
 * tracker, the calibration and the gesture rules put together.
 */
#ifndef TOUCHSCREEN_INPUT_H
#define TOUCHSCREEN_INPUT_H

#include <stdint.h>

#include "touch_map.h"
#include "touch_policy.h"
#include "touch_track.h"

/* Same bit values as vHidd_TouchContact_* in <hidd/touchscreen.h>. */
#define TOUCH_CONTACT_HOVER  (1U << 0)
#define TOUCH_CONTACT_REJECT (1U << 1)

struct TouchContact
{
    struct TouchPoint point;
    uint32_t flags;                 /* TOUCH_CONTACT_*, others ignored */
};

struct TouchReport
{
    unsigned int count;             /* at most TOUCH_TRACK_MAX */
    struct TouchContact contact[TOUCH_TRACK_MAX];
};

struct TouchInput
{
    struct TouchPolicy policy;
    struct TouchTracker tracker;
    struct TouchCal cal;
    struct TouchGeometry geometry;  /* a width of 0 is not known yet */
    int stable_ids;
    unsigned int contacts;          /* in the last report */
    unsigned int rejected;          /* likewise */
    /* A gesture was cancelled while a finger was down: it does not start
       another one until it lifts. */
    int blocked;
    uint32_t blocked_ms;            /* when it was last seen */
    /* The contact of the current report that the pointer follows, NULL if
       none; valid while touch_input_report() emits events. */
    const struct TouchContact *lead;
    uint32_t now_ms;                /* never goes back */
    int16_t hover_x, hover_y;
    int hovering;
};

void touch_input_init(struct TouchInput *input, int stable_ids);
/* No gesture in progress: the geometry may change. */
int touch_input_idle(const struct TouchInput *input);
void touch_input_set_geometry(struct TouchInput *input,
                              const struct TouchGeometry *geometry,
                              unsigned int scale);
/* One report.  Returns the contact the pointer follows, NULL if none. */
const struct TouchContact *touch_input_report(struct TouchInput *input,
                                              const struct TouchReport *report,
                                              uint32_t now_ms, TouchEmit emit,
                                              void *context);
/* No report, but time has passed; see touch_policy_deadline(). */
void touch_input_tick(struct TouchInput *input, uint32_t now_ms,
                      TouchEmit emit, void *context);
/* Ends the gesture; fingers that are down are ignored until they lift. */
void touch_input_cancel(struct TouchInput *input, uint32_t now_ms,
                        TouchEmit emit, void *context);

#endif
