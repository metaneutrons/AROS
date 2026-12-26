/*
    Copyright (C) 2013-2026, The AROS Development Team. All rights reserved.
*/

#define DEBUG 0
#include <aros/debug.h>
#include <aros/atomic.h>

#include <exec/errors.h>

#include <proto/exec.h>
#include <proto/kernel.h>
#include <proto/utility.h>

#include <proto/alib.h>

#include "usb2otg_intern.h"

#define DEVNAME         "usb2otg.device"

const char devname[]    = MOD_NAME_STRING;

AROS_INTP(FNAME_DEV(PendingInt));
AROS_INTP(FNAME_DEV(NakTimeoutInt));
AROS_INTP(FNAME_DEV(SofGateInt));

IPTR    usb2otg_regbase;

/*
 *===========================================================
 * Init(base)
 *===========================================================
 */
static int FNAME_DEV(Init)(LIBBASETYPEPTR USB2OTGBase)
{
    volatile unsigned int otg_RegVal;
    unsigned int otg_OperatingMode = 0;

    KernelBase = OpenResource("kernel.resource");

    D(bug("[USB2OTG] %s: USB2OTGBase @ 0x%p, SysBase @ 0x%p\n",
                 __PRETTY_FUNCTION__, USB2OTGBase, SysBase));

    usb2otg_regbase = usb2otg_plat_probe();
    if (usb2otg_regbase == 0)
    {
        D(bug("[USB2OTG] %s: no core to drive on this machine\n", __PRETTY_FUNCTION__));
        return FALSE;
    }

    otg_RegVal = rd32le(USB2OTG_VENDORID);

    if ((otg_RegVal & 0xFFFFF000) != 0x4F542000)
    {
        bug("[USB2OTG] Unsupported HS OTG USB Core Found\n");
        bug("[USB2OTG] Hardware: %c%c%x.%x%x%x\n",
                    ((otg_RegVal >> 24) & 0xFF), ((otg_RegVal >> 16) & 0xFF),
                    ((otg_RegVal >> 12) & 0xF), ((otg_RegVal >> 8) & 0xF), ((otg_RegVal >> 4) & 0xF), (otg_RegVal & 0xF)
                    );

        USB2OTGBase = NULL;
    }
    else
    {
        USB2OTGBase->hd_KernelBase = OpenResource("kernel.resource");
        D(bug("[USB2OTG] %s: kernel.resource opened @ 0x%p\n",
                __PRETTY_FUNCTION__, USB2OTGBase->hd_KernelBase));

        if((USB2OTGBase->hd_MsgPort = CreateMsgPort()))
        {
            if((USB2OTGBase->hd_TimerReq = (struct timerequest *) CreateIORequest(USB2OTGBase->hd_MsgPort, sizeof(struct timerequest))))
            {
                if(!OpenDevice("timer.device", UNIT_MICROHZ, (struct IORequest *) USB2OTGBase->hd_TimerReq, 0))
                {
                    USB2OTGBase->hd_TimerReq->tr_node.io_Message.mn_Node.ln_Name = "USB2OTG Timer";
                    USB2OTGBase->hd_TimerReq->tr_node.io_Command = TR_ADDREQUEST;
                    D(bug("[USB2OTG] %s: timer.device opened\n",
                            __PRETTY_FUNCTION__));

                    bug("[USB2OTG] HS OTG Core Release: %c%c%x.%x%x%x\n",
                                ((otg_RegVal >> 24) & 0xFF), ((otg_RegVal >> 16) & 0xFF),
                                ((otg_RegVal >> 12) & 0xF), ((otg_RegVal >> 8) & 0xF), ((otg_RegVal >> 4) & 0xF), (otg_RegVal & 0xF)
                                );

                    otg_RegVal = rd32le(USB2OTG_HARDWARE2);
                    bug("[USB2OTG] Architecture: %d - ", USB2OTG_HW2_ARCH(otg_RegVal));
                    switch (USB2OTG_HW2_ARCH(otg_RegVal))
                    {
                        case USB2OTG_HW2_ARCH_INT_DMA:
                            bug("Internal DMA\n");
                            break;
                        case USB2OTG_HW2_ARCH_EXT_DMA:
                            bug("External DMA\n");
                            break;
                        default:
                            bug("Slave Only\n");
                            break;
                    }

                    D(bug("[USB2OTG] %s: Disabling USB Interrupts (Globaly)..\n", __PRETTY_FUNCTION__));
                    otg_RegVal = rd32le(USB2OTG_AHB);
                    otg_RegVal &= ~USB2OTG_AHB_INTENABLE;
                    wr32le(USB2OTG_INTRMASK, 0);
                    wr32le(USB2OTG_AHB, otg_RegVal);

                    D(bug("[USB2OTG] Powering on USB controller\n"));
                    if (!usb2otg_plat_power(TRUE))
                    {
                        bug("[USB2OTG] Failed to power on USB controller\n");
                        return FALSE;
                    }

                    if ((USB2OTGBase->hd_UtilityBase = (APTR)OpenLibrary("utility.library", 39)) != NULL)
                    {
                        USB2OTGBase->hd_MemPool = CreatePool(MEMF_PUBLIC | MEMF_CLEAR | MEMF_SEM_PROTECTED, 16384, 4096);
                        if (USB2OTGBase->hd_MemPool)
                        {
                            int ns;

                            D(bug("[USB2OTG] %s: Allocated MemPool @ 0x%p\n",
                                        __PRETTY_FUNCTION__, USB2OTGBase->hd_MemPool));

                            if (USB2OTGBase)
                            {
                                D(
                                    otg_RegVal = rd32le(USB2OTG_HARDWARE);
                                    bug("[USB2OTG] %s: HWConfig: %08x-", __PRETTY_FUNCTION__, otg_RegVal);
                                    otg_RegVal = rd32le(USB2OTG_HARDWARE2);
                                    bug("%08x-", otg_RegVal);
                                    otg_RegVal = rd32le(USB2OTG_HARDWARE3);
                                    bug("%08x-", otg_RegVal);
                                    otg_RegVal = rd32le(USB2OTG_HARDWARE4);
                                    bug("%08x\n", otg_RegVal);
                                )

                                if ((USB2OTGBase->hd_Unit = AllocPooled(USB2OTGBase->hd_MemPool, sizeof(struct USB2OTGUnit))) != NULL)
                                {
                                    int i;

                                    D(bug("[USB2OTG] %s: Unit Allocated at 0x%p\n",
                                                __PRETTY_FUNCTION__, USB2OTGBase->hd_Unit));

                                    /* INT-as-BULK works around the BCM2835 core; QEMU's emulated 2.94a core runs direct INT natively */
                                    USB2OTGBase->hd_Unit->hu_IntAsBulk = (rd32le(USB2OTG_VENDORID) != 0x4F54294A);
                                    /* QEMU's GNPTXSTS is a constant (queue space 4), so the drain gate would always time out */
                                    USB2OTGBase->hd_Unit->hu_NPTxGate = USB2OTGBase->hd_Unit->hu_IntAsBulk;

                                    /* Heap memory, which the core's bus master reaches,
                                     * aligned so DMA cache maintenance owns its lines. */
                                    USB2OTGBase->hd_Unit->hu_BounceRaw = AllocMem((8 * DMA_BOUNCE_SIZE) + usb2otg_platform.pl_DmaAlign - 1,
                                                                                  MEMF_PUBLIC | MEMF_CLEAR);
                                    if (USB2OTGBase->hd_Unit->hu_BounceRaw == NULL)
                                    {
                                        bug("[USB2OTG] Failed to allocate DMA bounce buffers\n");
                                        return FALSE;
                                    }
                                    for (i = 0; i < 8; i++)
                                        USB2OTGBase->hd_Unit->hu_BounceBuf[i] =
                                            usb2otg_dma_round(USB2OTGBase->hd_Unit->hu_BounceRaw)
                                            + (i * DMA_BOUNCE_SIZE);


                                    NewList(&USB2OTGBase->hd_Unit->hu_IOPendingQueue);

                                    NewList(&USB2OTGBase->hd_Unit->hu_CtrlXFerQueue);
                                    NewList(&USB2OTGBase->hd_Unit->hu_IntXFerQueue);
                                    NewList(&USB2OTGBase->hd_Unit->hu_IntXFerScheduled);
                                    NewList(&USB2OTGBase->hd_Unit->hu_BulkXFerQueue);
                                    NewList(&USB2OTGBase->hd_Unit->hu_TDQueue);
                                    NewList(&USB2OTGBase->hd_Unit->hu_AbortQueue);
                                    NewList(&USB2OTGBase->hd_Unit->hu_PeriodicTDQueue);
                                    NewList(&USB2OTGBase->hd_Unit->hu_FinishedXfers);
                                    KrnSpinInit(&USB2OTGBase->hd_Unit->hu_Lock);
                                    if (!usb2otg_iso_init(USB2OTGBase->hd_Unit))
                                        return FALSE;

                                    USB2OTGBase->hd_Unit->hu_PendingInt.is_Node.ln_Type = NT_INTERRUPT;
                                    USB2OTGBase->hd_Unit->hu_PendingInt.is_Node.ln_Name = "OTG2USB Pending Work Interrupt";
                                    USB2OTGBase->hd_Unit->hu_PendingInt.is_Node.ln_Pri  = 0;
                                    USB2OTGBase->hd_Unit->hu_PendingInt.is_Data = USB2OTGBase->hd_Unit;
                                    USB2OTGBase->hd_Unit->hu_PendingInt.is_Code = (VOID_FUNC)FNAME_DEV(PendingInt);

                                    USB2OTGBase->hd_Unit->hu_NakTimeoutInt.is_Node.ln_Type = NT_INTERRUPT;
                                    USB2OTGBase->hd_Unit->hu_NakTimeoutInt.is_Node.ln_Name = "OTG2USB NakTimeout Interrupt";
                                    USB2OTGBase->hd_Unit->hu_NakTimeoutInt.is_Node.ln_Pri  = -16;
                                    USB2OTGBase->hd_Unit->hu_NakTimeoutInt.is_Data = USB2OTGBase->hd_Unit;
                                    USB2OTGBase->hd_Unit->hu_NakTimeoutInt.is_Code = (VOID_FUNC)FNAME_DEV(NakTimeoutInt);

                                    USB2OTGBase->hd_Unit->hu_WorkerAffinity = 0;
                                    KrnGetCPUMask(0, &USB2OTGBase->hd_Unit->hu_WorkerAffinity);
                                    USB2OTGBase->hd_Unit->hu_WorkerTask = NewCreateTask(
                                        TASKTAG_NAME, "USB2OTG Worker",
                                        TASKTAG_AFFINITY, &USB2OTGBase->hd_Unit->hu_WorkerAffinity,
                                        /* Stands in for the software
                                         * interrupt the non-SMP build uses,
                                         * so it must outrank application
                                         * tasks: at priority 0 completions
                                         * waited for quantum rotation. */
                                        TASKTAG_PRI, 50,
                                        TASKTAG_PC, FNAME_DEV(WorkerTask),
                                        TASKTAG_TASKMSGPORT, &USB2OTGBase->hd_Unit->hu_WorkerPort,
                                        TASKTAG_ARG1, USB2OTGBase->hd_Unit,
                                        TAG_DONE);
                                    if (!USB2OTGBase->hd_Unit->hu_WorkerTask || !USB2OTGBase->hd_Unit->hu_WorkerPort)
                                    {
                                        bug("[USB2OTG] Failed to create CPU0 worker task\n");
                                        return FALSE;
                                    }
                                    USB2OTGBase->hd_Unit->hu_SofGateWakeFrame = 0xffff;

                                    /* The SOF gate's wakes come back here as a softint */
                                    USB2OTGBase->hd_Unit->hu_SofGateInt.is_Node.ln_Type = NT_INTERRUPT;
                                    USB2OTGBase->hd_Unit->hu_SofGateInt.is_Node.ln_Name = "OTG2USB SOF Gate Interrupt";
                                    USB2OTGBase->hd_Unit->hu_SofGateInt.is_Node.ln_Pri  = 16;
                                    USB2OTGBase->hd_Unit->hu_SofGateInt.is_Data = USB2OTGBase->hd_Unit;
                                    USB2OTGBase->hd_Unit->hu_SofGateInt.is_Code = (VOID_FUNC)FNAME_DEV(SofGateInt);
                                    USB2OTGBase->hd_Unit->hu_SofGatePort.mp_Node.ln_Type = NT_MSGPORT;
                                    USB2OTGBase->hd_Unit->hu_SofGatePort.mp_Flags = PA_SOFTINT;
                                    USB2OTGBase->hd_Unit->hu_SofGatePort.mp_SigTask = &USB2OTGBase->hd_Unit->hu_SofGateInt;
                                    NEWLIST(&USB2OTGBase->hd_Unit->hu_SofGatePort.mp_MsgList);
                                    for (i = 0; i < 2; i++)
                                    {
                                        CopyMem(USB2OTGBase->hd_TimerReq, &USB2OTGBase->hd_Unit->hu_SofGateReq[i], sizeof(struct timerequest));
                                        USB2OTGBase->hd_Unit->hu_SofGateReq[i].tr_node.io_Message.mn_ReplyPort = &USB2OTGBase->hd_Unit->hu_SofGatePort;
                                    }

                                    CopyMem(USB2OTGBase->hd_TimerReq, &USB2OTGBase->hd_Unit->hu_NakTimeoutReq, sizeof(struct timerequest));
                                    USB2OTGBase->hd_Unit->hu_NakTimeoutReq.tr_node.io_Message.mn_ReplyPort = USB2OTGBase->hd_Unit->hu_WorkerPort;
                                    USB2OTGBase->hd_Unit->hu_NakTimeoutReq.tr_time.tv_secs = 0;
                                    USB2OTGBase->hd_Unit->hu_NakTimeoutReq.tr_time.tv_micro = 150 * 1000;
                                    SendIO((APTR)&USB2OTGBase->hd_Unit->hu_NakTimeoutReq);

                                    USB2OTGBase->hd_Unit->hu_HubPortChanged = FALSE;

                                    USB2OTGBase->hd_Unit->hu_OperatingMode = (otg_OperatingMode == (USB2OTG_USBHOSTMODE|USB2OTG_USBDEVICEMODE)) ? 0 : otg_OperatingMode;

                                    for (i=0; i < 128; i++)
                                    {
                                        USB2OTGBase->hd_Unit->hu_PIDBits[i] = 0;
                                        USB2OTGBase->hd_Unit->hu_NakGate[i][0] = USB2OTG_NAK_GATE_NONE;
                                        USB2OTGBase->hd_Unit->hu_NakGate[i][1] = USB2OTG_NAK_GATE_NONE;
                                    }
                                    for (i = 0; i < USB2OTG_TTCLEAR_PENDING; i++)
                                        USB2OTGBase->hd_Unit->hu_TTClearPending[i].tc_Hub = 0;

                                    USB2OTGBase->hd_Unit->hu_GlobalIRQHandle = usb2otg_plat_add_irq(FNAME_DEV(GlobalIRQHandler), USB2OTGBase->hd_Unit, SysBase);

                                    USB2OTGBase->hd_Unit->hu_USB2OTGBase = USB2OTGBase;

                                    D(bug("[USB2OTG] %s: Installed Global IRQ Handler [handle @ 0x%p]\n",
                                                __PRETTY_FUNCTION__, USB2OTGBase->hd_Unit->hu_GlobalIRQHandle));

                                    otg_RegVal = rd32le(USB2OTG_USB);
                                    otg_RegVal &= ~(USB2OTG_USB_ULPIDRIVEEXTERNALVBUS|USB2OTG_USB_TSDLINEPULSEENABLE);
                                    wr32le(USB2OTG_USB, otg_RegVal);
                                    D(bug("[USB2OTG] %s: Reseting Controller ..\n", __PRETTY_FUNCTION__));
                                    wr32le(USB2OTG_RESET, USB2OTG_RESET_CORESOFT);
                                    for (ns = 0; ns < 10000; ns++) { usb2otg_relax(); }
                                    if ((rd32le(USB2OTG_RESET) & USB2OTG_RESET_CORESOFT) != 0)
                                        bug("[USB2OTG] %s: Reset Timed-Out!\n", __PRETTY_FUNCTION__);

                                    D(bug("[USB2OTG] %s: Initialising PHY ..\n", __PRETTY_FUNCTION__));
                                    usb2otg_plat_phy();

                                    D(bug("[USB2OTG] %s: Enabling DMA configuration..\n", __PRETTY_FUNCTION__));
                                    otg_RegVal = rd32le(USB2OTG_AHB);
                                    otg_RegVal &= ~(1 << USB2OTG_AHB_DMAREMAINDERMODE);
                                    otg_RegVal &= ~(0x1f);
                                    otg_RegVal |= usb2otg_platform.pl_AHBConfig | (USB2OTG_AHB_DMAENABLE|USB2OTG_AHB_DMAREMAINDERMODE_INCR);
                                    D(bug("[USB2OTG] %s: AHB reg: %08x..\n", __PRETTY_FUNCTION__, otg_RegVal));
                                    wr32le(USB2OTG_AHB, otg_RegVal);

                                    otg_RegVal = rd32le(USB2OTG_HARDWARE3);
                                    USB2OTGBase->hd_Unit->hu_XferSizeWidth = 11 + (otg_RegVal & 0x0f);
                                    USB2OTGBase->hd_Unit->hu_PktSizeWidth = 4 + ((otg_RegVal >> 4) & 0x07);

                                    D(bug("[USB2OTG] %s: XferSizeWidth = %d, PktSizeWidth = %d\n", __PRETTY_FUNCTION__,
                                        USB2OTGBase->hd_Unit->hu_XferSizeWidth, USB2OTGBase->hd_Unit->hu_PktSizeWidth));


                                    D(bug("[USB2OTG] %s: Enabling Global Interrupts ...\n", __PRETTY_FUNCTION__));
                                    otg_RegVal = rd32le(USB2OTG_INTR);
                                    otg_RegVal = ~0U;
                                    wr32le(USB2OTG_INTR, otg_RegVal);

                                    otg_RegVal = rd32le(USB2OTG_INTRMASK);
                                    otg_RegVal |= USB2OTG_INTRCORE_DMASTARTOFFRAME;
                                    wr32le(USB2OTG_INTRMASK, otg_RegVal);

                                    otg_RegVal = rd32le(USB2OTG_AHB);
                                    otg_RegVal |= USB2OTG_AHB_INTENABLE;
                                    wr32le(USB2OTG_AHB, otg_RegVal);

                                    /* Release the worker only now: it
                                     * preempts us on the first port
                                     * interrupt, and what it reads is only
                                     * filled in by the init above. */
                                    Signal(USB2OTGBase->hd_Unit->hu_WorkerTask, SIGF_SINGLE);

                                    bug("[USB2OTG] HS OTG USB Driver Initialised\n");
                                }
                            }
                        }
                        else
                        {
                            D(bug("[USB2OTG] %s: Failed to Create MemPool\n",
                                        __PRETTY_FUNCTION__));

                            CloseLibrary((struct Library *) UtilityBase);
                            USB2OTGBase = NULL;
                        }
                    }
                    else
                    {
                        D(bug("[USB2OTG] %s: OpenLibrary(\"utility.library\", 39) failed!\n",
                                    __PRETTY_FUNCTION__));

                        USB2OTGBase = NULL;
                    }
                }
                else
                {
                    D(bug("[USB2OTG] %s: OpenDevice(\"timer.device\") failed!\n",
                                __PRETTY_FUNCTION__));

                    USB2OTGBase = NULL;
                }
            }
            else
            {
                D(bug("[USB2OTG] %s: Failed to allocate timer IORequest\n",
                            __PRETTY_FUNCTION__));

                USB2OTGBase = NULL;
            }
        }
        else
        {
            D(bug("[USB2OTG] %s: Failed to create MsgPort\n",
                        __PRETTY_FUNCTION__));

            USB2OTGBase = NULL;
        }
    }

    return USB2OTGBase ? TRUE : FALSE;
}

