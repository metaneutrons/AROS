/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/

#include "datatypes_intern.h"
#include <aros/text.h>

static UBYTE textUnknownDataTypeForS[] = "Unknown data type for %s";
static UBYTE textCouldnTSaveS[] = "Couldn't save %s";
static UBYTE textCouldnTOpenS[] = "Couldn't open %s";
static UBYTE textCouldnTSendMessage[] = "Couldn't send message";
static UBYTE textCouldnTOpenClipboard[] = "Couldn't open clipboard";
static UBYTE textUnknownDataType[] = "Unknown data type";
static UBYTE textUnknownCompressionType[] = "Unknown compression type";
static UBYTE textNotEnoughData[] = "Not enough data";
static UBYTE textInvalidData[] = "Invalid data";
static UBYTE textBinary[] = "Binary";
static UBYTE textAscii[] = "ASCII";
static UBYTE textIff[] = "IFF";
static UBYTE textMiscellaneous[] = "Miscellaneous";
static UBYTE textSystem[] = "System";
static UBYTE textText[] = "Text";
static UBYTE textDocument[] = "Document";
static UBYTE textSound[] = "Sound";
static UBYTE textInstrument[] = "Instrument";
static UBYTE textMusic[] = "Music";
static UBYTE textPicture[] = "Picture";
static UBYTE textAnimation[] = "Animation";
static UBYTE textMovie[] = "Movie";

#include <proto/locale.h>


struct StringDef
{
    ULONG sd_StringID;
    UBYTE *sd_String;
};

struct StringDef __dtStrings[]=
{
    { DTERROR_UNKNOWN_DATATYPE,       textUnknownDataTypeForS },
    { DTERROR_COULDNT_SAVE,           textCouldnTSaveS },
    { DTERROR_COULDNT_OPEN,           textCouldnTOpenS },
    { DTERROR_COULDNT_SEND_MESSAGE,   textCouldnTSendMessage },
    { DTERROR_COULDNT_OPEN_CLIPBOARD, textCouldnTOpenClipboard },
    { DTERROR_Reserved,               textUnknownDataType },
    { DTERROR_UNKNOWN_COMPRESSION,    textUnknownCompressionType },
    { DTERROR_NOT_ENOUGH_DATA,        textNotEnoughData },
    { DTERROR_INVALID_DATA,           textInvalidData },
    { DTMSG_TYPE_OFFSET + DTF_BINARY, textBinary },
    { DTMSG_TYPE_OFFSET + DTF_ASCII,  textAscii },
    { DTMSG_TYPE_OFFSET + DTF_IFF,    textIff },
    { DTMSG_TYPE_OFFSET + DTF_MISC,   textMiscellaneous },
    { GID_SYSTEM,                     textSystem },
    { GID_TEXT,                       textText },
    { GID_DOCUMENT,                   textDocument },
    { GID_SOUND,                      textSound },
    { GID_INSTRUMENT,                 textInstrument },
    { GID_MUSIC,                      textMusic },
    { GID_PICTURE,                    textPicture },
    { GID_ANIMATION,                  textAnimation },
    { GID_MOVIE,                      textMovie },
    { 0,                              NULL }
};


/*****************************************************************************

    NAME */
#include <proto/datatypes.h>

        AROS_LH1(CONST_STRPTR, GetDTString,

/*  SYNOPSIS */
        AROS_LHA(ULONG, id, D0),

/*  LOCATION */
        struct Library *, DataTypesBase, 23, DataTypes)

/*  FUNCTION

    Get a pointer to a localized datatypes string.

    INPUTS

    id   --  ID of the string to get

    RESULT

    Pointer to a NULL terminated string.

    NOTES

    EXAMPLE

    BUGS

    SEE ALSO

    INTERNALS

    HISTORY

*****************************************************************************/
{
    AROS_LIBFUNC_INIT

    CONST_STRPTR      str = NULL;
    struct StringDef *sd;
   
    if((LocaleBase != NULL) &&
       (GPB(DataTypesBase)->dtb_LibsCatalog != NULL))
        str = GetCatalogStr(GPB(DataTypesBase)->dtb_LibsCatalog, id, NULL);
   
    if(str == NULL)
    {
        for(sd = __dtStrings; sd->sd_String; sd++)
        {
            if (sd->sd_StringID == id)
            {
                str = sd->sd_String;
                break;
            }
        }
    }
    
    return str;

    AROS_LIBFUNC_EXIT
} /* GetDTString */
