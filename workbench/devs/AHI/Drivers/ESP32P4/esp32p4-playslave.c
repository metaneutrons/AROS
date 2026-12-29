/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: AHI driver for audio on the ESP32-P4: the process that mixes.
*/

#include <config.h>

#include <devices/ahi.h>
#include <dos/dos.h>
#include <libraries/ahi_sub.h>
#include <proto/exec.h>

#include "library.h"
#include "DriverData.h"

#define dd ((struct P4AudioData *) AudioCtrl->ahiac_DriverData)

/*
 * The converter is mono. It takes one of the two slots, so both get the
 * mean of left and right.
 */
static void convert(ULONG *out, const WORD *in, ULONG frames, BOOL stereo)
{
    while (frames--) {
        LONG sample = *in++;

        if (stereo)
            sample = (sample + *in++) >> 1;
        *out++ = ((ULONG) sample << 16) | (UWORD) sample;
    }
}

static void fill(struct AHIAudioCtrlDrv *AudioCtrl, ULONG slot)
{
    /* CallHookPkt() finds UtilityBase through this */
    struct DriverBase *AHIsubBase = &dd->base->driverbase;
    ULONG *out = dd->ring.data[slot];
    ULONG frames;
    BOOL skip;

    ObtainSemaphore(&dd->mixlock);
    skip = CallHookPkt(AudioCtrl->ahiac_PreTimerFunc, AudioCtrl, NULL);
    CallHookPkt(AudioCtrl->ahiac_PlayerFunc, AudioCtrl, NULL);

    /* The player may have changed it */
    frames = AudioCtrl->ahiac_BuffSamples;
    if (frames == 0 || frames > dd->ring.frames)
        frames = dd->ring.frames;

    if (!skip)
        CallHookPkt(AudioCtrl->ahiac_MixerFunc, AudioCtrl, dd->mixbuffer);
    CallHookPkt(AudioCtrl->ahiac_PostTimerFunc, AudioCtrl, NULL);
    ReleaseSemaphore(&dd->mixlock);

    if (skip) {
        ULONG i;

        for (i = 0; i < frames; i++)
            out[i] = 0;
    } else
        convert(out, dd->mixbuffer, frames,
                AudioCtrl->ahiac_BuffType == AHIST_S16S);

    p4audio_ring_queue(&dd->ring, slot, frames);
}

static void Slave(struct ExecBase *sysbase);

#include <aros/asmcall.h>

AROS_UFH3(void, SlaveEntry,
          AROS_UFHA(STRPTR, argPtr, A0),
          AROS_UFHA(ULONG, argSize, D0),
          AROS_UFHA(struct ExecBase *, sysbase, A6))
{
    AROS_USERFUNC_INIT
    Slave(sysbase);
    AROS_USERFUNC_EXIT
}

static void Slave(struct ExecBase *sysbase)
{
    struct AHIAudioCtrlDrv *AudioCtrl = FindTask(NULL)->tc_UserData;
    struct P4AudioData *data = dd;
    struct Task *master = data->master;
    BYTE signal = AllocSignal(-1);
    LONG next = -1;

    if (signal != -1) {
        data->wake.task = FindTask(NULL);
        data->wake.signals = 1UL << signal;

        data->slave_state = SLAVE_READY;
        Signal(master, SIGF_SINGLE);

        for (;;) {
            ULONG signals = Wait(SIGBREAKF_CTRL_C | data->wake.signals);
            LONG playing;

            /* A break that does not come from AHIsub_Stop() is ignored */
            if ((signals & SIGBREAKF_CTRL_C) && data->quit)
                break;

            /*
             * Everything between the last buffer filled and the one that
             * plays has been played. The DMA's position is asked anew for
             * each buffer, not counted from the interrupts: after a delay
             * that let the whole ring play, this is in step again with the
             * next buffer.
             */
            while ((playing = p4audio_ring_playing(&data->ring)) != -1) {
                if (next == -1)
                    next = playing;
                if (next == playing || data->quit)
                    break;
                fill(AudioCtrl, next);
                next = (next + 1) % P4AUDIO_BUFFERS;
            }
        }
        FreeSignal(signal);
    }

    /* The context may be freed on the other CPU as soon as this is set. */
    Forbid();
    master = data->master;
    data->slave_state = SLAVE_GONE;
    Signal(master, SIGF_SINGLE);
}
