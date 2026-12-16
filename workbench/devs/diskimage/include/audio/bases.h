/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#ifndef DISKIMAGE_AUDIO_BASES_H
#define DISKIMAGE_AUDIO_BASES_H

/* The plug-in receives these library bases from the device at startup. */
#ifdef __NOLIBBASE__
extern struct Library *SysBase;
extern struct Library *DOSBase;
extern struct Library *UtilityBase;
#endif

#endif
