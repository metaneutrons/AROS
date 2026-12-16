/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Single-stream XZ decoding before ExitBootServices.
*/
#include "efi.h"
#include <stdlib.h>
#include <string.h>
#include <xz.h>

static const Services *pool;

void *malloc(size_t bytes)
{
    void *p;
    return pool->allocatePool(2, bytes, &p) ? NULL : p;
}

void free(void *p)
{
    if (p)
        pool->freePool(p);
}

int memcmp(const void *left, const void *right, size_t bytes)
{
    const uint8_t *a = left, *b = right;
    for (size_t i = 0; i < bytes; i++)
        if (a[i] != b[i])
            return a[i] - b[i];
    return 0;
}

void *memmove(void *dst, const void *src, size_t bytes)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    if ((uintptr_t)d < (uintptr_t)s)
    {
        for (size_t i = 0; i < bytes; i++)
            d[i] = s[i];
    }
    else
    {
        while (bytes)
        {
            --bytes;
            d[bytes] = s[bytes];
        }
    }
    return dst;
}

size_t unpackXZ(const Services *bs, const uint8_t *src, size_t bytes, uint8_t *dst,
                size_t room)
{
    /* The SMP images use CRC32. Reject streams without a block check. */
    if (bytes < 12 || src[7] != 1)
        return 0;

    /* XZ_SINGLE uses the destination as the dictionary. Only the decoder
       state needs pool storage, even for a large declared dictionary. */
    pool = bs;
    xz_crc32_init();
    struct xz_dec *decoder = xz_dec_init(XZ_SINGLE, 0);
    if (!decoder)
        return 0;
    struct xz_buf buf = {.in = src, .in_size = bytes, .out = dst, .out_size = room};
    enum xz_ret result = xz_dec_run(decoder, &buf);
    xz_dec_end(decoder);
    if (result != XZ_STREAM_END || buf.in_pos != bytes)
        return 0;
    return buf.out_pos;
}
