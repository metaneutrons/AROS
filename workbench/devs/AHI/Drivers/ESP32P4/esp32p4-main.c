/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: AHI driver for audio on the ESP32-P4: allocation, start and stop.
*/

#include <config.h>

#include <aros/debug.h>
#include <devices/ahi.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <hidd/i2c.h>
#include <hidd/i2c-esp32p4.h>
#include <libraries/ahi_sub.h>
#include <proto/ahi_sub.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/kernel.h>
#include <proto/oop.h>

#include "library.h"
#include "DriverData.h"
#include "es8311.h"

#define dd ((struct P4AudioData *) AudioCtrl->ahiac_DriverData)

void SlaveEntry(void);

#ifdef PROCGW
PROCGW(static, void, slaveentry, SlaveEntry);
#else
#define slaveentry SlaveEntry
#endif

/* The codec has a setting for each of these with MCLK at 256 times it */
static const LONG frequencies[] = {
    8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000,
};

#define FREQUENCIES (sizeof frequencies / sizeof frequencies[0])

static ULONG nearest_frequency(LONG wanted)
{
    ULONG i;

    for (i = 0; i < FREQUENCIES - 1; i++) {
        if (wanted - frequencies[i] < frequencies[i + 1] - wanted)
            break;
    }
    return i;
}


/******************************************************************************
** The codec's bus ************************************************************
******************************************************************************/

/* The I2C controller is shared with the touch panel. The bus driver takes
 * turns between its objects. */
static BOOL codec_open(struct P4AudioBase *base)
{
    const struct P4BoardAudio *board = base->board;
    struct Library *driver = OpenLibrary(P4I2C_NAME, 0);
    OOP_AttrBase busattrs = OOP_ObtainAttrBase(IID_Hidd_I2C_ESP32P4);
    OOP_AttrBase devattrs = OOP_ObtainAttrBase(IID_Hidd_I2CDevice);

    if (driver != NULL && busattrs != 0 && devattrs != 0) {
        struct TagItem bustags[] = {
            { busattrs + aoHidd_I2C_ESP32P4_Port,  board->ba_I2CPort },
            { busattrs + aoHidd_I2C_ESP32P4_SDA,   board->ba_SDA },
            { busattrs + aoHidd_I2C_ESP32P4_SCL,   board->ba_SCL },
            { busattrs + aoHidd_I2C_ESP32P4_Speed, board->ba_I2CSpeed },
            { TAG_DONE, 0 }
        };

        base->bus = OOP_NewObject(NULL, CLID_Hidd_I2C_ESP32P4, bustags);
        if (base->bus != NULL) {
            struct TagItem devtags[] = {
                { devattrs + aoHidd_I2CDevice_Driver,  (IPTR) base->bus },
                { devattrs + aoHidd_I2CDevice_Address,
                  board->ba_I2CAddress << 1 },
                { devattrs + aoHidd_I2CDevice_Name,    (IPTR) "ES8311" },
                { TAG_DONE, 0 }
            };

            base->codec = OOP_NewObject(NULL, CLID_Hidd_I2CDevice, devtags);
        }
    }

    if (busattrs != 0)
        OOP_ReleaseAttrBase(IID_Hidd_I2C_ESP32P4);
    if (devattrs != 0)
        OOP_ReleaseAttrBase(IID_Hidd_I2CDevice);
    /* The module is in the kernel image and stays */
    CloseLibrary(driver);

    return base->codec != NULL && es8311_probe(base->codec);
}

static void codec_close(struct P4AudioBase *base)
{
    if (base->codec != NULL)
        OOP_DisposeObject(base->codec);
    if (base->bus != NULL)
        OOP_DisposeObject(base->bus);
    base->codec = base->bus = NULL;
}


/******************************************************************************
** AHIsub_AllocAudio **********************************************************
******************************************************************************/

ULONG
_AHIsub_AllocAudio(struct TagItem *taglist,
                   struct AHIAudioCtrlDrv *AudioCtrl,
                   struct DriverBase *AHIsubBase)
{
    struct P4AudioBase *base = (struct P4AudioBase *) AHIsubBase;
    BOOL ok;

    AudioCtrl->ahiac_DriverData = AllocVec(sizeof(struct P4AudioData),
                                           MEMF_PUBLIC | MEMF_CLEAR);
    if (dd == NULL)
        return AHISF_ERROR;
    dd->base = base;
    InitSemaphore(&dd->mixlock);

    ObtainSemaphore(&base->lock);
    ok = base->owner == NULL;
    if (ok) {
        base->owner = AudioCtrl;
        p4audio_amplifier(base->board, FALSE);
        p4audio_i2s_open(base->board);
        ok = codec_open(base);
        if (!ok)
            bug("[ESP32P4 audio] no ES8311 at I2C address 0x%02x\n",
                base->board->ba_I2CAddress);
    }
    ReleaseSemaphore(&base->lock);

