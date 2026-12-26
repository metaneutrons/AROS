/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/* Keep the existing library vectors and narrow their results exactly as
 * Expat does for its legacy APIs. New callers can use the 64-bit vectors. */
#include <expat.h>

long AROS_XML_GetCurrentByteIndex(XML_Parser parser)
{
    return (long)(XML_Index)XML_GetCurrentByteIndex64(parser);
}

XML_Size AROS_XML_GetCurrentLineNumber(XML_Parser parser)
{
    return (XML_Size)XML_GetCurrentLineNumber64(parser);
}

XML_Size AROS_XML_GetCurrentColumnNumber(XML_Parser parser)
{
    return (XML_Size)XML_GetCurrentColumnNumber64(parser);
}

int AROS_XML_GetCurrentByteCount(XML_Parser parser)
{
    return (int)XML_GetCurrentByteCount64(parser);
}

const char *AROS_XML_GetInputContext(XML_Parser parser, int *offset, int *size)
{
    int64_t wide_offset;
    uint64_t wide_size;
    const char *context = XML_GetInputContext64(parser, &wide_offset, &wide_size);

    if (context != NULL) {
        if (offset != NULL)
            *offset = (int)wide_offset;
        if (size != NULL)
            *size = (int)wide_size;
    }
    return context;
}
