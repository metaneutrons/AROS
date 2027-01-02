/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/
#ifndef AROS_PC_EFI_CONFIG_H
#define AROS_PC_EFI_CONFIG_H
#include <stddef.h>

#define CONFIG_LIMIT 8192
#define PATH_LIMIT 240
#define FILE_LIMIT 64
#define ENTRY_LIMIT 12

/* File names point into the caller's mutable configuration buffer. */
typedef char *BootPath;

struct BootConfig
{
    const char *title;
    BootPath files[FILE_LIMIT];
    const char *args;
    unsigned count;
};

struct BootMenu
{
    struct BootConfig entries[ENTRY_LIMIT];
    unsigned count;
    unsigned selected;
    unsigned timeout;
};

/* A parsed entry must remain usable by the loader even when the
 * configuration omits a title or arguments. */
static inline int bootMenuReady(const struct BootMenu *parsed)
{
    if (parsed->selected >= parsed->count || parsed->count > ENTRY_LIMIT || parsed->timeout > 300)
        return 0;
    for (unsigned i = 0; i < parsed->count; i++)
    {
        const struct BootConfig *entry = &parsed->entries[i];
        if (!entry->title || !entry->args || !entry->count ||
            entry->count > FILE_LIMIT || !entry->files[0])
            return 0;
    }
    return 1;
}

/* Parse in place. The caller provides one spare byte and retains the text. */
const char *parseConfig(struct BootMenu *menu, char *text, size_t bytes);
#endif