    /* AHI calls AHIsub_FreeAudio() for this too */
    if (!ok)
        return AHISF_ERROR;

    AudioCtrl->ahiac_MixFreq =
        frequencies[nearest_frequency(AudioCtrl->ahiac_MixFreq)];

    return AHISF_KNOWSTEREO | AHISF_MIXING | AHISF_TIMING;
}


/******************************************************************************
** AHIsub_FreeAudio ***********************************************************
******************************************************************************/

void
_AHIsub_FreeAudio(struct AHIAudioCtrlDrv *AudioCtrl,
                  struct DriverBase *AHIsubBase)
{
    struct P4AudioBase *base = (struct P4AudioBase *) AHIsubBase;

    if (dd == NULL)
        return;

    AHIsub_Stop(AHISF_PLAY, AudioCtrl);

    ObtainSemaphore(&base->lock);
    if (base->owner == AudioCtrl) {
        codec_close(base);
        p4audio_i2s_close(base->board);
        base->owner = NULL;
    }
    ReleaseSemaphore(&base->lock);

    FreeVec(AudioCtrl->ahiac_DriverData);
    AudioCtrl->ahiac_DriverData = NULL;
}


/******************************************************************************
** AHIsub_Disable *************************************************************
******************************************************************************/

/*
 * Forbid() keeps the holder from being preempted while the slave waits for
 * it. AHI allows some of its calls from interrupts. Those cannot take the
 * semaphore and get what every other driver gives them.
 */
void
_AHIsub_Disable(struct AHIAudioCtrlDrv *AudioCtrl, struct DriverBase *AHIsubBase)
{
    if (KrnIsSuper())
        Disable();
    else {
        ObtainSemaphore(&dd->mixlock);
        Forbid();
    }
}


/******************************************************************************
** AHIsub_Enable **************************************************************
******************************************************************************/

void
_AHIsub_Enable(struct AHIAudioCtrlDrv *AudioCtrl, struct DriverBase *AHIsubBase)
{
    if (KrnIsSuper())
        Enable();
    else {
        Permit();
        ReleaseSemaphore(&dd->mixlock);
    }
}


/******************************************************************************
** AHIsub_Start ***************************************************************
******************************************************************************/

static BOOL codec_start(struct P4AudioBase *base, ULONG rate)
{
    BOOL ok;

    ObtainSemaphore(&base->lock);
    base->codec_on = TRUE;
    ok = es8311_start(base->codec, rate)
         && es8311_volume(base->codec, base->volume)
         && es8311_mute(base->codec, FALSE);
    if (ok)
        p4audio_amplifier(base->board, TRUE);
    ReleaseSemaphore(&base->lock);
    return ok;
}

static void codec_stop(struct P4AudioBase *base)
{
    ObtainSemaphore(&base->lock);
    if (base->codec_on) {
        /* The amplifier first, or it lets the codec's steps be heard */
        p4audio_amplifier(base->board, FALSE);
        es8311_stop(base->codec);
        base->codec_on = FALSE;
    }
    ReleaseSemaphore(&base->lock);
}

static ULONG start_playback(struct AHIAudioCtrlDrv *AudioCtrl)
{
    struct TagItem proctags[] = {
        { NP_Entry,    (IPTR) &slaveentry },
        { NP_Name,     (IPTR) LibName },
        { NP_Priority, 50 },
        { NP_UserData, (IPTR) AudioCtrl },
        { TAG_DONE, 0 }
    };

    dd->mixbuffer = AllocVec(AudioCtrl->ahiac_BuffSize, MEMF_PUBLIC | MEMF_ANY);
    if (dd->mixbuffer == NULL
        || !p4audio_ring_alloc(&dd->ring, AudioCtrl->ahiac_MaxBuffSamples))
        return AHIE_NOMEM;

    /* The codec needs its clocks while it is set up; the ring is silent. */
    p4audio_i2s_rate(AudioCtrl->ahiac_MixFreq);
    if (!p4audio_i2s_start(&dd->ring)) {
        bug("[ESP32P4 audio] the I2S transmitter does not start\n");
        return AHIE_UNKNOWN;
    }
    if (!codec_start(dd->base, AudioCtrl->ahiac_MixFreq)) {
        bug("[ESP32P4 audio] the ES8311 does not answer\n");
        return AHIE_UNKNOWN;
    }

    dd->master = FindTask(NULL);
    dd->quit = FALSE;
    dd->slave_state = SLAVE_STARTING;
    dd->slave = CreateNewProc(proctags);
    if (dd->slave == NULL) {
        dd->slave_state = SLAVE_NONE;
        return AHIE_NOMEM;
    }
    while (dd->slave_state == SLAVE_STARTING)
        Wait(SIGF_SINGLE);
    if (dd->slave_state != SLAVE_READY)
        return AHIE_UNKNOWN;

    dd->irq = p4audio_irq_add(&dd->wake);
    return dd->irq != NULL ? AHIE_OK : AHIE_UNKNOWN;
}

