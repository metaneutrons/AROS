/*
    Copyright (C) 2004-2026, The AROS Development Team. All rights reserved.
*/

#include <proto/exec.h>
#include <exec/memory.h>
#include <aros/text.h>
#include <stdint.h>
#include <proto/dos.h>
#include <string.h>

#include "support.h"

BOOL ReadLine(BPTR fh, STRPTR buffer, ULONG size)
{
    if (FGets(fh, buffer, size) != NULL)
    {
        size_t len = strlen(AROS_CSTR(buffer));
        if (len && buffer[len - 1] == '\n')
            buffer[len - 1] = '\0';
        
        return TRUE;
    }
    
    return FALSE;
}

/* The caller owns the result, including the unexpanded fallback. */
STRPTR ExpandEnvName(CONST_STRPTR path)
{
    UBYTE directory[1024];
    CONST_STRPTR base = path;
    CONST_STRPTR part = NULL;
    if (!path)
        return NULL;
    if (strncmp(AROS_CSTR(path), "ENV:", 4) == 0)
    {
        BPTR lock = Lock("ENV:", SHARED_LOCK);
        if (lock)
        {
            if (NameFromLock(lock, directory, sizeof(directory)))
            {
                base = directory;
                part = path + 4;
            }
            UnLock(lock);
        }
    }
    size_t n = strlen(AROS_CSTR(base));
    size_t suffix = part ? strlen(AROS_CSTR(part)) : 0;
    if (n > UINT32_MAX - 2 || suffix > UINT32_MAX - n - 2)
        return NULL;
    ULONG capacity = n + suffix + 2;
    STRPTR full = AllocVec(capacity, MEMF_PUBLIC);
    if (!full)
        return NULL;
    CopyMem(base, full, n + 1);
    if (part && !AddPart(full, part, capacity))
    {
        FreeVec(full);
        return NULL;
    }
    return full;
}
