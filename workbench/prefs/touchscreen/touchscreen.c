/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Touchscreen: preferences editor for touchscreen.hidd.

    It writes ENV:Sys/touchscreen.prefs (Use) and ENVARC:Sys/touchscreen.prefs
    (Save); the drivers apply the file at boot and whenever it changes. A new
    calibration is also set in the driver directly, to show the result
    straight away; Cancel puts the previous one back.

    Each touchscreen has its own calibration, all share the gesture rules.
*/

#define MUIMASTER_YES_INLINE_STDARG

#include <dos/dos.h>
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <hidd/touchscreen.h>
#include <libraries/mui.h>
#include <proto/alib.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>

#include <stdio.h>
#include <string.h>

#include "touchscreen.h"

static const char version[] __attribute__((used)) =
    "$VER: Touchscreen 1.0 (23.12.2026)";

#define ENV_DIR     "ENV:Sys"
#define ENVARC_DIR  "ENVARC:Sys"
#define FILE_BYTES  2048

#define SCREENS_MAX 8
/* In the cycle gadget: "the frontmost screen's" and one that is configured
   but not there come on top. */
#define MONITORS_MAX 16

enum
{
    ID_SAVE = 1,
    ID_USE,
    ID_CANCEL,
    ID_CALIBRATE,
    ID_CAL_DEFAULT,
    ID_GESTURE_DEFAULTS,
    ID_TAPDRAG,
    ID_SCREEN,
    ID_MONITOR
};

/* One installed touchscreen. */
struct Surface
{
    struct TouchCal default_cal;
    struct TouchCal start_cal;      /* in effect when the editor opened */
    struct TouchCal cal;
    BOOL cal_edited;                /* else the file's line stays */
    char start_monitor[TOUCH_MONITOR_MAX];
    char monitor[TOUCH_MONITOR_MAX];
    BOOL monitor_edited;
};

struct Editor
{
    char names[SCREENS_MAX][DRIVER_NAME_MAX];
    const char *entries[SCREENS_MAX + 1];
    struct Surface panels[SCREENS_MAX];
    ULONG count, current;
    char monitors[MONITORS_MAX][TOUCH_MONITOR_MAX];
    ULONG monitor_count;
    /* What the cycle gadget offers for the current touchscreen. */
    const char *choices[MONITORS_MAX + 3];
    struct TouchPrefs prefs;
    char keep[FILE_BYTES];          /* the file as found, for other names */
    LONG keep_length;

    Object *app, *win, *screen, *cal_text, *mode, *hold, *slop, *release;
    Object *monitor;
    Object *tapdrag_on, *tapdrag_ms, *tapdrag_px, *two_finger;
};

static const char *pages[] = {"Calibration", "Gestures", NULL};
static const char *modes[] =
{
    "Tap to click, hold to drag",
    "Touch presses the button",
    NULL
};

static void cal_from_hidd(struct TouchCal *out,
                          const struct HIDD_TouchCalibration *in)
{
    out->x_min = in->x_min;
    out->x_max = in->x_max;
    out->y_min = in->y_min;
    out->y_max = in->y_max;
    out->flags = in->flags;
}

static void cal_to_hidd(struct HIDD_TouchCalibration *out,
                        const struct TouchCal *in)
{
    out->x_min = in->x_min;
    out->x_max = in->x_max;
    out->y_min = in->y_min;
    out->y_max = in->y_max;
    out->flags = in->flags;
}

static void editor_message(struct Editor *ed, const char *text)
{
    MUI_Request(ed->app, ed->win, 0, "Touchscreen", "_OK", (STRPTR)text,
                TAG_DONE);
}

/* Put a calibration into effect in the driver now. */
static void editor_apply_cal(struct Editor *ed, ULONG i,
                             const struct TouchCal *cal)
{
    struct HIDD_TouchCalibration c;

    cal_to_hidd(&c, cal);
    driver_set(ed->names[i], aHidd_TouchScreen_Calibration, (IPTR)&c);
}

static void editor_restore(struct Editor *ed)
{
    ULONG i;

    for (i = 0; i < ed->count; ++i)
    {
        const struct Surface *panel = &ed->panels[i];

        if (panel->cal_edited)
            editor_apply_cal(ed, i, &panel->start_cal);
        if (panel->monitor_edited)
            driver_set(ed->names[i], aHidd_TouchScreen_Monitor,
                       (IPTR)panel->start_monitor);
    }
}