ULONG
_AHIsub_Start(ULONG flags,
              struct AHIAudioCtrlDrv *AudioCtrl,
              struct DriverBase *AHIsubBase)
{
    ULONG error = AHIE_OK;

    AHIsub_Stop(flags, AudioCtrl);

    if (flags & AHISF_RECORD)
        return AHIE_UNKNOWN;

    if (flags & AHISF_PLAY) {
        error = start_playback(AudioCtrl);
        if (error != AHIE_OK)
            AHIsub_Stop(AHISF_PLAY, AudioCtrl);
    }

    return error;
}


/******************************************************************************
** AHIsub_Update **************************************************************
******************************************************************************/

void
_AHIsub_Update(ULONG flags,
               struct AHIAudioCtrlDrv *AudioCtrl,
               struct DriverBase *AHIsubBase)
{
    /* The slave reads ahiac_BuffSamples for each buffer */
}


/******************************************************************************
** AHIsub_Stop ****************************************************************
******************************************************************************/

void
_AHIsub_Stop(ULONG flags,
             struct AHIAudioCtrlDrv *AudioCtrl,
             struct DriverBase *AHIsubBase)
{
    /* A context that did not get the hardware is freed too, and must leave
     * it to the one that has it. */
    if (!(flags & AHISF_PLAY) || dd == NULL || dd->base->owner != AudioCtrl)
        return;

    codec_stop(dd->base);

    /* First the interrupt, which signals the slave, then the slave */
    if (dd->irq != NULL) {
        p4audio_irq_remove(dd->irq);
        dd->irq = NULL;
    }
    if (dd->slave != NULL) {
        /* It ends on this signal only, so it is there to receive it,
         * unless it did not get as far as SLAVE_READY. */
        dd->master = FindTask(NULL);
        dd->quit = TRUE;
        if (dd->slave_state == SLAVE_READY)
            Signal(&dd->slave->pr_Task, SIGBREAKF_CTRL_C);
        while (dd->slave_state != SLAVE_GONE)
            Wait(SIGF_SINGLE);
        dd->slave = NULL;
        dd->slave_state = SLAVE_NONE;
    }

    if (dd->ring.memory != NULL) {
        p4audio_i2s_stop();
        p4audio_ring_free(&dd->ring);
    }
    FreeVec(dd->mixbuffer);
    dd->mixbuffer = NULL;
}


/******************************************************************************
** AHIsub_GetAttr *************************************************************
******************************************************************************/

IPTR
_AHIsub_GetAttr(ULONG attribute,
                LONG argument,
                IPTR def,
                struct TagItem *taglist,
                struct AHIAudioCtrlDrv *AudioCtrl,
                struct DriverBase *AHIsubBase)
{
    switch (attribute) {
    case AHIDB_Bits:
        return 16;

    case AHIDB_Frequencies:
        return FREQUENCIES;

    case AHIDB_Frequency:
        return frequencies[argument];

    case AHIDB_Index:
        return nearest_frequency(argument);

    case AHIDB_Author:
        return (IPTR) "AROS Development Team";

    case AHIDB_Copyright:
        return (IPTR) "AROS Public License";

    case AHIDB_Version:
        return (IPTR) LibIDString;

    case AHIDB_Record:
        return FALSE;

    case AHIDB_Realtime:
        return TRUE;

    case AHIDB_MinOutputVolume:
        return 0x00000;

    case AHIDB_MaxOutputVolume:
        return 0x10000;

    case AHIDB_Outputs:
        return 1;

    case AHIDB_Output:
        return (IPTR) "Speaker";

    default:
        return def;
    }
}


/******************************************************************************
** AHIsub_HardwareControl *****************************************************
******************************************************************************/

ULONG
_AHIsub_HardwareControl(ULONG attribute,
                        LONG argument,
                        struct AHIAudioCtrlDrv *AudioCtrl,
                        struct DriverBase *AHIsubBase)
{
    struct P4AudioBase *base = (struct P4AudioBase *) AHIsubBase;

    switch (attribute) {
    case AHIC_OutputVolume:
        if (argument < 0)
            argument = 0;
        if (argument > 0x10000)
            argument = 0x10000;
        ObtainSemaphore(&base->lock);
        base->volume = argument;
        /* Otherwise the next start sets it */
        if (base->codec_on)
            es8311_volume(base->codec, base->volume);
        ReleaseSemaphore(&base->lock);
        return TRUE;

    case AHIC_OutputVolume_Query:
        return base->volume;

    case AHIC_Output:
        return TRUE;

    default:
        return 0;
    }
}
