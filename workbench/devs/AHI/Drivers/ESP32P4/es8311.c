/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: ES8311 codec, playback side.
*/

/*
 * A mono converter with a differential output, slave on I2S and clocked by
 * MCLK. The register values are those the board vendor's driver uses
 * for this chip; the recording half is left powered as there,
 * its data is just not read.
 */

#include <hidd/i2c.h>
#include <oop/oop.h>
#include <proto/exec.h>
#include <proto/oop.h>

#include "DriverData.h"
#include "es8311.h"

#define ES_RESET        0x00
#define  RESET_CSM_ON   0x80    /* state machine on; slave: bit 6 clear */
#define ES_CLK1         0x01    /* clock gates, MCLK from its pin */
#define ES_CLK2         0x02    /* bits 5-7 divider - 1, 3-4 multiplier */
#define ES_CLK3         0x03    /* bit 6 double speed, 0-5 ADC oversampling */
#define ES_CLK4         0x04    /* bits 0-6 DAC oversampling */
#define ES_CLK5         0x05    /* ADC and DAC dividers - 1 */
#define ES_CLK6         0x06    /* bit 5 BCLK inverted, 0-4 divider - 1 */
#define ES_CLK7         0x07    /* bits 0-5 LRCK divider, high */
#define ES_CLK8         0x08    /* LRCK divider, low */
#define ES_SDPIN        0x09    /* to the DAC: 6 mute, 2-4 size, 0-1 format */
#define ES_SDPOUT       0x0A    /* from the ADC, same layout */
#define  SDP_MUTE       0x40
#define  SDP_FORMAT_M   0x1F
#define  SDP_I2S_16     0x0C
#define ES_SYS0B        0x0B
#define ES_SYS0C        0x0C
#define ES_SYS0D        0x0D    /* analog power */
#define ES_SYS0E        0x0E
#define ES_SYS10        0x10
#define ES_SYS11        0x11
#define ES_SYS12        0x12    /* DAC power */
#define ES_SYS13        0x13    /* output drive */
#define ES_SYS14        0x14    /* microphone input */
#define ES_ADC15        0x15
#define ES_ADC16        0x16
#define ES_ADC17        0x17    /* ADC volume */
#define ES_ADC1B        0x1B
#define ES_ADC1C        0x1C
#define ES_DAC31        0x31
#define  DAC_MUTE_M     0x60
#define ES_DAC32        0x32    /* volume, 0.5 dB steps */
#define  DAC_0DB        0xBF
#define ES_DAC37        0x37
#define ES_GPIO44       0x44
#define ES_GP45         0x45
#define ES_ID1          0xFD
#define ES_ID2          0xFE
#define  ID1            0x83
#define  ID2            0x11

struct es_reg {
    UBYTE reg;
    UBYTE value;
};

static const struct es_reg es_open[] = {
    { ES_GPIO44, 0x08 },
    { ES_SYS0D, 0xFA },
    { ES_CLK1, 0x30 }, { ES_CLK2, 0x00 }, { ES_CLK3, 0x10 },
    { ES_ADC16, 0x24 }, { ES_CLK4, 0x10 }, { ES_CLK5, 0x00 },
    { ES_SYS0B, 0x00 }, { ES_SYS0C, 0x00 },
    { ES_SYS10, 0x1F }, { ES_SYS11, 0x7F },
    { ES_RESET, RESET_CSM_ON },
    { ES_CLK1, 0x3F },
    { ES_SYS13, 0x10 },
    { ES_ADC1B, 0x0A }, { ES_ADC1C, 0x6A },
};

static const struct es_reg es_run[] = {
    { ES_ADC17, 0xBF }, { ES_SYS0E, 0x02 }, { ES_SYS12, 0x00 },
    { ES_SYS14, 0x1A }, { ES_SYS0D, 0x01 }, { ES_ADC15, 0x40 },
    { ES_DAC37, 0x08 }, { ES_GP45, 0x00 },
};

static const struct es_reg es_suspend[] = {
    { ES_DAC32, 0x00 }, { ES_ADC17, 0x00 }, { ES_SYS0E, 0xFF },
    { ES_SYS12, 0x02 }, { ES_SYS14, 0x00 }, { ES_SYS0D, 0xFA },
    { ES_ADC15, 0x00 }, { ES_CLK2, 0x10 }, { ES_RESET, 0x00 },
    { ES_RESET, 0x1F }, { ES_CLK1, 0x30 }, { ES_CLK1, 0x00 },
    { ES_GP45, 0x00 }, { ES_SYS0D, 0xFC }, { ES_CLK2, 0x00 },
};

