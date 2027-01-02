#ifndef IA_EFI_H
#define IA_EFI_H
/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <exec/types.h>
#include <libraries/uuid.h>

struct InstallESP
{
    uuid_t id;
    ULONG number;
    UQUAD start, blocks;
};

BOOL EFI_RegisterBoot(const struct InstallESP *esp, CONST_STRPTR file);

#endif
