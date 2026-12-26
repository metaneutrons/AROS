#ifndef AHI_Drivers_ESP32P4_DriverData_h
#define AHI_Drivers_ESP32P4_DriverData_h

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: AHI driver for audio on the ESP32-P4: private structures.
*/

#include <exec/libraries.h>
#include <exec/semaphores.h>
#include <exec/tasks.h>
#include <oop/oop.h>
#include <resources/esp32p4board.h>

/* The OOP calls and the hardware part need SysBase without a driver base */
#define DRIVER_NEEDS_GLOBAL_EXECBASE

#include "DriverBase.h"
#include "esp32p4-i2s.h"

extern APTR KernelBase;

struct P4AudioBase {
    struct DriverBase            driverbase;
    const struct P4BoardAudio   *board;

    /* There is one I2S output and one codec: the first to allocate gets
     * them. The lock also covers the codec's registers and the volume. */
    struct SignalSemaphore       lock;
    struct AHIAudioCtrlDrv      *owner;
    OOP_Object                  *bus;
    OOP_Object                  *codec;
    BOOL                         codec_on;
    ULONG                        volume;        /* Fixed */
};

#define DRIVERBASE_SIZEOF (sizeof(struct P4AudioBase))

enum { SLAVE_NONE, SLAVE_STARTING, SLAVE_READY, SLAVE_GONE };

/* One audio context, in ahiac_DriverData */
struct P4AudioData {
    struct DriverData            driverdata;
    struct P4AudioBase          *base;

    /* What AHIsub_Disable() takes. The slave has it while it is in AHI's
     * player and mixer code: with two CPUs, Disable() would not keep the
     * slave out if it runs on the other one. */
    struct SignalSemaphore       mixlock;

    struct Task                 *master;        /* waits for slave_state */
    struct Process              *slave;
    volatile ULONG               slave_state;
    volatile BOOL                quit;
    struct P4AudioWake           wake;          /* the slave, for the IRQ */

    APTR                         mixbuffer;
    struct P4AudioRing           ring;
    APTR                         irq;
};

#endif /* AHI_Drivers_ESP32P4_DriverData_h */
