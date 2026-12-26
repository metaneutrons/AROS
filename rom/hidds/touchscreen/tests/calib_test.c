/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#include "../touch_calib.h"
#include "../touch_map.h"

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

static int close_to(int32_t a, int32_t b, int32_t tolerance)
{
    return a - b <= tolerance && b - a <= tolerance;
}

/* The raw value a panel that behaves like the bounds reports at u of
   0..size-1; the inverse of touch_coordinate(). */
static uint32_t axis_raw(int32_t u, uint32_t low, uint32_t high,
                         uint32_t size, int mirror)
{
    uint32_t v = mirror ? size - 1U - (uint32_t)u : (uint32_t)u;

    return low + (v * (high - low) + (size - 1U) / 2U) / (size - 1U);
}

/* What the controller reports when the picture is touched at x, y. */
static void panel_raw(const struct TouchCal *truth,
                      const struct TouchGeometry *geo, int32_t x, int32_t y,
                      uint32_t *raw_x, uint32_t *raw_y)
{
    int32_t w = (int32_t)geo->width, h = (int32_t)geo->height;
    int32_t u, v;
    uint32_t pw = geo->rotation & 1U ? geo->height : geo->width;
    uint32_t ph = geo->rotation & 1U ? geo->width : geo->height;
    uint32_t a, b;

    switch (geo->rotation)
    {
    case TOUCH_ROTATE_90:
        u = h - 1 - y;
        v = x;
        break;
    case TOUCH_ROTATE_180:
        u = w - 1 - x;
        v = h - 1 - y;
        break;
    case TOUCH_ROTATE_270:
        u = y;
        v = w - 1 - x;
        break;
    default:
        u = x;
        v = y;
        break;
    }
    a = axis_raw(u, truth->x_min, truth->x_max, pw,
                 (truth->flags & TOUCH_PREFS_MIRROR_X) != 0);
    b = axis_raw(v, truth->y_min, truth->y_max, ph,
                 (truth->flags & TOUCH_PREFS_MIRROR_Y) != 0);
    *raw_x = (truth->flags & TOUCH_PREFS_SWAP_XY) ? b : a;
    *raw_y = (truth->flags & TOUCH_PREFS_SWAP_XY) ? a : b;
}

static void targets(const struct TouchGeometry *geo, int32_t *tx, int32_t *ty)
{
    int32_t w = (int32_t)geo->width, h = (int32_t)geo->height;

    tx[0] = tx[3] = w / 8;
    tx[1] = tx[2] = w - 1 - w / 8;
    ty[0] = ty[1] = h / 8;
    ty[2] = ty[3] = h - 1 - h / 8;
}

/*
 * The user touches each target (plus jitter), the editor gets the raw
 * contacts.  The fit must find the panel's bounds and orientation again,
 * and a touch must then land where the finger is.
 */
static void run_calibration(const struct TouchCal *truth,
                            const struct TouchGeometry *geo, int jitter,
                            int32_t tolerance)
{
    struct TouchCalPoint points[4];
    struct TouchCal fitted;
    int32_t tx[4], ty[4];
    uint32_t w = geo->width, h = geo->height;
    int i;

    targets(geo, tx, ty);
    for (i = 0; i < 4; ++i)
    {
        int32_t jx = (i & 1) ? jitter : -jitter;
        int32_t jy = (i & 2) ? -jitter : jitter;

        points[i].sx = tx[i];
        points[i].sy = ty[i];
        panel_raw(truth, geo, tx[i] + jx, ty[i] + jy, &points[i].rx,
                  &points[i].ry);
    }
    touch_cal_unrotate(points, &w, &h, geo->rotation);
    CHECK(w == (geo->rotation & 1U ? geo->height : geo->width));
    CHECK(h == (geo->rotation & 1U ? geo->width : geo->height));
    CHECK(touch_cal_fit(points, w, h, &fitted) == TOUCH_CAL_OK);
    CHECK(fitted.flags == truth->flags);
    CHECK(close_to((int32_t)fitted.x_min, (int32_t)truth->x_min, tolerance));
    CHECK(close_to((int32_t)fitted.x_max, (int32_t)truth->x_max, tolerance));
    CHECK(close_to((int32_t)fitted.y_min, (int32_t)truth->y_min, tolerance));
    CHECK(close_to((int32_t)fitted.y_max, (int32_t)truth->y_max, tolerance));
    for (i = 0; i < 4; ++i)
    {
        uint32_t rx, ry;
        int16_t x, y;

        panel_raw(truth, geo, tx[i], ty[i], &rx, &ry);
        touch_map(&fitted, geo, rx, ry, &x, &y);
        CHECK(close_to(x, tx[i], tolerance));
        CHECK(close_to(y, ty[i], tolerance));
    }
}

/* However the panel is mounted and however the picture is turned on it. */
static void test_every_orientation(void)
{
    struct TouchGeometry geo = {0};
    struct TouchCal truth = {30, 4000, 60, 3900, 0};

    for (geo.rotation = 0; geo.rotation < 4; ++geo.rotation)
        for (truth.flags = 0; truth.flags < 8; ++truth.flags)
        {
            geo.width = geo.rotation & 1U ? 600 : 1024;
            geo.height = geo.rotation & 1U ? 1024 : 600;
            run_calibration(&truth, &geo, 0, 8);
        }
}