static void editor_defaults(struct Editor *ed, struct TouchPrefs *p)
{
    p->have = 0;
    p->cal = ed->panels[0].default_cal;
    touch_params_default(&p->params);
    p->mode = TOUCH_TAP;
}

static BOOL editor_find(struct Editor *ed)
{
    ULONG found = driver_names(ed->names, SCREENS_MAX), i;

    for (i = 0; i < found; ++i)
    {
        struct Surface *panel = &ed->panels[ed->count];
        struct HIDD_TouchCalibration cal = {0};

        if (!driver_get(ed->names[i], aHidd_TouchScreen_DefaultCalibration,
                        &cal))
            continue;
        cal_from_hidd(&panel->default_cal, &cal);
        if (!driver_get(ed->names[i], aHidd_TouchScreen_Calibration, &cal))
            continue;
        cal_from_hidd(&panel->start_cal, &cal);
        panel->cal = panel->start_cal;
        driver_get(ed->names[i], aHidd_TouchScreen_Monitor,
                   panel->start_monitor);
        memcpy(panel->monitor, panel->start_monitor, TOUCH_MONITOR_MAX);
        if (ed->count != i)
            memcpy(ed->names[ed->count], ed->names[i], DRIVER_NAME_MAX);
        ed->entries[ed->count] = ed->names[ed->count];
        ++ed->count;
    }
    return ed->count != 0;
}

static void editor_monitors(struct Editor *ed)
{
    Object **list = GetMonitorList(NULL);
    ULONG count = touch_monitor_count(list), i;

    for (i = 0; i < count && i < MONITORS_MAX; ++i)
        touch_monitor_name(IntuitionBase, list, i, ed->monitors[i]);
    ed->monitor_count = i;
    if (list)
        FreeMonitorList(list);
}

/* There is something to choose. */
static BOOL editor_has_monitors(const struct Editor *ed)
{
    ULONG i;

    for (i = 0; i < ed->count; ++i)
        if (ed->panels[i].start_monitor[0])
            return TRUE;
    return ed->monitor_count > 1;
}

static void editor_load(struct Editor *ed)
{
    BPTR file;

    editor_defaults(ed, &ed->prefs);
    /* ENV: falls through to ENVARC: when nothing was used this session. */
    file = Open(TOUCH_PREFS_PATH, MODE_OLDFILE);
    if (file)
    {
        LONG got = Read(file, ed->keep, sizeof(ed->keep) - 1);

        if (got > 0)
            ed->keep_length = got;
        Close(file);
    }
    if (ed->keep_length)
        touch_prefs_parse(&ed->prefs, ed->keep, (size_t)ed->keep_length,
                          ed->names[0]);
    /* The calibrations come from the drivers: they differ from the file
       only while another program calibrates. */
}

static BOOL editor_write(struct Editor *ed, const char *dir,
                         const char *path, const struct TouchPrefs *p)
{
    static char buffers[2][FILE_BYTES];
    const char *keep = ed->keep;
    size_t length = (size_t)ed->keep_length;
    struct TouchPrefs out = *p;
    BPTR lock, file;
    LONG written;
    ULONG i;

    /* Each round replaces one touchscreen's line and keeps the others. */
    for (i = 0; i < ed->count; ++i)
    {
        const struct Surface *panel = &ed->panels[i];
        unsigned int replace = 0;

        out.have = TOUCH_PREFS_HAVE_MODE | TOUCH_PREFS_HAVE_PARAMS;
        if (panel->cal_edited)
        {
            replace |= TOUCH_PREFS_HAVE_CAL;
            out.cal = panel->cal;
            /* The default needs no line, so a corrected default in a later
               driver still applies. */
            if (memcmp(&panel->cal, &panel->default_cal, sizeof(panel->cal)))
                out.have |= TOUCH_PREFS_HAVE_CAL;
        }
        if (panel->monitor_edited)
        {
            replace |= TOUCH_PREFS_HAVE_MONITOR;
            out.have |= TOUCH_PREFS_HAVE_MONITOR;
            memcpy(out.monitor, panel->monitor, TOUCH_MONITOR_MAX);
        }
        length = touch_prefs_format(&out, ed->names[i], replace, keep, length,
                                    buffers[i & 1], FILE_BYTES);
        if (!length)
            return FALSE;
        keep = buffers[i & 1];
    }
    lock = CreateDir((CONST_STRPTR)dir);
    if (lock)
        UnLock(lock);
    file = Open((CONST_STRPTR)path, MODE_NEWFILE);
    if (!file)
        return FALSE;
    written = Write(file, (APTR)keep, (LONG)length);
    if (!Close(file))
        return FALSE;
    return written == (LONG)length;
}

