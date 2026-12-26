/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: touchscreen.hidd: the worker, a process that reads the controller
          and does the driver's file work (touch_files.c), and the task that
          starts it once dos.library exists.
*/

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/oop.h>
#include <proto/timer.h>

#include "touchscreen_intern.h"

#define TOUCH_START_RETRY_MS   1000UL
/* A controller that never worked is given up after this many attempts. */
#define TOUCH_START_ATTEMPTS   5U
/* One that did work is started again after this many errors in a row; until
   a read succeeds again, with pauses that double up to the longest one. */
#define TOUCH_RECOVERY_ERRORS  3U
#define TOUCH_RECOVERY_MAX_MS  30000UL
/* Longest pause after an error. */
#define TOUCH_ERROR_WAIT_MS    50UL
/* Reports read in one go before the rest of the loop gets its turn. */
#define TOUCH_BURST            32U
/* How often the starter looks for dos.library during boot. */
#define TOUCH_DOS_WAIT_MS      200UL

#undef OOPBase
#define OOPBase data->tsd->cs_OOPBase

struct TouchTimer
{
    struct MsgPort     *port;
    struct timerequest *io;
    BOOL                open;
};

struct TouchWorker
{
    struct TouchData   *data;
    struct TouchTimer   timer;
    struct TouchFiles   files;
    BOOL                files_open;
    struct TouchDisplay display;
    BOOL                ignored;        /* a touch with nothing behind it */
    BOOL                started;        /* Stop is due */
    ULONG               backoff_ms;     /* before the next start */
    BOOL                notified;       /* as worker_refresh last saw it */
    struct TouchInput   input;
    struct TouchSettings settings;      /* the worker's copy */
    ULONG               generation;     /* of that copy */
    BYTE                notify_signal;
    ULONG               poll_ms;        /* 0: the controller notifies */
    ULONG               errors;         /* in a row */
    const struct HIDD_TouchFrame *frame;    /* being worked on */
    const struct TouchReport *report;       /* made of it */
    ULONG               events;
};

static BOOL touch_timer_open(struct ExecBase *SysBase, struct TouchTimer *t)
{
    t->open = FALSE;
    t->io = NULL;
    t->port = CreateMsgPort();
    if (t->port)
        t->io = (struct timerequest *)CreateIORequest(t->port,
                                                      sizeof(*t->io));
    if (t->io && !OpenDevice(TIMERNAME, UNIT_VBLANK, &t->io->tr_node, 0))
        t->open = TRUE;
    return t->open;
}

static void touch_timer_close(struct ExecBase *SysBase, struct TouchTimer *t)
{
    if (t->open)
        CloseDevice(&t->io->tr_node);
    if (t->io)
        DeleteIORequest(&t->io->tr_node);
    if (t->port)
        DeleteMsgPort(t->port);
}

/* Sleeps until one of the signals arrives or ms have passed; returns the
   signals that arrived. */
static ULONG touch_sleep(struct ExecBase *SysBase, struct TouchTimer *t,
                         ULONG ms, ULONG signals)
{
    ULONG mask = 1UL << t->port->mp_SigBit, got;

    if (ms == TOUCH_FOREVER)
        return Wait(signals);
    t->io->tr_node.io_Command = TR_ADDREQUEST;
    t->io->tr_time.tv_secs = ms / 1000UL;
    t->io->tr_time.tv_micro = (ms % 1000UL) * 1000UL;
    SendIO(&t->io->tr_node);
    got = Wait(mask | signals);
    if (!CheckIO(&t->io->tr_node))
        AbortIO(&t->io->tr_node);
    WaitIO(&t->io->tr_node);
    SetSignal(0, mask);
    return got & signals;
}

static ULONG touch_min(ULONG a, ULONG b)
{
    return a < b ? a : b;
}

static ULONG touch_ms(const struct timeval *tv)
{
    return (ULONG)tv->tv_secs * 1000U + (ULONG)tv->tv_micro / 1000U;
}

static ULONG touch_now(struct TouchTimer *t)
{
    struct Device *TimerBase = t->io->tr_node.io_Device;
    struct timeval now;

    GetUpTime(&now);
    return touch_ms(&now);
}

