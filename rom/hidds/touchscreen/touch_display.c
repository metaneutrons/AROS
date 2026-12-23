/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: touchscreen.hidd: which display is behind the touch surface, how
          large its picture is, and how the pointer gets there.
*/

#include <devices/input.h>
#include <devices/inputevent.h>
#include <exec/io.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <intuition/intuitionbase.h>
#include <intuition/monitorclass.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/input.h>
#include <proto/intuition.h>

#include "touch_monitor.h"
#include "touchscreen_intern.h"

void touch_display_close(struct TouchData *data, struct TouchDisplay *d)
{
    struct ExecBase *SysBase = data->tsd->cs_SysBase;

    if (d->input_open)
        CloseDevice((struct IORequest *)d->io);
    if (d->io)
        DeleteIORequest((struct IORequest *)d->io);
    if (d->port)
        DeleteMsgPort(d->port);
    if (d->GfxBase)
        CloseLibrary((struct Library *)d->GfxBase);
    if (d->IntuitionBase)
        CloseLibrary((struct Library *)d->IntuitionBase);
    *d = (struct TouchDisplay){0};
}

static BOOL display_input(struct TouchData *data, struct TouchDisplay *d)
{
    struct ExecBase *SysBase = data->tsd->cs_SysBase;

    if (!d->port)
        d->port = CreateMsgPort();
    if (d->port && !d->io)
        d->io = (struct IOStdReq *)CreateIORequest(d->port, sizeof(*d->io));
    if (d->io && !d->input_open)
        d->input_open = !OpenDevice("input.device", 0,
                                    (struct IORequest *)d->io, 0);
    return d->input_open;
}

/* What Intuition clips the pointer to on this monitor.  An older one does
   not know the method or answers with less than a pixel; then the mode has
   to do. */
static BOOL display_size(struct TouchDisplay *d, Object *monitor, ULONG mode,
                         ULONG *width, ULONG *height)
{
    struct GfxBase *GfxBase = d->GfxBase;
    struct Rectangle bounds = {0, 0, 0, 0};
    struct msGetDisplayBounds msg =
    {
        .MethodID = MM_GetDisplayBounds,
        .Bounds   = &bounds
    };
    struct DimensionInfo dims;

    if (monitor)
        touch_monitor_do(monitor, &msg);
    if ((bounds.MaxX <= bounds.MinX || bounds.MaxY <= bounds.MinY)
        && mode != (ULONG)INVALID_ID
        && GetDisplayInfoData(NULL, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS,
                              mode))
        bounds = dims.Nominal;
    if (bounds.MaxX <= bounds.MinX || bounds.MaxY <= bounds.MinY)
        return FALSE;
    *width = (LONG)bounds.MaxX - bounds.MinX + 1;
    *height = (LONG)bounds.MaxY - bounds.MinY + 1;
    return TRUE;
}

/*
 * Called when a contact starts, which picks up a new mode, screen or
 * monitor at the next touch.  A monitor that is not there counts as none
 * given, so that a panel does not go dead with the display it had before.
 */
ULONG touch_display_find(struct TouchData *data, struct TouchDisplay *d,
                         const char *name, ULONG *width, ULONG *height)
{
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    struct IntuitionBase *IntuitionBase;
    struct GfxBase *GfxBase;
    Object **monitors, *wanted, *monitor = NULL;
    ULONG count, lock, mode = INVALID_ID, result = TOUCH_DISPLAY_UNKNOWN;
    struct Screen *screen;

    d->screen = NULL;
    if (!d->IntuitionBase)
        d->IntuitionBase = (struct IntuitionBase *)
            OpenLibrary("intuition.library", 36);
    if (!d->GfxBase)
        d->GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 36);
    IntuitionBase = d->IntuitionBase;
    GfxBase = d->GfxBase;
    if (!IntuitionBase || !GfxBase)
        return result;

    monitors = GetMonitorList(NULL);
    count = touch_monitor_count(monitors);
    wanted = name[0] ? touch_monitor_find(IntuitionBase, monitors, name)
                     : NULL;

    lock = LockIBase(0);
    for (screen = IntuitionBase->FirstScreen; screen;
         screen = screen->NextScreen)
    {
        mode = GetVPModeID(&screen->ViewPort);
        monitor = count == 1 ? monitors[0]
                             : touch_monitor_of_mode(IntuitionBase, mode);
        if (!wanted || monitor == wanted)
            break;
    }
    if (screen && display_size(d, monitor, mode, width, height))
    {
        result = TOUCH_DISPLAY_FOUND;
        /* Positions count on the monitor that has the pointer. */
        if (count > 1)
            d->screen = screen;
    }
    else if (wanted && !screen)
        result = TOUCH_DISPLAY_EMPTY;
    UnlockIBase(lock);

    if (monitors)
        FreeMonitorList(monitors);
    return result;
}

/*
 * Moves the pointer to x, y of the display that d->screen is on.  A mouse
 * event cannot say which display it means, this event can.  It has gone
 * through the input handlers when this returns, so what follows is about
 * the new display.
 */
void touch_display_enter(struct TouchData *data, struct TouchDisplay *d,
                         WORD x, WORD y)
{
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    struct IntuitionBase *IntuitionBase = d->IntuitionBase;
    struct IEPointerPixel pixel;
    struct InputEvent event = {0};
    struct Device *InputBase;
    struct Screen *screen;
    ULONG lock;

    if (!d->screen || !display_input(data, d))
        return;
    /* It was there when the contact started; look again right before. */
    lock = LockIBase(0);
    for (screen = IntuitionBase->FirstScreen; screen && screen != d->screen;
         screen = screen->NextScreen)
        ;
    if (screen)
    {
        pixel.iepp_Screen = screen;
        pixel.iepp_Position.X = x - screen->LeftEdge;
        pixel.iepp_Position.Y = y - screen->TopEdge;
    }
    UnlockIBase(lock);
    d->screen = NULL;
    if (!screen)
        return;

    InputBase = d->io->io_Device;
    event.ie_Class = IECLASS_NEWPOINTERPOS;
    event.ie_SubClass = IESUBCLASS_PIXEL;
    event.ie_Code = IECODE_NOBUTTON;
    event.ie_Qualifier = PeekQualifier();
    event.ie_EventAddress = &pixel;
    d->io->io_Command = IND_WRITEEVENT;
    d->io->io_Flags = 0;
    d->io->io_Data = &event;
    d->io->io_Length = sizeof(event);
    DoIO((struct IORequest *)d->io);
}
