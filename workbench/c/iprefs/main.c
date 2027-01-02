/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
        
    Desc: Iprefs
*/
/******************************************************************************


    NAME

        Iprefs

    SYNOPSIS

        (N/A)

    LOCATION

        C:

    FUNCTION

    Initialises preferences files on startup.

    INPUTS

    RESULT

    NOTES
    This is a command executed on startup by the s:startup-sequence script file.
    So no actual need of the command afterwards.
        
    EXAMPLE

    BUGS

    SEE ALSO
        
    Decoration
        
    INTERNALS

    HISTORY
        
******************************************************************************/

#include "global.h"
#include <aros/text.h>

static UBYTE textIntuitionLibrary[] = "intuition.library";
static UBYTE textGraphicsLibrary[] = "graphics.library";
static UBYTE textUtilityLibrary[] = "utility.library";
static UBYTE textIffparseLibrary[] = "iffparse.library";
static UBYTE textLocaleLibrary[] = "locale.library";
static UBYTE textKeymapLibrary[] = "keymap.library";
static UBYTE textKmsLibrary[] = "kms.library";
static UBYTE textLayersLibrary[] = "layers.library";
static UBYTE textDatatypesLibrary[] = "datatypes.library";
static UBYTE textDiskfontLibrary[] = "diskfont.library";
static UBYTE textInput[] = "input";
static UBYTE textLocale[] = "locale";
static UBYTE textFont[] = "font";
static UBYTE textPalette[] = "palette";
static UBYTE textWbpattern[] = "wbpattern";
static UBYTE textIcontrol[] = "icontrol";
static UBYTE textScreenmode[] = "screenmode";
static UBYTE textSerial[] = "serial";
static UBYTE textPrinter[] = "printer";
static UBYTE textPointer[] = "pointer";
static UBYTE textOverscan[] = "overscan";
static UBYTE textBacklight[] = "backlight";
static UBYTE textIprefs[] = "IPrefs";
static UBYTE textOk[] = "Ok";
static UBYTE textErrorExpandingEnvToFullName[] = "Error expanding \"ENV:\" to full name!";
static UBYTE textCanTCreateNotificationMsgPortN[] = "Can't create notification msg port!\n";
static UBYTE textPrefsFilenameTooLongN[] = "Prefs filename too long!\n";
static UBYTE textOutOfMemory[] = "Out of memory!";

#include "trackdiskprefs.h"

#include <dos/dostags.h>

#include <aros/debug.h>

#include <aros/detach.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/*********************************************************************************************/

static const struct libinfo
{
    APTR        var;
    STRPTR      name;
    WORD        version;
    BOOL        nocloseafterpatch;
    BOOL        optional;           /* missing only disables a feature */
}
libtable[] =
{
    {&IntuitionBase     , textIntuitionLibrary           , 39, FALSE, .optional = 0 },
    {&GfxBase           , textGraphicsLibrary            , 39, FALSE, .optional = 0 },
    {&UtilityBase       , textUtilityLibrary             , 39, TRUE, .optional = 0 },
    {&IFFParseBase      , textIffparseLibrary            , 39, FALSE, .optional = 0 },
    {&LocaleBase        , textLocaleLibrary              , 39, TRUE, .optional = 0 },
    {&KeymapBase        , textKeymapLibrary              , 39, FALSE, .optional = 0 },
    {&KMSBase           , textKmsLibrary                 , 3,  FALSE, TRUE },
    {&LayersBase        , textLayersLibrary              , 39, FALSE, .optional = 0 },
    {&DataTypesBase     , textDatatypesLibrary           , 39, FALSE, .optional = 0 },
    {&DiskfontBase      , textDiskfontLibrary            , 39, FALSE, .optional = 0 },
    { 0 }
};

/*********************************************************************************************/

