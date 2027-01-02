#ifndef PREFS_BACKLIGHT_H
#define PREFS_BACKLIGHT_H

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Backlight prefs definitions
    Lang: english
*/

#ifndef EXEC_TYPES_H
#   include <exec/types.h>
#endif

#ifndef LIBRARIES_IFFPARSE_H
#   include <libraries/iffparse.h>
#endif

/*
 * ENV:Sys/backlight.prefs: FORM PREF with a PRHD and one BKLT chunk for
 * each monitor. IPrefs sets the levels with MA_BacklightLevel
 * (<intuition/monitorclass.h>). Numbers are big-endian in the file, as in
 * every IFF prefs chunk.
 */
#define ID_BKLT MAKE_ID('B','K','L','T')

#define BACKLIGHT_NAMESIZE 64

struct BacklightPrefs
{
    ULONG bp_Reserved[4];
    UBYTE bp_Driver[BACKLIGHT_NAMESIZE]; /* MA_DriverName of the monitor */
    UWORD bp_Unit;          /* 0 for the first monitor of that driver, ... */
    UWORD bp_Level;         /* percent of the brightest level */
};

/* Readers raise a lower percentage to this and never set level 0: a dark
   display at every boot cannot be undone through an editor on it. */
#define BACKLIGHT_MIN_PERCENT 5

#endif /* PREFS_BACKLIGHT_H */
