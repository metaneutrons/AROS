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

/* Writable character storage at C and AROS API boundaries. Never pass
 * string literals or cast away const. In C a literal has array-of-char
 * type, so the caller must still establish writability and capacity.
 * Conversion preserves the address, lifetime and byte representation.
 */
#ifdef __cplusplus
extern "C++" {
static inline char *__aros_char_buffer(char *p)
{
    return p;
}
static inline char *__aros_char_buffer(signed char *p)
{
    return reinterpret_cast<char *>(p);
}
static inline char *__aros_char_buffer(unsigned char *p)
{
    return reinterpret_cast<char *>(p);
}
}
#define AROS_BYTE_BUFFER(p)   reinterpret_cast<signed char *>(__aros_char_buffer((p)))
#define AROS_CHAR_BUFFER(p)   __aros_char_buffer((p))
#define AROS_STRPTR_BUFFER(p) __aros_char_buffer((p))
#else
#define __AROS_CHAR_BUFFER(p) _Generic((p), char *: (p), signed char *: (p), unsigned char *: (p))
#define AROS_BYTE_BUFFER(p)   ((signed char *)__AROS_CHAR_BUFFER(p))
#define AROS_CHAR_BUFFER(p)   ((char *)__AROS_CHAR_BUFFER(p))
#define AROS_STRPTR_BUFFER(p) ((STRPTR)__AROS_CHAR_BUFFER(p))
#endif

#endif /* AROS_TEXT_H */
