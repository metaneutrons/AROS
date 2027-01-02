#include <aros/text.h>
#include "filesystems_utilities.h"

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/muimaster.h>
#include <proto/intuition.h>
#include <clib/alib_protos.h>

#include <dos/dos.h>

#include <exec/exec.h>
#include <exec/memory.h>
#include <exec/rawfmt.h>

#include <libraries/mui.h>

#include <stdint.h>
#include <stdarg.h>
#include <string.h>

#include "locale.h"

#define BUFFER_SIZE 64
#define ERROR_LEN 1023

/*
** Copies every character in a string except for the specified character
**
** Params: s -> Source string pointer
**         d -> Destination string pointer
**         c -> Character that will not be copied
*/
static void strcrem(STRPTR s, STRPTR d, TEXT c)
{
    while (*s)
    {
        if (*s != c)
        {
            *d++ = *s;
        }
        s++;
    }
    *d = 0;
}

/* RAWFMTFUNC_COUNT includes the terminating NUL. Keep the original
 * argument list intact for the second pass. */
static ULONG format_size(CONST_STRPTR format, va_list args)
{
    ULONG n = 0;
    va_list copy;
    va_copy(copy, args);
    VNewRawDoFmt(format, RAWFMTFUNC_COUNT, &n, copy);
    va_end(copy);
    return n;
}

/**
 * Combines several strings into one string according to the format specified by using the VNewRawDoFmt 
 * function.
 *
 * Params: format -> Output string format
 *         vararg -> Strings to combine
 * Result: Concatenated and formatted string
 */
STRPTR CombineString(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    ULONG n = format_size(AROS_CONST_STRPTR(format), args);
    STRPTR text = n ? AllocVec(n, MEMF_ANY) : NULL;
    if (text)
        VNewRawDoFmt(AROS_CONST_STRPTR(format), RAWFMTFUNC_STRING, text, args);
    va_end(args);
    return text;
}

/**
 * Combines several strings into one string according to the format specified by using the VNewRawDoFmt 
 * function.
 *
 * Params: buffer -> Existing string pointer to fill with end result
  *         capacity -> Buffer size including the terminating NUL\n *         format -> Output string format
 *         vararg -> Strings to combine
 */
VOID CombineStringWithBuffer(STRPTR buffer, ULONG capacity, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    ULONG n = format_size(AROS_CONST_STRPTR(format), args);
    if (n && n <= capacity)
        VNewRawDoFmt(AROS_CONST_STRPTR(format), RAWFMTFUNC_STRING, buffer, args);
    else if (capacity)
        buffer[0] = 0;
    va_end(args);
}

/**
 * Checks if given directory is empty
 * 
 * Params: path -> Full path to examine
 * Result: TRUE if empty, FALSE if not 
 */ 
BOOL IsDirectoryEmpty(CONST_STRPTR path)
{
    struct FileInfoBlock *fib = GetFileInfoBlock(path);
    BPTR lock = ReadFileInfoBlockAndLockPath(path, fib); 
    BOOL result = TRUE;

    if (lock)
    {
        result = ExNext(lock, fib);
        UnLock(lock);
    }
    FreeDosObject(DOS_FIB, (APTR)fib);

    return !result;
}

static UWORD countFilesInDirectory(CONST_STRPTR path, struct FileInfoBlock *fib)
{
    BPTR lock = ReadFileInfoBlockAndLockPath(path, fib);
    WORD number = 0;

    if (lock != BNULL)
    {
        BOOL result = ExNext(lock, fib);
        while (result)
        {
            if (fib->fib_DirEntryType == 2)
            {
                STRPTR directory = CombinePath(fib->fib_FileName, path);
                struct FileInfoBlock *dirFib = GetFileInfoBlock(path);
                if (dirFib != NULL)
                {
                    number += countFilesInDirectory(directory, dirFib);
                    FreeDosObject(DOS_FIB, (APTR)dirFib);
                }
                FreeVec(directory);
            }
            else
            {
                number++;
            }
            result = ExNext(lock, fib);
        }
        UnLock(lock);
    }
    return number;
}

/**
 * Recursively count the number of files in a given directory
 * 
 * Params: path -> Full path to examine
 * Result: number of files
 */ 
UWORD CountFiles(CONST_STRPTR path) 
{
    struct FileInfoBlock *fib = GetFileInfoBlock(path);
    WORD number = 0;
    if (fib != NULL)
    {
        if (fib->fib_DirEntryType > 0)
        {
            number = countFilesInDirectory(path, fib);
        }
        else
        {
            number = 1;
        }
        FreeDosObject(DOS_FIB, (APTR)fib);

        STRPTR sourceInfoFilePath = ConstructInfofileName(path);
        if (FileExists(sourceInfoFilePath))
        {
            number++;
        }
        FreeVec(sourceInfoFilePath);
    }
    return number;
}