/* A plain C function that the controller calls, from an interrupt too. */
static VOID touch_notify(APTR arg)
{
    struct TouchData *data = arg;
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    struct Task *task = data->notify_task;

    data->notified = TRUE;
    if (task)
        Signal(task, data->notify_mask);
}

static IPTR touch_attr(struct TouchData *data, ULONG idx)
{
    IPTR value = 0;

    OOP_GetAttr(data->controller, data->tsd->hiddTouchControllerAB + idx,
                &value);
    return value;
}

static ULONG touch_start(struct TouchWorker *w)
{
    struct TouchData *data = w->data;
    struct pHidd_TouchController_Start msg;
    ULONG result;

    msg.mID = data->midStart;
    msg.notify = touch_notify;
    msg.notifyData = data;
    data->notified = FALSE;
    result = (ULONG)OOP_DoMethod(data->controller, (OOP_Msg)&msg);
    w->started = result == vHidd_TouchStart_OK;
    return result;
}

static void touch_stop(struct TouchWorker *w)
{
    struct TouchData *data = w->data;
    struct pHidd_TouchController_Stop msg;

    if (!w->started)
        return;
    w->started = FALSE;
    msg.mID = data->midStop;
    OOP_DoMethod(data->controller, (OOP_Msg)&msg);
}

static ULONG touch_read(struct TouchData *data, struct HIDD_TouchFrame *frame)
{
    struct pHidd_TouchController_ReadFrame msg;

    *frame = (struct HIDD_TouchFrame){{0}};
    msg.mID = data->midReadFrame;
    msg.frame = frame;
    return (ULONG)OOP_DoMethod(data->controller, (OOP_Msg)&msg);
}

/* Before the events of a report go out: who gets the button press may ask
   for the contact right away. */
static void worker_keep_contact(struct TouchWorker *w)
{
    struct TouchData *data = w->data;
    struct ExecBase *SysBase = data->tsd->cs_SysBase;

    if (!w->report || !w->input.lead)
        return;
    ObtainSemaphore(&data->lock);
    data->last_contact =
        w->frame->contact[w->input.lead - w->report->contact];
    ReleaseSemaphore(&data->lock);
}

static void touch_emit(void *context, unsigned int action,
                       unsigned int button, int16_t x, int16_t y)
{
    struct TouchWorker *w = context;
    struct TouchData *data = w->data;
    struct pHidd_Mouse_Event event;

    event.type = action == TOUCH_MOTION ? vHidd_Mouse_Motion
               : action == TOUCH_PRESS ? vHidd_Mouse_Press
               : vHidd_Mouse_Release;
    event.button = button == TOUCH_LEFT ? vHidd_Mouse_Button1
                 : button == TOUCH_RIGHT ? vHidd_Mouse_Button2
                 : vHidd_Mouse_NoButton;
    event.x = x;
    event.y = y;
    ++w->events;
    worker_keep_contact(w);
    if (w->display.screen)
        touch_display_enter(data, &w->display, x, y);
    if (action != TOUCH_MOTION)
        TOUCH_DIAG("[Touch] %s: event %lu type %u button %u at %d,%d\n",
                   data->name, (unsigned long)w->events,
                   (unsigned int)event.type, (unsigned int)event.button,
                   (int)x, (int)y);
    data->callback(data->callbackdata, &event);
}