static struct prefinfo
{
    STRPTR                  filename;
    STRPTR                  filenamebuffer;
    void                    (*func)(STRPTR);
    struct NotifyRequest    nr;
    BOOL                    notifystarted;
}
preftable[] =
{
    {textInput        , inputprefsname     , InputPrefs_Handler, .nr = { 0 } },
    {textLocale       , localeprefsname    , LocalePrefs_Handler, .nr = { 0 } }, /* Keep before font */
    {textFont         , fontprefsname      , FontPrefs_Handler, .nr = { 0 } },
    {textPalette      , paletteprefsname   , PalettePrefs_Handler, .nr = { 0 } },
    {textWbpattern    , patternprefsname   , WBPatternPrefs_Handler, .nr = { 0 } },
    {textIcontrol     , icontrolprefsname  , IControlPrefs_Handler, .nr = { 0 } },
    {textScreenmode   , screenmodeprefsname, ScreenModePrefs_Handler, .nr = { 0 } },
    {textSerial       , serialprefsname    , SerialPrefs_Handler, .nr = { 0 } },
    {textPrinter      , printerprefsname   , PrinterPrefs_Handler, .nr = { 0 } },
    {textPointer      , pointerprefsname   , PointerPrefs_Handler, .nr = { 0 } },
    {textOverscan     , overscanprefsname  , NULL, .nr = { 0 } },
    {textBacklight    , backlightprefsname , BacklightPrefs_Handler, .nr = { 0 } },
    { 0 }

};

/*********************************************************************************************/

static ULONG        notifysig;

/*********************************************************************************************/

static void CloseLibs(void);
static void KillNotifications(void);

/*********************************************************************************************/

LONG ShowMessage(STRPTR title, STRPTR text, STRPTR gadtext)
{
    struct EasyStruct es;

    es.es_StructSize   = sizeof(es);
    es.es_Flags        = 0;
    es.es_Title        = title;
    es.es_TextFormat   = text;
    es.es_GadgetFormat = gadtext;

    return EasyRequestArgs(NULL, &es, NULL, NULL);
}
/*********************************************************************************************/

static void Cleanup(STRPTR msg)
{
    if (msg)
    {
        if (IntuitionBase /* && !((struct Process *)FindTask(NULL))->pr_CLI */)
        {
            ShowMessage(textIprefs, msg, textOk);
        }
    }


    KillNotifications();
    RootPatternCleanup();
    CloseLibs();
    Detach();

    exit(prog_exitcode);
}


/*********************************************************************************************/

static void OpenLibs(void)
{
    const struct libinfo *li;

    for (li = libtable; li->var; li++)
    {
        if (!((*(struct Library **)li->var) = OpenLibrary(li->name,
                                                          li->version)))
        {
            if (li->optional)
            {
                D(bug("IPrefs: %s V%d not available\n", li->name,
                      li->version));
                continue;
            }
            sprintf(AROS_CHAR_BUFFER(s), "Can't open %s V%d!", li->name, li->version);
            Cleanup(s);
        }
    }
}

/*********************************************************************************************/

static void CloseLibs(void)
{
    const struct libinfo *li;

    for(li = libtable; li->var; li++)
    {
        if (!patches_installed || !li->nocloseafterpatch)
        {
            if (*(struct Library **)li->var) CloseLibrary((*(struct Library **)li->var));
        }
    }
}

/*********************************************************************************************/

static void GetENVName(void)
{
    BPTR lock;
    BOOL ok = FALSE;
    
    lock = Lock("ENV:", SHARED_LOCK);
    if (lock)
    {
        if (NameFromLock(lock, envname, 256)) ok = TRUE;
        UnLock(lock);
    }
    
    if (!ok) Cleanup(textErrorExpandingEnvToFullName);
}

/*********************************************************************************************/

static void StartNotifications(void)
{
    WORD i;
    
    notifyport = CreateMsgPort();
    if (!notifyport) Cleanup(textCanTCreateNotificationMsgPortN);
    
    notifysig = 1L << notifyport->mp_SigBit;
    
    for(i = 0; preftable[i].filename; i++)
    {
        strncpy(AROS_CHAR_BUFFER(preftable[i].filenamebuffer), AROS_CSTR(envname), 256);
        AddPart(preftable[i].filenamebuffer, "Sys", 256);
        AddPart(preftable[i].filenamebuffer, preftable[i].filename, 256);
        if (strlen(AROS_CSTR(preftable[i].filenamebuffer)) < 250)
            strcat(AROS_CHAR_BUFFER(preftable[i].filenamebuffer), ".prefs");
        else
        {
            D(bug("Filename too long for %s prefs\n", preftable[i].filename));
            Cleanup(textPrefsFilenameTooLongN);
        }

        preftable[i].nr.nr_Name                 = preftable[i].filenamebuffer;
        preftable[i].nr.nr_UserData             = i;
        preftable[i].nr.nr_Flags                = NRF_SEND_MESSAGE | NRF_NOTIFY_INITIAL;
        preftable[i].nr.nr_stuff.nr_Msg.nr_Port = notifyport;
        
        D(bug("\nTrying to start notification for file \"%s\".\n", preftable[i].filenamebuffer));
        
        if (StartNotify(&preftable[i].nr))
        {
            D(bug("Notification successfully started.\n"));
            
            preftable[i].notifystarted = TRUE;
        }
        else
        {
            D(bug("Notification start failed!! Continuing anyway!\n"));
        }

    } /* for(i = 0; preftable[i].filename; i++) */
}

