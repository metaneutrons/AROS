#include "async.h"

/*****************************************************************************

    NAME */
        AROS_LH4(APTR, FGetsLenAsync,

/*  SYNOPSIS */
        AROS_LHA(AsyncFile *, file, A0),
        AROS_LHA(APTR, buf, A1),
        AROS_LHA(LONG, numBytes, D0),
        AROS_LHA(LONG *, len, A2),

/*  LOCATION */
        struct Library *, AsyncIOBase, 16, Asyncio)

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

    UBYTE *dest = buf;
    LONG length = 0;

    *len = 0;
    if (numBytes <= 0)
        return NULL;

    /* Reserve the terminator even when ReadAsync refills the buffer. */
    while (length < numBytes - 1)
    {
        if (file->af_BytesLeft > 0)
        {
            UBYTE *src = file->af_Offset;
            LONG count = MIN(file->af_BytesLeft, numBytes - 1 - length);
            LONG copied = 0;

            do
            {
                dest[length++] = src[copied++];
            } while (copied < count && dest[length - 1] != '\n');

            file->af_Offset += copied;
            file->af_BytesLeft -= copied;
        }
        else
        {
            LONG result = ReadAsync(file, dest + length, 1);

            if (result < 0)
            {
                dest[length] = '\0';
                *len = -1;
                return NULL;
            }
            if (result == 0)
                break;
            ++length;
        }

        if (dest[length - 1] == '\n')
            break;
    }

    dest[length] = '\0';
    *len = length;
    return length ? buf : NULL;

        AROS_LIBFUNC_EXIT
}


/*****************************************************************************

    NAME */
        AROS_LH3(APTR, FGetsAsync,

/*  SYNOPSIS */
        AROS_LHA(AsyncFile *, file, A0),
        AROS_LHA(APTR, buf, A1),
        AROS_LHA(LONG, numBytes, D0),

/*  LOCATION */
        struct Library *, AsyncIOBase, 15, Asyncio)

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

	LONG	len;

	return( FGetsLenAsync( file, buf, numBytes, &len ) );

        AROS_LIBFUNC_EXIT
}
