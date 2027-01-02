/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Backlight: preferences editor for the brightness of the monitors.

    It works on every monitor whose backlight can be controlled
    (MA_BacklightControl of Intuition's monitorclass, as in MorphOS) and
    writes ENV:Sys/backlight.prefs (Use) and ENVARC:Sys/backlight.prefs
    (Save) in the format of <prefs/backlight.h>. IPrefs applies the file at
    boot and whenever it changes. The slider sets the level directly while it
    moves. Cancel puts the levels back.

    From a shell: Backlight LEVEL/N,MONITOR/K/N,USE/S,SAVE/S. LEVEL alone, in
    percent, sets the brightness without storing it. MONITOR limits it to one
    monitor, counted from 1.
*/

#define MUIMASTER_YES_INLINE_STDARG

#include <aros/macros.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <intuition/monitorclass.h>
#include <libraries/iffparse.h>
#include <libraries/mui.h>
#include <prefs/backlight.h>
#include <prefs/prefhdr.h>
#include <proto/alib.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/iffparse.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <proto/utility.h>

#include <string.h>

static const char version[] __attribute__((used)) =
    "$VER: Backlight 1.0 (26.12.2026)";

#define ENV_DIR     "ENV:Sys"
#define ENVARC_DIR  "ENVARC:Sys"
#define ENV_FILE    "ENV:Sys/backlight.prefs"
#define ENVARC_FILE "ENVARC:Sys/backlight.prefs"

#define MAX_PANELS  8
#define MAX_ABSENT  16
#define LABEL_SIZE  (BACKLIGHT_NAMESIZE + 8)

enum
{
    ID_SAVE = 1,
    ID_USE,
    ID_CANCEL,
    ID_MONITOR,
    ID_LEVEL
};

/* A monitor whose backlight can be controlled. */
struct DimMonitor
{
    Object *monitor;
    struct BacklightPrefs prefs;    /* as in the file */
    ULONG steps;
    ULONG start_level;              /* what Cancel puts back */
    ULONG percent;
    UBYTE label[LABEL_SIZE];
};

struct Editor
{
    Object **monitors;
    struct DimMonitor panels[MAX_PANELS];
    ULONG count, current;
    /* Settings of monitors that are not there now; they are kept. */
    struct BacklightPrefs absent[MAX_ABSENT];
    ULONG absent_count;
    CONST_STRPTR labels[MAX_PANELS + 1];
    Object *app, *win, *slider, *cycle;
};

struct FilePrefHeader
{
    UBYTE ph_Version;
    UBYTE ph_Type;
    UBYTE ph_Flags[4];
};

static ULONG percent_from_level(const struct DimMonitor *panel, ULONG level)
{
    return (level * 100 + (panel->steps - 1) / 2) / (panel->steps - 1);
}

/* Never 0, however few levels there are: that would be off. */
static ULONG level_from_percent(const struct DimMonitor *panel, ULONG percent)
{
    ULONG level = (percent * (panel->steps - 1) + 50) / 100;

    return level ? level : 1;
}

static void panel_set_level(const struct DimMonitor *panel, ULONG level)
{
    SetAttrs(panel->monitor, MA_BacklightLevel, level, TAG_DONE);
}

static void panel_set_percent(struct DimMonitor *panel, ULONG percent)
{
    panel->percent = percent;
    panel_set_level(panel, level_from_percent(panel, percent));
}

/* The driver's name and the number of the monitor among those it has. */
static CONST_STRPTR monitor_driver(Object *monitor)
{
    STRPTR name = NULL;

    GetAttr(MA_DriverName, monitor, (IPTR *)&name);
    return name ? name : (STRPTR)"";
}

static UWORD monitor_unit(Object **monitors, ULONG index)
{
    CONST_STRPTR driver = monitor_driver(monitors[index]);
    UWORD unit = 0;
    ULONG i;

    for (i = 0; i < index; ++i)
        if (!strncmp(driver, monitor_driver(monitors[i]),
                     BACKLIGHT_NAMESIZE - 1))
            ++unit;
    return unit;
}

static void panel_init(struct DimMonitor *panel, Object **monitors,
                       ULONG index, ULONG steps)
{
    UWORD unit = monitor_unit(monitors, index);
    IPTR level = 0;

    panel->monitor = monitors[index];
    panel->steps = steps;
    SNPrintf((STRPTR)panel->prefs.bp_Driver, BACKLIGHT_NAMESIZE, "%s",
             monitor_driver(monitors[index]));
    panel->prefs.bp_Unit = AROS_WORD2BE(unit);
    GetAttr(MA_BacklightLevel, panel->monitor, &level);
    panel->start_level = level;
    panel->percent = percent_from_level(panel, level);
    if (panel->percent < BACKLIGHT_MIN_PERCENT)
        panel->percent = BACKLIGHT_MIN_PERCENT;
    if (unit)
        SNPrintf((STRPTR)panel->label, LABEL_SIZE, "%s #%ld",
                 panel->prefs.bp_Driver, (LONG)unit + 1);
    else
        SNPrintf((STRPTR)panel->label, LABEL_SIZE, "%s",
                 panel->prefs.bp_Driver);
}

static BOOL panel_is(const struct DimMonitor *panel,
                     const struct BacklightPrefs *prefs)
{
    return panel->prefs.bp_Unit == prefs->bp_Unit
        && !strncmp((const char *)panel->prefs.bp_Driver,
                    (const char *)prefs->bp_Driver, BACKLIGHT_NAMESIZE - 1);
}

static void take_prefs(struct Editor *ed, const struct BacklightPrefs *prefs)
{
    ULONG i;

    for (i = 0; i < ed->count; ++i)
    {
        struct DimMonitor *panel = &ed->panels[i];
        ULONG percent = AROS_BE2WORD(prefs->bp_Level);

        if (!panel_is(panel, prefs))
            continue;
        /* With few levels the exact setting cannot be told from the level. */
        if (percent >= BACKLIGHT_MIN_PERCENT && percent <= 100
            && level_from_percent(panel, percent) == panel->start_level)
            panel->percent = percent;
        return;
    }
    if (ed->absent_count < MAX_ABSENT)
        ed->absent[ed->absent_count++] = *prefs;
}

static void editor_read(struct Editor *ed)
{
    struct IFFHandle *iff = AllocIFF();
    struct BacklightPrefs prefs;

    if (!iff)
        return;
    iff->iff_Stream = (IPTR)Open(ENV_FILE, MODE_OLDFILE);
    if (iff->iff_Stream)
    {
        InitIFFasDOS(iff);
        if (!OpenIFF(iff, IFFF_READ))
        {
            if (!StopChunk(iff, ID_PREF, ID_BKLT))
                while (!ParseIFF(iff, IFFPARSE_SCAN))
                    if (ReadChunkBytes(iff, &prefs, sizeof(prefs))
                        == sizeof(prefs))
                        take_prefs(ed, &prefs);
            CloseIFF(iff);
        }
        Close((BPTR)iff->iff_Stream);
    }
    FreeIFF(iff);
}

/* A boot mode driver has no monitor until a mode is looked for. */
static Object **list_monitors(void)
{
    Object **monitors = GetMonitorList(NULL);

    if (monitors && !monitors[0])
    {
        FreeMonitorList(monitors);
        BestModeID(TAG_DONE);
        monitors = GetMonitorList(NULL);
    }
    return monitors;
}

static BOOL editor_init(struct Editor *ed)
{
    ULONG i;

    ed->monitors = list_monitors();
    if (!ed->monitors)
        return FALSE;
    for (i = 0; ed->monitors[i] && ed->count < MAX_PANELS; ++i)
    {
        IPTR control = FALSE, steps = 0;

        GetAttr(MA_BacklightControl, ed->monitors[i], &control);
        GetAttr(MA_BacklightLevelSteps, ed->monitors[i], &steps);
        if (!control || steps < 2)
            continue;
        panel_init(&ed->panels[ed->count], ed->monitors, i, steps);
        ed->labels[ed->count] =
            (CONST_STRPTR)ed->panels[ed->count].label;
        ++ed->count;
    }
    if (!ed->count)
        return FALSE;
    editor_read(ed);
    return TRUE;
}

static void editor_message(const struct Editor *ed, CONST_STRPTR text)
{
    MUI_Request(ed->app, ed->win, 0, "Backlight", "_OK", (STRPTR)text,
                TAG_DONE);
}

static BOOL write_chunk(struct IFFHandle *iff, LONG id, APTR data, LONG size)
{
    return !PushChunk(iff, ID_PREF, id, size)
        && WriteChunkBytes(iff, data, size) == size
        && !PopChunk(iff);
}

/* FORM PREF with PRHD and a BKLT for each monitor, as IPrefs reads it. */
static BOOL write_form(struct Editor *ed, struct IFFHandle *iff)
{
    struct FilePrefHeader head;
    ULONG i;

    memset(&head, 0, sizeof(head));
    head.ph_Version = PHV_CURRENT;
    if (PushChunk(iff, ID_PREF, ID_FORM, IFFSIZE_UNKNOWN)
        || !write_chunk(iff, ID_PRHD, &head, sizeof(head)))
        return FALSE;
    for (i = 0; i < ed->count; ++i)
    {
        struct DimMonitor *panel = &ed->panels[i];

        panel->prefs.bp_Level = AROS_WORD2BE((UWORD)panel->percent);
        if (!write_chunk(iff, ID_BKLT, &panel->prefs, sizeof(panel->prefs)))
            return FALSE;
    }
    for (i = 0; i < ed->absent_count; ++i)
        if (!write_chunk(iff, ID_BKLT, &ed->absent[i], sizeof(ed->absent[i])))
            return FALSE;
    return !PopChunk(iff);
}

static BOOL editor_write(struct Editor *ed, CONST_STRPTR dir,
                         CONST_STRPTR path)
{
    struct IFFHandle *iff;
    BPTR lock, file;
    BOOL ok = FALSE;

    lock = CreateDir(dir);
    if (lock)
        UnLock(lock);
    file = Open(path, MODE_NEWFILE);
    if (!file)
        return FALSE;
    iff = AllocIFF();
    if (iff)
    {
        iff->iff_Stream = (IPTR)file;
        InitIFFasDOS(iff);
        if (!OpenIFF(iff, IFFF_WRITE))
        {
            ok = write_form(ed, iff);
            CloseIFF(iff);
        }
        FreeIFF(iff);
    }
    if (!Close(file))
        ok = FALSE;
    return ok;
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

/* NULL when stored, else what went wrong. */
static CONST_STRPTR editor_store(struct Editor *ed, BOOL save)
{
    ULONG i;

    if (!editor_write(ed, ENV_DIR, ENV_FILE))
        return "Cannot write " ENV_FILE ".";
    /* In use from here on, so a later Cancel keeps it. */
    for (i = 0; i < ed->count; ++i)
        ed->panels[i].start_level =
            level_from_percent(&ed->panels[i], ed->panels[i].percent);
    if (!save)
        return NULL;
    if (!envarc_writable())
        return "ENVARC: is read-only on this system.\n"
               "The setting is in use until the next reset.";
    if (!editor_write(ed, ENVARC_DIR, ENVARC_FILE))
        return "Cannot write " ENVARC_FILE ".\n"
               "The setting is in use until the next reset.";
    return NULL;
}

static BOOL editor_build(struct Editor *ed)
{
    Object *save, *use, *cancel, *top;

    ed->app = ApplicationObject,
        MUIA_Application_Title, (IPTR)"Backlight",
        MUIA_Application_Version, (IPTR)version,
        MUIA_Application_Description, (IPTR)"Backlight preferences",
        MUIA_Application_Base, (IPTR)"BACKLIGHTPREFS",
        MUIA_Application_SingleTask, TRUE,
        SubWindow, (IPTR)(ed->win = WindowObject,
            MUIA_Window_Title, (IPTR)"Backlight",
            MUIA_Window_ID, MAKE_ID('B', 'K', 'L', 'T'),
            WindowContents, (IPTR)(VGroup,
                Child, (IPTR)(top = ColGroup(2),
                    GroupFrame,
                    Child, (IPTR)Label1("Brightness:"),
                    Child, (IPTR)(ed->slider = SliderObject,
                        MUIA_Numeric_Min, BACKLIGHT_MIN_PERCENT,
                        MUIA_Numeric_Max, 100,
                        MUIA_Numeric_Format, (IPTR)"%ld %%",
                        MUIA_Numeric_Value, ed->panels[0].percent,
                        MUIA_CycleChain, TRUE,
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

    if (ed->count > 1)
    {
        Object *label = Label1("Monitor:");

        ed->cycle = CycleObject,
            MUIA_Cycle_Entries, (IPTR)ed->labels,
            MUIA_CycleChain, TRUE,
        End;
        if (!label || !ed->cycle)
        {
            if (label)
                MUI_DisposeObject(label);
            if (ed->cycle)
                MUI_DisposeObject(ed->cycle);
            MUI_DisposeObject(ed->app);
            return FALSE;
        }
        DoMethod(top, OM_ADDMEMBER, (IPTR)label);
        DoMethod(top, OM_ADDMEMBER, (IPTR)ed->cycle);
        DoMethod(ed->cycle, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime,
                 (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_MONITOR);
    }

    DoMethod(ed->win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_CANCEL);
    DoMethod(save, MUIM_Notify, MUIA_Pressed, FALSE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_SAVE);
    DoMethod(use, MUIM_Notify, MUIA_Pressed, FALSE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_USE);
    DoMethod(cancel, MUIM_Notify, MUIA_Pressed, FALSE,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_CANCEL);
    DoMethod(ed->slider, MUIM_Notify, MUIA_Numeric_Value, MUIV_EveryTime,
             (IPTR)ed->app, 2, MUIM_Application_ReturnID, ID_LEVEL);
    return TRUE;
}

static void editor_cancel(struct Editor *ed)
{
    ULONG i;

    for (i = 0; i < ed->count; ++i)
        panel_set_level(&ed->panels[i], ed->panels[i].start_level);
}

/* TRUE when the editor should close. */
static BOOL editor_handle(struct Editor *ed, ULONG id)
{
    CONST_STRPTR error;
    IPTR value = 0;

    switch (id)
    {
    case ID_SAVE:
    case ID_USE:
        error = editor_store(ed, id == ID_SAVE);
        if (error)
        {
            editor_message(ed, error);
            return FALSE;
        }
        return TRUE;

    case ID_CANCEL:
        editor_cancel(ed);
        return TRUE;

    case ID_MONITOR:
        get(ed->cycle, MUIA_Cycle_Active, &value);
        if (value < ed->count)
        {
            ed->current = value;
            nnset(ed->slider, MUIA_Numeric_Value,
                  ed->panels[ed->current].percent);
        }
        break;

    case ID_LEVEL:
        get(ed->slider, MUIA_Numeric_Value, &value);
        panel_set_percent(&ed->panels[ed->current], value);
        break;
    }
    return FALSE;
}

static int editor_run(struct Editor *ed)
{
    ULONG signals = 0;
    BOOL done = FALSE;

    if (!editor_build(ed))
        return RETURN_FAIL;
    set(ed->win, MUIA_Window_Open, TRUE);

    while (!done)
    {
        ULONG id = DoMethod(ed->app, MUIM_Application_NewInput,
                            (IPTR)&signals);

        if (id == (ULONG)MUIV_Application_ReturnID_Quit)
            done = editor_handle(ed, ID_CANCEL);
        else if (id)
            done = editor_handle(ed, id);
        else if (signals)   /* only when no ID is left in the queue */
        {
            signals = Wait(signals | SIGBREAKF_CTRL_C);
            if (signals & SIGBREAKF_CTRL_C)
                done = editor_handle(ed, ID_CANCEL);
        }
    }
    set(ed->win, MUIA_Window_Open, FALSE);
    MUI_DisposeObject(ed->app);
    return RETURN_OK;
}

enum
{
    ARG_LEVEL,
    ARG_MONITOR,
    ARG_USE,
    ARG_SAVE,
    ARG_COUNT
};

static int shell_run(struct Editor *ed, const IPTR *args)
{
    CONST_STRPTR error = NULL;
    LONG only = args[ARG_MONITOR] ? *(const LONG *)args[ARG_MONITOR] : 0;

    if (args[ARG_MONITOR] && (only < 1 || (ULONG)only > ed->count))
    {
        Printf("MONITOR is from 1 to %lu.\n", ed->count);
        return RETURN_ERROR;
    }
    if (args[ARG_LEVEL])
    {
        LONG percent = *(const LONG *)args[ARG_LEVEL];
        ULONG i;

        if (percent < BACKLIGHT_MIN_PERCENT || percent > 100)
        {
            Printf("LEVEL is from %ld to 100 percent.\n",
                   (LONG)BACKLIGHT_MIN_PERCENT);
            return RETURN_ERROR;
        }
        for (i = 0; i < ed->count; ++i)
            if (!only || (ULONG)only == i + 1)
                panel_set_percent(&ed->panels[i], percent);
    }
    if (args[ARG_USE] || args[ARG_SAVE])
        error = editor_store(ed, args[ARG_SAVE] != 0);
    if (error)
    {
        Printf("%s\n", error);
        return RETURN_ERROR;
    }
    return RETURN_OK;
}

int main(int argc, char **argv)
{
    static const char no_control[] =
        "No monitor of this system has a backlight that can be controlled.";
    static struct Editor ed;
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR window_ptr = me->pr_WindowPtr;
    IPTR args[ARG_COUNT] = { 0 };
    struct RDArgs *rda = NULL;
    BOOL shell;
    int rc = RETURN_FAIL;

    (void)argv;
    if (argc)
    {
        rda = ReadArgs("LEVEL/N,MONITOR/K/N,USE/S,SAVE/S", args, NULL);
        if (!rda)
        {
            PrintFault(IoErr(), "Backlight");
            return RETURN_FAIL;
        }
    }
    shell = args[ARG_LEVEL] || args[ARG_MONITOR] || args[ARG_USE]
         || args[ARG_SAVE];

    /* File errors are reported by the editor, not by DOS requesters (a
       write to a read-only ENVARC: would raise one). */
    me->pr_WindowPtr = (APTR)-1;
    if (editor_init(&ed))
        rc = shell ? shell_run(&ed, args) : editor_run(&ed);
    else if (shell)
        Printf("%s\n", no_control);
    else
        MUI_Request(NULL, NULL, 0, "Backlight", "_OK", (STRPTR)no_control,
                    TAG_DONE);
    if (ed.monitors)
        FreeMonitorList(ed.monitors);

    me->pr_WindowPtr = window_ptr;
    if (rda)
        FreeArgs(rda);
    return rc;
}