/*
 *===========================================================
 * Open(ioreq, unit, flags, base)
 *===========================================================
 *
 * This is the the DEV_OPEN function.
 *
 */
static int FNAME_DEV(Open)(LIBBASETYPEPTR USB2OTGBase, struct IOUsbHWReq *ioreq, ULONG otg_Unit, ULONG flags)
{
    D(bug("[USB2OTG] %s: IOReq @ 0x%p, unit #%ld, flags = 0x%08lx, USB2OTGBase @ 0x%p\n",
                __PRETTY_FUNCTION__, ioreq, otg_Unit, flags, USB2OTGBase));

    D(bug("[USB2OTG] %s: openCnt = %ld\n",
                __PRETTY_FUNCTION__, USB2OTGBase->hd_Library.lib_OpenCnt));

    if (ioreq->iouh_Req.io_Message.mn_Length < sizeof(struct IOUsbHWReq))
    {
        D(bug("[USB2OTG] %s: invalid MN_LENGTH!\n",
                    __PRETTY_FUNCTION__));

        ioreq->iouh_Req.io_Error = IOERR_BADLENGTH;
    }
    else
    {
        ioreq->iouh_Req.io_Error = IOERR_OPENFAIL;

        ioreq->iouh_Req.io_Unit = FNAME_DEV(OpenUnit)(ioreq, otg_Unit, USB2OTGBase);
        if (!(ioreq->iouh_Req.io_Unit))
        {
            D(bug("[USB2OTG] %s: could not open unit!\n",
                        __PRETTY_FUNCTION__));

        }
        else
        {
            ioreq->iouh_Req.io_Message.mn_Node.ln_Type = NT_REPLYMSG;
            ioreq->iouh_Req.io_Error                   = 0;

            return TRUE;
        }
    }

    return FALSE;
}