static void test_map_directions(void)
{
    struct TouchCal cal = {0, 999, 0, 499, 0};
    struct TouchGeometry geo = {1000, 500, TOUCH_ROTATE_0};
    int16_t x, y;

    /* The panel's top right corner in every rotation. */
    touch_map(&cal, &geo, 999, 0, &x, &y);
    CHECK(x == 999 && y == 0);
    geo.rotation = TOUCH_ROTATE_180;
    touch_map(&cal, &geo, 999, 0, &x, &y);
    CHECK(x == 0 && y == 499);
    geo.width = 500;
    geo.height = 1000;
    geo.rotation = TOUCH_ROTATE_90;
    touch_map(&cal, &geo, 999, 0, &x, &y);
    CHECK(x == 0 && y == 0);
    geo.rotation = TOUCH_ROTATE_270;
    touch_map(&cal, &geo, 999, 0, &x, &y);
    CHECK(x == 499 && y == 999);
}

static void test_fit_recovers_calibration(void)
{
    static const struct TouchGeometry small = {1024, 600, TOUCH_ROTATE_0};
    static const struct TouchGeometry large = {1280, 800, TOUCH_ROTATE_0};
    /* A controller that reports panel pixels, and one with its own range. */
    struct TouchCal pixels = {10, 1023, 16, 599, 0};
    struct TouchCal own = {30, 1610, 20, 860, TOUCH_PREFS_MIRROR_Y};

    run_calibration(&pixels, &small, 0, 2);
    run_calibration(&pixels, &small, 2, 4);
    run_calibration(&own, &large, 0, 3);
    run_calibration(&own, &large, 3, 8);
}

/* One that uses all 16 bits, touched a little too far outside. */
static void test_fit_at_the_end_of_the_range(void)
{
    static const struct TouchGeometry geo = {1024, 600, TOUCH_ROTATE_0};
    struct TouchCal full = {0, 65535, 0, 65535, 0};

    run_calibration(&full, &geo, 0, 150);
    run_calibration(&full, &geo, 3, 600);
    run_calibration(&full, &geo, -3, 600);
}

static void test_coordinates(void)
{
    uint32_t raw;
    int16_t previous_x = 0, previous_y = 799;

    CHECK(touch_coordinate(16, 16, 1638, 1280, 0) == 0);
    CHECK(touch_coordinate(1638, 16, 1638, 1280, 0) == 1279);
    CHECK(touch_coordinate(15, 15, 874, 800, 1) == 799);
    CHECK(touch_coordinate(874, 15, 874, 800, 1) == 0);
    CHECK(touch_coordinate(0, 15, 874, 800, 1) == 799);
    CHECK(touch_coordinate(UINT32_MAX, 15, 874, 800, 1) == 0);
    CHECK(touch_coordinate(UINT32_MAX, 0, 65535, 32768, 0) == 32767);
    CHECK(touch_coordinate(12, 16, 16, 800, 0) == 0);
    CHECK(touch_coordinate(12, 16, 15, 800, 0) == 0);
    CHECK(touch_coordinate(12, 0, 15, 0, 0) == 0);
    CHECK(touch_coordinate(12, 0, 15, 65535, 0) == 0);
    CHECK(touch_coordinate(12, 0, 65536, 800, 0) == 0);
    CHECK(touch_coordinate(12, 0, 15, 1, 1) == 0);
    for (raw = 0; raw < 1800; ++raw)
    {
        int16_t x = touch_coordinate(raw, 16, 1638, 1280, 0);
        int16_t y = touch_coordinate(raw, 15, 874, 800, 1);

        CHECK(x >= previous_x && x <= 1279);
        CHECK(y <= previous_y && y >= 0);
        previous_x = x;
        previous_y = y;
    }
}

static void test_density(void)
{
    struct TouchGeometry geo = {1024, 600, TOUCH_ROTATE_0};

    CHECK(touch_density_scale(&geo, 0, 0) == TOUCH_SCALE_ONE);
    /* 1024 pixels on 162.56 mm are 160 dpi. */
    CHECK(close_to((int32_t)touch_density_scale(&geo, 163, 95), 256, 2));
    geo.width = 3840;
    geo.height = 2160;
    CHECK(close_to((int32_t)touch_density_scale(&geo, 305, 172), 511, 3));
    /* Turned, the picture's width is the panel's height. */
    geo.width = 2160;
    geo.height = 3840;
    geo.rotation = TOUCH_ROTATE_90;
    CHECK(close_to((int32_t)touch_density_scale(&geo, 305, 172), 511, 3));
    CHECK(touch_density_scale(&geo, 1, 1) == 8 * TOUCH_SCALE_ONE);
    CHECK(touch_density_scale(&geo, 9999, 9999) == TOUCH_SCALE_ONE / 4);
}

static void test_fit_rejects_bad_input(void)
{
    struct TouchCalPoint same[4] =
    {
        {128, 75, 500, 300}, {895, 75, 501, 300},
        {895, 524, 500, 301}, {128, 524, 500, 300}
    };
    /* Only the top two exchanged: no orientation explains it. (Top right
       and bottom left exchanged would be a valid swap of the axes.) */
    struct TouchCalPoint crossed[4] =
    {
        {128, 75, 906, 82}, {895, 75, 138, 82},
        {895, 524, 906, 527}, {128, 524, 138, 527}
    };
    struct TouchCal out = {1, 2, 3, 4, 5};

    CHECK(touch_cal_fit(same, 1024, 600, &out) == TOUCH_CAL_AXES
          || touch_cal_fit(same, 1024, 600, &out) == TOUCH_CAL_SPREAD);
    CHECK(touch_cal_fit(crossed, 1024, 600, &out) == TOUCH_CAL_AXES);
    CHECK(out.x_min == 1 && out.flags == 5);
}

int main(void)
{
    test_coordinates();
    test_map_directions();
    test_every_orientation();
    test_fit_recovers_calibration();
    test_fit_at_the_end_of_the_range();
    test_fit_rejects_bad_input();
    test_density();
    printf("calib_test: %u checks passed\n", checks);
    return EXIT_SUCCESS;
}
