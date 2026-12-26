/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Touchscreen: the four-target calibration window.
*/

#include <graphics/modeid.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/monitorclass.h>
#include <proto/alib.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

#include <string.h>

#include "touchscreen.h"

#define TARGET_ARM 16
#define TARGET_BOX 5

static void draw_target(struct RastPort *rp, LONG x, LONG y, ULONG pen)
{
    SetAPen(rp, pen);
    Move(rp, x - TARGET_ARM, y);
    Draw(rp, x + TARGET_ARM, y);
    Move(rp, x, y - TARGET_ARM);
    Draw(rp, x, y + TARGET_ARM);
    Move(rp, x - TARGET_BOX, y - TARGET_BOX);
    Draw(rp, x + TARGET_BOX, y - TARGET_BOX);
    Draw(rp, x + TARGET_BOX, y + TARGET_BOX);
    Draw(rp, x - TARGET_BOX, y + TARGET_BOX);
    Draw(rp, x - TARGET_BOX, y - TARGET_BOX);
}

static void draw_line(struct RastPort *rp, LONG width, LONG y,
                      const char *text)
{
    CONST_STRPTR label = (CONST_STRPTR)text;
    LONG length = strlen(text);

    Move(rp, (width - TextLength(rp, label, length)) / 2, y);
    Text(rp, label, length);
}

static void draw_step(struct Window *win, const UWORD *pens,
                      const LONG *tx, const LONG *ty, int step)
{
    static const char *const lines[4] =
    {
        "Touch the centre of the cross, top left (1 of 4).",
        "Top right (2 of 4).",
        "Bottom right (3 of 4).",
        "Bottom left (4 of 4)."
    };
    struct RastPort *rp = win->RPort;
    LONG mid = win->Height / 2;
    LONG line = rp->TxHeight + 4;
    int i;

    SetAPen(rp, pens[BACKGROUNDPEN]);
    RectFill(rp, 0, 0, win->Width - 1, win->Height - 1);
    SetAPen(rp, pens[TEXTPEN]);
    SetDrMd(rp, JAM1);
    draw_line(rp, win->Width, mid - line, "Touchscreen calibration");
    draw_line(rp, win->Width, mid + rp->TxBaseline - rp->TxHeight / 2,
              lines[step]);
    draw_line(rp, win->Width, mid + line, "Press Esc to cancel.");
    for (i = 0; i < step; ++i)
        draw_target(win->RPort, tx[i], ty[i], pens[SHADOWPEN]);
    draw_target(win->RPort, tx[step], ty[step], pens[TEXTPEN]);
}

/* The picture under the touch surface, as the driver maps to it. */
static BOOL picture(const char *name, ULONG *width, ULONG *height,
                    ULONG *rotation)
{
    IPTR w = 0, h = 0, turned = 0;

    if (!driver_get(name, aHidd_TouchScreen_Width, &w)
        || !driver_get(name, aHidd_TouchScreen_Height, &h)
        || !driver_get(name, aHidd_TouchScreen_Rotation, &turned))
        return FALSE;
    *width = (ULONG)w;
    *height = (ULONG)h;
    *rotation = (ULONG)turned;
    return w >= 2 && h >= 2;
}

static BOOL same_contact(const struct HIDD_TouchContact *a,
                         const struct HIDD_TouchContact *b)
{
    return a->x == b->x && a->y == b->y && a->id == b->id;
}

/* The mode of the frontmost screen on the touchscreen's monitor, INVALID_ID
   if there is none.  *here: that is where screen is, too. */
static ULONG panel_mode(const char *name, struct Screen *screen, BOOL *here)
{
    char wanted[TOUCH_MONITOR_MAX] = "";
    Object **list, *monitor, *shown = NULL;
    ULONG mode = INVALID_ID, lock;
    struct Screen *front;

    *here = TRUE;
    driver_get(name, aHidd_TouchScreen_Monitor, wanted);
    list = GetMonitorList(NULL);
    monitor = wanted[0] ? touch_monitor_find(IntuitionBase, list, wanted)
                        : NULL;
    /* Only one there is, or the driver takes the frontmost screen's. */
    lock = LockIBase(0);
    for (front = IntuitionBase->FirstScreen; front; front = front->NextScreen)
    {
        mode = GetVPModeID(&front->ViewPort);
        shown = touch_monitor_of_mode(IntuitionBase, mode);
        if (!monitor || shown == monitor)
            break;
    }
    if (!front)
        mode = INVALID_ID;
    else if (touch_monitor_count(list) > 1)
        *here = shown == touch_monitor_of_mode(IntuitionBase,
                                       GetVPModeID(&screen->ViewPort));
    UnlockIBase(lock);
    if (list)
        FreeMonitorList(list);
    return mode;
}

