/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#include "stream.h"
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/rdargs.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

static const char version[] __attribute__((used)) = "\0$VER: ARemOteS 0.1 (14.12.2026)";

enum
{
    ARG_SCREEN,
    ARG_ROOT,
    ARG_MOUSE,
    ARG_COUNT
};

static long receive_bytes(void *context, uint8_t *data, size_t size)
{
    (void)context;
    if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
    {
        return -1;
    }
    return Read(Input(), data, (LONG)size);
}

static long send_bytes(void *context, const uint8_t *data, size_t size)
{
    (void)context;
    return Write(Output(), (APTR)data, (LONG)size);
}

static int serve(const SIPTR *options)
{
    const struct rd_stream stream = {NULL, receive_bytes, send_bytes};
    struct rd_connection *connection;
    int rc = RETURN_FAIL;

    if ((!options[ARG_SCREEN] && !options[ARG_ROOT]) ||
        (options[ARG_MOUSE] && !options[ARG_SCREEN]))
    {
        return RETURN_ERROR;
    }
    connection = AllocVec(sizeof(*connection), MEMF_PUBLIC | MEMF_CLEAR);
    if (!connection)
    {
        return RETURN_FAIL;
    }

    struct rd_service *service = &connection->service;
    if (options[ARG_SCREEN])
    {
        service->mouse = options[ARG_MOUSE] != 0;
        service->screen =
            rd_screen_open((const char *)options[ARG_SCREEN], service->mouse);
        if (!service->screen || (service->mouse && !rd_screen_has_mouse(service->screen)))
        {
            goto done;
        }
    }
    if (options[ARG_ROOT])
    {
        service->files = rd_files_open((const char *)options[ARG_ROOT]);
        if (!service->files)
        {
            goto done;
        }
    }
    rc = rd_serve(connection, &stream) == RD_STREAM_OK ? RETURN_OK : RETURN_ERROR;
done:
    rd_files_close(service->files);
    rd_screen_close(service->screen);
    FreeVec(connection);
    return rc;
}

/* PIPE: sets fh_Interactive for line buffering. IsInteractive alone
 * would reject the normal two-pipe transport. Check the console port. */
static bool on_console(BPTR stream)
{
    const struct FileHandle *handle = BADDR(stream);
    return IsInteractive(stream) && handle->fh_Type &&
           handle->fh_Type == GetConsoleTask();
}

int main(int argc, char **argv)
{
    SIPTR options[ARG_COUNT] = {0};
    struct RDArgs *args;
    int rc;

    (void)argv;
    if (argc == 0 || !Input() || !Output())
    {
        return RETURN_FAIL;
    }
    /* The output stream is binary. Never print a diagnostic into it. */
    if (on_console(Input()) || on_console(Output()))
    {
        if (on_console(Output()))
        {
            PutStr((CONST_STRPTR) "Usage: ARemOteS <requests >replies "
                                  "SCREEN/K,ROOT/K,MOUSE/S\n");
        }
        return RETURN_ERROR;
    }
    args = ReadArgs((CONST_STRPTR) "SCREEN/K,ROOT/K,MOUSE/S", options, NULL);
    if (!args)
    {
        return RETURN_ERROR;
    }
    rc = serve(options);
    FreeArgs(args);
    return rc;
}
