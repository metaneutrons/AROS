/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Host tests for the EFI configuration parser.
*/
#include "config.h"
#include <assert.h>
#include <string.h>
#include <stdlib.h>

static struct BootMenu menu;

#define CHECK(text) parseConfig(&menu, (char[]){text}, sizeof(text) - 1)

int main(void)
{
    assert(!CHECK("# Test\r\n\tkernel boot/smp.xz\rmodule a.pkg\nargs a=b  c  "));
    assert(bootMenuReady(&menu));
    assert(menu.entries[0].count == 2);
    assert(!strcmp(menu.entries[0].files[0], "boot/smp.xz"));
    assert(!strcmp(menu.entries[0].files[1], "a.pkg"));
    assert(!strcmp(menu.entries[0].args, "a=b  c"));
    assert(!CHECK("kernel k"));
    assert(!*menu.entries[0].args && menu.entries[0].count == 1);

    assert(menu.count == 1 && !menu.timeout && !menu.selected);
    assert(!CHECK("default 2\ntimeout 300\nentry A\nkernel a\nmodule m\nargs first\n"
                  "entry B\nkernel b\nargs second"));
    assert(menu.count == 2 && menu.selected == 1 && menu.timeout == 300);
    assert(menu.entries[0].count == 2 && menu.entries[1].count == 1);
    assert(!strcmp(menu.entries[1].files[0], "b"));
    assert(!strcmp(menu.entries[0].args, "first"));
    assert(!strcmp(menu.entries[1].args, "second"));
    assert(!CHECK("entry Default\nkernel k"));
    assert(menu.timeout == 5 && !menu.selected);
    assert(!CHECK("timeout 0\nentry A\nkernel k"));
    assert(!menu.timeout);
    assert(CHECK("default 0\nkernel k"));
    assert(CHECK("default 2\nkernel k"));
    assert(CHECK("default 1\ndefault 1\nkernel k"));
    assert(CHECK("timeout 0\ntimeout 1\nkernel k"));
    assert(CHECK("timeout 301\nkernel k"));
    assert(CHECK("timeout -1\nkernel k"));
    assert(CHECK("timeout 1s\nkernel k"));
    assert(CHECK("entry A\nkernel k\ntimeout 0"));
    assert(CHECK("entry A\nkernel k\nentry A\nkernel k"));
    assert(CHECK("entry\nkernel k"));
    assert(CHECK("entry A\nentry B\nkernel k"));
    assert(CHECK("kernel k\nentry A\nkernel k"));
    assert(CHECK("entry A\nkernel k\nentry B\nmodule m"));

    assert(CHECK(""));
    assert(CHECK("# empty"));
    assert(CHECK("kernel "));
    assert(CHECK("kernel k\nargs a\nargs b"));
    assert(CHECK("kernel k\nkernel k"));
    assert(CHECK("module m\nkernel k"));
    assert(CHECK("kernel a\0module m"));
    assert(CHECK("kernel a\nunknown"));
    assert(CHECK("kernel /absolute"));
    assert(CHECK("kernel dir//file"));
    assert(CHECK("kernel dir/../file"));
    assert(CHECK("kernel dir/./file"));
    assert(CHECK("kernel SYS:file"));
    assert(CHECK("kernel dir\\file"));
    assert(CHECK("kernel k\nmodule "));

    char *path = calloc(7 + PATH_LIMIT + 2, 1);
    assert(path);
    for (size_t j = 0; j < sizeof("kernel ") - 1; j++)
        path[j] = "kernel "[j];
    memset(path + 7, 'a', PATH_LIMIT + 1);
    assert(!parseConfig(&menu, path, 7 + PATH_LIMIT));
    path[7 + PATH_LIMIT] = 'a';
    assert(parseConfig(&menu, path, 8 + PATH_LIMIT));

    free(path);
    char *full = calloc(CONFIG_LIMIT + 2, 1);
    assert(full);
    for (size_t j = 0; j < sizeof("kernel k\n#") - 1; j++)
        full[j] = "kernel k\n#"[j];
    memset(full + 10, 'a', CONFIG_LIMIT - 10);
    assert(!parseConfig(&menu, full, CONFIG_LIMIT));
    assert(parseConfig(&menu, full, CONFIG_LIMIT + 1));

    free(full);
    for (unsigned count = FILE_LIMIT; count <= FILE_LIMIT + 1; count++)
    {
        char *list = calloc(9 * count + 1, 1);
        assert(list);
        for (size_t j = 0; j < sizeof("kernel k\n") - 1; j++)
            list[j] = "kernel k\n"[j];
        for (unsigned i = 1; i < count; i++)
            for (unsigned j = 0; j < 9; j++)
                list[9 * i + j] = "module m\n"[j];
        const char *error = parseConfig(&menu, list, 9 * count);
        assert((error == NULL) == (count == FILE_LIMIT));
        assert(menu.entries[0].count == FILE_LIMIT);
        free(list);
    }
    return 0;
}
