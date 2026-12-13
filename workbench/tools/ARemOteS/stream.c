/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#include "stream.h"

/* DOS calls are synchronous. Finishing the operation in the caller's task
 * keeps library bases, current directory and all native handles task-local. */
static bool execute(void *context, uint32_t ticket, unsigned op, const uint8_t *request,
                    size_t count)
{
    struct rd_connection *connection = context;
    size_t size;
    int status = rd_service_execute(&connection->service, op, request, count,
                                    connection->result, sizeof(connection->result), &size);

    rd_link_complete(&connection->link, ticket, status, connection->result, size);
    return true;
}

static bool drain(struct rd_link *link, const struct rd_stream *stream)
{
    const uint8_t *data;
    size_t size;

    while ((size = rd_link_peek(link, &data)) != 0)
    {
        long written = stream->send(stream->context, data, size);
        if (written <= 0 || !rd_link_consume(link, (size_t)written))
        {
            return false;
        }
    }
    return true;
}

static enum rd_result exchange(struct rd_connection *connection,
                               const struct rd_stream *stream)
{
    struct rd_link *link = &connection->link;
    uint8_t buffer[256];

    for (;;)
    {
        /* A pipe can wait for the full read. Never ask for bytes from the
         * next request while the client is still waiting for this reply. */
        size_t room = link->rx_need - link->rx_used;
        size_t limit = room < sizeof(buffer) ? room : sizeof(buffer);
        long count = stream->receive(stream->context, buffer, limit);
        if (count < 0 || (size_t)count > limit)
        {
            return RD_STREAM_INPUT;
        }
        if (!count)
        {
            return link->rx_used ? RD_STREAM_TRUNCATED : RD_STREAM_OK;
        }
        uint32_t generation = link->generation;
        if (rd_link_feed(link, buffer, count) != (size_t)count || link->poisoned)
        {
            return RD_STREAM_INVALID;
        }
        if (generation != link->generation)
        {
            /* HELLO supersedes the old client. Forget its snapshot before
             * acknowledging the new session, even on a persistent stream. */
            rd_service_clear(&connection->service);
        }
        if (!drain(link, stream))
        {
            return RD_STREAM_OUTPUT;
        }
    }
}

enum rd_result rd_serve(struct rd_connection *connection, const struct rd_stream *stream)
{
    rd_link_init(&connection->link, execute, connection);
    enum rd_result result = exchange(connection, stream);
    rd_service_clear(&connection->service);
    return result;
}
