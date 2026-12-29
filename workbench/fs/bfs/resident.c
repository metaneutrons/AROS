/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Native entry for the resident BFS handler.
*/

#include <exec/execbase.h>
#include <dos/dos.h>

extern struct ExecBase *SysBase;
extern void EntryPoint(void);

LONG BFSHandler(struct ExecBase *sysBase)
{
    SysBase = sysBase;
    EntryPoint();
    return RETURN_OK;
}
