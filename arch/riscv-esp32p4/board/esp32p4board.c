/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: esp32p4board.resource - the board's devices, from its profile.
*/

/*
 * The drivers for what sits on the board are portable: gt911.hidd knows its
 * chip, touchscreen.hidd turns any touch controller into a pointing device,
 * hidd.i2c.esp32p4 drives the SoC's I2C controllers. Which controller is wired to which pads, at which address,
 * with which reset line and default calibration is the board's.
 * The profile (board.h) says it as data; the board's own file (d1001.c,
 * jc1060p470c.c, chosen by board.mk) holds what is code, such as a reset
 * line behind a port expander. This file is the common part:
 *
 *   bus        = hidd.i2c.esp32p4 on the profile's touch port and pads
 *   controller = the board's touch controller on that bus
 *   driver     = hidd.mouse.touchscreen for the controller, installed in
 *                the pointing device subsystem
 *
 * Priority 8 runs it after the I2C, touch and controller modules and the
 * input subsystem have initialised, and before DOS. Nothing here touches
 * a bus: the controller is started by the touchscreen driver's own task,
 * which also calls the line hook. A failure leaves the desktop without
 * touch and says why in the log. The audio codec's driver comes from the
 * system volume; it finds the wiring in the resource's base. The RTC
 * belongs here too when it gets a driver.
 */

#include <aros/debug.h>
#include <aros/symbolsets.h>
#include <exec/interrupts.h>
#include <exec/types.h>
#include <hardware/intbits.h>
#include <hidd/hidd.h>
#include <hidd/i2c.h>
#include <hidd/i2c-esp32p4.h>
#include <hidd/mouse.h>
#include <hidd/touchi2c.h>
#include <hidd/touchscreen.h>

#include <proto/exec.h>
#include <proto/kernel.h>
#include <proto/oop.h>

#include "../kernel/hardware.h"
#include "esp32p4board_intern.h"
#include LC_LIBDEFS_FILE

struct ExecBase *SysBase;
APTR KernelBase;
struct Library *OOPBase;

OOP_AttrBase board_I2CP4AB, board_I2CDeviceAB;
OOP_AttrBase board_TouchI2CAB, board_TouchScreenAB;
static OOP_MethodID board_midI2CDevWriteRead;

OOP_Object *board_bus(ULONG port, ULONG sda, ULONG scl, ULONG hz)
{
    struct TagItem tags[] =
    {
        {board_I2CP4AB + aoHidd_I2C_ESP32P4_Port,  port},
        {board_I2CP4AB + aoHidd_I2C_ESP32P4_SDA,   sda},
        {board_I2CP4AB + aoHidd_I2C_ESP32P4_SCL,   scl},
        {board_I2CP4AB + aoHidd_I2C_ESP32P4_Speed, hz},
        {TAG_DONE, 0}
    };

    return OOP_NewObject(NULL, CLID_Hidd_I2C_ESP32P4, tags);
}

OOP_Object *board_i2c_device(OOP_Object *bus, ULONG addr7, CONST_STRPTR name)
{
    struct TagItem tags[] =
    {
        {board_I2CDeviceAB + aoHidd_I2CDevice_Driver,  (IPTR)bus},
        {board_I2CDeviceAB + aoHidd_I2CDevice_Address, addr7 << 1},
        {board_I2CDeviceAB + aoHidd_I2CDevice_Name,    (IPTR)name},
        {TAG_DONE, 0}
    };

    return bus ? OOP_NewObject(NULL, CLID_Hidd_I2CDevice, tags) : NULL;
}

BOOL board_i2c_xfer(OOP_Object *dev, UBYTE *w, ULONG wlen,
                    UBYTE *r, ULONG rlen)
{
    struct pHidd_I2CDevice_WriteRead msg;

    msg.mID = board_midI2CDevWriteRead;
    msg.writeBuffer = w;
    msg.writeLength = wlen;
    msg.readBuffer = r;
    msg.readLength = rlen;
    return (BOOL)OOP_DoMethod(dev, (OOP_Msg)&msg);
}

