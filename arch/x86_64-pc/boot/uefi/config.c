/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    PC boot configuration. Independent of EFI file services.
*/
#include "config.h"
#include <string.h>

#define TIMEOUT_UNSET 301

static int space(char c)
{
    return c == ' ' || c == '\t';
}

static int validPath(const char *path)
{
    const char *part = path;
    for (const char *p = path; ; p++)
    {
        if (p - path > PATH_LIMIT)
            return 0;
        if (*p == '/' || !*p)
        {
            if (p == part || p[-1] == '.' || p[-1] == ' ')
                return 0;
            if (!*p)
                return 1;
            part = p + 1;
        }
        else
        {
            for (const char *bad = ":\\*?\"<>|\t"; *bad; bad++)
                if (*bad == *p)
                    return 0;
        }
    }
}

static int number(const char *text, unsigned limit, unsigned *out)
{
    if (!*text)
        return 0;
    unsigned value = 0;
    while (*text)
    {
        if (*text < '0' || *text > '9')
            return 0;
        value = value * 10 + (*text++ - '0');
        if (value > limit)
            return 0;
    }
    *out = value;
    return 1;
}

static const char *beginEntry(struct BootMenu *menu, const char *title)
{
    if (!*title)
        return "invalid entry title";
    for (unsigned i = 0; title[i]; i++)
        if (i >= 60 || title[i] == '\t')
            return "invalid entry title";
    if (menu->count == ENTRY_LIMIT)
        return "too many entries";
    for (unsigned i = 0; i < menu->count; i++)
    {
        if (!menu->entries[i].title)
            return "entry after implicit configuration";
        if (!strcmp(menu->entries[i].title, title))
            return "duplicate entry";
    }
    menu->entries[menu->count++].title = title;
    return NULL;
}

static const char *bootFile(struct BootConfig *cfg, const char *key, char *value)
{
    if (!strcmp(key, "args"))
    {
        if (cfg->args)
            return "duplicate args";
        cfg->args = value;
        return NULL;
    }
    if (!strcmp(key, "kernel"))
    {
        if (cfg->count)
            return "duplicate kernel";
    }
    else if (!strcmp(key, "module"))
    {
        if (!cfg->count)
            return "module before kernel";
    }
    else
        return "unknown directive";

    if (cfg->count == FILE_LIMIT)
        return "too many boot files";
    if (!validPath(value))
        return "invalid boot path";
    cfg->files[cfg->count++] = value;
    return NULL;
}

static const char *directive(struct BootMenu *menu, char *key)
{
    while (space(*key))
        key++;
    if (!*key || *key == '#')
        return NULL;

    char *value = key;
    while (*value && !space(*value))
        value++;
    if (*value)
        *value++ = 0;
    while (space(*value))
        value++;

    if (!strcmp(key, "entry"))
        return beginEntry(menu, value);
    if (!strcmp(key, "default"))
    {
        if (menu->count || menu->selected || !number(value, ENTRY_LIMIT, &menu->selected)
            || !menu->selected)
            return "invalid default";
        return NULL;
    }
    if (!strcmp(key, "timeout"))
    {
        if (menu->count || menu->timeout != TIMEOUT_UNSET || !number(value, 300, &menu->timeout))
            return "invalid timeout";
        return NULL;
    }
    if (!menu->count)
        menu->count = 1;
    return bootFile(&menu->entries[menu->count - 1], key, value);
}

const char *parseConfig(struct BootMenu *menu, char *text, size_t bytes)
{
    memset(menu, 0, sizeof(*menu));
    menu->timeout = TIMEOUT_UNSET;
    if (bytes > CONFIG_LIMIT)
        return "file too large";
    text[bytes] = 0;
    char *line = text;
    for (size_t i = 0; i <= bytes; i++)
    {
        unsigned char c = text[i];
        if (i != bytes && c != '\n' && c != '\r')
        {
            if ((c < 32 && c != '\t') || c > 126)
                return "invalid character";
            continue;
        }
        char *end = text + i;
        while (end > line && space(end[-1]))
            end--;
        *end = 0;
        const char *error = directive(menu, line);
        if (error)
            return error;
        line = text + i + 1;
    }
    if (!menu->count)
        return "missing kernel";
    if (menu->selected > menu->count)
        return "default out of range";
    if (menu->selected)
        menu->selected--;
    if (menu->timeout == TIMEOUT_UNSET)
        menu->timeout = menu->entries[0].title ? 5 : 0;
    for (unsigned i = 0; i < menu->count; i++)
    {
        struct BootConfig *cfg = &menu->entries[i];
        if (!cfg->count)
            return "missing kernel";
        if (!cfg->args)
            cfg->args = "";
        if (!cfg->title)
            cfg->title = "AROS";
    }
    return NULL;
}
