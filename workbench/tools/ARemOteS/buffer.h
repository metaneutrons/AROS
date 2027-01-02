/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#ifndef RD_BUFFER_H
#define RD_BUFFER_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Callers validate the readable source range. Avoid offset + length
 * overflow and allow empty payloads with no source storage. */
static inline bool rd_copy_at(void *dst, size_t capacity, size_t offset,
                              const void *src, size_t length)
{
    if (!dst || (length && !src) || offset > capacity || length > capacity - offset)
    {
        return false;
    }
    if (length)
    {
        memmove((uint8_t *)dst + offset, src, length);
    }
    return true;
}

#endif
