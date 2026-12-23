/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: How a touch controller chip on an I2C bus is wired.

    Installed as <hidd/touchi2c.h>.  Creation attributes that every
    IID_Hidd_TouchController driver for an I2C chip takes, so that board
    code describes the wiring the same way for all of them.
*/

#ifndef HIDD_TOUCHI2C_H
#define HIDD_TOUCHI2C_H

#ifndef EXEC_TYPES_H
#include <exec/types.h>
#endif

#ifndef OOP_OOP_H
#include <oop/oop.h>
#endif

#ifndef HIDD_TOUCHSCREEN_H
#include <hidd/touchscreen.h>
#endif

#define IID_Hidd_TouchI2C "hidd.touchi2c"

#define HiddTouchI2CAttrBase __IHidd_TouchI2C
#ifndef __OOP_NOATTRBASES__
extern OOP_AttrBase HiddTouchI2CAttrBase;
#endif

enum
{
    /* The hidd.i2c bus object the chip is on. Stays the caller's. [I..] */
    aoHidd_TouchI2C_Bus,
    /* 7-bit address, and another one the chip may answer at. The driver
       knows the chip's defaults. [I.G] and [I..] */
    aoHidd_TouchI2C_Address,
    aoHidd_TouchI2C_AltAddress,
    /* struct Hook * for the chip's reset and interrupt lines, called with a
       struct HIDD_TouchLineMsg; NULL if neither is wired. The driver knows
       the sequence, the board the pins. [I..] */
    aoHidd_TouchI2C_LineHook,

    num_Hidd_TouchI2C_Attrs
};

#define aHidd_TouchI2C_Bus        (HiddTouchI2CAttrBase + aoHidd_TouchI2C_Bus)
#define aHidd_TouchI2C_Address \
    (HiddTouchI2CAttrBase + aoHidd_TouchI2C_Address)
#define aHidd_TouchI2C_AltAddress \
    (HiddTouchI2CAttrBase + aoHidd_TouchI2C_AltAddress)
#define aHidd_TouchI2C_LineHook \
    (HiddTouchI2CAttrBase + aoHidd_TouchI2C_LineHook)

#define IS_TOUCHI2C_ATTR(attr, idx) \
    (((idx) = (attr) - HiddTouchI2CAttrBase) < num_Hidd_TouchI2C_Attrs)

/*
 * What the line hook is asked to do.  It returns FALSE for what the board
 * cannot do, which a driver has to live with: without a reset line it takes
 * the chip as it is, without an interrupt it polls.
 *
 * Reset and Int drive that line to level, or stop driving it.
 *
 * Listen is about the interrupt line as an input: from now on every change
 * to level (1: a rising edge, 0: a falling one) calls notify(notifyData),
 * usually from an interrupt.  A new Listen replaces the one before; with
 * vHidd_TouchLine_Release it ends, and notify does not run any more when
 * the hook returns.  A board that cannot tell the edges apart may call for
 * both.  The line may be active already when this returns.
 */
enum
{
    vHidd_TouchLine_Reset,
    vHidd_TouchLine_Int,
    vHidd_TouchLine_Listen
};
#define vHidd_TouchLine_Release (-1)    /* stop driving: input, high-Z */

struct HIDD_TouchLineMsg
{
    ULONG line;             /* vHidd_TouchLine_* */
    LONG  level;            /* 0, 1 or vHidd_TouchLine_Release */
    HIDD_TouchNotify_t notify;      /* Listen only */
    APTR  notifyData;
};

#endif /* HIDD_TOUCHI2C_H */