/*
 *===========================================================
 * Close(ioreq, base)
 *===========================================================
 *
 * This is the the DEV_EXPUNGE function.
 *
 */
static int FNAME_DEV(Close)(LIBBASETYPEPTR USB2OTGBase, struct IOUsbHWReq *ioreq)
{
    D(bug("[USB2OTG] %s: IOReq @ 0x%p, USB2OTGBase @ 0x%p\n",
                __PRETTY_FUNCTION__, ioreq, USB2OTGBase));

    FNAME_DEV(CloseUnit)(ioreq, (struct USB2OTGUnit *) ioreq->iouh_Req.io_Unit, USB2OTGBase);

    ioreq->iouh_Req.io_Unit   = (APTR) -1;
    ioreq->iouh_Req.io_Device = (APTR) -1;
    return TRUE;
}

static int FNAME_DEV(Expunge)(LIBBASETYPEPTR USB2OTGBase)
{
    DeletePool(USB2OTGBase->hd_MemPool);

    D(bug("[USB2OTG] %s: closing utility.library @ 0x%p\n",
                __PRETTY_FUNCTION__, UtilityBase));

    CloseLibrary((struct Library *) UtilityBase);
    return TRUE;
}

ADD2INITLIB(FNAME_DEV(Init), 0)
ADD2OPENDEV(FNAME_DEV(Open), 0)
ADD2CLOSEDEV(FNAME_DEV(Close), 0)
ADD2EXPUNGELIB(FNAME_DEV(Expunge), 0)