static BOOL envarc_writable(void)
{
    struct InfoData *info = AllocVec(sizeof(*info), MEMF_ANY);
    BPTR lock = Lock("ENVARC:", SHARED_LOCK);
    BOOL writable = FALSE;

    if (info && lock && Info(lock, info))
        writable = info->id_DiskState == ID_VALIDATED;
    if (lock)
        UnLock(lock);
    FreeVec(info);
    return writable;
}

static void editor_show_cal(struct Editor *ed)
{
    const struct Surface *panel = &ed->panels[ed->current];
    const struct TouchCal *c = &panel->cal;
    char text[256];
    char orientation[48];

    snprintf(orientation, sizeof(orientation), "%s%s%s%s",
             c->flags ? "" : "as mounted",
             c->flags & TOUCH_PREFS_SWAP_XY ? "axes swapped  " : "",
             c->flags & TOUCH_PREFS_MIRROR_X ? "X mirrored  " : "",
             c->flags & TOUCH_PREFS_MIRROR_Y ? "Y mirrored" : "");
    snprintf(text, sizeof(text),
             "\33cTouchscreen: %s\n"
             "Raw range X %lu-%lu, Y %lu-%lu\n"
             "Orientation: %s\n"
             "%s",
             ed->names[ed->current],
             (unsigned long)c->x_min, (unsigned long)c->x_max,
             (unsigned long)c->y_min, (unsigned long)c->y_max,
             orientation,
             memcmp(c, &panel->default_cal, sizeof(*c))
                 ? "Calibrated"
                 : "Default");
    set(ed->cal_text, MUIA_Text_Contents, (IPTR)text);
}

static void editor_show_monitor(struct Editor *ed)
{
    const char *current = ed->panels[ed->current].monitor;
    ULONG i, n = 0, active = 0;

    ed->choices[n++] = "Of the frontmost screen";
    for (i = 0; i < ed->monitor_count; ++i)
    {
        if (!strcmp(ed->monitors[i], current))
            active = n;
        ed->choices[n++] = ed->monitors[i];
    }
    if (current[0] && !active)
    {
        active = n;
        ed->choices[n++] = current;
    }
    ed->choices[n] = NULL;
    nnset(ed->monitor, MUIA_Cycle_Entries, (IPTR)ed->choices);
    nnset(ed->monitor, MUIA_Cycle_Active, active);
}

static void editor_show(struct Editor *ed)
{
    const struct TouchParams *pp = &ed->prefs.params;

    set(ed->mode, MUIA_Cycle_Active, ed->prefs.mode == TOUCH_DIRECT);
    set(ed->hold, MUIA_Numeric_Value, pp->hold_ms);
    set(ed->slop, MUIA_Numeric_Value, pp->slop_px);
    set(ed->release, MUIA_Numeric_Value, pp->release_ms);
    set(ed->tapdrag_on, MUIA_Selected, pp->tapdrag_ms != 0);
    set(ed->tapdrag_ms, MUIA_Numeric_Value,
        pp->tapdrag_ms ? pp->tapdrag_ms : TOUCH_TAPDRAG_MS);
    set(ed->tapdrag_px, MUIA_Numeric_Value, pp->tapdrag_px);
    set(ed->tapdrag_ms, MUIA_Disabled, pp->tapdrag_ms == 0);
    set(ed->tapdrag_px, MUIA_Disabled, pp->tapdrag_ms == 0);
    set(ed->two_finger, MUIA_Selected, pp->two_finger_right != 0);
    editor_show_cal(ed);
    editor_show_monitor(ed);
}

static ULONG get_value(Object *obj, ULONG attribute)
{
    IPTR value = 0;

    get(obj, attribute, &value);
    return (ULONG)value;
}

