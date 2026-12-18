#include "async.h"

/*****************************************************************************

    NAME */
        AROS_LH3(LONG, ReadLineAsync,

/*  SYNOPSIS */
        AROS_LHA(AsyncFile *, file, A0),
        AROS_LHA(APTR, buffer, A1),
        AROS_LHA(LONG, size, D0),

/*  LOCATION */
        struct Library *, AsyncIOBase, 13, Asyncio)

/*  FUNCTION

    INPUTS

    RESULT

    NOTES

    EXAMPLE

    BUGS

    SEE ALSO

    INTERNALS

    HISTORY

*****************************************************************************/
{
        AROS_LIBFUNC_INIT

    UBYTE *dest = buffer;
    LONG len;

    if (!FGetsLenAsync(file, buffer, size, &len))
        return len;

    /* A short line without LF has already reached EOF. */
    if (len < size - 1 || dest[len - 1] == '\n')
        return len;

    /* Discard only the rest of this line, including its LF. */
    for (;;)
    {
        UBYTE ch;

        if (file->af_BytesLeft > 0)
        {
            ch = *file->af_Offset++;
            --file->af_BytesLeft;
        }
        else
        {
            LONG result = ReadAsync(file, &ch, 1);

            if (result < 0)
                return -1;
            if (result == 0)
                break;
        }

        if (ch == '\n')
        {
            dest[len - 1] = ch;
            break;
        }
    }

    return len;

        AROS_LIBFUNC_EXIT
}
