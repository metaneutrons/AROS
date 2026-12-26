#define DEBUG 0
/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Goodix GT911 touch controller.

    The GT911 runs from its own ROM, so there is no firmware to load:
    reset it, read its identity and configured resolution, then read its
    report buffer. Register addresses are 16 bit, sent high byte first;
    multi-byte values in the registers are little endian.

      0x804D  configuration, bits 0-1: how INT signals a report; 0 rising
              edge, 1 falling edge, 2 low level, 3 high level
      0x8140  product ID, four ASCII bytes ("911\0")
      0x8144  firmware version, 16 bit
      0x8146  X resolution, 0x8148 Y resolution (the active configuration)
      0x814E  status: bit 7 a fresh report is ready, bits 0-3 contacts (<= 5)
      0x814F  first contact, eight bytes each: track ID, X, Y, size, reserved

    INT is used if the line hook can listen to it. Whether the wiring works
    shows only when something touches, so the driver asks to be polled until
    the first interrupt has come, and rarely after that: the chip reports
    again and again while something touches, but a lost interrupt for the
    lift would leave a button down. A level counts as the edge that leads to
    it; the chip holds it until the report was read, so each report has one.

    After a report is read the status register has to be written back to
    zero, or the controller never fills the buffer again.

    The address is chosen by the level of INT while RST rises: low gives
    0x5D, high 0x14. With a line hook this driver drives INT to select the
    preferred address and then releases it; without a reset it leaves INT
    alone, which is then the chip's output. It tries the other address
    only if the preferred one does not answer.

    Contacts arrive in panel pixels on the boards seen so far, whatever the
    configured resolution says (1085 x 600 on a 1024 x 600 panel; scaling
    by it left the pointer behind the finger). So they are reported as they
    come; the touchscreen driver's calibration maps them.
*/

#include <aros/debug.h>

#include <proto/exec.h>
#include <proto/oop.h>
#include <proto/utility.h>

#include <aros/symbolsets.h>

#include <devices/timer.h>
#include <exec/io.h>
#include <exec/types.h>
#include <hidd/hidd.h>
#include <hidd/i2c.h>
#include <utility/hooks.h>
#include <utility/tagitem.h>

#include LC_LIBDEFS_FILE
#include "gt911_intern.h"

#define GT911_REG_TRIGGER       0x804D
#define GT911_REG_PRODUCT_ID    0x8140
#define GT911_REG_STATUS        0x814E
#define GT911_STATUS_READY      0x80
#define GT911_STATUS_COUNT      0x0F
#define GT911_MAX_CONTACTS      5
#define GT911_CONTACT_BYTES     8
/* Between two reads without the interrupt, and with it: while something
   touches, and as a safeguard while nothing does. */
#define GT911_POLL_US           50000
#define GT911_POLL_TOUCHED_US   100000
#define GT911_POLL_IDLE_US      1000000
#define GT911_REPORT_BYTES      (1 + GT911_MAX_CONTACTS * GT911_CONTACT_BYTES)

static CONST_STRPTR gt911ChipName = (CONST_STRPTR)"GT911";

static BOOL gt911_xfer(OOP_Class *cl, OOP_Object *dev,
                       UBYTE *w, ULONG wlen, UBYTE *r, ULONG rlen)
{
    struct pHidd_I2CDevice_WriteRead msg;

    msg.mID = GSD(cl)->midWriteRead;
    msg.writeBuffer = w;
    msg.writeLength = wlen;
    msg.readBuffer = r;
    msg.readLength = rlen;
    return (BOOL)OOP_DoMethod(dev, (OOP_Msg)&msg);
}

static BOOL gt911_read(OOP_Class *cl, OOP_Object *dev, UWORD reg,
                       UBYTE *out, ULONG bytes)
{
    UBYTE r[2];

    r[0] = (UBYTE)(reg >> 8);
    r[1] = (UBYTE)reg;
    return gt911_xfer(cl, dev, r, 2, out, bytes);
}