/* Pick up what Set or the preferences changed. */
static void worker_refresh(struct TouchWorker *w)
{
    struct TouchData *data = w->data;
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    ULONG confirm = data->notified ? 0 : w->poll_ms + w->poll_ms / 2;

    if (w->generation == data->generation && w->notified == data->notified)
        return;
    w->notified = data->notified;
    ObtainSemaphoreShared(&data->lock);
    w->settings = data->settings;
    w->generation = data->generation;
    ReleaseSemaphore(&data->lock);

    /* Of a controller that is only polled, the next report has to have a
       chance to say that the finger is still there. */
    if (w->settings.params.release_ms
        && w->settings.params.release_ms < confirm)
        w->settings.params.release_ms = confirm;

    w->input.cal = w->settings.calibration;
    touch_policy_set_params(&w->input.policy, &w->settings.params);
    touch_policy_set_mode(&w->input.policy, w->settings.mode);
    TOUCH_DIAG("[Touch] %s: settings %lu: mode %u, X=%lu..%lu Y=%lu..%lu "
               "flags 0x%lx, rotation %lu, hold %lu ms, slop %ld px\n",
               data->name, (unsigned long)w->generation, w->settings.mode,
               (unsigned long)w->input.cal.x_min,
               (unsigned long)w->input.cal.x_max,
               (unsigned long)w->input.cal.y_min,
               (unsigned long)w->input.cal.y_max,
               (unsigned long)w->input.cal.flags,
               (unsigned long)w->settings.rotation,
               (unsigned long)w->settings.params.hold_ms,
               (long)w->settings.params.slop_px);
}

/* A contact starts: where does the picture lie now?  FALSE if there is
   none that the touch could mean. */
static BOOL worker_geometry(struct TouchWorker *w)
{
    struct TouchData *data = w->data;
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    struct TouchGeometry geo = w->input.geometry;
    ULONG width, height, found;

    found = touch_display_find(data, &w->display, w->settings.monitor, &width,
                               &height);
    if (found == TOUCH_DISPLAY_EMPTY)
        return FALSE;
    if (w->settings.width && w->settings.height)
    {
        geo.width = w->settings.width;
        geo.height = w->settings.height;
    }
    else if (found == TOUCH_DISPLAY_FOUND)
    {
        geo.width = width;
        geo.height = height;
    }
    /* Else no screen is open and the last size stays. */
    geo.rotation = w->settings.rotation;
    if (geo.width == w->input.geometry.width
        && geo.height == w->input.geometry.height
        && geo.rotation == w->input.geometry.rotation)
        return TRUE;
    touch_input_set_geometry(&w->input, &geo,
                             touch_density_scale(&geo, data->panel_width,
                                                 data->panel_height));
    ObtainSemaphore(&data->lock);
    data->width = geo.width;
    data->height = geo.height;
    ReleaseSemaphore(&data->lock);
    TOUCH_DIAG("[Touch] %s: picture %lux%lu, rotation %u\n", data->name,
               (unsigned long)geo.width, (unsigned long)geo.height,
               geo.rotation);
    return TRUE;
}

static void worker_report(struct TouchWorker *w,
                          const struct HIDD_TouchFrame *frame)
{
    struct TouchReport report;
    ULONG i, now;

    report.count = frame->count < HIDD_TOUCH_MAX_CONTACTS
                 ? frame->count : HIDD_TOUCH_MAX_CONTACTS;
    for (i = 0; i < report.count; ++i)
    {
        const struct HIDD_TouchContact *c = &frame->contact[i];

        report.contact[i].point.id = c->id;
        report.contact[i].point.x = c->x < 65535 ? c->x : 65535;
        report.contact[i].point.y = c->y < 65535 ? c->y : 65535;
        report.contact[i].flags = c->flags & (vHidd_TouchContact_Hover
                                              | vHidd_TouchContact_Rejected);
    }
    if (!report.count)
        w->ignored = FALSE;
    else if (!w->ignored && !w->input.contacts && !w->input.blocked
             && touch_input_idle(&w->input) && !w->input.hovering)
        w->ignored = !worker_geometry(w);
    if (w->ignored)
        return;

    now = touch_now(&w->timer);
    if (frame->time.tv_secs || frame->time.tv_micro)
    {
        ULONG stamp = touch_ms(&frame->time);

        if ((LONG)(stamp - now) < 0)
            now = stamp;
    }
    w->frame = frame;
    w->report = &report;
    touch_input_report(&w->input, &report, now, touch_emit, w);
    worker_keep_contact(w);
    w->frame = NULL;
    w->report = NULL;
}

