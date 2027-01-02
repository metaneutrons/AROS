/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#include "service_fake.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

bool rd_screen_has_mouse(const struct rd_screen *screen)
{
    return screen != NULL;
}
int rd_screen_capture(const struct rd_screen *s, uint32_t x, uint32_t y, uint32_t w,
                      uint32_t h, struct rd_snapshot *out)
{
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    if (s->status)
    {
        return s->status;
    }
    out->data = malloc(6);
    assert(out->data);
    memcpy(out->data, "RGBRGB", 6);
    out->size = 6;
    out->width = 2;
    out->height = 1;
    return RD_OK;
}
int rd_screen_mouse(struct rd_screen *s, uint32_t x, uint32_t y, unsigned button)
{
    (void)x;
    (void)y;
    (void)button;
    ++s->clicks;
    return s->status;
}
int rd_files_stat(struct rd_files *f, const char *p, struct rd_metadata *m)
{
    (void)f;
    (void)p;
    *m = (struct rd_metadata){.protection = 0xfacebeefu,
                              .type = -3,
                              .days = -20,
                              .size = 6,
                              .name = "native",
                              .comment = "comment"};
    return RD_OK;
}
int rd_files_list(struct rd_files *f, const char *p, uint32_t i, struct rd_metadata *m)
{
    if (i > 0)
    {
        return RD_END;
    }
    return rd_files_stat(f, p, m);
}
int rd_files_snapshot(struct rd_files *f, const char *p, uint32_t o, uint32_t n,
                      struct rd_snapshot *out)
{
    (void)p;
    (void)o;
    ++f->reads;
    if (n > 16)
    {
        return RD_LIMIT;
    }
    out->data = calloc(n ? n : 1, 1);
    assert(out->data);
    out->size = n;
    return RD_OK;
}
