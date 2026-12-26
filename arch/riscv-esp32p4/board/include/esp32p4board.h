#ifndef RESOURCES_ESP32P4BOARD_H
#define RESOURCES_ESP32P4BOARD_H

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: What esp32p4board.resource tells drivers loaded from disk about
          the board they run on. Installed as <resources/esp32p4board.h>.

    A driver on the system volume is built once for the SoC. The wiring it
    needs is in the board profile, which is compiled into the kernel image:

        struct P4Board *board = OpenResource(P4BOARD_NAME);

        if (board != NULL && board->b_Audio != NULL)
            ...
*/

#ifndef EXEC_LIBRARIES_H
#include <exec/libraries.h>
#endif

struct ExecBase;

#define P4BOARD_NAME            "esp32p4board.resource"

/* ba_Codec */
#define P4BOARD_CODEC_ES8311    1

/* An audio codec on I2S, slave to the SoC's clocks, controlled over I2C.
   GPIO numbers are the P4's, -1 where nothing is connected. */
struct P4BoardAudio
{
    UBYTE   ba_Codec;           /* P4BOARD_CODEC_* */
    UBYTE   ba_I2CPort;         /* controller, for hidd.i2c.esp32p4 */
    UBYTE   ba_I2CAddress;      /* 7 bits */
    BYTE    ba_SDA;
    BYTE    ba_SCL;
    BYTE    ba_MCLK;
    BYTE    ba_BCLK;
    BYTE    ba_WS;
    BYTE    ba_DataOut;         /* to the codec's DAC */
    BYTE    ba_DataIn;          /* from the codec's ADC */
    BYTE    ba_Amplifier;       /* speaker amplifier enable */
    UBYTE   ba_AmplifierOn;     /* its level for "on" */
    ULONG   ba_I2CSpeed;        /* Hz */
};

struct P4Board
{
    struct Library              b_Library;
    struct ExecBase            *b_SysBase;
    CONST_STRPTR                b_Name;     /* the profile's name */
    const struct P4BoardAudio  *b_Audio;    /* NULL: no audio */
};

#endif /* RESOURCES_ESP32P4BOARD_H */
