/****** PrintQueue
    NAME
        PrintQueue -- Monitor and control spooled print jobs.

    SYNOPSIS
        PrintQueue

    LOCATION
        SYS:Tools

    FUNCTION
        Displays jobs managed by printspool.device, with their title,
        printer unit, size (rounded up to units of 1024 bytes) and state.
        The list refreshes every second.
        The spool directory is SPOOL: if present, otherwise T:PrintSpool.
        Select a job to control it:

        Hold - Hold a waiting job or pause an active transfer between blocks.
        Release - Remove the hold on a job.
        Stop - Stop an active transfer and retain the job on hold.
            A waiting job is simply held.
        Restart - Request a new transfer from the beginning of an active
            job, or release a waiting job.
        Cancel job - Request cancellation of the selected job.
        Cancel all - Request cancellation of all listed jobs that have
            finished spooling, across all printer units.

        Select Unit 0 through Unit 9 in the Queue control to pause or
        resume that unit's queue. Pause queue and Resume queue act on the
        selected unit, independently of the selected job.

    NOTES
        Jobs still being spooled cannot be controlled by the job buttons.
        A paused active transfer retains the open output device.
        Restarting a job or releasing a stopped job sends it from the
        beginning. Pages already printed may be printed again.
        Cancellation cannot undo pages already printed. Control requests
        are processed by the spooler; they need not take effect immediately.
        Close the window to quit PrintQueue, not the spooler.
*******/

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    PrintQueue - the jobs printspool.device holds: their printer unit, size and
    state, with the spooler's progress. Jobs are held, released, stopped (kept,
    held), restarted (sent again from the start) and cancelled, and each unit's
    queue paused and resumed, from here rather than by the applications.
*/

#include <aros/asmcall.h>
#include <aros/text.h>

static UBYTE text033bjob[] = "\033bJob";
static UBYTE text033bunit[] = "\033bUnit";
static UBYTE text033bsize[] = "\033bSize";
static UBYTE text033bstate[] = "\033bState";

#include <clib/alib_protos.h>
#include <dos/dos.h>
#include <dos/var.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <devices/printer.h>
#include <libraries/mui.h>

#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <proto/utility.h>

#include <stdio.h>
#include <string.h>

#define REFRESH_MS 1000

const char version[] = "$VER: PrintQueue 1.2 (9.11.2026)";

struct Job
{
    TEXT name[64];      /* without the suffix */
    TEXT title[200];    /* "Application: Document" from <job>.info, else the name */
    TEXT unit[8];
    TEXT size[16];
    TEXT state[128];
    BOOL writing;       /* still being spooled */
};

static Object *app, *win, *list, *status, *cancel, *cancel_all;
static Object *hold, *release, *stop, *restart, *queue_unit, *pause_queue, *resume_queue;
static CONST_STRPTR unit_names[] = { AROS_CONST_STRPTR("Unit 0"), AROS_CONST_STRPTR("Unit 1"), AROS_CONST_STRPTR("Unit 2"), AROS_CONST_STRPTR("Unit 3"), AROS_CONST_STRPTR("Unit 4"),
    AROS_CONST_STRPTR("Unit 5"), AROS_CONST_STRPTR("Unit 6"), AROS_CONST_STRPTR("Unit 7"), AROS_CONST_STRPTR("Unit 8"), AROS_CONST_STRPTR("Unit 9"), NULL };
static TEXT spool_dir[256];

AROS_UFH3(APTR, construct_func, AROS_UFHA(struct Hook *, hook, A0),
    AROS_UFHA(APTR, pool, A2), AROS_UFHA(struct Job *, job, A1))
{
    AROS_USERFUNC_INIT
    struct Job *copy = AllocPooled(pool, sizeof(*copy));

    if (copy != NULL)
        *copy = *job;
    return copy;
    AROS_USERFUNC_EXIT
}

AROS_UFH3(void, destruct_func, AROS_UFHA(struct Hook *, hook, A0),
    AROS_UFHA(APTR, pool, A2), AROS_UFHA(struct Job *, job, A1))
{
    AROS_USERFUNC_INIT
    FreePooled(pool, job, sizeof(*job));
    AROS_USERFUNC_EXIT
}