WORD AskChoice2(APTR appptr, CONST_STRPTR title, CONST_STRPTR strg, CONST_STRPTR gadgets, UWORD selected, BOOL centered)
{
    Object *app, *win, *button, *buttonGroup, *selObject;
    LONG back, old;
    BOOL running = TRUE;
    ULONG signals;
    ULONG id;


    app = (Object *)appptr;

    back = 0;

    if (app)
    {
        win = MUI_NewObject(MUIC_Window,
            MUIA_Window_Title,           title,
            MUIA_Window_Activate,        TRUE,
            MUIA_Window_DepthGadget,     TRUE,
            MUIA_Window_SizeGadget,  FALSE,
            MUIA_Window_AppWindow,      FALSE,
            MUIA_Window_CloseGadget,    FALSE,
            MUIA_Window_Borderless,  FALSE,
            MUIA_Window_TopEdge,        MUIV_Window_TopEdge_Moused,
            MUIA_Window_LeftEdge,       MUIV_Window_LeftEdge_Moused,

            WindowContents, (IPTR)MUI_NewObject(MUIC_Group,
                Child, (IPTR)MUI_NewObject(MUIC_Text,
                    TextFrame,
                    MUIA_InnerLeft,(12),
                    MUIA_InnerRight,(12),
                    MUIA_InnerTop,(12),
                    MUIA_InnerBottom,(12),
                    MUIA_Background, MUII_TextBack,
                    MUIA_Text_PreParse, (IPTR)"\33c",
                    MUIA_Text_Contents, (IPTR)strg,
                TAG_DONE),
                Child, (IPTR)(buttonGroup = MUI_NewObject(MUIC_Group,MUIA_Group_Horiz, TRUE,TAG_DONE)),
            TAG_DONE),
        TAG_DONE);

        old = 0;
        back = 11;
        selObject = NULL;

        DoMethod(app, OM_ADDMEMBER, win);

        while (old != -1)
        {
            UBYTE sourceBuffer[BUFFER_SIZE] = {0}, destinationBuffer[BUFFER_SIZE];
        old = SplitName(gadgets, '|', sourceBuffer, old, BUFFER_SIZE);
            if (old == -1)
            {
                back = 10;
            }

            strcrem(sourceBuffer, destinationBuffer, '_');
            button = SimpleButton(destinationBuffer);

            if (button)
            {
                if ((back - 10) == selected)
                {
                    selObject = button;
                }

                set(button, MUIA_CycleChain, 1);
                DoMethod(buttonGroup, MUIM_Group_InitChange);
                DoMethod(buttonGroup, OM_ADDMEMBER, button);
                DoMethod(buttonGroup, MUIM_Group_ExitChange);

                DoMethod(button, MUIM_Notify, MUIA_Pressed, FALSE, app, 2, MUIM_Application_ReturnID, back);
            }
            back++;
        }

        back = -1;

        if (centered)
        {
            set(win, MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered);
            set(win, MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered);
        }

        if (selObject)
        {
            set(win, MUIA_Window_ActiveObject, selObject);
        }

        set(win, MUIA_Window_Open, TRUE);

        while (running)
        {
            id = DoMethod(app, MUIM_Application_Input, &signals);
            switch (id)
            {
            case MUIV_Application_ReturnID_Quit:
                running = FALSE;
                break;
            case 10:
                running = FALSE;
                back = 0;
                break;
            case 11:
                running = FALSE;
                back = 1;
                break;
            case 12:
                running = FALSE;
                back = 2;
                break;
            case 13:
                running = FALSE;
                back = 3;
                break;
            case 14:
                running = FALSE;
                back = 4;
                break;
            case 15:
                running = FALSE;
                back = 5;
                break;
            case 16:
                running = FALSE;
                back = 6;
                break;
            case 17:
                running = FALSE;
                back = 7;
                break;
            case 18:
                running = FALSE;
                back = 8;
                break;
            }
            if (running && signals)
                Wait(signals);
        }

        set(win, MUIA_Window_Open, FALSE);
        DoMethod(app, OM_REMMEMBER, win);
        MUI_DisposeObject(win);
    }

    return back;
}

/**
 * Displays a request window, can display a set of buttons each with a unique numeric return value
 *
 * Params: title    -> Window title
 *         strg     -> Text displayed
 *         gadgets  -> Buttons provided as a string split by the | character
 *         selected -> Position of the pre-selected button
 *         centered -> Centeres window on screen if true
 *
 * Result: The index of the button pressed, starting with 0
 */
extern Object *_WandererIntern_AppObj;

WORD AskChoice(CONST_STRPTR title, CONST_STRPTR strg, CONST_STRPTR gadgets, UWORD selected, BOOL centered)
{
    return AskChoice2(_WandererIntern_AppObj, title, strg, gadgets, selected, centered);
}

