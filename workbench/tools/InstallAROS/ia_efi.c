/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Register the native x86-64 loader using a GPT short-form device path.
*/

#include <proto/exec.h>
#include <resources/efi.h>
#include <string.h>

#include "ia_efi.h"
#include "ia_log.h"

#define BOOT_ATTRS 7 /* nonvolatile, boot service and runtime access */
#define ORDER_LIMIT 65536

static const EFI_GUID global = MAKE_UUID(0x8be4df61, 0x93ca, 0x11d2,
    0xaa0d, 0x00e098032b8cULL);
static const CHAR16 orderName[] = {'B','o','o','t','O','r','d','e','r',0};

/* Both BOOT and AROS have four letters. The node lengths include the
 * four-byte header and the file path includes a leading backslash. */
struct BootOption
{
    ULONG active;
    UWORD length;
    CHAR16 label[5];
    UBYTE hd[4];
    ULONG number;
    UQUAD start, blocks;
    uuid_t id;
    UBYTE mbrType, signatureType;
    UBYTE file[4];
    CHAR16 path[sizeof("/EFI/BOOT/BOOTX64.EFI")];
    UBYTE end[4];
} __attribute__((packed));

static BOOL MakeOption(struct BootOption *option, const struct InstallESP *esp,
    CONST_STRPTR file)
{
    static const uuid_t zero = { 0 };
    ULONG i;

    if (!esp->number || !esp->blocks || !memcmp(&esp->id, &zero, sizeof(zero)))
        return FALSE;
    *option = (struct BootOption) {
        .active = 1, .length = sizeof(*option) - 16,
        .label = {'A','R','O','S',0},
        .hd = {4, 1, 42, 0}, .number = esp->number,
        .start = esp->start, .blocks = esp->blocks, .id = esp->id,
        .mbrType = 2, .signatureType = 2,
        .file = {4, 4, 4 + sizeof(option->path), 0},
        .end = {0x7f, 0xff, 4, 0}
    };
    option->path[0] = '\\';
    for (i = 1; i < sizeof(option->path) / sizeof(CHAR16) - 1; i++, file++)
    {
        if (!*file)
            return FALSE;
        option->path[i] = *file == '/' ? '\\' : *file;
    }
    return !*file;
}

static void BootName(CHAR16 *name, ULONG number)
{
    static const char digits[] = "0123456789ABCDEF";
    int i;

    for (i = 7; i >= 4; i--, number >>= 4)
        name[i] = digits[number & 15];
}

struct BootList
{
    UWORD order[ORDER_LIMIT + 1];
    UBYTE reserved[ORDER_LIMIT / 8];
};

static BOOL AlreadyRegistered(struct EFI_RuntimeServices *rt,
    const struct BootOption *option, struct BootList *list, ULONG count)
{
    CHAR16 name[] = {'B','o','o','t',0,0,0,0,0};
    struct BootOption other;
    ULONG i;

    for (i = 0; i < count; i++)
    {
        UQUAD bytes = sizeof(other);
        UWORD id = list->order[i];

        list->reserved[id / 8] |= 1U << (id % 8);
        BootName(name, id);
        if (!rt->GetVariable(name, &global, NULL, &bytes, &other) &&
            bytes == sizeof(other) && !memcmp(option, &other, sizeof(other)))
            return TRUE;
    }
    return FALSE;
}

/* Skip dangling references and also probe for variables outside BootOrder. */
static EFI_STATUS FindFreeNumber(struct EFI_RuntimeServices *rt,
    const struct BootList *list, CHAR16 *name, UWORD *number)
{
    ULONG i;

    for (i = 0; i < ORDER_LIMIT; i++)
    {
        UQUAD bytes = 0;
        EFI_STATUS status;

        if (list->reserved[i / 8] & (1U << (i % 8)))
            continue;
        BootName(name, i);
        status = rt->GetVariable(name, &global, NULL, &bytes, NULL);
        if (status == EFI_NOT_FOUND)
        {
            *number = i;
            return EFI_SUCCESS;
        }
        if (status && status != EFI_BUFFER_TOO_SMALL)
            return status;
    }
    return EFI_BUFFER_TOO_SMALL;
}

static EFI_STATUS AppendOption(struct EFI_RuntimeServices *rt,
    struct BootOption *option, struct BootList *list)
{
    CHAR16 name[] = {'B','o','o','t',0,0,0,0,0};
    UQUAD size = ORDER_LIMIT * sizeof(UWORD);
    ULONG attrs = 0;
    EFI_STATUS status = rt->GetVariable(orderName, &global, &attrs, &size, list->order);

    if (status == EFI_NOT_FOUND)
        size = 0;
    else if (status)
        return status;
    else if (attrs != BOOT_ATTRS || (size & 1))
        return EFI_INVALID_PARAMETER;
    if (AlreadyRegistered(rt, option, list, size / sizeof(UWORD)))
        return EFI_SUCCESS;

    status = FindFreeNumber(rt, list, name, &list->order[size / sizeof(UWORD)]);
    if (status)
        return status;
    status = rt->SetVariable(name, &global, BOOT_ATTRS, sizeof(*option), option);
    if (status)
        return status;
    status = rt->SetVariable(orderName, &global, BOOT_ATTRS, size + sizeof(UWORD), list->order);
    if (status)
    {
        /* Only remove the new entry. Never rewrite a failed BootOrder. */
        rt->SetVariable(name, &global, 0, 0, NULL);
    }
    return status;
}

BOOL EFI_RegisterBoot(const struct InstallESP *esp, CONST_STRPTR file)
{
    struct EFIBase *base = OpenResource("efi.resource");
    struct BootOption option;
    struct BootList *list;
    EFI_STATUS status = -1;
    APTR ssp;

    if (!base || !base->Runtime || !base->Runtime->GetVariable ||
        !base->Runtime->SetVariable || !MakeOption(&option, esp, file))
        return FALSE;
    list = AllocVec(sizeof(*list), MEMF_PUBLIC | MEMF_CLEAR);
    if (!list)
        return FALSE;

    Forbid();
    ssp = SuperState();
    if (ssp)
    {
        status = AppendOption(base->Runtime, &option, list);
        UserState(ssp);
    }
    Permit();
    FreeVec(list);
    LOG_Printf("EFI: BootOrder registration for %s returned %lx", file, (unsigned long)status);
    return status == 0;
}
