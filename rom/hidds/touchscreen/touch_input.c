/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/* Controller reports to pointer events; see touch_input.h. */

#include <stddef.h>

#include "touch_input.h"

/* The lift may have gone unseen: a contact after this long is a new one. */
#define BLOCK_GAP_MS 250U

void touch_input_init(struct TouchInput *in, int stable_ids)
{
    *in = (struct TouchInput){0};
    touch_policy_init(&in->policy, TOUCH_TAP);
    touch_track_reset(&in->tracker);
    in->stable_ids = stable_ids;
}

int touch_input_idle(const struct TouchInput *in)
{
    return !in->policy.active;
}

void touch_input_set_geometry(struct TouchInput *in,
                              const struct TouchGeometry *geometry,
                              unsigned int scale)
{
    in->geometry = *geometry;
    in->hovering = 0;
    touch_policy_set_scale(&in->policy, scale);
}

/* A controller's own time stamp may be older than the last timer tick. */
static uint32_t input_time(struct TouchInput *in, uint32_t now_ms)
{
    if ((int32_t)(now_ms - in->now_ms) > 0 || touch_input_idle(in))
        in->now_ms = now_ms;
    return in->now_ms;
}

static void input_step(struct TouchInput *in, int16_t x, int16_t y,
                       TouchEmit emit, void *context)
{
    touch_policy_step(&in->policy, in->contacts, x, y, in->now_ms, emit,
                      context);
    if (touch_input_idle(in))
        touch_track_reset(&in->tracker);
}

static void input_hover(struct TouchInput *in, const struct TouchContact *c,
                        TouchEmit emit, void *context)
{
    int16_t x, y;

    touch_map(&in->cal, &in->geometry, c->point.x, c->point.y, &x, &y);
    if (in->hovering && x == in->hover_x && y == in->hover_y)
        return;
    in->hovering = 1;
    in->hover_x = x;
    in->hover_y = y;
    emit(context, TOUCH_MOTION, TOUCH_NONE, x, y);
}

const struct TouchContact *touch_input_report(struct TouchInput *in,
                                              const struct TouchReport *report,
                                              uint32_t now_ms, TouchEmit emit,
                                              void *context)
{
    struct TouchPoint down[TOUCH_TRACK_MAX];
    const struct TouchContact *source[TOUCH_TRACK_MAX];
    const struct TouchContact *hover = NULL;
    unsigned int i, count = 0, rejected = 0;
    int leader, restart;
    int16_t x = in->policy.x, y = in->policy.y;

    in->lead = NULL;
    if (!in->geometry.width || !in->geometry.height)
        return NULL;
    input_time(in, now_ms);
    for (i = 0; i < report->count && i < TOUCH_TRACK_MAX; ++i)
    {
        const struct TouchContact *c = &report->contact[i];

        if (c->flags & TOUCH_CONTACT_REJECT)
        {
            ++rejected;
            continue;
        }
        if (c->flags & TOUCH_CONTACT_HOVER)
        {
            if (!hover)
                hover = c;
            continue;
        }
        source[count] = c;
        down[count++] = c->point;
    }

    /* One of the fingers turned out to be a palm: that is no lift. */
    if (rejected > in->rejected && count < in->contacts)
        touch_input_cancel(in, now_ms, emit, context);
    in->rejected = rejected;
    if (in->blocked)
    {
        if (count && (uint32_t)(now_ms - in->blocked_ms) < BLOCK_GAP_MS)
        {
            in->blocked_ms = now_ms;
            return NULL;
        }
        in->blocked = 0;
    }

    in->contacts = count;
    if (!count)
    {
        input_step(in, x, y, emit, context);
        if (hover && touch_input_idle(in))
            input_hover(in, hover, emit, context);
        else if (!hover)
            in->hovering = 0;
        return NULL;
    }

    in->hovering = 0;
    leader = touch_track_update(&in->tracker, in->stable_ids, down, count,
                                &restart);
    if (restart)
        touch_policy_lift(&in->policy, in->now_ms, emit, context);
    if (leader >= 0)
    {
        in->lead = source[leader];
        touch_map(&in->cal, &in->geometry, down[leader].x, down[leader].y,
                  &x, &y);
    }
    input_step(in, x, y, emit, context);
    return in->lead;
}

void touch_input_tick(struct TouchInput *in, uint32_t now_ms,
                      TouchEmit emit, void *context)
{
    if (touch_input_idle(in))
        return;
    input_time(in, now_ms);
    input_step(in, in->policy.x, in->policy.y, emit, context);
}

void touch_input_cancel(struct TouchInput *in, uint32_t now_ms,
                        TouchEmit emit, void *context)
{
    if (in->contacts || !touch_input_idle(in))
    {
        in->blocked = 1;
        in->blocked_ms = now_ms;
    }
    touch_policy_cancel(&in->policy, emit, context);
    touch_track_reset(&in->tracker);
    in->contacts = 0;
    in->hovering = 0;
}
