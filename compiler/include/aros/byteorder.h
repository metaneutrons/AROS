/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#ifndef AROS_BYTEORDER_H
#define AROS_BYTEORDER_H

#include <aros/cpu.h>

/* Use the BSD values consistently in the C runtime and network headers. */
#define _LITTLE_ENDIAN 1234
#define _BIG_ENDIAN    4321
#define _PDP_ENDIAN    3412
#if AROS_BIG_ENDIAN
# define _BYTE_ORDER _BIG_ENDIAN
#else
# define _BYTE_ORDER _LITTLE_ENDIAN
#endif

#endif