static void editor_collect(struct Editor *ed)
{
    struct TouchParams *pp = &ed->prefs.params;

    ed->prefs.mode = get_value(ed->mode, MUIA_Cycle_Active)
                   ? TOUCH_DIRECT : TOUCH_TAP;
    pp->hold_ms = get_value(ed->hold, MUIA_Numeric_Value);
    pp->slop_px = (int32_t)get_value(ed->slop, MUIA_Numeric_Value);
    pp->release_ms = get_value(ed->release, MUIA_Numeric_Value);
    pp->tapdrag_ms = get_value(ed->tapdrag_on, MUIA_Selected)
                   ? get_value(ed->tapdrag_ms, MUIA_Numeric_Value) : 0;
    pp->tapdrag_px = (int32_t)get_value(ed->tapdrag_px, MUIA_Numeric_Value);
    pp->two_finger_right = get_value(ed->two_finger, MUIA_Selected) != 0;
}

static void editor_choose_monitor(struct Editor *ed)
{
    struct Surface *panel = &ed->panels[ed->current];
    ULONG active = get_value(ed->monitor, MUIA_Cycle_Active);

    /* The last choice may be the current name itself: then it stays. */
    if (!active)
        panel->monitor[0] = 0;
    else if (active <= ed->monitor_count)
        memcpy(panel->monitor, ed->monitors[active - 1], TOUCH_MONITOR_MAX);
    else
        return;
    panel->monitor_edited = TRUE;
    driver_set(ed->names[ed->current], aHidd_TouchScreen_Monitor,
               (IPTR)panel->monitor);
}

static void editor_calibrate(struct Editor *ed)
{
    struct Surface *panel = &ed->panels[ed->current];
    struct TouchCal fitted;
    struct Screen *screen = NULL;
    int result;

    get(ed->win, MUIA_Window_Screen, &screen);
    set(ed->app, MUIA_Application_Sleep, TRUE);
    result = Touch_Calibrate(screen, ed->names[ed->current], &fitted);
    set(ed->app, MUIA_Application_Sleep, FALSE);

    switch (result)
    {
    case TOUCH_CAL_OK:
        panel->cal = fitted;
        panel->cal_edited = TRUE;
        editor_apply_cal(ed, ed->current, &panel->cal);
        editor_show_cal(ed);
        break;
    case CALIBRATE_CANCELLED:
        break;
    case CALIBRATE_NO_TOUCH:
        editor_message(ed, "That was not a touch on this touchscreen.\n"
                           "The previous calibration stays.");
        break;
    case CALIBRATE_NO_SCREEN:
        editor_message(ed, "No screen is open on this touchscreen's "
                           "monitor.");
        break;
    case TOUCH_CAL_SPREAD:
        editor_message(ed, "The touches were too close together.\n"
                           "The previous calibration stays.");
        break;
    case TOUCH_CAL_AXES:
        editor_message(ed, "The touches did not match the four corners.\n"
                           "The previous calibration stays.");
        break;
    default:
        editor_message(ed, "The result is outside the controller's range.\n"
                           "The previous calibration stays.");
        break;
    }
}

static Object *slider(LONG min, LONG max, const char *format)
{
    return SliderObject,
        MUIA_Numeric_Min, min,
        MUIA_Numeric_Max, max,
        MUIA_Numeric_Format, (IPTR)format,
        MUIA_CycleChain, TRUE,
    End;
}

static Object *checkmark(void)
{
    Object *obj = MUI_MakeObject(MUIO_Checkmark, NULL);

    if (obj)
        set(obj, MUIA_CycleChain, TRUE);
    return obj;
}

