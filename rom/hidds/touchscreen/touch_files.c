/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: touchscreen.hidd: applies ENV:Sys/touchscreen.prefs to the driver's
          settings once ENV: exists and again whenever the file changes.

    All of it runs in the worker, which is a process for this reason: from a
    plain task SetIoErr() does nothing and IoErr() reads past the end of
    struct Task, so a failed Open() can come back as a handle to nothing.
    Nothing here blocks the touch: what has to wait says until when.
*/

#include <aros/debug.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/notify.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

#include "touchscreen_intern.h"
#include "touch_prefs.h"

#define TOUCH_PREFS_BYTES       2048
/* Between looks for ENV: during boot. */
#define TOUCH_ENV_LOOK_MS       1000
/* A Startup-Sequence may assign ENV: to RAM: first and add ENVARC: to it a
   line later; a read in between would miss a saved file. */
#define TOUCH_ENV_SETTLE_MS     1000
/* A writer may create, write and close in several steps, each of which
   notifies; reading after a short quiet time sees the finished file. */
#define TOUCH_CHANGE_SETTLE_MS  200

enum
{
    TOUCH_FILES_WAIT_ENV,
    TOUCH_FILES_ENV_SETTLE,
    TOUCH_FILES_WATCHING
};

BOOL touch_files_open(struct TouchData *data, struct TouchFiles *f)
{
    struct ExecBase *SysBase = data->tsd->cs_SysBase;

    f->state = TOUCH_FILES_WAIT_ENV;
    f->due = 0;
    f->pending = TRUE;
    f->applied = FALSE;
    f->notifying = FALSE;
    f->notify = (struct NotifyRequest){0};
    f->DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 36);
    f->buf = AllocVec(TOUCH_PREFS_BYTES, MEMF_ANY);
    f->notify_signal = AllocSignal(-1);
    if (f->DOSBase && f->buf && f->notify_signal >= 0)
        return TRUE;
    touch_files_close(data, f);
    return FALSE;
}

void touch_files_close(struct TouchData *data, struct TouchFiles *f)
{
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    struct DosLibrary *DOSBase = f->DOSBase;

    if (f->notifying)
        EndNotify(&f->notify);
    f->notifying = FALSE;
    if (f->notify_signal >= 0)
        FreeSignal(f->notify_signal);
    f->notify_signal = -1;
    if (f->buf)
        FreeVec(f->buf);
    f->buf = NULL;
    if (DOSBase)
        CloseLibrary((struct Library *)DOSBase);
    f->DOSBase = NULL;
}

static BOOL touch_env_present(struct DosLibrary *DOSBase)
{
    struct DosList *list;
    BOOL found;

    list = LockDosList(LDF_ASSIGNS | LDF_DEVICES | LDF_VOLUMES | LDF_READ);
    found = FindDosEntry(list, "ENV",
                         LDF_ASSIGNS | LDF_DEVICES | LDF_VOLUMES) != NULL;
    UnLockDosList(LDF_ASSIGNS | LDF_DEVICES | LDF_VOLUMES | LDF_READ);
    return found;
}

/* The file, or nothing; a missing file means defaults. */
static LONG touch_read_prefs(struct DosLibrary *DOSBase, char *buf,
                             LONG size)
{
    BPTR file = Open((CONST_STRPTR)TOUCH_PREFS_PATH, MODE_OLDFILE);
    LONG got;

    if (!file)
        return 0;
    got = Read(file, buf, size);
    Close(file);
    return got > 0 ? got : 0;
}

static void touch_apply_prefs(struct TouchData *data, struct TouchFiles *f)
{
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    struct TouchPrefs prefs;
    LONG length;
    ULONG i;

    ObtainSemaphoreShared(&data->lock);
    prefs.cal = data->default_cal;
    for (i = 0; i < TOUCH_MONITOR_MAX; ++i)
        prefs.monitor[i] = data->default_monitor[i];
    ReleaseSemaphore(&data->lock);
    touch_params_default(&prefs.params);
    prefs.mode = TOUCH_TAP;
    prefs.have = 0;

    length = touch_read_prefs(f->DOSBase, f->buf, TOUCH_PREFS_BYTES);
    if (length)
        touch_prefs_parse(&prefs, f->buf, (size_t)length, data->name);

    ObtainSemaphore(&data->lock);
    /* What Set changed before the first look stays, unless the file has a
       line for it. */
    if (f->applied || !data->cal_set || (prefs.have & TOUCH_PREFS_HAVE_CAL))
        data->settings.calibration = prefs.cal;
    if (f->applied || !data->monitor_set
        || (prefs.have & TOUCH_PREFS_HAVE_MONITOR))
        for (i = 0; i < TOUCH_MONITOR_MAX; ++i)
            data->settings.monitor[i] = prefs.monitor[i];
    f->applied = TRUE;
    data->settings.params = prefs.params;
    data->settings.mode = prefs.mode;
    ++data->generation;
    ReleaseSemaphore(&data->lock);

    TOUCH_DIAG("[Touch] %s: prefs %s, %ld bytes, found 0x%x\n", data->name,
               TOUCH_PREFS_PATH, (long)length, prefs.have);
}

/*
 * ENV: comes from the Startup-Sequence; until then there is nothing to
 * read, and asking DOS for a missing assign would raise a requester, so the
 * DOS list is looked at instead. Once ENV: is settled the file is read and
 * watched; RAM: notifies even for a file that does not exist yet.
 */
ULONG touch_files_poll(struct TouchData *data, struct TouchFiles *f,
                       ULONG now, ULONG signals)
{
    struct ExecBase *SysBase = data->tsd->cs_SysBase;
    struct DosLibrary *DOSBase = f->DOSBase;

    if (f->state == TOUCH_FILES_WATCHING
        && (signals & (1UL << f->notify_signal)))
    {
        /* Every further change restarts the quiet time. */
        f->pending = TRUE;
        f->due = now + TOUCH_CHANGE_SETTLE_MS;
    }
    if (!f->pending)
        return TOUCH_FOREVER;
    if ((LONG)(now - f->due) < 0)
        return f->due - now;

    switch (f->state)
    {
    case TOUCH_FILES_WAIT_ENV:
        if (touch_env_present(DOSBase))
        {
            f->state = TOUCH_FILES_ENV_SETTLE;
            f->due = now + TOUCH_ENV_SETTLE_MS;
        }
        else
            f->due = now + TOUCH_ENV_LOOK_MS;
        return f->due - now;

    case TOUCH_FILES_ENV_SETTLE:
        f->notify.nr_Name = (STRPTR)TOUCH_PREFS_PATH;
        f->notify.nr_Flags = NRF_SEND_SIGNAL;
        f->notify.nr_stuff.nr_Signal.nr_Task = FindTask(NULL);
        f->notify.nr_stuff.nr_Signal.nr_SignalNum = f->notify_signal;
        f->notifying = StartNotify(&f->notify);
        if (!f->notifying)
            bug("[Touch] %s: cannot watch %s (error %ld); it is read "
                "once\n", data->name, TOUCH_PREFS_PATH, (long)IoErr());
        f->state = TOUCH_FILES_WATCHING;
        break;
    }
    f->pending = FALSE;
    touch_apply_prefs(data, f);
    return TOUCH_FOREVER;
}
