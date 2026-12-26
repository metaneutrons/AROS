/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Goodix GT911 touch controller driver; installed as <hidd/gt911.h>.

    An IID_Hidd_TouchController (see <hidd/touchscreen.h>) on a hidd.i2c
    bus.  Creation attributes are those of <hidd/touchi2c.h>:

    Bus         required
    Address, AltAddress
                default 0x5D and 0x14; the chip takes the one selected by
                the INT level during reset
    LineHook    optional; without a reset line the chip is not reset and
                both addresses are tried as it is, without an interrupt it
                is polled

    The raw range is the resolution in the chip's configuration.  Some panel
    makers leave another one there than the chip then reports, so whoever
    installs the touchscreen driver for a known panel should give it a
    DefaultCalibration.
*/

#ifndef HIDD_GT911_H
#define HIDD_GT911_H

#define CLID_Hidd_TouchController_GT911 "hidd.touchcontroller.gt911"
#define GT911_NAME                      "gt911.hidd"

#endif
