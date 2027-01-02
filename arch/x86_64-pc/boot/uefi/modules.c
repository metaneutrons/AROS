/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    In-memory file operations for the shared AROS ELF loader.
*/
#include <string.h>
#include <dos/elf.h>
#include <elfloader.h>
#include <runtime.h>
#include "efi.h"

_Static_assert(sizeof(struct elfheader) == 64 && sizeof(struct sheader) == 64,
               "ELF64 layout");

struct Module
{
    struct ELFNode node;
    uint8_t *base;
    size_t bytes;
};
static struct Module modules[512];
static unsigned count;
static uint64_t footprint;

void *memset(void *dst, int value, size_t bytes)
{
    uint8_t *d = dst;
    while (bytes--)
        *d++ = value;
    return dst;
}

#undef strcmp
int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

void kprintf(const char *fmt, ...)
{
    trace(fmt);
}

void DisplayError(char *fmt, ...)
{
    trace(fmt);
}

/* The shared ELF loader passes a mutable opaque handle to every file callback. */
typedef void *ModuleHandle;

ModuleHandle open_file(struct ELFNode *node, unsigned int *err)
{
    *err = 0;
    return node;
}

void close_file(ModuleHandle file)
{
    (void)file;
}

void free_block(void *addr)
{
    (void)addr;
}

void *load_block(ModuleHandle file, unsigned long offset, unsigned long length, unsigned int *err)
{
    const struct Module *m = file;
    *err = offset > m->bytes || length > m->bytes - offset;
    return *err ? NULL : m->base + offset;
}

int read_block(ModuleHandle file, unsigned long offset, void *dest, unsigned long length)
{
    unsigned int err;
    const void *p = load_block(file, offset, length, &err);
    if (!err && length)
        __builtin_memcpy(dest, p, length);
    return err;
}

static int checkSections(const uint8_t *base, size_t bytes, const struct elfheader *eh)
{
    /* Offsets and sizes passed to the shared loader use COFF unsigned long.
       Bound both individual reads and the total including alignment. */
    for (unsigned i = 0; i < eh->shnum; i++)
    {
        struct sheader sh;
        memcpy(&sh, base + eh->shoff + i * sizeof(sh), sizeof(sh));
        if (sh.type != SHT_NOBITS && (sh.offset > bytes || sh.size > bytes - sh.offset))
            return 0;
        if (sh.size > (64u << 20) || sh.addralign > (64u << 20) ||
            (sh.addralign & (sh.addralign - 1)))
            return 0;
        footprint += sh.size + sh.addralign;
        if (footprint > (64u << 20))
            return 0;
    }
    return 1;
}

static int append(char *name, uint8_t *base, size_t bytes)
{
    struct elfheader eh;
    if (count >= sizeof(modules) / sizeof(*modules) || bytes < sizeof(eh))
        return 0;
    memcpy(&eh, base, sizeof(eh));
    if (eh.ident[0] != 0x7f || eh.ident[1] != 'E' ||
        eh.ident[2] != 'L' || eh.ident[3] != 'F')
        return 0;
    if (eh.ident[4] != 2 || eh.ident[5] != 1 || !eh.shnum ||
        eh.shentsize != sizeof(struct sheader) || eh.shoff > bytes ||
        eh.shnum > (bytes - eh.shoff) / sizeof(struct sheader))
        return 0;
    if (!checkSections(base, bytes, &eh))
        return 0;
    struct Module *m = &modules[count];
    m->node.Name = name;
    m->base = base;
    m->bytes = bytes;
    if (count)
        modules[count - 1].node.Next = &m->node;
    count++;
    return 1;
}

static uint32_t big32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

struct ELFNode *addFile(char *name, uint8_t *p, size_t bytes)
{
    if (!count)
        return append("Kickstart ELF", p, bytes) ? &modules[0].node : NULL;
    if (bytes >= 4 && big32(p) == 0x7f454c46)
        return append(name, p, bytes) ? &modules[0].node : NULL;
    if (bytes <= 8 || big32(p) != 0x504b4701 || big32(p + 4) != bytes)
        return NULL;
    const uint8_t *end = p + bytes;
    p += 8;
    while (p < end)
    {
        if (end - p < 9)
            return NULL;
        uint32_t n = big32(p);
        p += 4;
        if (!n || n > (size_t)(end - p) - 5 || p[n])
            return NULL;
        char *member = (char *)p;
        p += n + 1;
        size_t length = big32(p);
        p += 4;
        if (length > (size_t)(end - p) || !append(member, p, length))
            return NULL;
        p += length;
    }
    return &modules[0].node;
}
