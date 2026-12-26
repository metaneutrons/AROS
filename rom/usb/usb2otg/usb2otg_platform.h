#ifndef USB2OTG_PLATFORM_H
#define USB2OTG_PLATFORM_H
/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: What usb2otg.device needs from the machine around the DWC2 core.

    The driver proper lives in rom/usb/usb2otg. A machine adds the
    structure and the functions declared here with %build_archspecific.
*/

#include <exec/types.h>
#include <asm/cpu.h>

struct ExecBase;
struct USB2OTGUnit;

struct USB2OTGPlatform
{
    CONST_STRPTR    pl_HubName;     /* product string of the root hub */
    ULONG           pl_DmaAlign;    /* power of two: start and length of memory
                                       whose cache lines DMA may invalidate */
    ULONG           pl_DmaBusBase;  /* or'ed into the addresses the core gets */
    ULONG           pl_AHBConfig;   /* GAHBCFG bits 1 to 4: burst length, or
                                       what the integrator made of them */
    ULONG           pl_PhyClock;    /* MHz of the PHY clock the core counts
                                       frame intervals in, 0 to leave HFIR at
                                       its reset value of 60000 */
};

extern const struct USB2OTGPlatform usb2otg_platform;

/* The core's registers, from usb2otg_plat_probe(). */
extern IPTR usb2otg_regbase;

/* Find the core and make its registers readable: their address, or 0 if
   this machine has none for us. */
IPTR usb2otg_plat_probe(void);

/* Switch the core's power, or the closest the machine has to it. Task
   context. FALSE if the core is not in that state afterwards. */
BOOL usb2otg_plat_power(BOOL on);

/* Select and set up the PHY in GUSBCFG, once after the first core reset.
   The driver carries that register over later resets. */
void usb2otg_plat_phy(void);

/* Every later core reset is over and GUSBCFG is back: restore what else
   the reset cleared. May run in an interrupt. */
void usb2otg_plat_core_reset(void);

/* Have the handler called on CPU 0 for the core's interrupt. */
APTR usb2otg_plat_add_irq(void (*handler)(struct USB2OTGUnit *, struct ExecBase *),
                          struct USB2OTGUnit *unit, struct ExecBase *SysBase);

/* A free running microsecond count that wraps at 32 bits. */
ULONG usb2otg_plat_usec(void);

/* Busy-wait, also in an interrupt. */
void usb2otg_plat_delay(ULONG usec);

/* Waits after a core reset */
#define USB2OTG_RESET_SETTLE_US     84
#define USB2OTG_HOSTMODE_SETTLE_US  25000

/* What the driver needs from the CPU: device memory order and a spin hint */
#if defined(__riscv)
static inline void dsb(void)
{
    asm volatile("fence iorw,iorw" : : : "memory");
}

static inline void dmb(void)
{
    asm volatile("fence iorw,iorw" : : : "memory");
}

static inline void usb2otg_relax(void)
{
    asm volatile("nop" : : : "memory");
}
#else
static inline void usb2otg_relax(void)
{
    asm volatile("yield\n");
}
#endif

#endif /* USB2OTG_PLATFORM_H */