/*********************************************************************************************/

static void KillNotifications(void)
{
    WORD i;
    
    for(i = 0; preftable[i].filename; i++)
    {
        if (preftable[i].notifystarted)
        {
            EndNotify(&preftable[i].nr);
            preftable[i].notifystarted = FALSE;
        }
    }
    
    if (notifyport)
    {
        DeleteMsgPort(notifyport);
            notifyport = NULL;
            notifysig  = 0;
    }
}

/*********************************************************************************************/

static void PreparePatches(void)
{
    struct IPrefsSem       *sem;
    BOOL                   created_sem = FALSE;

    sem = AllocVec(sizeof(struct IPrefsSem), MEMF_PUBLIC | MEMF_CLEAR);
    if (!sem) Cleanup(textOutOfMemory);

    InitSemaphore(&sem->sem);
    sem->sem.ss_Link.ln_Name = AROS_CHAR_BUFFER(sem->semname);
    strcpy(AROS_CHAR_BUFFER(sem->semname), IPREFS_SEMAPHORE_NAME);

    Forbid();
    if(!(iprefssem = (struct IPrefsSem *)FindSemaphore(IPREFS_SEMAPHORE_NAME)))
    {
        iprefssem = sem;
        AddSemaphore(&iprefssem->sem);
        
        created_sem = TRUE;
    }
    Permit();
    
    if (created_sem)
    {
        InstallPatches();
    }
    else
    {
        FreeVec(sem);
    }
        
}

/*********************************************************************************************/

static void HandleNotify(void)
{
    struct NotifyMessage *msg;

    while((msg = (struct NotifyMessage *)GetMsg(notifyport)))
    {
        WORD id = msg->nm_NReq->nr_UserData;

        D(bug("Received notify message. UserData = %d --> File = \"%s\"\n", id,
                                                                            preftable[id].filenamebuffer));

        if (preftable[id].func)
        {
            preftable[id].func(preftable[id].filenamebuffer);
        }

        ReplyMsg(&msg->nm_ExecMessage);
        
    } /* while((msg = (struct NotifyMessage *)GetMsg(notifyport))) */
}

/*********************************************************************************************/

static void HandleAll(void)
{
    ULONG sigs;

    for(;;)
    {
        sigs = Wait(notifysig | SIGBREAKF_CTRL_C);

        if (sigs & SIGBREAKF_CTRL_C) break;

        if (sigs & notifysig) HandleNotify();

    } /* for(;;) */
}


/*********************************************************************************************/


int __nocommandline = 1;
STRPTR __detached_name = AROS_STRPTR_BUFFER(IPREFS_SEMAPHORE_NAME);

int main(void)
{
    struct Process *myproc = (struct Process *)FindTask(NULL);
    APTR            oldwindowptr;

    OpenLibs();
    ReadTDPrefs();
    GetENVName();
    StartNotifications();
    PreparePatches();

    /* Hold the public IPrefs semaphore while the saved preferences are
       applied. A desktop obtains it shared before it opens the Workbench
       screen, so the screen comes up with the final mode and fonts. */
    ObtainSemaphore(&iprefssem->sem);

    Detach();  // No more console I/O beyond this point.

    /* The initial load runs from the startup sequence, where there is
       nobody to answer a requester yet. Suppress them for its duration;
       live preference changes get them back. */
    oldwindowptr = myproc->pr_WindowPtr;
    myproc->pr_WindowPtr = (APTR)-1;
    HandleNotify();
    myproc->pr_WindowPtr = oldwindowptr;

    ReleaseSemaphore(&iprefssem->sem);

    HandleAll();
    Cleanup(NULL);

    return 0;
}

/*********************************************************************************************/