AROS_UFH3(void, display_func, AROS_UFHA(struct Hook *, hook, A0),
    AROS_UFHA(STRPTR *, columns, A2), AROS_UFHA(struct Job *, job, A1))
{
    AROS_USERFUNC_INIT
    if (job == NULL)
    {
        columns[0] = text033bjob;
        columns[1] = text033bunit;
        columns[2] = text033bsize;
        columns[3] = text033bstate;
    }
    else
    {
        columns[0] = job->title;
        columns[1] = job->unit;
        columns[2] = job->size;
        columns[3] = job->state;
    }
    AROS_USERFUNC_EXIT
}

static struct Hook construct_hook, destruct_hook, display_hook;

/* Where printspool.device keeps its jobs: SPOOL: when that is assigned, else T:PrintSpool. */
static void read_spool_dir(void)
{
    struct DosList *dl = LockDosList(LDF_ALL | LDF_READ);
    BOOL spool = FindDosEntry(dl, "SPOOL", LDF_ALL) != NULL;

    UnLockDosList(LDF_ALL | LDF_READ);
    strcpy(AROS_CHAR_BUFFER(spool_dir), spool ? "SPOOL:" : "T:PrintSpool");
}

/* The spooler's state line, and the job it names ("" when idle). */
static void spooler_state(STRPTR line, LONG size, STRPTR active, LONG asize)
{
    STRPTR colon;

    if (GetVar("PrintSpool/Status", line, size, GVF_GLOBAL_ONLY) <= 0)
        strcpy(AROS_CHAR_BUFFER(line), "idle");
    active[0] = '\0';
    colon = AROS_STRPTR_BUFFER(strchr(AROS_CSTR(line), ':'));
    if (colon != NULL && colon - line < asize)
    {
        CopyMem(line, active, colon - line);
        active[colon - line] = '\0';
    }
}

/* "Application: Document" from the job's .info file, or its name. */
static void job_title(struct Job *job)
{
    TEXT path[300], line[160], app[64] = "", doc[128] = "";
    BPTR file;

    strcpy(AROS_CHAR_BUFFER(path), AROS_CSTR(spool_dir));
    AddPart(path, job->name, sizeof(path));
    strcat(AROS_CHAR_BUFFER(path), ".info");
    if ((file = Open(path, MODE_OLDFILE)) != BNULL)
    {
        while (FGets(file, line, sizeof(line)) != NULL)
        {
            line[strcspn(AROS_CSTR(line), "\n")] = '\0';
            if (strncmp(AROS_CSTR(line), "Application=", 12) == 0)
                snprintf(AROS_CHAR_BUFFER(app), sizeof(app), "%s", line + 12);
            else if (strncmp(AROS_CSTR(line), "Document=", 9) == 0)
                snprintf(AROS_CHAR_BUFFER(doc), sizeof(doc), "%s", line + 9);
        }
        Close(file);
    }
    if (app[0] != '\0' && doc[0] != '\0')
        snprintf(AROS_CHAR_BUFFER(job->title), sizeof(job->title), "%s: %s", app, doc);
    else if (app[0] != '\0' || doc[0] != '\0')
        snprintf(AROS_CHAR_BUFFER(job->title), sizeof(job->title), "%s", app[0] != '\0' ? app : doc);
    else
        snprintf(AROS_CHAR_BUFFER(job->title), sizeof(job->title), "%s", job->name);
}

static void job_flag_path(struct Job *job, CONST_STRPTR suffix, STRPTR path, LONG size)
{
    strcpy(AROS_CHAR_BUFFER(path), AROS_CSTR(spool_dir));
    AddPart(path, job->name, size);
    strcat(AROS_CHAR_BUFFER(path), AROS_CSTR(suffix));
}

static BOOL job_flag(struct Job *job, CONST_STRPTR suffix)
{
    TEXT path[300];
    BPTR lock;

    job_flag_path(job, suffix, path, sizeof(path));
    if ((lock = Lock(path, SHARED_LOCK)) == BNULL)
        return FALSE;
    UnLock(lock);
    return TRUE;
}

/* "held", with the spooler's reason when it held the job itself. */
static void held_state(struct Job *job)
{
    TEXT path[300], why[100];
    BPTR file;
    LONG len;

    strcpy(AROS_CHAR_BUFFER(job->state), "held");
    job_flag_path(job, AROS_CONST_STRPTR(".hold"), path, sizeof(path));
    if ((file = Open(path, MODE_OLDFILE)) == BNULL)
        return;
    if (FGets(file, why, sizeof(why)) != NULL && (len = strlen(AROS_CSTR(why))) > 0)
    {
        if (why[len - 1] == '\n')
            why[len - 1] = '\0';
        snprintf(AROS_CHAR_BUFFER(job->state), sizeof(job->state), "held: %s", why);
    }
    Close(file);
}

