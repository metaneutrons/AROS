#ifndef _AROS_TYPES_IOVEC_S_H
#define _AROS_TYPES_IOVEC_S_H

/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
    $Id$
*/

#include <aros/types/size_t.h>

struct iovec
{
    void        *iov_base;
    size_t       iov_len;
};

#endif /* _AROS_TYPES_IOVEC_S_H */
