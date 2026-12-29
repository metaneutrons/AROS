/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Requests that are larger than the memory must fail, also where the size
    plus the allocator's own overhead does not fit in an IPTR.
*/

#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

static APTR pool;
static APTR free_address;

static APTR by_allocmem(IPTR size)
{
    return AllocMem(size, MEMF_ANY);
}

static APTR by_allocvec(IPTR size)
{
    return AllocVec(size, MEMF_ANY);
}

static APTR by_allocpooled(IPTR size)
{
    return AllocPooled(pool, size);
}

static APTR by_allocvecpooled(IPTR size)
{
    return AllocVecPooled(pool, size);
}

static APTR by_allocabs(IPTR size)
{
    return AllocAbs(size, free_address);
}

static const struct
{
    CONST_STRPTR name;
    APTR (*alloc)(IPTR size);
} functions[] =
{
    { "AllocMem",       by_allocmem       },
    { "AllocVec",       by_allocvec       },
    { "AllocPooled",    by_allocpooled    },
    { "AllocVecPooled", by_allocvecpooled },
    { "AllocAbs",       by_allocabs       }
};

static int check(int function, IPTR size)
{
    APTR block = functions[function].alloc(size);

    if (!block)
        return 0;

    /* The block is not freed, its stored size is wrong */
    Printf("FAIL %s(%p) returned %p\n", functions[function].name,
        (APTR)size, block);
    Flush(Output());
    return 1;
}

int main(void)
{
    const IPTR max = ~(IPTR)0;
    int function, i, tests = 0, failed = 0;

    pool = CreatePool(MEMF_ANY, 65536, 4096);
    if (!pool)
    {
        Printf("CreatePool() failed\n");
        return RETURN_FAIL;
    }

    /* AllocAbs() looks at the size only for an address that is free */
    free_address = AllocMem(65536, MEMF_ANY);
    if (!free_address)
    {
        DeletePool(pool);
        Printf("AllocMem() failed\n");
        return RETURN_FAIL;
    }
    FreeMem(free_address, 65536);

    for (function = 0; function < (int)(sizeof(functions) / sizeof(functions[0])); function++)
    {
        /* 0 to 64 KB below the largest number */
        failed += check(function, max);
        for (i = 0; i <= 16; i++)
            failed += check(function, max - ((IPTR)1 << i) + 1);
        tests += 18;

        /* Large numbers of every magnitude above the size of the memory */
        for (i = 1; (max >> (i + 1)) > AvailMem(MEMF_TOTAL); i++)
        {
            failed += check(function, (max >> i) + 17);
            failed += check(function, (max >> i) - (max >> (i + 6)));
            failed += check(function, max - (max >> i));
            tests += 3;
        }
        Printf("%s done\n", functions[function].name);
        Flush(Output());
    }

    /* The pool still works */
    for (i = 1; i <= 64; i++)
    {
        APTR block = AllocPooled(pool, i * 1000);

        if (block)
            FreePooled(pool, block, i * 1000);
        else
            failed++;
        tests++;
    }
    DeletePool(pool);

    Printf("allocsize: %ld of %ld tests failed\n", (LONG)failed, (LONG)tests);

    return failed ? RETURN_FAIL : RETURN_OK;
}