static BOOL gt911_write8(OOP_Class *cl, OOP_Object *dev, UWORD reg,
                         UBYTE value)
{
    UBYTE w[3];

    w[0] = (UBYTE)(reg >> 8);
    w[1] = (UBYTE)reg;
    w[2] = value;
    return gt911_xfer(cl, dev, w, 3, NULL, 0);
}

static OOP_Object *gt911_device(OOP_Class *cl, struct gt911_data *data,
                                UBYTE addr)
{
    struct TagItem tags[] =
    {
        {aHidd_I2CDevice_Driver,  (IPTR)data->bus},
        {aHidd_I2CDevice_Address, (IPTR)addr << 1},
        {aHidd_I2CDevice_Name,    (IPTR)gt911ChipName},
        {TAG_DONE,                0}
    };

    return OOP_NewObject(NULL, CLID_Hidd_I2CDevice, tags);
}

static BOOL gt911_line(struct gt911_data *data, OOP_Object *o, ULONG line,
                       LONG level)
{
    struct HIDD_TouchLineMsg msg;

    msg.line = line;
    msg.level = level;
    msg.notify = NULL;
    msg.notifyData = NULL;
    return (BOOL)CALLHOOKPKT(data->lines, o, &msg);
}

/* A plain C function that the board calls, usually from an interrupt. */
static VOID gt911_interrupt(APTR arg)
{
    struct gt911_data *data = arg;

    data->irq_seen = TRUE;
    data->notify(data->notify_data);
}

static void gt911_listen(OOP_Class *cl, struct gt911_data *data,
                         OOP_Object *o)
{
    struct HIDD_TouchLineMsg msg;
    UBYTE trigger;

    if (!data->lines || !gt911_read(cl, data->dev, GT911_REG_TRIGGER,
                                    &trigger, 1))
        return;
    trigger &= 3;
    msg.line = vHidd_TouchLine_Listen;
    msg.level = trigger == 0 || trigger == 3;
    msg.notify = gt911_interrupt;
    msg.notifyData = data;
    data->listening = (BOOL)CALLHOOKPKT(data->lines, o, &msg);
}

/* After this nothing notifies any more. */
static void gt911_unlisten(struct gt911_data *data, OOP_Object *o)
{
    if (data->listening)
        gt911_line(data, o, vHidd_TouchLine_Listen, vHidd_TouchLine_Release);
    data->listening = FALSE;
}

/* At least ms milliseconds; the caller's task sleeps. */
static void gt911_delay(struct timerequest *tr, ULONG ms)
{
    tr->tr_node.io_Command = TR_ADDREQUEST;
    tr->tr_time.tv_secs = ms / 1000;
    tr->tr_time.tv_micro = (ms % 1000) * 1000;
    DoIO(&tr->tr_node);
}

/*
 * The reset that selects the preferred address: RST low, then high with INT
 * held at the selecting level, INT released, then a pause before
 * the first transfer. The programming guide's minimums are 100 us, 5 ms
 * and 50 ms; these are rounded up generously.
 */
static BOOL gt911_reset(struct gt911_data *data, OOP_Object *o)
{
    struct MsgPort *port = CreateMsgPort();
    struct timerequest *tr = port
        ? (struct timerequest *)CreateIORequest(port, sizeof(*tr)) : NULL;
    LONG select = data->addr_pref == GT911_ADDR_ALT ? 1 : 0;
    BOOL reset = FALSE;

    if (tr && !OpenDevice(TIMERNAME, UNIT_MICROHZ, &tr->tr_node, 0))
    {
        /* INT is the chip's output unless it is in reset. */
        gt911_line(data, o, vHidd_TouchLine_Int, vHidd_TouchLine_Release);
        reset = gt911_line(data, o, vHidd_TouchLine_Reset, 0);
        if (reset)
        {
            gt911_line(data, o, vHidd_TouchLine_Int, select);
            gt911_delay(tr, 10);
            gt911_line(data, o, vHidd_TouchLine_Reset, 1);
            gt911_delay(tr, 10);
            gt911_line(data, o, vHidd_TouchLine_Int,
                       vHidd_TouchLine_Release);
            gt911_delay(tr, 60);
        }
        CloseDevice(&tr->tr_node);
    }
    if (tr)
        DeleteIORequest(&tr->tr_node);
    if (port)
        DeleteMsgPort(port);
    return reset;
}