static BOOL editor_build(struct Editor *ed)
{
    Object *save, *use, *cancel, *calibrate, *cal_default;
    Object *gesture_defaults;

    ed->app = ApplicationObject,
        MUIA_Application_Title, (IPTR)"Touchscreen",
        MUIA_Application_Version, (IPTR)version,
        MUIA_Application_Description, (IPTR)"Touchscreen preferences",
        MUIA_Application_Base, (IPTR)"TOUCHSCREENPREFS",
        MUIA_Application_SingleTask, TRUE,
        SubWindow, (IPTR)(ed->win = WindowObject,
            MUIA_Window_Title, (IPTR)"Touchscreen",
            MUIA_Window_ID, MAKE_ID('T', 'S', 'C', 'R'),
            WindowContents, (IPTR)(VGroup,
                Child, (IPTR)(RegisterGroup(pages),
                    MUIA_Register_Frame, TRUE,

                    Child, (IPTR)(VGroup,
                        Child, (IPTR)(ed->screen = CycleObject,
                            MUIA_Cycle_Entries, (IPTR)ed->entries,
                            MUIA_CycleChain, TRUE,
                            MUIA_ShowMe, ed->count > 1,
                        End),
                        Child, (IPTR)(HGroup,
                            MUIA_ShowMe, editor_has_monitors(ed),
                            Child, (IPTR)Label1("Monitor:"),
                            Child, (IPTR)(ed->monitor = CycleObject,
                                MUIA_Cycle_Entries, (IPTR)ed->choices,
                                MUIA_CycleChain, TRUE,
                            End),
                        End),
                        Child, (IPTR)(ed->cal_text = TextObject,
                            TextFrame,
                            MUIA_Background, MUII_TextBack,
                        End),
                        Child, (IPTR)(HGroup,
                            Child, (IPTR)(calibrate =
                                SimpleButton("_Calibrate...")),
                            Child, (IPTR)(cal_default =
                                SimpleButton("_Default calibration")),
                        End),
                        Child, (IPTR)VSpace(0),
                    End),

                    Child, (IPTR)(ColGroup(2),
                        Child, (IPTR)Label1("Touch mode:"),
                        Child, (IPTR)(ed->mode = CycleObject,
                            MUIA_Cycle_Entries, (IPTR)modes,
                            MUIA_CycleChain, TRUE,
                        End),
                        Child, (IPTR)Label1("Hold to drag:"),
                        Child, (IPTR)(ed->hold = slider(100, 3000, "%ld ms")),
                        Child, (IPTR)Label1("Tap tolerance:"),
                        Child, (IPTR)(ed->slop = slider(1, 64, "%ld px")),
                        Child, (IPTR)Label1("Release after:"),
                        Child, (IPTR)(ed->release = slider(0, 500, "%ld ms")),
                        Child, (IPTR)Label1("Double-tap and drag:"),
                        Child, (IPTR)(HGroup,
                            Child, (IPTR)(ed->tapdrag_on = checkmark()),
                            Child, (IPTR)HSpace(0),
                        End),
                        Child, (IPTR)Label1("Second tap within:"),
                        Child, (IPTR)(ed->tapdrag_ms = slider(50, 1000, "%ld ms")),
                        Child, (IPTR)Label1("and within:"),
                        Child, (IPTR)(ed->tapdrag_px = slider(1, 256, "%ld px")),
                        Child, (IPTR)Label1("Two fingers, right button:"),
                        Child, (IPTR)(HGroup,
                            Child, (IPTR)(ed->two_finger = checkmark()),
                            Child, (IPTR)HSpace(0),
                        End),
                        Child, (IPTR)HSpace(0),
                        Child, (IPTR)(gesture_defaults =
                            SimpleButton("D_efaults")),
                    End),
                End),
                Child, (IPTR)(HGroup,
                    Child, (IPTR)(save = SimpleButton("_Save")),
                    Child, (IPTR)HSpace(0),
                    Child, (IPTR)(use = SimpleButton("_Use")),
                    Child, (IPTR)HSpace(0),
                    Child, (IPTR)(cancel = SimpleButton("_Cancel")),
                End),
            End),
        End),
    End;
    if (!ed->app)
        return FALSE;

    DoMethod(ed->win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_CANCEL);
    DoMethod(save, MUIM_Notify, MUIA_Pressed, FALSE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_SAVE);
    DoMethod(use, MUIM_Notify, MUIA_Pressed, FALSE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_USE);
    DoMethod(cancel, MUIM_Notify, MUIA_Pressed, FALSE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_CANCEL);
    DoMethod(calibrate, MUIM_Notify, MUIA_Pressed, FALSE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_CALIBRATE);
    DoMethod(cal_default, MUIM_Notify, MUIA_Pressed, FALSE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_CAL_DEFAULT);
    DoMethod(gesture_defaults, MUIM_Notify, MUIA_Pressed, FALSE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID,
             ID_GESTURE_DEFAULTS);
    DoMethod(ed->tapdrag_on, MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_TAPDRAG);
    DoMethod(ed->screen, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_SCREEN);
    DoMethod(ed->monitor, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_MONITOR);
    return TRUE;
}