static void worker_poll_interval(struct TouchWorker *w)
{
    ULONG us = touch_attr(w->data, aoHidd_TouchController_PollInterval);
    ULONG ms = us / 1000UL + (us % 1000UL != 0);

    if (ms != w->poll_ms)
        w->generation = 0;          /* the settings depend on it */
    w->poll_ms = ms;
}

/* What the controller can say only once it runs. */
static BOOL worker_learn(struct TouchWorker *w)
{
    struct TouchData *data = w->data;
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    ULONG raw_w = touch_attr(data, aoHidd_TouchController_RawWidth);
    ULONG raw_h = touch_attr(data, aoHidd_TouchController_RawHeight);
    CONST_STRPTR chip = (CONST_STRPTR)
        touch_attr(data, aoHidd_TouchController_ChipName);
    BOOL usable;

    worker_poll_interval(w);
    w->input.stable_ids =
        touch_attr(data, aoHidd_TouchController_StableIDs) != 0;

    ObtainSemaphore(&data->lock);
    if (!data->default_cal.x_max && raw_w >= 2 && raw_h >= 2
        && raw_w <= 65536 && raw_h <= 65536)
    {
        data->default_cal.x_max = raw_w - 1;
        data->default_cal.y_max = raw_h - 1;
        if (!data->cal_set)
            data->settings.calibration = data->default_cal;
        ++data->generation;
    }
    usable = data->default_cal.x_max != 0;
    ReleaseSemaphore(&data->lock);

    bug("[Touch] %s: %s started, raw %lux%lu, %s\n", data->name,
        chip ? (const char *)chip : "controller", (unsigned long)raw_w,
        (unsigned long)raw_h, w->poll_ms ? "polled" : "event driven");
    if (!usable)
        bug("[Touch] %s: neither a raw range nor a calibration\n",
            data->name);
    return usable;
}

/* Start the controller and keep trying while that makes sense.  FALSE ends
   the worker. */
static BOOL worker_bring_up(struct TouchWorker *w, BOOL first)
{
    struct TouchData *data = w->data;
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    ULONG wait = TOUCH_START_RETRY_MS, failed = 0, missing = 0;

    if (!first)
    {
        if (w->backoff_ms)
            touch_sleep(SysBase, &w->timer, w->backoff_ms, SIGBREAKF_CTRL_C);
        else
            bug("[Touch] %s: starting it again\n", data->name);
        wait = w->backoff_ms ? w->backoff_ms : TOUCH_START_RETRY_MS;
        w->backoff_ms = touch_min(wait * 2, TOUCH_RECOVERY_MAX_MS);
    }
    while (data->running)
    {
        ULONG result = touch_start(w);

        if (result == vHidd_TouchStart_OK)
            return worker_learn(w);
        if (result == vHidd_TouchStart_NotYet)
        {
            if (!missing++)
                bug("[Touch] %s: the controller waits for something it "
                    "needs\n", data->name);
        }
        else
        {
            ++failed;
            if (first || failed == 1)
                bug("[Touch] %s: controller start failed, attempt %lu\n",
                    data->name, (unsigned long)failed);
            if (first && failed >= TOUCH_START_ATTEMPTS)
            {
                bug("[Touch] %s: given up\n", data->name);
                return FALSE;
            }
            if (!first)
            {
                wait = touch_min(wait * 2, TOUCH_RECOVERY_MAX_MS);
                w->backoff_ms = wait;
            }
        }
        touch_sleep(SysBase, &w->timer, wait, SIGBREAKF_CTRL_C);
    }
    return FALSE;
}

/* Everything the controller has, or one look at one that is only polled.
   FALSE ends the worker. */
