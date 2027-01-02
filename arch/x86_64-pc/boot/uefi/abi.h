/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
    Match AROS LP64 pointer types when compiling COFF with LLP64 long.
*/
#include <stddef.h>
#include <aros/cpu.h>
#undef AROS_64BIT_TYPE
#undef AROS_64BIT_STACKTYPE
#undef AROS_INTPTR_TYPE
#define AROS_64BIT_TYPE long long
#define AROS_64BIT_STACKTYPE long long
#define AROS_INTPTR_TYPE long long
#include <exec/types.h>
#include <inttypes.h>
_Static_assert(sizeof(IPTR) == 8 && sizeof(UQUAD) == 8 && sizeof(uintptr_t) == 8 &&
                   sizeof(size_t) == 8,
               "wrong ABI");