void board_gpio(unsigned int gpio, LONG level)
{
    unsigned long bit = 1UL << (gpio & 31);
    unsigned long iomux = P4_IOMUX_BASE + P4_IOMUX_PIN(gpio);
    unsigned long out_set = gpio < 32 ? P4_GPIO_OUT_W1TS : P4_GPIO_OUT1_W1TS;
    unsigned long out_clr = gpio < 32 ? P4_GPIO_OUT_W1TC : P4_GPIO_OUT1_W1TC;
    unsigned long en_set = gpio < 32 ? P4_GPIO_ENABLE_W1TS
                                     : P4_GPIO_ENABLE1_W1TS;
    unsigned long en_clr = gpio < 32 ? P4_GPIO_ENABLE_W1TC
                                     : P4_GPIO_ENABLE1_W1TC;
    unsigned long v;

    if (level == vHidd_TouchLine_Release)
        p4_w32(P4_GPIO_BASE + en_clr, bit);
    else
        /* Level first, then the driver, so the pad never shows the
           other one. */
        p4_w32(P4_GPIO_BASE + (level ? out_set : out_clr), bit);

    v = p4_r32(iomux);
    v &= ~(P4_IOMUX_MCU_SEL_M | P4_IOMUX_FUN_PU | P4_IOMUX_FUN_PD);
    v |= (unsigned long)P4_IOMUX_FUNC_GPIO << P4_IOMUX_MCU_SEL_S;
    v |= P4_IOMUX_FUN_IE;
    p4_w32(iomux, v);

    if (level != vHidd_TouchLine_Release)
    {
        v = p4_r32(P4_GPIO_BASE + P4_GPIO_FUNC_OUT_SEL(gpio));
        v &= ~P4_GPIO_OUT_SEL_MASK;
        v |= P4_GPIO_OUT_SEL_GPIO | P4_GPIO_OEN_SEL;
        p4_w32(P4_GPIO_BASE + P4_GPIO_FUNC_OUT_SEL(gpio), v);
        p4_w32(P4_GPIO_BASE + en_set, bit);
    }
}

/*
 * A pad's edges as an interrupt: GPIO_INTR0, one of the bank's four outputs
 * (Wi-Fi has INTR3), through the interrupt matrix to a CLIC line of the hart
 * this first runs on. Route and server then stay; listening is switched on
 * and off at the pad alone.
 */
#define BOARD_GPIO_PIN(gpio)        (P4_GPIO_BASE + 0x0074 + (gpio) * 4)
#define BOARD_GPIO_STATUS           (P4_GPIO_BASE + 0x0044)
#define BOARD_GPIO_STATUS_W1TC      (P4_GPIO_BASE + 0x004C)
#define BOARD_GPIO_PINS             55
#define BOARD_PIN_INT_TYPE_S        7
#define BOARD_PIN_INT_TYPE_M        (7UL << BOARD_PIN_INT_TYPE_S)
#define BOARD_PIN_INT_RISING        1UL
#define BOARD_PIN_INT_FALLING       2UL
#define BOARD_PIN_INT_ENA_S         13
#define BOARD_PIN_INT_ENA_M         (0x1FUL << BOARD_PIN_INT_ENA_S)
#define BOARD_PIN_INT0_ENA          (1UL << BOARD_PIN_INT_ENA_S)
#define BOARD_GPIO_INTR0_SOURCE     74
#define BOARD_GPIO_LINE             25
#define BOARD_INTMTX_SOURCES        128
#define BOARD_INTMTX_MAP(cpu, source) \
    (P4_INTMTX_MAP(source) + (cpu) * 0x800UL)
#define BOARD_INTMTX_LINE_M         0x3FUL

static struct
{
    struct Interrupt server;
    volatile unsigned long bit;     /* the pad's, 0: nobody listens */
    volatile BOOL busy;             /* the server calls notify */
    HIDD_TouchNotify_t notify;
    APTR data;
    BOOL installed, refused;
} board_irq;

AROS_INTH0(board_gpio_interrupt)
{
    AROS_INTFUNC_INIT

    unsigned long bit;

    /* Before bit is read: whoever clears it waits for busy after that. */
    __atomic_store_n(&board_irq.busy, TRUE, __ATOMIC_SEQ_CST);
    bit = __atomic_load_n(&board_irq.bit, __ATOMIC_SEQ_CST);
    bit &= p4_r32(BOARD_GPIO_STATUS);
    if (bit)
    {
        /* First this, then the look at the chip: an edge that comes in
           between is a new interrupt. */
        p4_w32(BOARD_GPIO_STATUS_W1TC, bit);
        board_irq.notify(board_irq.data);
    }
    __atomic_store_n(&board_irq.busy, FALSE, __ATOMIC_SEQ_CST);
    return bit != 0;

    AROS_INTFUNC_EXIT
}

