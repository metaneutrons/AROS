#ifndef AROS_TEXT_H
#define AROS_TEXT_H
/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Read-only views of NUL-terminated text. Neither operation copies bytes,
    changes their encoding or extends the lifetime of the input. Callers must
    supply char or unsigned char storage, optionally const. Use a typed null
    pointer when a string is optional.
*/

#include <exec/types.h>

#ifdef __cplusplus
/* STRPTR already uses plain char in C++. Keep C linkage blocks usable. */
extern "C++" {
#if __cplusplus >= 201103L
static constexpr const char * __aros_text_view(const char *text)
#else
static inline const char * __aros_text_view(const char *text)
#endif
{
    return text;
}

static inline const char * __aros_text_view(const unsigned char *text)
{
    return reinterpret_cast<const char *>(text);
}
}
#define AROS_CSTR(text)         __aros_text_view((text))
#define AROS_CONST_STRPTR(text) __aros_text_view((text))
#else
/* No default: an unrelated pointer, a volatile object or an integer is
 * a constraint violation. The controlling expression is not evaluated.
 * A selected address constant stays valid in a static initializer.
 */
#define __AROS_TEXT_VIEW(text) _Generic((text), \
    char *: (text), const char *: (text), \
    unsigned char *: (text), const unsigned char *: (text))

#define AROS_CSTR(text)         ((const char *)__AROS_TEXT_VIEW(text))
#define AROS_CONST_STRPTR(text) ((CONST_STRPTR)__AROS_TEXT_VIEW(text))
#endif

#endif /* AROS_TEXT_H */
