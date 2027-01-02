/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#include "../touch_input.h"

#include <stdio.h>
#include <stdlib.h>

static unsigned int checks;

#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, \
                #expression); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

struct Event
{
    unsigned int action, button;
    int16_t x, y;
};

struct Log
{
    struct Event e[64];
    unsigned int count;
};

static void record(void *context, unsigned int action, unsigned int button,
                   int16_t x, int16_t y)
{
    struct Log *log = context;

    CHECK(log->count < 64);
    log->e[log->count++] = (struct Event){action, button, x, y};
}

static unsigned int count_of(const struct Log *log, unsigned int action,
                             unsigned int button)
{
    unsigned int i, n = 0;

    for (i = 0; i < log->count; ++i)
        n += log->e[i].action == action && log->e[i].button == button;
    return n;
}

static void setup(struct TouchInput *in, int stable_ids)
{
    static const struct TouchGeometry geo = {1000, 500, TOUCH_ROTATE_0};
    struct TouchCal cal = {0, 999, 0, 499, 0};

    touch_input_init(in, stable_ids);
    in->cal = cal;
    touch_input_set_geometry(in, &geo, TOUCH_SCALE_ONE);
}

static struct TouchReport report1(uint32_t id, uint32_t x, uint32_t y,
                                  uint32_t flags)
{
    struct TouchReport r = {0};

    r.count = 1;
    r.contact[0] = (struct TouchContact){{id, x, y}, flags};
    return r;
}

static struct TouchReport report2(uint32_t id0, uint32_t x0, uint32_t y0,
                                  uint32_t id1, uint32_t x1, uint32_t y1)
{
    struct TouchReport r = {0};

    r.count = 2;
    r.contact[0] = (struct TouchContact){{id0, x0, y0}, 0};
    r.contact[1] = (struct TouchContact){{id1, x1, y1}, 0};
    return r;
}

static const struct TouchReport none;

/* The controller lists the contacts in any order and renumbers them. */
static void test_unstable_ids_follow_the_first_finger(void)
{
    struct TouchInput in;
    struct Log log = {0};
    struct TouchReport r;

    setup(&in, 0);
    r = report1(0, 100, 100, 0);
    touch_input_report(&in, &r, 0, record, &log);
    r = report2(0, 500, 400, 1, 105, 100);
    CHECK(touch_input_report(&in, &r, 10, record, &log) == &r.contact[1]);
    CHECK(in.policy.x == 105 && in.policy.button == TOUCH_RIGHT);
    r = report2(0, 110, 100, 1, 505, 400);
    CHECK(touch_input_report(&in, &r, 20, record, &log) == &r.contact[0]);
    CHECK(in.policy.x == 110);
}

/* Lifting two fingers one after the other must not throw the pointer from
   the menu item to the other finger. */
static void test_pointer_stays_when_the_first_finger_lifts(void)
{
    struct TouchInput in;
    struct Log log = {0};
    struct TouchReport r;
    int stable;

    for (stable = 0; stable < 2; ++stable)
    {
        setup(&in, stable);
        log.count = 0;
        r = report2(3, 100, 100, 7, 500, 400);
        touch_input_report(&in, &r, 0, record, &log);
        r = report1(7, 501, 400, 0);
        CHECK(touch_input_report(&in, &r, 10, record, &log) == NULL);
        CHECK(in.policy.x == 100 && in.policy.y == 100);
        CHECK(in.policy.button == TOUCH_RIGHT);
        touch_input_report(&in, &none, 20, record, &log);
        touch_input_tick(&in, 20 + TOUCH_RELEASE_MS, record, &log);
        CHECK(touch_input_idle(&in));
        CHECK(log.e[log.count - 1].action == TOUCH_RELEASE);
        CHECK(log.e[log.count - 1].x == 100);
        CHECK(count_of(&log, TOUCH_MOTION, TOUCH_NONE) == 1);
        /* The next touch leads again. */
        r = report1(9, 300, 300, 0);
        CHECK(touch_input_report(&in, &r, 100, record, &log) != NULL);
        CHECK(in.policy.x == 300);
    }
}

