/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Licensed under the AROS PUBLIC LICENSE (APL) Version 1.1
*/
#ifndef NETWORKS_INTERRUPTCODE_H
#define NETWORKS_INTERRUPTCODE_H

#include <exec/interrupts.h>

/* is_Code stores an interrupt entry. Exec invokes it using AROS_INTC4. */
static inline VOID_FUNC InterruptCode(AROS_INTP(handler))
{
    return (void (*)(void))handler;
}

#endif