/**
 * Formats an error message and displays it using the AskChoice function
 * 
 * Params: errormessage -> Error message 
 *         ioError      -> Error number from IoErr() function
 *         varargs      -> Additional information used to enrich the error message
 *  
 */
VOID DisplayIOError(CONST_STRPTR errormessage, IPTR ioError, ...)
{
    CONST_STRPTR title = _(MSG_IO_ERROR);
    TEXT buffer[ERROR_LEN + 1];
    va_list args;
    CONST_STRPTR prefix = _(MSG_WANDERER_ERROR_FILE_OPERATION);
    CONST_STRPTR suffix = _(MSG_FAILED_ERROR);
    size_t used = strlen(AROS_CSTR(prefix));

    va_start(args, ioError);
    ULONG n = format_size(errormessage, args);
    if (used < ERROR_LEN && n && n <= ERROR_LEN - used)
    {
        CopyMem(prefix, buffer, used);
        buffer[used++] = '\n';
        VNewRawDoFmt(errormessage, RAWFMTFUNC_STRING, buffer + used, args);
        used += n - 1;
    }
    else
    {
        used = 0;
        buffer[0] = 0;
    }
    va_end(args);

    if (ioError > 0 && used < ERROR_LEN)
    {
        size_t len = strlen(AROS_CSTR(suffix));
        if (len < ERROR_LEN - used)
        {
            buffer[used++] = '\n';
            CopyMem(suffix, buffer + used, len + 1);
            Fault(ioError, buffer, buffer, ERROR_LEN);
        }
    }

    AskChoice(title, buffer, _(MSG_MEN_ICONSCLOSE), 0, TRUE);
}

/**
 * Checks if string ends with .info
 * 
 * Input: path -> Filepath/name string
 * Result: TRUE if filename ends with .info
*/
BOOL CheckIfInfoFile(CONST_STRPTR path)
{
    size_t n = strlen(AROS_CSTR(path));
    return n >= 5 && memcmp(path + n - 5, ".info", 5) == 0;
}

/**
 * Allocates a FileInfoBlock struct and passes it to the DOS Examine function which 
 * fills it with data for the specified path. 
 * 
 * Params: path -> File to be examined
 * Result: FileInfoBlock struct pointer for path or NULL if any error occurs
*/
struct FileInfoBlock *GetFileInfoBlock(CONST_STRPTR path)
{
    struct TagItem DummyTags[] = {{TAG_DONE, 0}};
    struct FileInfoBlock *fib;
    BPTR nLock;


    fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, DummyTags);
    if (fib != NULL)
    {
        nLock = Lock(path, ACCESS_READ);
        if (nLock)
        {
            LONG result = Examine(nLock, fib);

            if (!result)
            {
                FreeDosObject(DOS_FIB, (APTR)fib);
                fib = NULL;
                DisplayIOError(_(MSG_FAILED_TO_READ_FILE_INFO_BLOCK), IoErr(), (IPTR)path);
            }

            UnLock(nLock);
        }
        else
        {
            FreeDosObject(DOS_FIB, (APTR)fib);
            fib = NULL;
            DisplayIOError(_(MSG_FAILED_TO_LOCK_PATH), IoErr(), (IPTR)path);
        }
    }
    else
    {
        DisplayIOError(_(MSG_FAILED_TO_ALLOCATE_MEMORY), -1, (IPTR)path);
    }

    return fib;
}

/**
 * Populates a provided FileInfoBlock struct pointer with data and returns
 * a read lock for the given path.
 * 
 * Params: path -> Full path
 *         fib  -> Pre-allocated FileInfoBlock struct pointer
 * Result: Shared lock for path
 */
BPTR ReadFileInfoBlockAndLockPath(CONST_STRPTR path, struct FileInfoBlock *fib)
{
    BPTR nLock;

    nLock = Lock(path, ACCESS_READ);
    if (nLock)
    {
        BOOL result = Examine(nLock, fib);
        if (result == DOSFALSE)
        {
            DisplayIOError(_(MSG_FAILED_TO_READ_FILE_INFO_BLOCK), IoErr(), (IPTR)path);
        }
    }
    else
    {
        DisplayIOError(_(MSG_FAILED_TO_LOCK_PATH), IoErr(), (IPTR)path);
    }

    return nLock;
}

/**
 * Allocates a new string and copies the path part of the provided filepath to it.
 * 
 * Params: path -> Filepath for which path is extracted
 * Result: String pointer containing path part
 */
