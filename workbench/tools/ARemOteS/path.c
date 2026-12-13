/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#include "backend.h"

static bool valid_component(const char *start, size_t size)
{
    if (!size)
    {
        return false;
    }
    if (start[0] != '.')
    {
        return true;
    }
    return size != 1 && (size != 2 || start[1] != '.');
}

bool rd_valid_relative(const char *path)
{
    if (!path)
    {
        return false;
    }
    size_t start = 0;
    for (size_t n = 0; n < RD_PATH_MAX; ++n)
    {
        unsigned char c = (unsigned char)path[n];
        if (!c)
        {
            /* The empty path denotes the configured root. */
            return n == 0 || valid_component(path + start, n - start);
        }
        if (c < 32 || c == 127 || c == ':' || c == '\\')
        {
            return false;
        }
        if (c == '/')
        {
            if (!valid_component(path + start, n - start))
            {
                return false;
            }
            start = n + 1;
        }
    }
    return false;
}
