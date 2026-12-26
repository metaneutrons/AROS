#ifndef AHI_Drivers_ESP32P4_i2s_h
#define AHI_Drivers_ESP32P4_i2s_h

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: I2S0 transmitter of the ESP32-P4, fed by AHB DMA.
*/

#include <exec/tasks.h>
#include <exec/types.h>
#include <resources/esp32p4board.h>

/*
 * The DMA goes round a ring of buffers and never stops by itself. One plays
 * and the others wait, so a refill may be late by nearly two buffers.
 */
#define P4AUDIO_BUFFERS         3

/* 16 bits, two slots */
#define P4AUDIO_FRAME_BYTES     4

struct P4AudioDesc;

struct P4AudioRing {
    APTR                    memory;             /* as allocated */
    struct P4AudioDesc     *desc[P4AUDIO_BUFFERS];
    ULONG                  *data[P4AUDIO_BUFFERS];
    ULONG                   frames;             /* room in each buffer */
};

/* Whom the interrupt wakes at the end of each buffer */
struct P4AudioWake {
    struct Task            *task;
    ULONG                   signals;
};

BOOL p4audio_ring_alloc(struct P4AudioRing *ring, ULONG frames);
void p4audio_ring_free(struct P4AudioRing *ring);
/* Hand a filled buffer to the DMA. FALSE if the cache could not be written
 * back. */
BOOL p4audio_ring_queue(struct P4AudioRing *ring, ULONG slot, ULONG frames);
/* The buffer that plays now, or -1 if none has ended yet */
LONG p4audio_ring_playing(const struct P4AudioRing *ring);

void p4audio_i2s_open(const struct P4BoardAudio *board);
void p4audio_i2s_close(const struct P4BoardAudio *board);
/* MCLK runs at 256 times the rate from here on */
void p4audio_i2s_rate(ULONG rate);
BOOL p4audio_i2s_start(struct P4AudioRing *ring);
void p4audio_i2s_stop(void);
void p4audio_amplifier(const struct P4BoardAudio *board, BOOL on);

APTR p4audio_irq_add(struct P4AudioWake *wake);
/* No interrupt is running or will run any more when this returns */
void p4audio_irq_remove(APTR irq);

#endif /* AHI_Drivers_ESP32P4_i2s_h */
