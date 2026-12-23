/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/* Contact tracking; see touch_track.h. */

#include "touch_track.h"

#define NO_MATCH TOUCH_TRACK_MAX

void touch_track_reset(struct TouchTracker *t)
{
    t->count = 0;
}

static uint64_t track_distance(const struct TouchPoint *a,
                               const struct TouchPoint *b)
{
    int64_t dx = (int64_t)a->x - (int64_t)b->x;
    int64_t dy = (int64_t)a->y - (int64_t)b->y;

    return (uint64_t)(dx * dx + dy * dy);
}

static void track_match_ids(const struct TouchTracker *t,
                            const struct TouchPoint *p, unsigned int count,
                            unsigned int *match)
{
    unsigned int i, j;

    for (i = 0; i < count; ++i)
        for (j = 0; j < t->count; ++j)
            if (p[i].id == t->point[j].id)
                match[i] = j;
}

/* The closest pair first, then the closest of the rest. */
static void track_match_nearest(const struct TouchTracker *t,
                                const struct TouchPoint *p,
                                unsigned int count, unsigned int *match)
{
    unsigned int used[TOUCH_TRACK_MAX] = {0};
    unsigned int pairs = count < t->count ? count : t->count;

    while (pairs--)
    {
        uint64_t best = UINT64_MAX;
        unsigned int best_i = 0, best_j = 0, i, j;

        for (i = 0; i < count; ++i)
        {
            if (match[i] != NO_MATCH)
                continue;
            for (j = 0; j < t->count; ++j)
            {
                uint64_t d;

                if (used[j])
                    continue;
                d = track_distance(&p[i], &t->point[j]);
                if (d < best)
                {
                    best = d;
                    best_i = i;
                    best_j = j;
                }
            }
        }
        match[best_i] = best_j;
        used[best_j] = 1;
    }
}

int touch_track_update(struct TouchTracker *t, int stable_ids,
                       const struct TouchPoint *p, unsigned int count,
                       int *restart)
{
    unsigned int match[TOUCH_TRACK_MAX], leads[TOUCH_TRACK_MAX] = {0};
    unsigned int i, matched = 0;
    int leader = -1;

    *restart = 0;
    if (!count)
        return -1;
    for (i = 0; i < count; ++i)
        match[i] = NO_MATCH;
    if (stable_ids)
        track_match_ids(t, p, count, match);
    else
        track_match_nearest(t, p, count, match);

    for (i = 0; i < count; ++i)
    {
        if (match[i] == NO_MATCH)
            continue;
        ++matched;
        if (t->leads[match[i]] && leader < 0)
        {
            leads[i] = 1;
            leader = (int)i;
        }
    }
    if (!matched)
    {
        *restart = t->count != 0;
        leads[0] = 1;
        leader = 0;
    }
    for (i = 0; i < count; ++i)
    {
        t->point[i] = p[i];
        t->leads[i] = leads[i];
    }
    t->count = count;
    return leader;
}
