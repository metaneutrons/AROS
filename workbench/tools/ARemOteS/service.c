/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#include "buffer.h"
#include "service.h"
#include <string.h>
#ifdef RD_SERVICE_TEST
#include <stdlib.h>
#define FreeVec free
#else
#include <proto/exec.h>
#endif
void rd_service_clear(struct rd_service *s)
{
    if (s->snapshot.data)
    {
        FreeVec(s->snapshot.data);
    }
    memset(&s->snapshot, 0, sizeof(s->snapshot));
}

static const char *path_at(const uint8_t *p, size_t n, size_t offset)
{
    if (n <= offset || n - offset > RD_PATH_MAX || p[n - 1] != 0 ||
        memchr(p + offset, 0, n - offset - 1))
    {
        return NULL;
    }
    const char *path = (const char *)p + offset;
    return rd_valid_relative(path) ? path : NULL;
}

/* RDG1 uses six little-endian words followed by two fixed-width fields.
 * Derive the offsets from those fields, never from native struct padding. */
enum
{
    RD_NAME_OFFSET = 6 * 4,
    RD_COMMENT_OFFSET = RD_NAME_OFFSET + sizeof(((struct rd_metadata *)0)->name),
    RD_METADATA_SIZE = RD_COMMENT_OFFSET + sizeof(((struct rd_metadata *)0)->comment)
};
_Static_assert(RD_COMMENT_OFFSET == 132 && RD_METADATA_SIZE == 212,
               "RDG1 metadata layout changed");
_Static_assert(RD_METADATA_SIZE <= RD_DATA_MAX, "metadata exceeds the reply buffer");

static void metadata(uint8_t *out, const struct rd_metadata *m)
{
    rd_put32(out, m->protection);
    rd_put32(out + 4, m->size);
    rd_put32(out + 8, (uint32_t)m->type);
    rd_put32(out + 12, (uint32_t)m->days);
    rd_put32(out + 16, (uint32_t)m->minutes);
    rd_put32(out + 20, (uint32_t)m->ticks);
    memcpy(out + RD_NAME_OFFSET, m->name, sizeof(m->name));
    memcpy(out + RD_COMMENT_OFFSET, m->comment, sizeof(m->comment));
}

static int status_reply(const struct rd_service *s, size_t n, uint8_t *out,
                        size_t *length)
{
    if (n)
    {
        return RD_BAD_REQUEST;
    }
    rd_put32(out,
             (s->screen ? 1u : 0u) |
                 (s->screen && s->mouse && rd_screen_has_mouse(s->screen) ? 2u : 0u) |
                 (s->files ? 4u : 0u));
    rd_put32(out + 4, s->snapshot.data ? s->snapshot_id : 0);
    *length = 8;
    return RD_OK;
}

static int chunk(const struct rd_service *s, const uint8_t *p, size_t n, uint8_t *out,
                 size_t capacity, size_t *length)
{
    if (n != 12)
    {
        return RD_BAD_REQUEST;
    }
    uint32_t id = rd_u32(p), offset = rd_u32(p + 4), count = rd_u32(p + 8);
    if (!s->snapshot.data || id != s->snapshot_id)
    {
        return RD_CHANGED;
    }
    if (!count || count > RD_DATA_MAX || offset > s->snapshot.size ||
        count > s->snapshot.size - offset)
    {
        return RD_LIMIT;
    }
    if (!rd_copy_at(out, capacity, 0, s->snapshot.data + offset, count))
    {
        return RD_LIMIT;
    }
    *length = count;
    return RD_OK;
}

static int release_snapshot(struct rd_service *s, const uint8_t *p, size_t n)
{
    if (n != 4)
    {
        return RD_BAD_REQUEST;
    }
    if (!s->snapshot.data || rd_u32(p) != s->snapshot_id)
    {
        return RD_CHANGED;
    }
    rd_service_clear(s);
    return RD_OK;
}

static int pointer(const struct rd_service *s, unsigned op, const uint8_t *p, size_t n)
{
    if (n != (op == RD_MOVE ? 8u : 12u))
    {
        return RD_BAD_REQUEST;
    }
    if (!s->screen || !s->mouse)
    {
        return RD_DENIED;
    }
    unsigned button = op == RD_MOVE ? 0 : rd_u32(p + 8);
    if (op == RD_CLICK && (button < 1 || button > 3))
    {
        return RD_BAD_REQUEST;
    }
    return rd_screen_mouse(s->screen, rd_u32(p), rd_u32(p + 4), button);
}