/*
 *===========================================================
 * BeginIO(ioreq, base)
 *===========================================================
 *
 * This is the DEV_BEGINIO vector of the device.
 *
 */
AROS_LH1(void, FNAME_DEV(BeginIO),
         AROS_LHA(struct IOUsbHWReq *, ioreq, A1),
             LIBBASETYPEPTR, USB2OTGBase, 5, usb2otg)
{
    AROS_LIBFUNC_INIT

    struct USB2OTGUnit *otg_Unit = (struct USB2OTGUnit *) ioreq->iouh_Req.io_Unit;
    WORD ret;

    D(bug("[USB2OTG] %s: IOReq @ 0x%08lx, USB2OTGBase @ 0x%08lx [cmd:%lu]\n",
                __PRETTY_FUNCTION__, ioreq, USB2OTGBase, ioreq->iouh_Req.io_Command));

    ioreq->iouh_Req.io_Message.mn_Node.ln_Type = NT_MESSAGE;
    ioreq->iouh_Req.io_Error                   = UHIOERR_NO_ERROR;

    D(
        if (ioreq->iouh_Req.io_Command == UHCMD_CONTROLXFER ||
            ioreq->iouh_Req.io_Command == UHCMD_INTXFER)
        {
            bug("[USB2OTG:BIO] cmd=%lu dev=%ld ep=%ld len=%ld\n",
                (ULONG)ioreq->iouh_Req.io_Command,
                (LONG)ioreq->iouh_DevAddr,
                (LONG)ioreq->iouh_Endpoint,
                (LONG)ioreq->iouh_Length);
        }
    )

    if (ioreq->iouh_Req.io_Command < NSCMD_DEVICEQUERY)
    {
        switch (ioreq->iouh_Req.io_Command)
        {
            case CMD_RESET:
                ret = FNAME_DEV(cmdReset)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case CMD_FLUSH:
                ret = FNAME_DEV(cmdFlush)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case UHCMD_QUERYDEVICE:
                ret = FNAME_DEV(cmdQueryDevice)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case UHCMD_USBRESET:
                ret = FNAME_DEV(cmdUsbReset)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case UHCMD_USBRESUME:
                ret = FNAME_DEV(cmdUsbResume)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case UHCMD_USBSUSPEND:
                ret = FNAME_DEV(cmdUsbSuspend)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case UHCMD_USBOPER:
                ret = FNAME_DEV(cmdUsbOper)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case UHCMD_CONTROLXFER:
                ret = FNAME_DEV(cmdControlXFer)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case UHCMD_BULKXFER:
                ret = FNAME_DEV(cmdBulkXFer)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case UHCMD_INTXFER:
                ret = FNAME_DEV(cmdIntXFer)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case UHCMD_ISOXFER:
                ret = FNAME_DEV(cmdIsoXFer)(ioreq, otg_Unit, USB2OTGBase);
                break;

            case UHCMD_ADDISOHANDLER:
            case UHCMD_REMISOHANDLER:
            case UHCMD_STARTRTISO:
            case UHCMD_STOPRTISO:
                ret = FNAME_DEV(cmdRTIso)(ioreq, otg_Unit, USB2OTGBase);
                break;

            default:
                ret = IOERR_NOCMD;
                break;
        }
    }
    else
    {
        switch(ioreq->iouh_Req.io_Command)
        {
            case NSCMD_DEVICEQUERY:
                ret = FNAME_DEV(cmdNSDeviceQuery)((struct IOStdReq *) ioreq, otg_Unit, USB2OTGBase);
                break;

            default:
                ret = IOERR_NOCMD;
                break;
        }
    }

    if (ret != RC_DONTREPLY)
    {
        D(
            if (ioreq->iouh_Req.io_Command == UHCMD_CONTROLXFER)
                bug("[USB2OTG:BIO] CTRL done dev=%ld ret=%ld\n",
                    (LONG)ioreq->iouh_DevAddr, (LONG)ret);
        )
        D(bug("[USB2OTG] %s: Terminating I/O..\n",
                    __PRETTY_FUNCTION__));

        if (ret != RC_OK)
        {
            ioreq->iouh_Req.io_Error = ret & 0xff;
        }
        FNAME_DEV(TermIO)(ioreq, USB2OTGBase);
    }

    AROS_LIBFUNC_EXIT
}

