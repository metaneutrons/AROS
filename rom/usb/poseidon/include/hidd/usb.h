#ifndef HIDD_USB_H
#define HIDD_USB_H

/*
    Copyright © 2020-2026, The AROS Development Team. All rights reserved.
    $Id$

    Desc: USB driver HIDD definitions
    Lang: english
*/

#define CLID_Hidd_USBController         "hidd.usb.controller"

#define POSEIDON_CLID_Hidd_USBDevice "hidd.usb.device"
#ifdef __AROS_ALIAS_CLID_Hidd_USBDevice
# undef CLID_Hidd_USBDevice
#else
# define __AROS_ALIAS_CLID_Hidd_USBDevice
# define CLID_Hidd_USBDevice POSEIDON_CLID_Hidd_USBDevice
#endif

#endif
