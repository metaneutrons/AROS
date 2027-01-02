/*
    Copyright (C) 2013-2026, The AROS Development Team. All rights reserved.

    Desc: usb2otg.device on the BCM2835, BCM2836 and BCM2837.
*/

#define DEBUG 0
#include <aros/debug.h>

#include <exec/memory.h>

#include <proto/exec.h>
#define __KERNEL_NOLIBBASE__
#include <proto/kernel.h>
#define __MBOX_NOLIBBASE__
#include <proto/mbox.h>
#define __OPENFIRMWARE_NOLIBBASE__
#include <proto/openfirmware.h>

#include "usb2otg_platform.h"

static APTR KernelBase;
static APTR MBoxBase;
static APTR OpenFirmwareBase;

static IPTR bcm_periiobase;
#define ARM_PERIIOBASE bcm_periiobase
#include <hardware/bcm2708.h>
#include <hardware/usb2otg.h>
#include <hardware/videocore.h>

#define USB2OTG_DT_COMPATIBLE "brcm,bcm2835-usb"
#define USB2OTG_DT_COMPATIBLE_LEGACY "brcm,bcm2708-usb"

#define VCMB_PROPCHAN   8
#define VCPOWER_USBHCD  3

/* yields a microsecond: 30 million took the 25 ms of a mode switch on a
   1.2 GHz Cortex-A53 */
#define BCM_YIELDS_PER_US   1200

const struct USB2OTGPlatform usb2otg_platform =
{
    .pl_HubName     = "BCM2708 OTG2USB Root Hub",
    .pl_DmaAlign    = 64,
    /* The VideoCore's uncached alias of memory */
    .pl_DmaBusBase  = 0xc0000000,
    /* As dwc2 does on the BCM2835: wait for AXI writes */
    .pl_AHBConfig   = USB2OTG_AHB_WAITFORAXIWRITES
};

static BOOL bcm_streq(CONST_STRPTR a, CONST_STRPTR b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return (*a == *b);
}

/*
 * The OTG core is wired to a usable port on the BCM283x boards only. On
 * BCM2711 it serves the USB-C socket and the firmware leaves it powered down
 * - the USB-A ports hang off a PCIe XHCI controller instead - so the device
 * tree marks the node disabled. Driving it there hangs the core.
 */
static BOOL bcm_dt_enabled(void)
{
    void *key, *prop;
    CONST_STRPTR status;

    OpenFirmwareBase = OpenResource("openfirmware.resource");

    /* Without a device tree, behave as before and probe the core. */
    if (OpenFirmwareBase == NULL)
        return TRUE;

    /* By binding, not by path: the unit address in a node name is a bus
       address and moves between SoC generations. A populated tree with no
       such node means this machine has no OTG core of ours - BCM2712 puts a
       different controller somewhere else entirely. */
    key = OF_FindNodeByCompatible(NULL, USB2OTG_DT_COMPATIBLE);
    if (key == NULL)
        key = OF_FindNodeByCompatible(NULL, USB2OTG_DT_COMPATIBLE_LEGACY);
    if (key == NULL)
        return FALSE;

    prop = OF_FindProperty(key, "status");
    if (prop == NULL)
        return TRUE;

    status = OF_GetPropValue(prop);
    if (status == NULL)
        return TRUE;

    return (bcm_streq(status, "okay") || bcm_streq(status, "ok"));
}

IPTR usb2otg_plat_probe(void)
{
    KernelBase = OpenResource("kernel.resource");
    bcm_periiobase = KrnGetSystemAttr(KATTR_PeripheralBase);

    return bcm_dt_enabled() ? USB2OTG_BASE : 0;
}

/*
 * Set the VideoCore power state of the USB HCD block. Task context only
 * (MBoxCall busy-waits on the firmware).
 */
BOOL usb2otg_plat_power(BOOL on)
{
    ULONG *raw, *msg;
    BOOL ok = TRUE;

    MBoxBase = OpenResource("mbox.resource");
    if (MBoxBase == NULL)
        return FALSE;

    /* MBoxCall invalidates the reply a whole cache line at a time, so the
     * message must own its 64-byte line exclusively. */
    raw = AllocVec(64 + 63, MEMF_CLEAR);
    if (raw == NULL)
        return FALSE;
    msg = (ULONG *)(((IPTR)raw + 63) & ~63);

    msg[0] = AROS_LE2LONG(8 * sizeof(ULONG));
    msg[1] = AROS_LE2LONG(VCTAG_REQ);
    msg[2] = AROS_LE2LONG(VCTAG_SETPOWER);
    msg[3] = AROS_LE2LONG(8);
    msg[4] = AROS_LE2LONG(0);
    msg[5] = AROS_LE2LONG(VCPOWER_USBHCD);
    msg[6] = AROS_LE2LONG((on ? VCPOWER_STATE_ON : 0) | VCPOWER_STATE_WAIT);
    msg[7] = 0;

    /* A firmware that does not answer is no reason not to try the core. */
    if (MBoxCall((void *)VCMB_BASE, VCMB_PROPCHAN, msg) == msg)
    {
        ULONG state = AROS_LE2LONG(msg[6]);

        D(bug("[USB2OTG] Power state: %08x\n", state));
        if (state & 2)
        {
            bug("[USB2OTG] USB HCD does not exist\n");
            ok = FALSE;
        }
        else
            ok = ((state & 1) == (ULONG)(on ? 1 : 0));
    }

    FreeVec(raw);
    return ok;
}

static inline ULONG bcm_rd(IPTR reg)
{
    ULONG val;

    dmb();
    val = AROS_LE2LONG(*(volatile ULONG *)reg);
    dsb();
    return val;
}

static inline void bcm_wr(IPTR reg, ULONG val)
{
    dsb();
    *(volatile ULONG *)reg = AROS_LONG2LE(val);
    dmb();
}

void usb2otg_plat_phy(void)
{
    ULONG usbcfg = bcm_rd(USB2OTG_USB);
    ULONG hw2 = bcm_rd(USB2OTG_HARDWARE2);

    usbcfg &= ~(USB2OTG_USB_PHYINTERFACE | USB2OTG_USB_MODESELECT_UTMI);
    bcm_wr(USB2OTG_USB, usbcfg);

    usbcfg = bcm_rd(USB2OTG_USB);
    if (USB2OTG_HW2_FSPHY_TYPE(hw2) == USB2OTG_HW2_FSPHY_TYPE_ULPI &&
        USB2OTG_HW2_HSPHY_TYPE(hw2) == USB2OTG_HW2_HSPHY_TYPE_UTMI)
        usbcfg |= (USB2OTG_USB_ULPIFSLS | USB2OTG_USB_ULPI_CLK_SUS_M);
    else
        usbcfg &= ~(USB2OTG_USB_ULPIFSLS | USB2OTG_USB_ULPI_CLK_SUS_M);
    bcm_wr(USB2OTG_USB, usbcfg);
}

void usb2otg_plat_core_reset(void)
{
}

APTR usb2otg_plat_add_irq(void (*handler)(struct USB2OTGUnit *, struct ExecBase *),
                          struct USB2OTGUnit *unit, struct ExecBase *SysBase)
{
    return KrnAddIRQHandler(IRQ_VC_USB, handler, unit, SysBase);
}

ULONG usb2otg_plat_usec(void)
{
    return bcm_rd(SYSTIMER_CLO);
}

void usb2otg_plat_delay(ULONG usec)
{
    volatile ULONG i;

    for (i = 0; i < usec * BCM_YIELDS_PER_US; i++)
        usb2otg_relax();
}