/* Take the output, the route and the line, if nobody else has them. */
static BOOL board_irq_install(void)
{
    ULONG cpu, source, pin;
    BOOL free = TRUE;

    if (board_irq.installed || board_irq.refused)
        return board_irq.installed;
    KernelBase = OpenResource("kernel.resource");
    if (!KernelBase)
        return FALSE;
    board_irq.server.is_Node.ln_Name = (STRPTR)"board GPIO";
    board_irq.server.is_Node.ln_Pri = 0;
    board_irq.server.is_Code = (VOID_FUNC)board_gpio_interrupt;

    /* Not to move to the other hart between the route and the server. */
    Disable();
    cpu = KrnGetCPUNumber();
    if ((p4_r32(BOARD_INTMTX_MAP(0, BOARD_GPIO_INTR0_SOURCE))
         | p4_r32(BOARD_INTMTX_MAP(1, BOARD_GPIO_INTR0_SOURCE)))
        & BOARD_INTMTX_LINE_M)
        free = FALSE;
    for (source = 0; source < BOARD_INTMTX_SOURCES; ++source)
        if ((p4_r32(BOARD_INTMTX_MAP(cpu, source)) & BOARD_INTMTX_LINE_M)
            == BOARD_GPIO_LINE)
            free = FALSE;
    for (pin = 0; pin < BOARD_GPIO_PINS; ++pin)
        if (p4_r32(BOARD_GPIO_PIN(pin)) & BOARD_PIN_INT0_ENA)
            free = FALSE;
    if (free)
    {
        p4_w32(BOARD_INTMTX_MAP(cpu, BOARD_GPIO_INTR0_SOURCE),
               BOARD_GPIO_LINE);
        AddIntServer(INTB_KERNEL + BOARD_GPIO_LINE, &board_irq.server);
        board_irq.installed = board_irq.server.is_Node.ln_Succ != NULL;
        if (!board_irq.installed)
            p4_w32(BOARD_INTMTX_MAP(cpu, BOARD_GPIO_INTR0_SOURCE), 0);
    }
    Enable();
    board_irq.refused = !board_irq.installed;
    bug("[Board] GPIO interrupt: %s\n",
        board_irq.installed ? "ready" : free ? "no server" : "not free");
    return board_irq.installed;
}

BOOL board_gpio_listen(unsigned int gpio, LONG level,
                       HIDD_TouchNotify_t notify, APTR data)
{
    unsigned long pin;

    if (gpio >= 32 || !board_irq_install())
        return FALSE;

    pin = p4_r32(BOARD_GPIO_PIN(gpio));
    pin &= ~(BOARD_PIN_INT_TYPE_M | BOARD_PIN_INT_ENA_M);
    p4_w32(BOARD_GPIO_PIN(gpio), pin);
    __atomic_store_n(&board_irq.bit, 0UL, __ATOMIC_SEQ_CST);
    /* It can only run on the other hart, and only for a moment. */
    while (__atomic_load_n(&board_irq.busy, __ATOMIC_SEQ_CST))
        ;
    if (level == vHidd_TouchLine_Release)
        return TRUE;

    board_irq.notify = notify;
    board_irq.data = data;
    p4_w32(BOARD_GPIO_STATUS_W1TC, 1UL << gpio);
    __atomic_store_n(&board_irq.bit, 1UL << gpio, __ATOMIC_SEQ_CST);
    pin |= (level ? BOARD_PIN_INT_RISING : BOARD_PIN_INT_FALLING)
        << BOARD_PIN_INT_TYPE_S;
    p4_w32(BOARD_GPIO_PIN(gpio), pin | BOARD_PIN_INT0_ENA);
    return TRUE;
}

static const struct HIDD_TouchCalibration board_touch_cal =
{
    P4_BOARD_TOUCH_X_MIN, P4_BOARD_TOUCH_X_MAX,
    P4_BOARD_TOUCH_Y_MIN, P4_BOARD_TOUCH_Y_MAX,
    P4_BOARD_TOUCH_MIRROR_Y ? vHidd_TouchCal_MirrorY : 0
};

