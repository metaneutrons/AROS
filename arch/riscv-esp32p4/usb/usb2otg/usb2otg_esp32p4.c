/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: usb2otg.device on the ESP32-P4's high-speed OTG controller.

    The controller has pins and a PHY of its own, so console, JTAG and reset
    on USB-Serial-JTAG go on while it runs. VBUS is the board's business.
*/

#define DEBUG 0
#include <aros/debug.h>

#include <exec/tasks.h>
#include <dos/dos.h>

#include <proto/exec.h>
#include <proto/kernel.h>

#include "../../kernel/hardware.h"

#include "usb2otg_platform.h"

#define USB2OTG_BASE            (P4_HPPERIPH0_BASE + 0x0)
#include <hardware/usb2otg.h>

/* Clock and reset. Both registers have other drivers' bits in them, the
   second one USB-Serial-JTAG's reset. */
#define P4USB_SOC_CLK_CTRL1     (P4_HP_SYS_CLKRST_BASE + 0x18)
#define  P4USB_OTG20_SYS_CLK_EN (1UL << 16)
#define P4USB_CLKRST_CTRL1      (P4_LP_CLKRST_BASE + 0x48)
#define  P4USB_RST_OTG20_PHY    (1UL << 1)
#define  P4USB_RST_OTG20        (1UL << 2)
#define  P4USB_PHYREF_CLK_EN    (1UL << 30)

/* Not tied high in the chip; without it a disconnect goes unnoticed */
#define P4USB_OTG20_CTRL        (P4_HPPERIPH1_BASE + 0x25000 + 0x15C)
#define  P4USB_OTG_SUSPENDM     (1UL << 21)

/* UTMI PHY: low-speed signalling */
#define P4USB_UTMI_FC_06        (P4_HPPERIPH0_BASE + 0x9C000 + 0x18)
#define  P4USB_UTMI_LS_PAR_EN   (1UL << 0)
#define  P4USB_UTMI_LS_KPALV_EN (1UL << 3)

/* Interrupt matrix source, and the CLIC line it goes to on hart 0 */
#define P4USB_SOURCE            93
#define P4USB_LINE              26
#define P4USB_SOURCES           128
#define P4USB_MAP(cpu, source)  (P4_INTMTX_MAP(source) + (cpu) * 0x800UL)
#define P4USB_MAP_LINE_M        0x3FUL

/* GUSBCFG and GHWCFG2 fields the driver has no names for */
#define P4USB_TOUTCAL_M         7UL
#define P4USB_TOUTCAL           5UL
#define P4USB_HW2_OTGMODE_M     7UL     /* 0: HNP and SRP capable */

const struct USB2OTGPlatform usb2otg_platform =
{
    .pl_HubName     = "ESP32-P4 High Speed USB Root Hub",
    /* The L2 cache's line: the PSRAM most memory comes from is behind it */
    .pl_DmaAlign    = 128,
    .pl_DmaBusBase  = 0,
    .pl_AHBConfig   = 0,
    /* UTMI, 16 bits wide */
    .pl_PhyClock    = 30
};

static void p4usb_update(IPTR reg, ULONG clear, ULONG set)
{
    Disable();
    p4_w32(reg, (p4_r32(reg) & ~clear) | set);
    dsb();
    (void)p4_r32(reg);
    Enable();
}

static void p4usb_reset(BOOL release)
{
    p4usb_update(P4USB_CLKRST_CTRL1, 0, P4USB_RST_OTG20);
    p4usb_update(P4USB_CLKRST_CTRL1, 0, P4USB_RST_OTG20_PHY);
    if (!release)
        return;
    usb2otg_plat_delay(10);
    p4usb_update(P4USB_CLKRST_CTRL1, P4USB_RST_OTG20_PHY, 0);
    p4usb_update(P4USB_CLKRST_CTRL1, P4USB_RST_OTG20, 0);
    usb2otg_plat_delay(10);
}

/*
 * The block has no power domain of its own. Its reset, held while "off",
 * clears as much. The clocks stay on: a register access without them hangs.
 */
BOOL usb2otg_plat_power(BOOL on)
{
    p4usb_update(P4USB_SOC_CLK_CTRL1, 0, P4USB_OTG20_SYS_CLK_EN);
    p4usb_update(P4USB_CLKRST_CTRL1, 0, P4USB_PHYREF_CLK_EN);
    p4usb_reset(on);
    if (on)
    {
        p4usb_update(P4USB_OTG20_CTRL, 0, P4USB_OTG_SUSPENDM);
        p4usb_update(P4USB_UTMI_FC_06, 0,
                     P4USB_UTMI_LS_PAR_EN | P4USB_UTMI_LS_KPALV_EN);
    }
    return TRUE;
}

IPTR usb2otg_plat_probe(void)
{
    ULONG source;

    /* Before anything is switched on: is the interrupt still ours to take? */
    if ((p4_r32(P4USB_MAP(0, P4USB_SOURCE)) |
         p4_r32(P4USB_MAP(1, P4USB_SOURCE))) & P4USB_MAP_LINE_M)
    {
        bug("[USB2OTG] The controller's interrupt is in use\n");
        return 0;
    }
    for (source = 0; source < P4USB_SOURCES; source++)
    {
        if ((p4_r32(P4USB_MAP(0, source)) & P4USB_MAP_LINE_M) == P4USB_LINE)
        {
            bug("[USB2OTG] Interrupt line %d is in use by source %d\n",
                P4USB_LINE, (int)source);
            return 0;
        }
    }

    usb2otg_plat_power(TRUE);
    return USB2OTG_BASE;
}