/* The spooler acts on <job><suffix> (.hold, .stop, .restart, .cancel). */
static void set_job_flag(struct Job *job, CONST_STRPTR suffix, BOOL on)
{
    TEXT path[300];
    BPTR file;

    job_flag_path(job, suffix, path, sizeof(path));
    if (!on)
        DeleteFile(path);
    else if ((file = Open(path, MODE_NEWFILE)) != BNULL)
        Close(file);
}

static BOOL queue_paused(CONST_STRPTR unit)
{
    TEXT paused[40];

    return GetVar("PrintSpool/Paused", paused, sizeof(paused), GVF_GLOBAL_ONLY) > 0
        && unit[0] != '\0' && strchr(AROS_CSTR(paused), unit[0]) != NULL;
}

/* Pauses or resumes a unit's queue: CMD_STOP or CMD_START on printspool.device,
   opened for its settings so that no job is started. */
static void control_queue(LONG unit, UWORD command)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = port != NULL ? (struct IOStdReq *)CreateIORequest(port, sizeof(*io)) : NULL;

    if (io != NULL && OpenDevice("printspool.device", unit, (struct IORequest *)io, PRDOF_SETTINGS) == 0)
    {
        io->io_Command = command;
        DoIO((struct IORequest *)io);
        CloseDevice((struct IORequest *)io);
    }
    if (io != NULL)
        DeleteIORequest((struct IORequest *)io);
    if (port != NULL)
        DeleteMsgPort(port);
}

static void refresh(void)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    TEXT line[200], active[64], selected[64] = "";
    struct Job *sel = NULL;
    BPTR lock;
    LONG count = 0, i, n;

    read_spool_dir();
    spooler_state(line, sizeof(line), active, sizeof(active));
    DoMethod(list, MUIM_List_GetEntry, MUIV_List_GetEntry_Active, &sel);
    if (sel != NULL)
        strcpy(AROS_CHAR_BUFFER(selected), AROS_CSTR(sel->name));

    set(list, MUIA_List_Quiet, TRUE);
    DoMethod(list, MUIM_List_Clear);
    lock = Lock(spool_dir, SHARED_LOCK);
    if (lock != BNULL && fib != NULL && Examine(lock, fib))
    {
        while (ExNext(lock, fib))
        {
            struct Job job;
            LONG len = strlen(AROS_CSTR(fib->fib_FileName));
            STRPTR u;

            memset(&job, 0, sizeof(job));
            if (len > 4 && strcmp(AROS_CSTR(fib->fib_FileName + len - 4), ".job") == 0)
                job.writing = FALSE;
            else if (len > 4 && strcmp(AROS_CSTR(fib->fib_FileName + len - 4), ".tmp") == 0)
                job.writing = TRUE;
            else
                continue;
            if (len - 4 >= (LONG)sizeof(job.name))
                continue;
            CopyMem(fib->fib_FileName, job.name, len - 4);
            job.name[len - 4] = '\0';
            job_title(&job);
            u = AROS_STRPTR_BUFFER(strstr(AROS_CSTR(job.name), "-u"));
            snprintf(AROS_CHAR_BUFFER(job.unit), sizeof(job.unit), "%s", u != NULL ? (const char *)u + 2 : "?");
            snprintf(AROS_CHAR_BUFFER(job.size), sizeof(job.size), "%ld KB", (long)((fib->fib_Size + 1023) / 1024));
            if (job.writing)
                strcpy(AROS_CHAR_BUFFER(job.state), "being spooled");
            else if (strcmp(AROS_CSTR(job.name), AROS_CSTR(active)) == 0)
                snprintf(AROS_CHAR_BUFFER(job.state), sizeof(job.state), "%s", line + strlen(AROS_CSTR(active)) + 2);
            else if (job_flag(&job, AROS_CONST_STRPTR(".hold")))
                held_state(&job);
            else if (queue_paused(job.unit))
                strcpy(AROS_CHAR_BUFFER(job.state), "queue paused");
            else
                strcpy(AROS_CHAR_BUFFER(job.state), "queued");
            /* Sorted by name, which is the order the spooler prints in. */
            n = 0;
            get(list, MUIA_List_Entries, &n);
            for (i = 0; i < n; i++)
            {
                struct Job *other = NULL;

                DoMethod(list, MUIM_List_GetEntry, i, &other);
                if (other != NULL && strcmp(AROS_CSTR(job.name), AROS_CSTR(other->name)) < 0)
                    break;
            }
            DoMethod(list, MUIM_List_InsertSingle, &job, i);
            count++;
        }
    }
    if (lock != BNULL)
        UnLock(lock);
    FreeDosObject(DOS_FIB, fib);

    n = 0;
    get(list, MUIA_List_Entries, &n);
    for (i = 0; i < n && selected[0] != '\0'; i++)
    {
        struct Job *other = NULL;

        DoMethod(list, MUIM_List_GetEntry, i, &other);
        if (other != NULL && strcmp(AROS_CSTR(other->name), AROS_CSTR(selected)) == 0)
            set(list, MUIA_List_Active, i);
    }
    set(list, MUIA_List_Quiet, FALSE);

    snprintf(AROS_CHAR_BUFFER(line + strlen(AROS_CSTR(line))), sizeof(line) - strlen(AROS_CSTR(line)), "  -  %ld job%s in %s",
        (long)count, count == 1 ? "" : "s", spool_dir);
    set(status, MUIA_Text_Contents, line);
}