OOP_Object *GT911__Root__New(OOP_Class *cl, OOP_Object *o,
                             struct pRoot_New *msg)
{
    OOP_Object *bus = (OOP_Object *)GetTagData(aHidd_TouchI2C_Bus, 0,
                                               msg->attrList);
    IPTR pref = GetTagData(aHidd_TouchI2C_Address, GT911_ADDR_DEFAULT,
                           msg->attrList);
    IPTR alt = GetTagData(aHidd_TouchI2C_AltAddress,
                          pref == GT911_ADDR_ALT ? GT911_ADDR_DEFAULT
                                                 : GT911_ADDR_ALT,
                          msg->attrList);

    if (!bus || !pref || pref > 0x7F || alt > 0x7F)
    {
        bug("[GT911] refused: bus %p, address %02lx/%02lx\n", bus,
            (unsigned long)pref, (unsigned long)alt);
        return NULL;
    }
    o = (OOP_Object *)OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
    if (o)
    {
        struct gt911_data *data = OOP_INST_DATA(cl, o);

        data->bus = bus;
        data->addr_pref = (UBYTE)pref;
        data->addr_alt = (UBYTE)alt;
        data->lines = (struct Hook *)GetTagData(aHidd_TouchI2C_LineHook,
                                                0, msg->attrList);
    }
    return o;
}

VOID GT911__Root__Dispose(OOP_Class *cl, OOP_Object *o, OOP_Msg msg)
{
    struct gt911_data *data = OOP_INST_DATA(cl, o);

    gt911_unlisten(data, o);
    if (data->dev)
        OOP_DisposeObject(data->dev);
    OOP_DoSuperMethod(cl, o, msg);
}

VOID GT911__Root__Get(OOP_Class *cl, OOP_Object *o, struct pRoot_Get *msg)
{
    struct gt911_data *data = OOP_INST_DATA(cl, o);
    ULONG idx;

    if (IS_TOUCHI2C_ATTR(msg->attrID, idx) && idx == aoHidd_TouchI2C_Address)
    {
        *msg->storage = data->started ? data->addr : data->addr_pref;
        return;
    }
    if (IS_TOUCHCONTROLLER_ATTR(msg->attrID, idx))
    {
        switch (idx)
        {
        case aoHidd_TouchController_RawWidth:
            *msg->storage = data->res_x;
            return;
        case aoHidd_TouchController_RawHeight:
            *msg->storage = data->res_y;
            return;
        case aoHidd_TouchController_PollInterval:
            *msg->storage = !data->irq_seen ? GT911_POLL_US
                          : data->touched ? GT911_POLL_TOUCHED_US
                          : GT911_POLL_IDLE_US;
            return;
        case aoHidd_TouchController_StableIDs:
            /* The data sheet calls it a track ID, but that it stays with
               the finger has not been verified. */
            *msg->storage = FALSE;
            return;
        case aoHidd_TouchController_ChipName:
            *msg->storage = (IPTR)gt911ChipName;
            return;
        }
    }
    OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
}

/* Reset (if the board gave a hook), find the chip and read its identity. */
ULONG GT911__Hidd_TouchController__Start(OOP_Class *cl, OOP_Object *o,
                                         struct pHidd_TouchController_Start *msg)
{
    struct gt911_data *data = OOP_INST_DATA(cl, o);
    UBYTE addrs[2], id[11];
    ULONG i;

    gt911_unlisten(data, o);
    data->started = FALSE;
    data->irq_seen = FALSE;
    data->touched = FALSE;
    data->notify = msg->notify;
    data->notify_data = msg->notifyData;
    if (data->dev)
    {
        OOP_DisposeObject(data->dev);
        data->dev = NULL;
    }
    if (data->lines && !gt911_reset(data, o))
        bug("[GT911] no reset; trying the chip as it is\n");