static BOOL worker_read(struct TouchWorker *w)
{
    struct TouchData *data = w->data;
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    struct HIDD_TouchFrame frame;
    ULONG burst;

    for (burst = 0; burst < TOUCH_BURST; ++burst)
    {
        ULONG result = touch_read(data, &frame);

        if (result == vHidd_TouchRead_Error)
        {
            /* One of them is no reason to end a drag. */
            if (++w->errors == 1 && !w->backoff_ms)
                bug("[Touch] %s: read error\n", data->name);
            if (w->errors < TOUCH_RECOVERY_ERRORS)
                return TRUE;
            touch_input_cancel(&w->input, touch_now(&w->timer), touch_emit,
                               w);
            touch_stop(w);
            w->errors = 0;
            if (!worker_bring_up(w, FALSE))
                return FALSE;
            break;
        }
        w->errors = 0;
        w->backoff_ms = 0;
        if (result == vHidd_TouchRead_Nothing)
            return TRUE;
        worker_report(w, &frame);
        if (w->poll_ms && !data->notified)
            return TRUE;
    }
    /* There may be more: come back at once. */
    Signal(FindTask(NULL), 1UL << w->notify_signal);
    return TRUE;
}

/* After an error the next read comes soon, whatever the interval. */
static ULONG worker_error_wait(ULONG every)
{
    return every ? touch_min(every, TOUCH_ERROR_WAIT_MS)
                 : TOUCH_ERROR_WAIT_MS;
}

static void worker_run(struct TouchWorker *w)
{
    struct TouchData *data = w->data;
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    ULONG notify_mask = 1UL << w->notify_signal;
    ULONG wanted = notify_mask | SIGBREAKF_CTRL_C;
    ULONG got = notify_mask;        /* a report may be waiting already */
    ULONG last_read = touch_now(&w->timer);

    if (w->files_open)
    {
        wanted |= 1UL << w->files.notify_signal;
        w->files.due = last_read;
    }

    while (data->running)
    {
        ULONG now = touch_now(&w->timer);
        ULONG wait = TOUCH_FOREVER, every = w->poll_ms;
        uint32_t due;

        if (w->files_open)
            wait = touch_files_poll(data, &w->files, now, got);
        worker_refresh(w);

        if (w->errors)
            every = worker_error_wait(every);
        if ((got & notify_mask) || (every && now - last_read >= every))
        {
            if (!worker_read(w))
                return;
            worker_poll_interval(w);
            /* From its end: a slow bus must not keep this busy. */
            last_read = touch_now(&w->timer);
            every = w->poll_ms;
            if (w->errors)
                every = worker_error_wait(every);
        }

        /* The gesture rules may wait for time alone. */
        now = touch_now(&w->timer);
        if (touch_policy_deadline(&w->input.policy, now, &due) && !due)
            touch_input_tick(&w->input, now, touch_emit, w);
        if (touch_policy_deadline(&w->input.policy, now, &due))
            wait = touch_min(wait, due ? due : 1);

        if (every)
        {
            ULONG since = now - last_read;

            wait = touch_min(wait, since < every ? every - since : 0);
        }
        got = touch_sleep(SysBase, &w->timer, wait, wanted);
    }
}

AROS_UFH3S(ULONG, Touch_Worker,
           AROS_UFHA(STRPTR, argptr, A0),
           AROS_UFHA(ULONG, argsize, D0),
           AROS_UFHA(struct ExecBase *, SysBase, A6))
{
    AROS_USERFUNC_INIT

    struct Task *self = FindTask(NULL);
    struct TouchData *data = self->tc_UserData;
    struct TouchStaticData *tsd = data->tsd;
    struct TouchWorker *w;

    (void)argptr;
    (void)argsize;
    w = AllocVec(sizeof(*w), MEMF_ANY | MEMF_CLEAR);
    if (w)
    {
        w->data = data;
        touch_input_init(&w->input, FALSE);
        w->notify_signal = AllocSignal(-1);
        if (touch_timer_open(SysBase, &w->timer) && w->notify_signal >= 0)
        {
            w->files_open = touch_files_open(data, &w->files);
            if (!w->files_open)
                bug("[Touch] %s: no preferences\n", data->name);
            data->notify_mask = 1UL << w->notify_signal;
            data->notify_task = self;

            if (worker_bring_up(w, TRUE))
            {
                worker_run(w);
                touch_input_cancel(&w->input, touch_now(&w->timer),
                                   touch_emit, w);
            }
            touch_stop(w);
            touch_display_close(data, &w->display);
            data->notify_task = NULL;
            if (w->files_open)
                touch_files_close(data, &w->files);
        }
        else
            bug("[Touch] %s: no timer or signal\n", data->name);
        touch_timer_close(SysBase, &w->timer);
        if (w->notify_signal >= 0)
            FreeSignal(w->notify_signal);
        TOUCH_DIAG("[Touch] %s: worker ends after %lu events\n", data->name,
                   (unsigned long)w->events);
        FreeVec(w);
    }

    /* The driver object may go as soon as the lock is free. */
    ObtainSemaphore(&tsd->worker_lock);
    data->worker = NULL;
    if (data->waiter)
        Signal(data->waiter, SIGF_SINGLE);
    ReleaseSemaphore(&tsd->worker_lock);
    return 0;

    AROS_USERFUNC_EXIT
}

