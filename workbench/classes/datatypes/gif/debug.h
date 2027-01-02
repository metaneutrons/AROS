/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
*/

#ifndef __DEBUG_H
#define __DEBUG_H

/* Debug Macros */

#ifdef __AROS__

#undef DEBUG
#define DEBUG 0
#include <aros/debug.h>
#define GIF_DEBUG DEBUG

#else /* __AROS__ */

#define bug kprintf

#ifdef MYDEBUG
#define GIF_DEBUG 1
void kprintf(char *string, ...);
#define D(x) {kprintf("%s/%ld (%s): ", __FILE__, __LINE__, FindTask(NULL)->tc_Node.ln_Name);(x);};
#else
#define GIF_DEBUG 0
#define D(x) ;

#endif /* MYDEBUG */

#endif /*__AROS__ */

/* The codec operation is required even when its diagnostic is disabled. */
#if GIF_DEBUG
#define GIF_TRACE_CALL(call, message) do { \
    int result = (call); \
    D(bug(message, result)); \
} while (0)
#else
#define GIF_TRACE_CALL(call, message) ((void)(call))
#endif

#endif /* __DEBUG_H */