/* Two taps with no empty report between them, told apart by the ID. */
static void test_replaced_finger_is_a_new_gesture(void)
{
    struct TouchInput in;
    struct Log log = {0};
    struct TouchReport r;

    setup(&in, 1);
    r = report1(1, 100, 100, 0);
    touch_input_report(&in, &r, 0, record, &log);
    r = report1(2, 400, 400, 0);
    touch_input_report(&in, &r, 50, record, &log);
    CHECK(count_of(&log, TOUCH_PRESS, TOUCH_LEFT) == 1);
    CHECK(count_of(&log, TOUCH_RELEASE, TOUCH_LEFT) == 1);
    CHECK(log.e[1].x == 100 && log.e[2].x == 100);
    touch_input_report(&in, &none, 100, record, &log);
    CHECK(count_of(&log, TOUCH_PRESS, TOUCH_LEFT) == 2);
    CHECK(touch_input_idle(&in));
}

/* One empty report in a drag is noise, whatever the IDs do. */
static void test_gap_in_a_drag(void)
{
    struct TouchInput in;
    struct Log log = {0};
    struct TouchReport r;

    setup(&in, 0);
    touch_policy_set_mode(&in.policy, TOUCH_DIRECT);
    r = report1(0, 100, 100, 0);
    touch_input_report(&in, &r, 0, record, &log);
    touch_input_report(&in, &none, 10, record, &log);
    r = report1(4, 110, 100, 0);
    touch_input_report(&in, &r, 20, record, &log);
    CHECK(in.policy.button == TOUCH_LEFT);
    CHECK(count_of(&log, TOUCH_PRESS, TOUCH_LEFT) == 1);
    CHECK(count_of(&log, TOUCH_RELEASE, TOUCH_LEFT) == 0);
}

/* A controller that reports nothing while a finger rests. */
static void test_tick_alone_starts_a_hold(void)
{
    struct TouchInput in;
    struct Log log = {0};
    struct TouchReport r = report1(0, 100, 100, 0);
    uint32_t wait;

    setup(&in, 1);
    touch_input_report(&in, &r, 1000, record, &log);
    CHECK(touch_policy_deadline(&in.policy, 1000, &wait));
    touch_input_tick(&in, 1000 + wait, record, &log);
    CHECK(in.policy.button == TOUCH_LEFT);
    /* A stamp from before the tick does not turn time back. */
    r = report1(0, 150, 100, 0);
    touch_input_report(&in, &r, 1000 + wait - 5, record, &log);
    CHECK(in.now_ms == 1000 + wait);
    CHECK(in.policy.x == 150 && in.policy.button == TOUCH_LEFT);
}

static void test_hover_and_rejected_contacts(void)
{
    struct TouchInput in;
    struct Log log = {0};
    struct TouchReport r;

    setup(&in, 1);
    r = report1(1, 200, 100, TOUCH_CONTACT_HOVER);
    touch_input_report(&in, &r, 0, record, &log);
    touch_input_report(&in, &r, 10, record, &log);
    CHECK(log.count == 1 && log.e[0].action == TOUCH_MOTION);
    CHECK(log.e[0].x == 200 && touch_input_idle(&in));
    /* The pen comes down and is a tap. */
    r = report1(1, 200, 100, 0);
    touch_input_report(&in, &r, 20, record, &log);
    r = report1(1, 200, 100, TOUCH_CONTACT_HOVER);
    touch_input_report(&in, &r, 60, record, &log);
    CHECK(count_of(&log, TOUCH_PRESS, TOUCH_LEFT) == 1);
    CHECK(count_of(&log, TOUCH_RELEASE, TOUCH_LEFT) == 1);
    /* A palm next to a finger is neither a second finger nor a touch. */
    log.count = 0;
    r = report2(5, 700, 400, 6, 100, 100);
    r.contact[0].flags = TOUCH_CONTACT_REJECT;
    CHECK(touch_input_report(&in, &r, 1000, record, &log) == &r.contact[1]);
    CHECK(in.policy.button == TOUCH_NONE && in.policy.x == 100);
    touch_input_cancel(&in, 1000, record, &log);
    CHECK(touch_input_idle(&in) && in.contacts == 0);
}

/* What the controller first took for a finger turns out to be a palm. */
static void test_rejected_later_is_no_click(void)
{
    struct TouchInput in;
    struct Log log = {0};
    struct TouchReport r = report1(1, 200, 100, 0);

    setup(&in, 1);
    touch_input_report(&in, &r, 0, record, &log);
    r.contact[0].flags = TOUCH_CONTACT_REJECT;
    touch_input_report(&in, &r, 50, record, &log);
    touch_input_report(&in, &none, 100, record, &log);
    touch_input_tick(&in, 100 + TOUCH_RELEASE_MS, record, &log);
    CHECK(count_of(&log, TOUCH_PRESS, TOUCH_LEFT) == 0);
    CHECK(touch_input_idle(&in));
    r = report1(2, 300, 100, 0);
    touch_input_report(&in, &r, 200, record, &log);
    touch_input_report(&in, &none, 250, record, &log);
    touch_input_tick(&in, 250 + TOUCH_RELEASE_MS, record, &log);
    CHECK(count_of(&log, TOUCH_PRESS, TOUCH_LEFT) == 1);
}