/*
 *===========================================================
 * AbortIO(ioreq, base)
 *===========================================================
 *
 * This is the DEV_ABORTIO vector of the device. It abort
 * the given iorequest, and set
 *
 */
AROS_LH1(LONG, FNAME_DEV(AbortIO),
         AROS_LHA(struct IOUsbHWReq *, ioreq, A1),
             LIBBASETYPEPTR, USB2OTGBase, 6, usb2otg)
{
    AROS_LIBFUNC_INIT

    D(bug("[USB2OTG] %s: IOReq @ 0x%p, command %ld, status %ld\n",
                __PRETTY_FUNCTION__, ioreq, ioreq->iouh_Req.io_Command, ioreq->iouh_Req.io_Message.mn_Node.ln_Type));

    /* Is it pending? */
    if (ioreq->iouh_Req.io_Message.mn_Node.ln_Type == NT_MESSAGE)
    {
        /*
         * Queue-resident requests are aborted for real: removed and
         * replied with IOERR_ABORTED (hub.class treats that as normal
         * teardown flow). A channel-active request is left to the
         * watchdog — halting mid-split here would wedge the core's
         * split arbiter (the exact poison this driver recovers from).
         */
        struct USB2OTGUnit *unit = (struct USB2OTGUnit *)ioreq->iouh_Req.io_Unit;
        const char *loc = "not-found";
        int chan_at = -1;
        BOOL aborted = FALSE;

        /* Iso requests are replied aborted by their own done list */
        if (ioreq->iouh_Req.io_Command == UHCMD_ISOXFER)
            return usb2otg_iso_abort(unit, ioreq) ? 0 : -1;

        if (unit != NULL)
        {
            struct List *queues[] = {
                &unit->hu_CtrlXFerQueue,
                &unit->hu_BulkXFerQueue,
                &unit->hu_IntXFerQueue,
                &unit->hu_IntXFerScheduled,
                &unit->hu_IOPendingQueue,
                &unit->hu_FinishedXfers,
            };
            static const char *const qnames[] = {
                "ctrl-queue", "bulk-queue", "int-queue",
                "int-scheduled", "roothub-pending", "finished",
            };
            struct IOUsbHWReq *cmp;
            unsigned int q;
            int c;

            Disable();
#if defined(__AROSEXEC_SMP__)
            KrnSpinLock(&unit->hu_Lock, NULL, SPINLOCK_MODE_WRITE);
#endif
            for (c = 0; c < 8; c++)
            {
                if (unit->hu_Channel[c].hc_Request == ioreq)
                {
                    loc = "channel";
                    chan_at = c;
                    break;
                }
            }
            if (chan_at < 0)
            {
                for (q = 0; q < sizeof(queues) / sizeof(queues[0]); q++)
                {
                    ForeachNode(queues[q], cmp)
                    {
                        if (cmp == ioreq)
                        {
                            Remove((struct Node *)ioreq);
                            usb2otg_bulk_forget(unit, ioreq);
                            loc = qnames[q];
                            aborted = TRUE;
                            break;
                        }
                    }
                    if (aborted)
                        break;
                }
            }
#if defined(__AROSEXEC_SMP__)
            KrnSpinUnLock(&unit->hu_Lock);
#endif
            Enable();
        }

        D(bug("[USB2OTG:ABORT] AbortIO req=%p cmd=%lu dev=%d ep=%d at=%s(%d) tick=%lu — %s\n",
            ioreq,
            (unsigned long)ioreq->iouh_Req.io_Command,
            (int)ioreq->iouh_DevAddr,
            (int)ioreq->iouh_Endpoint,
            loc, chan_at,
            (unsigned long)unit->hu_WdTicks,
            aborted ? "aborted" : "NOT aborted (channel/not-found)");)
        (void)loc; (void)chan_at;


        if (aborted)
        {
            ioreq->iouh_Req.io_Error = IOERR_ABORTED;
            FNAME_DEV(TermIO)(ioreq, USB2OTGBase);
            return(0);
        }
    }
    return(-1);

    AROS_LIBFUNC_EXIT
}