static OOP_MethodID es_mid;

BOOL es8311_init(void)
{
    es_mid = OOP_GetMethodID(IID_Hidd_I2CDevice, moHidd_I2CDevice_WriteRead);
    return es_mid != 0;
}

static BOOL es_transfer(OOP_Object *codec, UBYTE *out, ULONG outlen,
                        UBYTE *in, ULONG inlen)
{
    struct pHidd_I2CDevice_WriteRead msg;

    msg.mID = es_mid;
    msg.writeBuffer = out;
    msg.writeLength = outlen;
    msg.readBuffer = in;
    msg.readLength = inlen;
    return (BOOL) OOP_DoMethod(codec, (OOP_Msg) &msg);
}

static BOOL es_write(OOP_Object *codec, UBYTE reg, UBYTE value)
{
    UBYTE out[2] = { reg, value };

    return es_transfer(codec, out, 2, NULL, 0);
}

static BOOL es_read(OOP_Object *codec, UBYTE reg, UBYTE *value)
{
    return es_transfer(codec, &reg, 1, value, 1);
}

static BOOL es_update(OOP_Object *codec, UBYTE reg, UBYTE clear, UBYTE set)
{
    UBYTE value;

    return es_read(codec, reg, &value)
           && es_write(codec, reg, (value & ~clear) | set);
}

/* All of it even after an error, so that a suspend gets as far as it can */
static BOOL es_table(OOP_Object *codec, const struct es_reg *table, ULONG count)
{
    BOOL ok = TRUE;

    while (count--) {
        if (!es_write(codec, table->reg, table->value))
            ok = FALSE;
        table++;
    }
    return ok;
}

#define TABLE(t)        (t), sizeof(t) / sizeof((t)[0])

BOOL es8311_probe(OOP_Object *codec)
{
    UBYTE id1 = 0, id2 = 0;

    /* Raises the I2C pads' noise immunity. The chip sometimes misses the
     * very first transfer, says the vendor's driver, so this one may. */
    es_write(codec, ES_GPIO44, 0x08);
    return es_read(codec, ES_ID1, &id1) && es_read(codec, ES_ID2, &id2)
           && id1 == ID1 && id2 == ID2;
}

BOOL es8311_mute(OOP_Object *codec, BOOL mute)
{
    return es_update(codec, ES_DAC31, DAC_MUTE_M, mute ? DAC_MUTE_M : 0);
}

BOOL es8311_volume(OOP_Object *codec, ULONG volume)
{
    /* Down from 0 dB in the register's steps. Above it the converter would
     * clip, below -95.5 dB is the register's zero. */
    UQUAD level = (UQUAD) 0x10000 << 16;
    UQUAD target = (UQUAD) volume << 16;
    UBYTE reg = DAC_0DB;

    if (volume == 0)
        reg = 0;
    while (reg != 0 && level > target) {
        level = (level * 61870) >> 16;          /* 10^(-0.5/20) */
        reg--;
    }
    return es_write(codec, ES_DAC32, reg);
}

BOOL es8311_start(OOP_Object *codec, ULONG rate)
{
    /*
     * With MCLK at 256 times the rate every divider is 1 and the rate only
     * decides the DAC's oversampling. LRCK is MCLK / 256, BCLK MCLK / 4;
     * a slave takes both from outside.
     */
    return es_table(codec, TABLE(es_open))
           && es8311_mute(codec, TRUE)
           && es_update(codec, ES_SDPIN, SDP_FORMAT_M | SDP_MUTE, SDP_I2S_16)
           && es_update(codec, ES_SDPOUT, SDP_FORMAT_M | SDP_MUTE, SDP_I2S_16)
           && es_update(codec, ES_CLK2, 0xF8, 0)
           && es_write(codec, ES_CLK5, 0)
           && es_update(codec, ES_CLK3, 0x7F, 0x10)
           && es_update(codec, ES_CLK4, 0x7F, rate <= 16000 ? 0x20 : 0x10)
           && es_update(codec, ES_CLK7, 0x3F, 0)
           && es_write(codec, ES_CLK8, 0xFF)
           && es_update(codec, ES_CLK6, 0x3F, 3)
           && es_table(codec, TABLE(es_run));
}

BOOL es8311_stop(OOP_Object *codec)
{
    BOOL ok = es8311_mute(codec, TRUE);

    return es_table(codec, TABLE(es_suspend)) && ok;
}