/* A cancelled gesture does not go on as a new one while the finger is
   down, and a lift that nobody saw does not block the next touch. */
static void test_cancel_waits_for_the_lift(void)
{
    struct TouchInput in;
    struct Log log = {0};
    struct TouchReport r = report1(1, 200, 100, 0);
    uint32_t now;

    setup(&in, 1);
    touch_input_report(&in, &r, 0, record, &log);
    touch_input_cancel(&in, 10, record, &log);
    log.count = 0;
    for (now = 20; now < 2000; now += 50)
        CHECK(touch_input_report(&in, &r, now, record, &log) == NULL);
    touch_input_report(&in, &none, now, record, &log);
    CHECK(log.count == 0 && touch_input_idle(&in));
    CHECK(touch_input_report(&in, &r, now + 10, record, &log) != NULL);
    touch_input_cancel(&in, now + 20, record, &log);
    CHECK(touch_input_report(&in, &r, now + 1000, record, &log) != NULL);
    /* Nothing was down: nothing to wait for. */
    setup(&in, 1);
    touch_input_cancel(&in, 0, record, &log);
    CHECK(touch_input_report(&in, &r, 10, record, &log) != NULL);
}

static void test_unknown_geometry_reports_nothing(void)
{
    struct TouchInput in;
    struct Log log = {0};
    struct TouchReport r = report1(0, 100, 100, 0);

    touch_input_init(&in, 0);
    CHECK(touch_input_report(&in, &r, 0, record, &log) == NULL);
    CHECK(log.count == 0 && touch_input_idle(&in));
}

/* Random reports: presses and releases stay paired and inside the picture. */
static void test_random_reports(void)
{
    struct TouchInput in;
    unsigned int seed = 1, run, step;

    for (run = 0; run < 400; ++run)
    {
        uint32_t now = UINT32_MAX - 2000U;
        unsigned int held = TOUCH_NONE;

        setup(&in, run & 1);
        touch_policy_set_mode(&in.policy, run & 2 ? TOUCH_DIRECT : TOUCH_TAP);
        for (step = 0; step < 200; ++step)
        {
            struct TouchReport r = {0};
            struct Log log = {0};
            unsigned int i;

            seed = seed * 1103515245U + 12345U;
            r.count = (seed >> 16) % 11;
            if (r.count > 5)
                r.count = 0;
            for (i = 0; i < r.count; ++i)
            {
                seed = seed * 1103515245U + 12345U;
                r.contact[i].point.id = (seed >> 24) % 6;
                r.contact[i].point.x = (seed >> 8) & 0xFFFF;
                r.contact[i].point.y = (seed >> 12) & 0xFFFF;
                r.contact[i].flags = (seed >> 28) == 1 ? 1 : 0;
            }
            now += (seed >> 20) % 90;
            if (seed & 0x80000)
                touch_input_tick(&in, now, record, &log);
            else
                touch_input_report(&in, &r, now, record, &log);
            for (i = 0; i < log.count; ++i)
            {
                CHECK(log.e[i].x >= 0 && log.e[i].x < 1000);
                CHECK(log.e[i].y >= 0 && log.e[i].y < 500);
                if (log.e[i].action == TOUCH_PRESS)
                {
                    CHECK(held == TOUCH_NONE);
                    held = log.e[i].button;
                }
                else if (log.e[i].action == TOUCH_RELEASE)
                {
                    CHECK(held == log.e[i].button);
                    held = TOUCH_NONE;
                }
            }
            CHECK(held == in.policy.button);
        }
    }
}

int main(void)
{
    test_unstable_ids_follow_the_first_finger();
    test_pointer_stays_when_the_first_finger_lifts();
    test_replaced_finger_is_a_new_gesture();
    test_gap_in_a_drag();
    test_tick_alone_starts_a_hold();
    test_hover_and_rejected_contacts();
    test_rejected_later_is_no_click();
    test_cancel_waits_for_the_lift();
    test_unknown_geometry_reports_nothing();
    test_random_reports();
    printf("input_test: %u checks passed\n", checks);
    return EXIT_SUCCESS;
}