void FNAME_DEV(Cause)(LIBBASETYPEPTR USB2OTGBase, struct Interrupt *interrupt)
{
#if defined(__AROSEXEC_SMP__)
    if (USB2OTGBase && USB2OTGBase->hd_Unit && USB2OTGBase->hd_Unit->hu_WorkerTask)
    {
        struct USB2OTGUnit *unit = USB2OTGBase->hd_Unit;
        ULONG sigmask = 1UL << unit->hu_WorkerPort->mp_SigBit;

        if (interrupt == &unit->hu_PendingInt)
        {
            Disable();
#if defined(__AROSEXEC_SMP__)
            KrnSpinLock(&unit->hu_Lock, NULL, SPINLOCK_MODE_WRITE);
#endif
            unit->hu_WorkFlags |= USB2OTG_WORK_PENDING;
#if defined(__AROSEXEC_SMP__)
            KrnSpinUnLock(&unit->hu_Lock);
#endif
            Enable();
            Signal(unit->hu_WorkerTask, sigmask);
            return;
        }
        if (interrupt == &unit->hu_NakTimeoutInt)
        {
            Disable();
#if defined(__AROSEXEC_SMP__)
            KrnSpinLock(&unit->hu_Lock, NULL, SPINLOCK_MODE_WRITE);
#endif
            unit->hu_WorkFlags |= USB2OTG_WORK_NAKTIMEOUT;
#if defined(__AROSEXEC_SMP__)
            KrnSpinUnLock(&unit->hu_Lock);
#endif
            Enable();
            Signal(unit->hu_WorkerTask, sigmask);
            return;
        }
    }
#endif

    Cause(interrupt);
}
