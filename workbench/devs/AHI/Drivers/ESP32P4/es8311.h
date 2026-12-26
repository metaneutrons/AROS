#ifndef AHI_Drivers_ESP32P4_es8311_h
#define AHI_Drivers_ESP32P4_es8311_h

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: ES8311 codec, playback side.
*/

#include <exec/types.h>
#include <oop/oop.h>

/* All of these talk over I2C and need a task. FALSE: no acknowledge. */
BOOL es8311_init(void);
BOOL es8311_probe(OOP_Object *codec);
/* Needs MCLK at 256 times the rate, 16 bit I2S. Leaves the DAC muted. */
BOOL es8311_start(OOP_Object *codec, ULONG rate);
BOOL es8311_stop(OOP_Object *codec);
BOOL es8311_mute(OOP_Object *codec, BOOL mute);
/* Fixed: 0x10000 is the converter's full scale */
BOOL es8311_volume(OOP_Object *codec, ULONG volume);

#endif /* AHI_Drivers_ESP32P4_es8311_h */
