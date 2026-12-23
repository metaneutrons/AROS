/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Internals of touchscreen.hidd.
*/

#ifndef TOUCHSCREEN_INTERN_H
#define TOUCHSCREEN_INTERN_H

#include <dos/bptr.h>
#include <dos/notify.h>
#include <exec/libraries.h>
#include <exec/semaphores.h>
#include <exec/tasks.h>
#include <hidd/input.h>
#include <hidd/mouse.h>
#include <hidd/touchscreen.h>
#include <oop/oop.h>

#include "touch_input.h"
#include "touch_prefs.h"

/* Routine diagnostics are opt-in; failures and warnings are always logged.
   The arguments are compiled either way. */
#ifndef TOUCHSCREEN_DIAGNOSTICS
#define TOUCHSCREEN_DIAGNOSTICS 0
#endif
#define TOUCH_DIAG(...) \
    do { if (TOUCHSCREEN_DIAGNOSTICS) bug(__VA_ARGS__); } while (0)

/*
 * What can change while the driver runs.  Set and the worker's file part
 * (touch_files.c) write it under `lock` and bump `generation`; the worker
 * copies it when the generation moved, so a change applies at its next
 * round (gesture rules, size and rotation at the next contact).
 */
struct TouchSettings
{
    struct TouchCal calibration;
    struct TouchParams params;
    unsigned int mode;              /* TOUCH_TAP or TOUCH_DIRECT */
    ULONG width, height;            /* 0: follow the display */
    ULONG rotation;
    char monitor[TOUCH_MONITOR_MAX];    /* "": that of the frontmost screen */
};

struct TouchStaticData
{
    struct ExecBase *cs_SysBase;
    struct Library  *cs_OOPBase;
    struct Library  *cs_UtilityBase;
    BPTR             cs_SegList;
    OOP_Class       *touchClass;

    OOP_AttrBase     hiddInputAB;
    OOP_AttrBase     hiddMouseAB;
    OOP_AttrBase     hiddTouchScreenAB;
    OOP_AttrBase     hiddTouchControllerAB;

    /* Guards the hand-over between Dispose and the workers. It is here and
       not in the driver object because the worker's last act is to let go
       of it, when the object may be gone. */
    struct SignalSemaphore worker_lock;
};

struct TouchBase
{
    struct Library         lib;
    struct TouchStaticData tsd;
};

#define TOUCH_NAME_MAX 32

/* One driver object: one controller, one touch surface. */
struct TouchData
{
    struct TouchStaticData *tsd;
    InputIrqCallBack_t      callback;
    APTR                    callbackdata;

    OOP_Object             *controller;
    char                    name[TOUCH_NAME_MAX];
    ULONG                   panel_width, panel_height;  /* mm or 0 */

    /* IID_Hidd_TouchController methods: the interface exists only once a
       controller class is registered, so New looks them up. */
    OOP_MethodID            midStart;
    OOP_MethodID            midStop;
    OOP_MethodID            midReadFrame;

    struct SignalSemaphore  lock;           /* the next eight */
    struct TouchSettings    settings;
    struct TouchCal         default_cal;    /* x_max 0: not known yet */
    BOOL                    cal_set;        /* by Set, before that */
    char                    default_monitor[TOUCH_MONITOR_MAX];
    BOOL                    monitor_set;    /* like cal_set */
    ULONG                   width, height;  /* in effect */
    struct HIDD_TouchContact last_contact;
    volatile ULONG          generation;

    /* The worker (touch_worker.c): a process, started by a short-lived
       task once dos.library exists. `worker` is whichever of the two runs
       and `waiter` the task in Dispose; both under tsd->worker_lock. */
    struct Task            *worker;
    struct Task            *waiter;
    volatile BOOL           running;
    struct Task * volatile  notify_task;
    ULONG                   notify_mask;
    volatile BOOL           notified;       /* since the last start */
};

/* The worker's DOS side (touch_files.c). */
struct TouchFiles
{
    struct DosLibrary      *DOSBase;
    char                   *buf;
    struct NotifyRequest    notify;
    BYTE                    notify_signal;
    BOOL                    notifying;
    BOOL                    pending;        /* a change waits to settle */
    BOOL                    applied;        /* the file was read once */
    UWORD                   state;
    ULONG                   due;            /* when to go on, in ms */
};

#define TSD(cl) (&((struct TouchBase *)(cl)->UserData)->tsd)

#undef HiddInputAB
#define HiddInputAB (TSD(cl)->hiddInputAB)
#undef HiddMouseAB
#define HiddMouseAB (TSD(cl)->hiddMouseAB)
#undef HiddTouchScreenAttrBase
#define HiddTouchScreenAttrBase (TSD(cl)->hiddTouchScreenAB)
#undef HiddTouchControllerAttrBase
#define HiddTouchControllerAttrBase (TSD(cl)->hiddTouchControllerAB)

BOOL Touch_StartWorker(struct TouchData *data);
void Touch_StopWorker(struct TouchData *data);

/* The worker's way to the display (touch_display.c). All 0 at first. */
struct TouchDisplay
{
    struct IntuitionBase   *IntuitionBase;
    struct GfxBase         *GfxBase;
    struct MsgPort         *port;
    struct IOStdReq        *io;
    BOOL                    input_open;
    /* The pointer has to be sent to the display of this screen before the
       next event; NULL if there is only one display. */
    struct Screen          *screen;
};

enum
{
    TOUCH_DISPLAY_UNKNOWN,      /* no screen is open yet */
    TOUCH_DISPLAY_FOUND,
    TOUCH_DISPLAY_EMPTY         /* the monitor shows no screen */
};

/* name is that of a monitor (touch_monitor.h) or "" for the one with the
   frontmost screen. */
ULONG touch_display_find(struct TouchData *data, struct TouchDisplay *d,
                         const char *name, ULONG *width, ULONG *height);
void touch_display_enter(struct TouchData *data, struct TouchDisplay *d,
                         WORD x, WORD y);
void touch_display_close(struct TouchData *data, struct TouchDisplay *d);

#define TOUCH_FOREVER (~(ULONG)0)

BOOL touch_files_open(struct TouchData *data, struct TouchFiles *f);
void touch_files_close(struct TouchData *data, struct TouchFiles *f);
/* Goes on with what is due at now (ms); signals are those that arrived.
   Returns how long it needs no call unless notify_signal arrives. */
ULONG touch_files_poll(struct TouchData *data, struct TouchFiles *f,
                       ULONG now, ULONG signals);

#endif /* TOUCHSCREEN_INTERN_H */