/* TRUE when the editor should close. */
static BOOL editor_handle(struct Editor *ed, ULONG id)
{
    switch (id)
    {
    case ID_SAVE:
    case ID_USE:
        editor_collect(ed);
        if (!editor_write(ed, ENV_DIR, TOUCH_PREFS_PATH, &ed->prefs))
        {
            editor_message(ed, "Cannot write " TOUCH_PREFS_PATH ".");
            return FALSE;
        }
        if (id == ID_SAVE)
        {
            if (!envarc_writable())
                editor_message(ed,
                    "ENVARC: is read-only on this system.\n"
                    "The settings are in use until the next reset.");
            else if (!editor_write(ed, ENVARC_DIR, TOUCH_PREFS_ENVARC,
                                   &ed->prefs))
                editor_message(ed, "Cannot write " TOUCH_PREFS_ENVARC ".\n"
                                   "The settings are in use until the "
                                   "next reset.");
        }
        return TRUE;

    case ID_CANCEL:
        editor_restore(ed);
        return TRUE;

    case ID_CALIBRATE:
        editor_calibrate(ed);
        break;

    case ID_CAL_DEFAULT:
        ed->panels[ed->current].cal = ed->panels[ed->current].default_cal;
        ed->panels[ed->current].cal_edited = TRUE;
        editor_apply_cal(ed, ed->current, &ed->panels[ed->current].cal);
        editor_show_cal(ed);
        break;

    case ID_SCREEN:
        ed->current = get_value(ed->screen, MUIA_Cycle_Active);
        editor_show_cal(ed);
        editor_show_monitor(ed);
        break;

    case ID_MONITOR:
        editor_choose_monitor(ed);
        break;

    case ID_GESTURE_DEFAULTS:
        editor_collect(ed);
        touch_params_default(&ed->prefs.params);
        ed->prefs.mode = TOUCH_TAP;
        editor_show(ed);
        break;

    case ID_TAPDRAG:
    {
        BOOL off = !get_value(ed->tapdrag_on, MUIA_Selected);

        set(ed->tapdrag_ms, MUIA_Disabled, off);
        set(ed->tapdrag_px, MUIA_Disabled, off);
        break;
    }
    }
    return FALSE;
}

int main(void)
{
    static struct Editor ed;
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR window_ptr = me->pr_WindowPtr;
    ULONG signals = 0;
    BOOL done = FALSE;
    int rc = RETURN_FAIL;

    if (!driver_open() || !editor_find(&ed))
    {
        MUI_Request(NULL, NULL, 0, "Touchscreen", "_OK",
                    "This system has no touchscreen driver.", TAG_DONE);
        goto out;
    }

    /* File errors are reported by the editor, not by DOS requesters (a
       write that falls through to read-only ENVARC: would raise one). */
    me->pr_WindowPtr = (APTR)-1;
    editor_load(&ed);
    editor_monitors(&ed);
    /* The cycle gadget needs an entry from the start. */
    ed.choices[0] = "Of the frontmost screen";
    if (!editor_build(&ed))
        goto out;
    editor_show(&ed);
    set(ed.win, MUIA_Window_Open, TRUE);

    while (!done)
    {
        ULONG id = DoMethod(ed.app, MUIM_Application_NewInput, (IPTR)&signals);

        if (id == (ULONG)MUIV_Application_ReturnID_Quit)
        {
            editor_restore(&ed);
            done = TRUE;
        }
        else if (id)
            done = editor_handle(&ed, id);
        else if (signals)   /* only when no ID is left in the queue */
        {
            signals = Wait(signals | SIGBREAKF_CTRL_C);
            if (signals & SIGBREAKF_CTRL_C)
            {
                editor_restore(&ed);
                done = TRUE;
            }
        }
    }
    set(ed.win, MUIA_Window_Open, FALSE);
    rc = RETURN_OK;

out:
    if (ed.app)
        MUI_DisposeObject(ed.app);
    me->pr_WindowPtr = window_ptr;
    driver_close();
    return rc;
}