/*
 * The driver may be created during ROM initialisation, before dos.library
 * exists, and the worker has to be a process for its file work. This task
 * waits for dos.library, starts the worker process and ends. If the driver
 * is disposed of first, it ends without starting anything.
 */
static VOID Touch_Starter(struct TouchData *data)
{
    struct TouchStaticData *tsd = data->tsd;
    struct ExecBase *SysBase = tsd->cs_SysBase;
    struct TouchTimer timer;
    struct DosLibrary *DOSBase = NULL;
    struct Process *proc = NULL;

    if (touch_timer_open(SysBase, &timer))
        while (data->running
               && !(DOSBase = (struct DosLibrary *)OpenLibrary("dos.library",
                                                               36)))
            touch_sleep(SysBase, &timer, TOUCH_DOS_WAIT_MS, SIGBREAKF_CTRL_C);
    touch_timer_close(SysBase, &timer);

    /* Hand over to the worker, or say that nothing runs. A worker that ends
       at once waits for the lock. */
    ObtainSemaphore(&tsd->worker_lock);
    if (DOSBase && data->running)
    {
        proc = CreateNewProcTags(NP_Entry, (IPTR)Touch_Worker,
                                 NP_Name, (IPTR)"touchscreen",
                                 NP_UserData, (IPTR)data,
                                 NP_Priority, 20,
                                 NP_StackSize, 32768,
                                 NP_WindowPtr, (IPTR)-1,
                                 TAG_DONE);
        if (!proc)
            bug("[Touch] %s: cannot start the worker\n", data->name);
    }
    data->worker = (struct Task *)proc;
    if (!proc && data->waiter)
        Signal(data->waiter, SIGF_SINGLE);
    ReleaseSemaphore(&tsd->worker_lock);
    if (DOSBase)
        CloseLibrary((struct Library *)DOSBase);
}

BOOL Touch_StartWorker(struct TouchData *data)
{
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    struct TagItem tags[] =
    {
        {TASKTAG_NAME, (IPTR)"touchscreen start"},
        {TASKTAG_PRI, 0},
        {TASKTAG_PC, (IPTR)Touch_Starter},
        {TASKTAG_ARG1, (IPTR)data},
        {TASKTAG_STACKSIZE, 8192},
        {TAG_DONE, 0}
    };
    BOOL started;

    data->running = TRUE;
    ObtainSemaphore(&data->tsd->worker_lock);
    data->worker = NewCreateTaskA(tags);
    started = data->worker != NULL;
    ReleaseSemaphore(&data->tsd->worker_lock);
    if (!started)
        data->running = FALSE;
    return started;
}

/* Ends whichever of the two runs and waits for it, in any task. */
void Touch_StopWorker(struct TouchData *data)
{
    struct TouchStaticData *tsd = data->tsd;
    struct ExecBase *SysBase = tsd->cs_SysBase;
    BOOL running;

    data->running = FALSE;
    do
    {
        ObtainSemaphore(&tsd->worker_lock);
        running = data->worker != NULL;
        if (running)
        {
            SetSignal(0, SIGF_SINGLE);
            data->waiter = FindTask(NULL);
            Signal(data->worker, SIGBREAKF_CTRL_C);
        }
        ReleaseSemaphore(&tsd->worker_lock);
        if (running)
            Wait(SIGF_SINGLE);
    } while (running);
}
