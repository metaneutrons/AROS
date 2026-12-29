/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#ifndef _AROS_POSIXC_THREAD_OPTIONS_H
#define _AROS_POSIXC_THREAD_OPTIONS_H

/* Keep the POSIX feature-test values independent of header order.
 * Individual pthread functions do not imply full option conformance. */
#define _POSIX_READER_WRITER_LOCKS          -1
#define _POSIX_SPIN_LOCKS                   -1
#define _POSIX_THREADS                      -1
#define _POSIX_THREAD_ATTR_STACKSIZE        -1
#define _POSIX_THREAD_PRIORITY_SCHEDULING   -1

#endif