void usb2otg_plat_phy(void)
{
    ULONG usbcfg = p4_r32(USB2OTG_USB);

    usbcfg &= ~(P4USB_TOUTCAL_M | USB2OTG_USB_MODESELECT_UTMI |
                USB2OTG_USB_FSINTF | USB2OTG_USB_PHYSEL |
                USB2OTG_USB_SRPCAPABLE | USB2OTG_USB_HNPCAPABLE |
                USB2OTG_USB_ULPIFSLS | USB2OTG_USB_ULPI_CLK_SUS_M);
    /* In this core's GUSBCFG bit 4 is ULPI, clear is UTMI+ */
    usbcfg |= P4USB_TOUTCAL | USB2OTG_USB_PHYINTERFACE;
    if ((p4_r32(USB2OTG_HARDWARE2) & P4USB_HW2_OTGMODE_M) == 0)
        usbcfg |= USB2OTG_USB_HNPCAPABLE;
    dsb();
    p4_w32(USB2OTG_USB, usbcfg);
    dsb();
}

/*
 * Neither VBUS nor ID reaches the core. Tell it that both sessions an A
 * device needs are valid, or it leaves host mode again.
 */
void usb2otg_plat_core_reset(void)
{
    ULONG otgctrl = p4_r32(USB2OTG_OTGCTRL);

    otgctrl &= ~(USB2OTG_OTGCTRL_BVALIDOVEN | USB2OTG_OTGCTRL_SESREQ |
                 USB2OTG_OTGCTRL_HNPREQ);
    otgctrl |= USB2OTG_OTGCTRL_VBVALIDOVEN | USB2OTG_OTGCTRL_VBVALIDOVVAL |
               USB2OTG_OTGCTRL_AVALIDOVEN | USB2OTG_OTGCTRL_AVALIDOVVAL;
    p4_w32(USB2OTG_OTGCTRL, otgctrl);
    /* PCGCCTL: run the PHY clock */
    p4_w32(USB2OTG_POWER, 0);
    dsb();
}

/* The CLIC is per hart, and a line is enabled on the one that asks */
struct p4usb_irq
{
    void (*handler)(struct USB2OTGUnit *, struct ExecBase *);
    struct USB2OTGUnit *unit;
    struct ExecBase *sysbase;
    struct Task *parent;
    APTR handle;
};

static void p4usb_irq_install(struct p4usb_irq *irq)
{
    void *KernelBase = OpenResource("kernel.resource");

    if (KrnGetCPUNumber() == 0)
    {
        irq->handle = KrnAddIRQHandler(P4USB_LINE, irq->handler, irq->unit,
                                       irq->sysbase);
        if (irq->handle != NULL)
        {
            dsb();
            p4_w32(P4USB_MAP(0, P4USB_SOURCE), P4USB_LINE);
            dsb();
        }
    }
    Signal(irq->parent, SIGF_SINGLE);
}

APTR usb2otg_plat_add_irq(void (*handler)(struct USB2OTGUnit *, struct ExecBase *),
                          struct USB2OTGUnit *unit, struct ExecBase *SysBase)
{
    void *KernelBase = OpenResource("kernel.resource");
    struct p4usb_irq irq = { handler, unit, SysBase, FindTask(NULL), NULL };
    APTR mask = KrnAllocCPUMask();

    if (mask == NULL)
        return NULL;
    KrnClearCPUMask(mask);
    KrnGetCPUMask(0, mask);

    SetSignal(0, SIGF_SINGLE);
    /* The mask is the task's from here on, freed with it */
    if (NewCreateTask(TASKTAG_NAME, "USB2OTG interrupt setup",
                      TASKTAG_AFFINITY, mask,
                      TASKTAG_PC, p4usb_irq_install,
                      TASKTAG_ARG1, &irq,
                      TAG_DONE))
        Wait(SIGF_SINGLE);
    else
        KrnFreeCPUMask(mask);

    if (irq.handle == NULL)
        bug("[USB2OTG] No interrupt server on CPU 0\n");
    return irq.handle;
}

/*
 * The counter's snapshot registers are one set for both harts and the
 * kernel. A snapshot from the other hart in between is a later "now" and
 * still right, unless the high half carried: then it reads differently
 * the second time.
 */
ULONG usb2otg_plat_usec(void)
{
    unsigned int tries = 8;
    ULONG high, low, again;

    do
    {
        unsigned int spins = 1000;

        p4_w32(P4_SYSTIMER_BASE + P4_ST_UNIT0_OP, P4_ST_UNIT0_UPDATE);
        dsb();
        while (spins-- != 0 &&
               !(p4_r32(P4_SYSTIMER_BASE + P4_ST_UNIT0_OP) & P4_ST_UNIT0_VALID))
            ;
        high = p4_r32(P4_SYSTIMER_BASE + P4_ST_UNIT0_VALUE_HI);
        low = p4_r32(P4_SYSTIMER_BASE + P4_ST_UNIT0_VALUE_LO);
        again = p4_r32(P4_SYSTIMER_BASE + P4_ST_UNIT0_VALUE_HI);
    } while (again != high && --tries);

    return (ULONG)((((UQUAD)again << 32) | low) / (P4_SYSTIMER_HZ / 1000000UL));
}

void usb2otg_plat_delay(ULONG usec)
{
    ULONG start = usb2otg_plat_usec();

    while (usb2otg_plat_usec() - start < usec)
        usb2otg_relax();
}
