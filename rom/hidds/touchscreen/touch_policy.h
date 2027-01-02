/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/*
 * Touch to mouse: the gesture rules, independent of the controller and of
 * AROS.  They depend on time and never on how often they are called, so a
 * controller that reports only changes behaves like one that is polled:
 * the caller steps the rules for every report, and once more when
 * touch_policy_deadline() says a rule falls due without one.
 */
#ifndef TOUCHSCREEN_POLICY_H
#define TOUCHSCREEN_POLICY_H

#include <stdint.h>

/* Default parameters; the preferences replace them at runtime. */
#define TOUCH_HOLD_MS 400U
#define TOUCH_SLOP_PX 8
/* A held button is released once the surface was empty for this long: one
   empty report from a noisy controller must not end a drag. */
#define TOUCH_RELEASE_MS 40U
/* Tap, then touch again within this time and radius: the second contact
   holds the left button (double-tap-and-drag, e.g. to drag a selection). */
#define TOUCH_TAPDRAG_MS 350U
#define TOUCH_TAPDRAG_PX 32

/* The unit of the pixel scale: 256 is one to one. */
#define TOUCH_SCALE_ONE 256U

enum TouchMode { TOUCH_TAP, TOUCH_DIRECT };
enum TouchAction { TOUCH_MOTION, TOUCH_PRESS, TOUCH_RELEASE };
enum TouchButton { TOUCH_NONE, TOUCH_LEFT, TOUCH_RIGHT };

/* The tunable part of the policy, so a preferences editor can change it
   without rebuilding the HIDD.  tapdrag_ms 0 disables double-tap-and-drag;
   two_finger_right 0 treats extra fingers as the first one.  The distances
   are pixels of a 160 dpi display; the scale adapts them to denser ones. */
struct TouchParams
{
    uint32_t hold_ms, release_ms, tapdrag_ms;
    int32_t slop_px, tapdrag_px;
    unsigned int two_finger_right;
};

struct TouchPolicy
{
    struct TouchParams params;
    uint32_t started_ms, lifted_ms, tap_ms;
    int32_t slop, tapdrag_radius;           /* params in display pixels */
    int16_t origin_x, origin_y, x, y, tap_x, tap_y;
    unsigned int mode, active, moved, button, lifted;
    unsigned int tap_valid, tapdrag, scale;
    struct TouchParams pending;
    unsigned int have_pending, pending_mode, have_pending_mode;
};

typedef void (*TouchEmit)(void *context, unsigned int action,
                           unsigned int button, int16_t x, int16_t y);

void touch_params_default(struct TouchParams *params);
/* Resets the policy to idle with the default parameters. */
void touch_policy_init(struct TouchPolicy *policy, unsigned int mode);
/* These three take effect at the next contact; a gesture in progress keeps
   its own.  scale is in units of 1/TOUCH_SCALE_ONE. */
void touch_policy_set_params(struct TouchPolicy *policy,
                               const struct TouchParams *params);
void touch_policy_set_mode(struct TouchPolicy *policy, unsigned int mode);
void touch_policy_set_scale(struct TouchPolicy *policy, unsigned int scale);
/* The surface has this many contacts, the leading one at x, y. */
void touch_policy_step(struct TouchPolicy *policy, unsigned int contacts,
                         int16_t x, int16_t y, uint32_t now_ms,
                         TouchEmit emit, void *context);
/* The contacts certainly ended: finish the gesture without waiting for
   release_ms.  A short one is still a tap. */
void touch_policy_lift(struct TouchPolicy *policy, uint32_t now_ms,
                         TouchEmit emit, void *context);
/* Errors and shutdown release a held button without synthesizing a tap. */
void touch_policy_cancel(struct TouchPolicy *policy,
                           TouchEmit emit, void *context);
/* Is a rule waiting for time to pass?  Then *wait_ms is how long, 0 if it
   is due, and the policy wants a step with unchanged contacts by then. */
int touch_policy_deadline(const struct TouchPolicy *policy, uint32_t now_ms,
                            uint32_t *wait_ms);

#endif
