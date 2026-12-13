/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#ifndef RD_STREAM_H
#define RD_STREAM_H

#include "service.h"

/* A single process owns both ends. Return the actual byte count, zero at
 * EOF, or a negative value on failure. Writes must make progress. */
struct rd_stream
{
    void *context;
    long (*receive)(void *, uint8_t *, size_t);
    long (*send)(void *, const uint8_t *, size_t);
};

/* Keep the frame buffers off the caller's stack. */
struct rd_connection
{
    struct rd_service service;
    struct rd_link link;
    uint8_t result[RD_DATA_MAX];
};

enum rd_result
{
    RD_STREAM_OK,
    RD_STREAM_INPUT,
    RD_STREAM_OUTPUT,
    RD_STREAM_TRUNCATED,
    RD_STREAM_INVALID
};

enum rd_result rd_serve(struct rd_connection *, const struct rd_stream *);

#endif