    addrs[0] = data->addr_pref;
    addrs[1] = data->addr_alt;
    for (i = 0; i < 2 && !data->dev; ++i)
    {
        OOP_Object *dev;

        if (!addrs[i] || (i == 1 && addrs[1] == addrs[0]))
            continue;
        dev = gt911_device(cl, data, addrs[i]);
        if (!dev)
            continue;
        if (gt911_read(cl, dev, GT911_REG_PRODUCT_ID, id, sizeof(id)))
        {
            data->dev = dev;
            data->addr = addrs[i];
        }
        else
            OOP_DisposeObject(dev);
    }
    if (!data->dev)
    {
        bug("[GT911] no answer at %02x or %02x\n", data->addr_pref,
            data->addr_alt);
        return vHidd_TouchStart_Failed;
    }
    if (id[0] != '9' || id[1] != '1' || id[2] != '1')
    {
        bug("[GT911] another chip at %02x: product %02x %02x %02x %02x\n",
            data->addr, id[0], id[1], id[2], id[3]);
        OOP_DisposeObject(data->dev);
        data->dev = NULL;
        return vHidd_TouchStart_Failed;
    }

    data->firmware = (UWORD)(id[4] | (id[5] << 8));
    data->res_x = (ULONG)id[6] | ((ULONG)id[7] << 8);
    data->res_y = (ULONG)id[8] | ((ULONG)id[9] << 8);
    /* A report left from before the reset must not count as new. */
    gt911_write8(cl, data->dev, GT911_REG_STATUS, 0);
    data->started = TRUE;
    gt911_listen(cl, data, o);
    bug("[GT911] at %02x: firmware %04x, configured %lux%lu, %s\n",
        data->addr, data->firmware, (unsigned long)data->res_x,
        (unsigned long)data->res_y,
        data->listening ? "interrupt" : "no interrupt");
    return vHidd_TouchStart_OK;
}

/* Nothing to power down; the chip idles between reports. */
VOID GT911__Hidd_TouchController__Stop(OOP_Class *cl, OOP_Object *o,
                                       struct pHidd_TouchController_Stop *msg)
{
    struct gt911_data *data = OOP_INST_DATA(cl, o);

    gt911_unlisten(data, o);
    data->started = FALSE;
}

/* One report, if the chip has a new one. */
ULONG GT911__Hidd_TouchController__ReadFrame(OOP_Class *cl, OOP_Object *o,
                                  struct pHidd_TouchController_ReadFrame *msg)
{
    struct gt911_data *data = OOP_INST_DATA(cl, o);
    struct HIDD_TouchFrame *frame = msg->frame;
    UBYTE report[GT911_REPORT_BYTES];
    ULONG i;

    if (data->irq_seen && !data->irq_told)
    {
        data->irq_told = TRUE;
        bug("[GT911] the interrupt works\n");
    }

    if (!data->started
        || !gt911_read(cl, data->dev, GT911_REG_STATUS, report,
                       sizeof(report)))
        return vHidd_TouchRead_Error;
    if (!(report[0] & GT911_STATUS_READY))
        return vHidd_TouchRead_Nothing;

    frame->count = report[0] & GT911_STATUS_COUNT;
    if (frame->count > GT911_MAX_CONTACTS)
        frame->count = GT911_MAX_CONTACTS;
    for (i = 0; i < frame->count; ++i)
    {
        const UBYTE *c = &report[1 + i * GT911_CONTACT_BYTES];
        struct HIDD_TouchContact *contact = &frame->contact[i];

        contact->id = c[0];
        contact->x = (ULONG)c[1] | ((ULONG)c[2] << 8);
        contact->y = (ULONG)c[3] | ((ULONG)c[4] << 8);
    }
    data->touched = frame->count != 0;
    return gt911_write8(cl, data->dev, GT911_REG_STATUS, 0)
         ? vHidd_TouchRead_Report : vHidd_TouchRead_Error;
}