/* The timer input handler calls one method without arguments: this
   object's only method refreshes the list. */
#define MUIM_PrintQueue_Refresh (TAG_USER | 0x50510001)

static struct MUI_CustomClass *refresher_class;

BOOPSI_DISPATCHER(IPTR, refresher_dispatcher, cl, obj, msg)
{
    if (msg->MethodID == MUIM_PrintQueue_Refresh)
    {
        refresh();
        return 0;
    }
    return DoSuperMethodA(cl, obj, msg);
}
BOOPSI_DISPATCHER_END

/* A job is dropped by the spooler when <job>.cancel exists. */
static void cancel_job(struct Job *job)
{
    set_job_flag(job, AROS_CONST_STRPTR(".cancel"), TRUE);
}

/* Whether the spooler is sending this job now. */
static BOOL job_active(struct Job *job)
{
    TEXT line[200], active[64];

    spooler_state(line, sizeof(line), active, sizeof(active));
    return strcmp(AROS_CSTR(job->name), AROS_CSTR(active)) == 0;
}

int main(void)
{
    struct MUI_InputHandlerNode timer;
    Object *refresher;
    ULONG sigs = 0;
    BOOL running = TRUE;

    construct_hook.h_Entry = construct_func;
    destruct_hook.h_Entry = destruct_func;
    display_hook.h_Entry = display_func;

    app = ApplicationObject,
        MUIA_Application_Title, (IPTR)"PrintQueue",
        MUIA_Application_Version, (IPTR)version,
        MUIA_Application_Description, (IPTR)"Jobs waiting for the printer",
        MUIA_Application_Base, (IPTR)"PRINTQUEUE",
        SubWindow, (IPTR)(win = WindowObject,
            MUIA_Window_Title, (IPTR)"Print Queue",
            MUIA_Window_ID, MAKE_ID('P', 'R', 'Q', 'U'),
            MUIA_Window_Width, MUIV_Window_Width_Screen(40),
            MUIA_Window_Height, MUIV_Window_Height_Screen(35),
            WindowContents, (IPTR)(VGroup,
                Child, (IPTR)(ListviewObject,
                    MUIA_Listview_List, (IPTR)(list = ListObject,
                        InputListFrame,
                        MUIA_List_Format, (IPTR)"BAR,BAR P=\033r,BAR P=\033r,",
                        MUIA_List_Title, TRUE,
                        MUIA_List_ConstructHook, (IPTR)&construct_hook,
                        MUIA_List_DestructHook, (IPTR)&destruct_hook,
                        MUIA_List_DisplayHook, (IPTR)&display_hook,
                        End),
                    End),
                Child, (IPTR)(status = TextObject, TextFrame, MUIA_Background, MUII_TextBack, End),
                Child, (IPTR)(HGroup,
                    Child, (IPTR)(hold = SimpleButton("_Hold")),
                    Child, (IPTR)(release = SimpleButton("R_elease")),
                    Child, (IPTR)(stop = SimpleButton("_Stop")),
                    Child, (IPTR)(restart = SimpleButton("Res_tart")),
                    Child, (IPTR)(cancel = SimpleButton("_Cancel job")),
                    Child, (IPTR)(cancel_all = SimpleButton("Cancel _all")),
                    End),
                Child, (IPTR)(HGroup,
                    Child, (IPTR)Label1("Queue"),
                    Child, (IPTR)(queue_unit = CycleObject, MUIA_Cycle_Entries, (IPTR)unit_names, End),
                    Child, (IPTR)(pause_queue = SimpleButton("_Pause queue")),
                    Child, (IPTR)(resume_queue = SimpleButton("Res_ume queue")),
                    End),
                End),
            End),
        End;
    if (app == NULL)
        return RETURN_FAIL;

    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (IPTR)app, 2,
        MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
    DoMethod(cancel, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, 1);
    DoMethod(cancel_all, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, 2);
    DoMethod(hold, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, 3);
    DoMethod(release, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, 4);
    DoMethod(stop, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, 5);
    DoMethod(restart, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, 6);
    DoMethod(pause_queue, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, 7);
    DoMethod(resume_queue, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, 8);

    refresher_class = MUI_CreateCustomClass(NULL, (ClassID)MUIC_Notify, NULL, 0, refresher_dispatcher);
    refresher = refresher_class != NULL ? NewObject(refresher_class->mcc_Class, NULL, TAG_END) : NULL;
    if (refresher == NULL)
    {
        MUI_DisposeObject(app);
        return RETURN_FAIL;
    }
    memset(&timer, 0, sizeof(timer));
    timer.ihn_Object = refresher;
    timer.ihn_Flags = MUIIHNF_TIMER;
    timer.ihn_Millis = REFRESH_MS;
    timer.ihn_Method = MUIM_PrintQueue_Refresh;
    DoMethod(app, MUIM_Application_AddInputHandler, (IPTR)&timer);

    refresh();
    set(win, MUIA_Window_Open, TRUE);
    while (running)
    {
        IPTR id = DoMethod(app, MUIM_Application_NewInput, (IPTR)&sigs);

        switch (id)
        {
        case MUIV_Application_ReturnID_Quit:
            running = FALSE;
            break;
        case 1:
        {
            struct Job *job = NULL;

            DoMethod(list, MUIM_List_GetEntry, MUIV_List_GetEntry_Active, &job);
            if (job != NULL && !job->writing)
                cancel_job(job);
            refresh();
            break;
        }
        case 2:
        {
            LONG n = 0, i;

            get(list, MUIA_List_Entries, &n);
            for (i = 0; i < n; i++)
            {
                struct Job *job = NULL;

                DoMethod(list, MUIM_List_GetEntry, i, &job);
                if (job != NULL && !job->writing)
                    cancel_job(job);
            }
            refresh();
            break;
        }
        case 3:
        case 4:
        case 5:
        case 6:
        {
            struct Job *job = NULL;

            DoMethod(list, MUIM_List_GetEntry, MUIV_List_GetEntry_Active, &job);
            if (job == NULL || job->writing)
                break;
            if (id == 3)
                set_job_flag(job, AROS_CONST_STRPTR(".hold"), TRUE);
            else if (id == 4)
                set_job_flag(job, AROS_CONST_STRPTR(".hold"), FALSE);
            else if (id == 5)
                /* one not being sent is simply held */
                set_job_flag(job, AROS_CONST_STRPTR(job_active(job) ? ".stop" : ".hold"), TRUE);
            else if (job_active(job))
                set_job_flag(job, AROS_CONST_STRPTR(".restart"), TRUE);
            else
                /* sent from the start once it is released */
                set_job_flag(job, AROS_CONST_STRPTR(".hold"), FALSE);
            refresh();
            break;
        }
        case 7:
        case 8:
        {
            IPTR unit = 0;

            get(queue_unit, MUIA_Cycle_Active, &unit);
            control_queue((LONG)unit, id == 7 ? CMD_STOP : CMD_START);
            refresh();
            break;
        }
        default:
            break;
        }
        if (running && sigs)
        {
            sigs = Wait(sigs | SIGBREAKF_CTRL_C);
            if (sigs & SIGBREAKF_CTRL_C)
                running = FALSE;
        }
    }
    DoMethod(app, MUIM_Application_RemInputHandler, (IPTR)&timer);
    MUI_DisposeObject(app);
    DisposeObject(refresher);
    MUI_DeleteCustomClass(refresher_class);
    return RETURN_OK;
}