static int file_info(const struct rd_service *s, unsigned op, const uint8_t *p, size_t n,
                     uint8_t *out, size_t *length)
{
    const char *path = path_at(p, n, op == RD_STAT ? 0 : 4);
    if (!path)
    {
        return RD_BAD_REQUEST;
    }
    if (!s->files)
    {
        return RD_DENIED;
    }
    struct rd_metadata m = {0};
    int status = op == RD_STAT ? rd_files_stat(s->files, path, &m)
                               : rd_files_list(s->files, path, rd_u32(p), &m);
    if (status != RD_OK)
    {
        return status;
    }
    /* Always bounded C strings on the wire, no uninitialized padding. */
    m.name[sizeof(m.name) - 1] = 0;
    m.comment[sizeof(m.comment) - 1] = 0;
    metadata(out, &m);
    *length = RD_METADATA_SIZE;
    return RD_OK;
}

static int get_snapshot(const struct rd_service *s, unsigned op, const uint8_t *p,
                        size_t n, struct rd_snapshot *fresh)
{
    if (op == RD_CAPTURE)
    {
        if (n != 16)
        {
            return RD_BAD_REQUEST;
        }
        if (!s->screen)
        {
            return RD_DENIED;
        }
        return rd_screen_capture(s->screen, rd_u32(p), rd_u32(p + 4), rd_u32(p + 8),
                                 rd_u32(p + 12), fresh);
    }
    const char *path = path_at(p, n, 8);
    if (!path)
    {
        return RD_BAD_REQUEST;
    }
    if (!s->files)
    {
        return RD_DENIED;
    }
    return rd_files_snapshot(s->files, path, rd_u32(p), rd_u32(p + 4), fresh);
}

static int new_snapshot(struct rd_service *s, unsigned op, const uint8_t *p, size_t n,
                        uint8_t *out, size_t *length)
{
    struct rd_snapshot fresh = {0};
    int status = get_snapshot(s, op, p, n, &fresh);
    if (status != RD_OK)
    {
        if (fresh.data)
        {
            FreeVec(fresh.data);
        }
        return status;
    }
    if (!fresh.data || fresh.size > RD_SNAPSHOT_MAX)
    {
        if (fresh.data)
        {
            FreeVec(fresh.data);
        }
        return RD_IO;
    }
    rd_service_clear(s);
    s->snapshot = fresh;
    if (!++s->snapshot_id)
    {
        ++s->snapshot_id;
    }
    rd_put32(out, s->snapshot_id);
    rd_put32(out + 4, fresh.size);
    rd_put32(out + 8, fresh.width);
    rd_put32(out + 12, fresh.height);
    rd_put32(out + 16, rd_crc(fresh.data, fresh.size));
    *length = 20;
    return RD_OK;
}

int rd_service_execute(struct rd_service *s, unsigned op, const uint8_t *p, size_t n,
                       uint8_t *out, size_t capacity, size_t *length)
{
    if (!length)
    {
        return RD_BAD_REQUEST;
    }
    *length = 0;
    if (!s || (n && !p) || !out || n > RD_REQUEST_MAX)
    {
        return RD_BAD_REQUEST;
    }

    switch (op)
    {
    case RD_STATUS:
        if (capacity < 8)
        {
            return RD_LIMIT;
        }
        return status_reply(s, n, out, length);
    case RD_CHUNK:
        return chunk(s, p, n, out, capacity, length);
    case RD_RELEASE:
        return release_snapshot(s, p, n);
    case RD_MOVE:
    case RD_CLICK:
        return pointer(s, op, p, n);
    case RD_STAT:
    case RD_LIST:
        if (capacity < RD_METADATA_SIZE)
        {
            return RD_LIMIT;
        }
        return file_info(s, op, p, n, out, length);
    case RD_CAPTURE:
    case RD_READ:
        if (capacity < 20)
        {
            return RD_LIMIT;
        }
        return new_snapshot(s, op, p, n, out, length);
    default:
        return RD_BAD_REQUEST;
    }
}
