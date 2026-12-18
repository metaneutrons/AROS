/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#include "stream.h"
#include "service_fake.h"
#include <string.h>
#include <unistd.h>

struct fixture
{
    const char *mode;
    unsigned reads;
    unsigned writes;
};

/* Force short transfers on both sides, including the final response. */
static long receive_fragment(void *context, uint8_t *data, size_t count)
{
    struct fixture *fixture = context;
    ++fixture->reads;
    if (!strcmp(fixture->mode, "read-error") && fixture->reads == 2)
    {
        return -1;
    }
    if (!strcmp(fixture->mode, "read-overrun"))
    {
        return (long)count + 1;
    }
    return read(STDIN_FILENO, data, count > 3 ? 3 : count);
}

static long send_fragment(void *context, const uint8_t *data, size_t count)
{
    struct fixture *fixture = context;
    ++fixture->writes;
    if (!strcmp(fixture->mode, "write-error") && fixture->writes == 2)
    {
        return -1;
    }
    if (!strcmp(fixture->mode, "write-stall"))
    {
        return 0;
    }
    if (!strcmp(fixture->mode, "write-overrun"))
    {
        return (long)count + 1;
    }
    return write(STDOUT_FILENO, data, count > 5 ? 5 : count);
}

int main(int argc, char **argv)
{
    struct fixture fixture = {.mode = argc > 1 ? argv[1] : ""};
    const struct rd_stream stream = {&fixture, receive_fragment, send_fragment};
    static struct rd_connection connection;
    struct rd_screen screen = {0};
    struct rd_files files = {0};

    connection.service.screen = &screen;
    connection.service.files = &files;
    connection.service.mouse = true;
    return rd_serve(&connection, &stream);
}