STRPTR GetPathPart(CONST_STRPTR path)
{
    CONST_STRPTR pathPos = PathPart(path);
    ULONG length = pathPos - path;
    STRPTR directory = AllocVec(length + 1, MEMF_CLEAR | MEMF_ANY);

    if (directory)
    {
        memcpy(directory, path, length);
        directory[length] = '\0';
    }
    else
    {
        directory = NULL;
        DisplayIOError(_(MSG_FAILED_TO_ALLOCATE_MEMORY), -1, (IPTR)&length);
    }

    return directory;
}

/*
** Concatenates the directory and filename into one filepath which is copied to a newly allocated string.
**
** Params: dir  -> Path part
**         file -> Filename
** Result: Concatenated string
*/
STRPTR CombinePath(CONST_STRPTR file, CONST_STRPTR dir)
{
    size_t dirLength = strlen(AROS_CSTR(dir));
    size_t fileLength = strlen(AROS_CSTR(file));
    if (dirLength > UINT32_MAX - 2 || fileLength > UINT32_MAX - 2 - dirLength)
        return NULL;
    ULONG length = dirLength + fileLength + 2;
    STRPTR out;
    out = AllocVec(length, MEMF_CLEAR | MEMF_ANY);

    if (out != NULL)
    {
        CopyMem(dir, out, dirLength + 1);
        if (!AddPart(out, file, length))
        {
            FreeVec(out);
            return NULL;
        }
    }
    else
    {
        DisplayIOError(_(MSG_FAILED_TO_ALLOCATE_MEMORY), -1, (IPTR)&length);
    }

    return out;
}

/**
 * Copies the comment and protection data from the source to the target.
 * If a FileInfoBlock struct pointer is provided, it will be used. If not, it will read the 
 * FileInfoBlock for the source path.
 * 
 * Params: fib        -> Existing FileInfoBlock struct pointer (optional)
 *         sourcePath -> Source path
 *         destPath   -> Target path
 * Result: TRUE if the file info were copied successfully
 */
BOOL CopyFileInfo(struct FileInfoBlock *fib, CONST_STRPTR sourcePath, CONST_STRPTR destPath)
{
    struct FileInfoBlock *localfib = (fib == NULL) ? GetFileInfoBlock(sourcePath) : fib;

    if (localfib != NULL)
    {
        CONST_STRPTR comment = localfib->fib_Comment;
        LONG protection = localfib->fib_Protection;

        SetComment(destPath, comment);
        SetProtection(destPath, protection);

        if (fib == NULL)
        {
            FreeDosObject(DOS_FIB, (APTR)localfib);
        }
    }
    else
    {
        return FALSE;
    }

    return TRUE;
}

/**
 * Checks if file exists by attempting to obtain a lock on the file
 * 
 * Params: path -> File path to check
 * Result: TRUE if it exists, FALSE if not
 */
BOOL FileExists(CONST_STRPTR path)
{
    BPTR lock = Lock(path, ACCESS_READ);

    if (!lock)
    {
        return FALSE;
    }

    UnLock(lock);
    return TRUE;
}

/**
 * Allocates a new string and fills it with the file path + .info  
 * 
 * Input: path -> File path 
 * Result: Constructed file path 
 */
STRPTR ConstructInfofileName(CONST_STRPTR path)
{
    size_t n = strlen(AROS_CSTR(path));
    if (n > UINT32_MAX - 6)
        return NULL;
    STRPTR infoFileName = AllocVec(n + 6, MEMF_ANY);

    if (infoFileName)
    {
        
        CopyMem(path, infoFileName, n);
        memcpy(infoFileName + n, ".info", 6);
    }
    else
    {
        infoFileName = NULL;
        DisplayIOError(_(MSG_FAILED_TO_ALLOCATE_MEMORY), -1, (IPTR)path);
    }

    return infoFileName;
}

/**
 * Acquires a read lock for path
 * 
 * Params: path -> File path to obtain a lock for
 * Result: lock for path, 0 if anything failes
 */
BPTR LockDirectory(CONST_STRPTR path)
{
    STRPTR directory = GetPathPart(path);

    if (directory)
    {
        BPTR sourceDirectoryLock = Lock(directory, ACCESS_READ);
        FreeVec(directory);

        if (sourceDirectoryLock != 0)
        {
            return sourceDirectoryLock;
        }
        else
        {
            DisplayIOError(_(MSG_FAILED_TO_LOCK_PATH), IoErr(), (IPTR)path);
        }
    }

    return 0;
}

/** 
 * Checks if path points to a directory
 * 
 * Params: path to check
 * Result: TRUE if path points to a directory, FALSE if not
 */
BOOL IsDirectory(CONST_STRPTR path)
{
    BOOL retValue = FALSE;
    struct FileInfoBlock *fib = GetFileInfoBlock(path);

    if (fib != NULL)
    {
        retValue = fib->fib_DirEntryType > 0;
        FreeDosObject(DOS_FIB, fib);
    }

    return retValue;
}