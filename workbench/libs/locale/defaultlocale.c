/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: Default Locale Preferences
*/

#include <aros/isoascii.h>
#include <aros/text.h>

static UBYTE textUnitedStatesCountry[] = "united_states.country";
static UBYTE textEnglishLanguage[] = "english.language";
static UBYTE textEnglish[] = "english";
static UBYTE textABEYQMP[] = "%A %B %e %Y %Q:%M %p";
static UBYTE textABE[] = "%A %B %e";
static UBYTE textQMSP[] = "%Q:%M:%S %p";
static UBYTE textMDYQMP[] = "%m/%d/%y %Q:%M %p";
static UBYTE textMDY[] = "%m/%d/%y";
static UBYTE textQMP[] = "%Q:%M %p";
static UBYTE textPeriod[] = ".";
static UBYTE textValue[] = ",";
static UBYTE textX03X00[] = "\x03\x00";
static UBYTE textValueAlt[] = "$";
static UBYTE textUsd[] = "USD";
static UBYTE textEmpty[] = "";
static UBYTE textValueAltAlt[] = "-";

#include <exec/types.h>
#include <libraries/locale.h>
#include <libraries/iffparse.h>

#include "locale_intern.h"


/* stegerg: the strings "united_states.country", "english.language" and
   "english" have been verified on the Amiga with a test program which
   does OpenLocale(NULL) and then print out this fields. The Amiga was
   booted "without startup-sequence" and the program then started as first,
   without other programs before" */

/* We have to be careful not to try and change any of this */
const struct Locale defLocale = {
    textUnitedStatesCountry,        /* Locale Name */
    textEnglishLanguage,             /* Language Name */
    {
        textEnglish, NULL, NULL,
        NULL, NULL, NULL,
        NULL, NULL, NULL, NULL
    },   /* Prefered Languages */
    0,                              /* Flags */

    4,                              /* CodeSet: ISO-8859-1 (IANA MIBenum) */
    MAKE_ID('U', 'S', 'A', 0), 1,   /* CountryCode, Telephone Code */
    0,                              /* GMT Offset */
    MS_AMERICAN,                    /* MeasuringSystem */
    CT_7SUN,                        /* Calendar Type */
    { 0, 0 },                       /* Reserved */

    textABEYQMP,         /* Date/Time Format */
    textABE,                     /* Date Format */
    textQMSP,                  /* Time Format */
    textMDYQMP,            /* Short Date/Time Format */
    textMDY,                     /* Short Date Format */
    textQMP,                     /* Short Time Format */

    textPeriod, textValue, textPeriod,                  /* Decimal Point, Group Separators */
    textX03X00, textX03X00,

    textPeriod, textValue, textValue,                  /* Monetary Separators (as above) */
    textX03X00, textX03X00,         /* Monetary Frac Groupings */

    2, 2, { 0, 0 },                 /* Monetary (Reg/Int) Frac Digits, Resvd */

    textValueAlt, AROS_STRPTR_BUFFER(ISOASCII_CENT), textUsd,                /* Currency Symbols */

    /* Positive Representation */
    textEmpty, SS_NOSPACE, SP_PREC_ALL, CSP_PRECEDES, 0,

    /* Negative Representation */
    textValueAltAlt, SS_NOSPACE, SP_PREC_ALL, CSP_PRECEDES, 0,
};
