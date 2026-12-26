/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: AHI driver for audio on the ESP32-P4: library set-up.
*/

#include <config.h>

#include <hidd/i2c-esp32p4.h>
#include <proto/exec.h>
#include <proto/oop.h>

#include "library.h"
#include "DriverData.h"
#include "es8311.h"

APTR KernelBase;
struct Library *OOPBase;
struct DosLibrary *DOSBase;

/* Opens nothing that has to be there on every board: without audio the
 * driver just does not come up, and AddAudioModes says so. */
BOOL DriverInit(struct DriverBase *AHIsubBase)
{
    struct P4AudioBase *base = (struct P4AudioBase *) AHIsubBase;
    const struct P4Board *board = OpenResource(P4BOARD_NAME);

    KernelBase = OpenResource("kernel.resource");
    InitSemaphore(&base->lock);
    base->volume = 0x10000;

    if (KernelBase == NULL || board == NULL || board->b_Audio == NULL
        || board->b_Audio->ba_Codec != P4BOARD_CODEC_ES8311)
        return FALSE;
    base->board = board->b_Audio;

    DOSBase = (struct DosLibrary *) OpenLibrary("dos.library", 37);
    OOPBase = OpenLibrary("oop.library", 0);
    if (DOSBase == NULL || OOPBase == NULL) {
        Req("Unable to open dos.library or oop.library.\n");
        return FALSE;
    }

    return es8311_init();
}

VOID DriverCleanup(struct DriverBase *AHIsubBase)
{
    CloseLibrary(OOPBase);
    OOPBase = NULL;
    CloseLibrary((struct Library *) DOSBase);
    DOSBase = NULL;
}