static BOOL board_touch(void)
{
    struct BoardTouch t = {0};
    OOP_Object *bus, *controller, *hw, *driver;
    OOP_Class *touch_class;

    if (!board_touch_prepare(&t))
    {
        bug("[Board] touch: board wiring not set up\n");
        return FALSE;
    }
    if (!OpenLibrary(P4I2C_NAME, 0) || !OpenLibrary(t.module, 0)
        || !OpenLibrary(TOUCHSCREEN_NAME, 0))
    {
        bug("[Board] touch: a driver module is missing (%s, %s, %s)\n",
            P4I2C_NAME, t.module, TOUCHSCREEN_NAME);
        return FALSE;
    }

    bus = board_bus(P4_BOARD_TOUCH_I2C_PORT, P4_BOARD_TOUCH_SDA_GPIO,
                    P4_BOARD_TOUCH_SCL_GPIO, P4_BOARD_TOUCH_I2C_HZ);
    if (!bus)
    {
        bug("[Board] touch: no I2C bus\n");
        return FALSE;
    }
    {
        struct TagItem tags[] =
        {
            {board_TouchI2CAB + aoHidd_TouchI2C_Bus, (IPTR)bus},
            {board_TouchI2CAB + aoHidd_TouchI2C_Address, P4_BOARD_TOUCH_ADDR},
            {board_TouchI2CAB + aoHidd_TouchI2C_LineHook, (IPTR)t.lines},
            {t.controller_tags ? TAG_MORE : TAG_DONE,
             (IPTR)t.controller_tags}
        };

        controller = OOP_NewObject(NULL, t.class_id, tags);
    }
    if (!controller)
    {
        bug("[Board] touch: no %s object\n", t.chip);
        return FALSE;
    }

    hw = OOP_NewObject(NULL, CLID_HW_Mouse, NULL);
    touch_class = OOP_FindClass(CLID_Hidd_Mouse_TouchScreen);
    driver = NULL;
    if (hw && touch_class)
    {
        struct TagItem tags[] =
        {
            {board_TouchScreenAB + aoHidd_TouchScreen_Controller,
             (IPTR)controller},
            {board_TouchScreenAB + aoHidd_TouchScreen_Name,
             (IPTR)P4_BOARD_NAME},
            {board_TouchScreenAB + aoHidd_TouchScreen_DefaultCalibration,
             (IPTR)&board_touch_cal},
            {TAG_DONE, 0}
        };

        driver = HW_AddDriver(hw, touch_class, tags);
    }
    if (!driver)
    {
        /* The buses stay: neither is worth tearing down at boot for a
           driver that will not come. */
        bug("[Board] touch: driver not installed (subsystem %p, class %p)\n",
            hw, touch_class);
        OOP_DisposeObject(controller);
        return FALSE;
    }
    bug("[Board] touch: %s on i2c%u pads %u/%u at %u Hz, driver %p\n",
        t.chip, P4_BOARD_TOUCH_I2C_PORT, P4_BOARD_TOUCH_SDA_GPIO,
        P4_BOARD_TOUCH_SCL_GPIO, P4_BOARD_TOUCH_I2C_HZ, driver);
    return TRUE;
}

#if P4_BOARD_AUDIO_ES8311
static const struct P4BoardAudio board_audio =
{
    .ba_Codec       = P4BOARD_CODEC_ES8311,
    .ba_I2CPort     = P4_BOARD_AUDIO_I2C_PORT,
    .ba_I2CAddress  = P4_BOARD_AUDIO_ADDR,
    .ba_SDA         = P4_BOARD_AUDIO_SDA_GPIO,
    .ba_SCL         = P4_BOARD_AUDIO_SCL_GPIO,
    .ba_MCLK        = P4_BOARD_AUDIO_MCLK_GPIO,
    .ba_BCLK        = P4_BOARD_AUDIO_BCLK_GPIO,
    .ba_WS          = P4_BOARD_AUDIO_WS_GPIO,
    .ba_DataOut     = P4_BOARD_AUDIO_DOUT_GPIO,
    .ba_DataIn      = P4_BOARD_AUDIO_DIN_GPIO,
    .ba_Amplifier   = P4_BOARD_AUDIO_AMP_GPIO,
    .ba_AmplifierOn = P4_BOARD_AUDIO_AMP_LEVEL,
    .ba_I2CSpeed    = P4_BOARD_AUDIO_I2C_HZ
};
#endif

static int P4Board_Init(LIBBASETYPEPTR P4BoardBase)
{
    SysBase = P4BoardBase->b_SysBase;
    P4BoardBase->b_Name = P4_BOARD_NAME;
#if P4_BOARD_AUDIO_ES8311
    P4BoardBase->b_Audio = &board_audio;
#endif
    OOPBase = OpenLibrary("oop.library", 0);
    if (!OOPBase)
        return FALSE;
    bug("[Board] " P4_BOARD_NAME "\n");

    board_I2CP4AB = OOP_ObtainAttrBase(IID_Hidd_I2C_ESP32P4);
    board_I2CDeviceAB = OOP_ObtainAttrBase(IID_Hidd_I2CDevice);
    board_TouchI2CAB = OOP_ObtainAttrBase(IID_Hidd_TouchI2C);
    board_TouchScreenAB = OOP_ObtainAttrBase(IID_Hidd_TouchScreen);
    board_midI2CDevWriteRead = OOP_GetMethodID(IID_Hidd_I2CDevice,
                                               moHidd_I2CDevice_WriteRead);
    if (board_I2CP4AB && board_I2CDeviceAB && board_TouchI2CAB
        && board_TouchScreenAB)
        board_touch();
    else
        bug("[Board] the I2C and touch interfaces are missing\n");

    /* Stay resident whatever happened: the hooks and the calibration are
       referenced by the objects made above. */
    return TRUE;
}

ADD2INITLIB(P4Board_Init, 0)