/* Where the pointer is when it is at x, y of the screen. */
static void to_display(struct Screen *screen, LONG x, LONG y, int32_t *dx,
                       int32_t *dy)
{
    Object *monitor = touch_monitor_of_mode(IntuitionBase,
                                        GetVPModeID(&screen->ViewPort));
    UWORD px = x + screen->LeftEdge, py = y + screen->TopEdge;
    struct msScreenToDisplayCoords msg =
    {
        .MethodID = MM_ScreenToDisplayCoords,
        .Screen   = screen,
        .ScrX     = px,
        .ScrY     = py,
        .DispX    = &px,
        .DispY    = &py
    };

    if (monitor)
        DoMethodA(monitor, (Msg)&msg);
    /* A screen may begin left of the display or above it. */
    *dx = (WORD)px;
    *dy = (WORD)py;
}

static int calibrate_on(struct Screen *screen, const char *name,
                        struct TouchCal *result)
{
    struct TouchCalPoint points[4];
    struct Window *win;
    struct DrawInfo *dri;
    LONG tx[4], ty[4];
    LONG inset_x, inset_y, sw, sh;
    struct HIDD_TouchContact before = {0};
    int step = 0, outcome = CALIBRATE_CANCELLED, i;
    BOOL done = FALSE;

    if (!screen || !driver_get(name, aHidd_TouchScreen_LastContact, &before))
        return CALIBRATE_CANCELLED;
    sw = screen->Width;
    sh = screen->Height;
    win = OpenWindowTags(NULL,
                         WA_CustomScreen, (IPTR)screen,
                         WA_Left, 0,
                         WA_Top, 0,
                         WA_Width, sw,
                         WA_Height, sh,
                         WA_Borderless, TRUE,
                         WA_Activate, TRUE,
                         WA_RMBTrap, TRUE,
                         WA_NoCareRefresh, TRUE,
                         WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_VANILLAKEY,
                         TAG_DONE);
    if (!win)
        return CALIBRATE_CANCELLED;
    dri = GetScreenDrawInfo(screen);
    if (!dri)
    {
        CloseWindow(win);
        return CALIBRATE_CANCELLED;
    }

    /* An eighth in from each edge, where the panel is still linear. */
    inset_x = sw / 8;
    inset_y = sh / 8;
    tx[0] = tx[3] = inset_x;
    tx[1] = tx[2] = sw - 1 - inset_x;
    ty[0] = ty[1] = inset_y;
    ty[2] = ty[3] = sh - 1 - inset_y;
    draw_step(win, dri->dri_Pens, tx, ty, step);
    while (!done)
    {
        struct IntuiMessage *msg;

        WaitPort(win->UserPort);
        while (!done && (msg = (struct IntuiMessage *)GetMsg(win->UserPort)))
        {
            /* The message is gone once replied: keep a copy. */
            struct IntuiMessage im = *msg;

            ReplyMsg(&msg->ExecMessage);
            if (im.Class == IDCMP_VANILLAKEY && im.Code == 27)
                done = TRUE;
            else if (im.Class == IDCMP_MOUSEBUTTONS && im.Code == SELECTDOWN)
            {
                struct HIDD_TouchContact contact = {0};
                ULONG width, height, rotation;

                /* The raw contact, whatever the calibration made of it.
                   Two touches never repeat it exactly; if nothing changed,
                   it was the mouse. */
                if (!driver_get(name, aHidd_TouchScreen_LastContact,
                                &contact)
                    || same_contact(&contact, &before))
                {
                    outcome = CALIBRATE_NO_TOUCH;
                    done = TRUE;
                    break;
                }
                before = contact;
                points[step].rx = contact.x;
                points[step].ry = contact.y;
                if (++step == 4)
                {
                    done = TRUE;
                    /* The driver maps to the display, whose pixels need
                       not be the screen's. */
                    if (!picture(name, &width, &height, &rotation))
                        break;
                    for (i = 0; i < 4; ++i)
                        to_display(screen, tx[i], ty[i], &points[i].sx,
                                   &points[i].sy);
                    touch_cal_unrotate(points, &width, &height, rotation);
                    outcome = touch_cal_fit(points, width, height, result);
                }
                else
                    draw_step(win, dri->dri_Pens, tx, ty, step);
            }
        }
    }

    FreeScreenDrawInfo(screen, dri);
    CloseWindow(win);
    return outcome;
}

int Touch_Calibrate(struct Screen *screen, const char *name,
                    struct TouchCal *result)
{
    static UWORD pens[] = {(UWORD)~0};
    struct Screen *own;
    BOOL here;
    ULONG mode;
    int outcome;

    if (!screen)
        return CALIBRATE_CANCELLED;
    mode = panel_mode(name, screen, &here);
    if (mode == (ULONG)INVALID_ID)
        return CALIBRATE_NO_SCREEN;
    if (here)
        return calibrate_on(screen, name, result);
    own = OpenScreenTags(NULL,
                         SA_DisplayID, mode,
                         SA_Type, CUSTOMSCREEN,
                         SA_Title, (IPTR)"Touchscreen calibration",
                         SA_ShowTitle, FALSE,
                         SA_Quiet, TRUE,
                         SA_Pens, (IPTR)pens,
                         TAG_DONE);
    if (!own)
        return CALIBRATE_NO_SCREEN;
    outcome = calibrate_on(own, name, result);
    CloseScreen(own);
    return outcome;
}
