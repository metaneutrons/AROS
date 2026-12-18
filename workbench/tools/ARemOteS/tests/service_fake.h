/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#ifndef RD_SERVICE_FAKE_H
#define RD_SERVICE_FAKE_H
#include "service.h"

struct rd_screen
{
    int status;
    unsigned clicks;
};

struct rd_files
{
    unsigned reads;
};

#endif
