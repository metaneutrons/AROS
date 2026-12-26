/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Tests touchscreen.hidd without a touchscreen.

    A controller class made here reports the contacts the test asks for. The
    driver on top of it is the real one, and what it makes of them is read
    from the input stream. Needs an open screen and ENV:.

    With the arguments EDITOR <x> <y> [MONITORS] it instead taps at this place, where
    the Calibrate button of the Touchscreen preferences is, touches the four
    targets like on a panel whose axes are swapped and mirrored, and stays
    until Ctrl-C.

    The tests with a second display use headlessgfx.hidd, which stays
    installed.
*/

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <hidd/hidd.h>
#include <hidd/mouse.h>
#include <hidd/touchscreen.h>
#include <graphics/driver.h>
#include <graphics/modeid.h>
#include <intuition/extensions.h>
#include <intuition/intuitionbase.h>
#include <intuition/monitorclass.h>
#include <oop/oop.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/oop.h>
#include <utility/hooks.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PREFS     "ENV:Sys/touchscreen.prefs"
#define RAW_W     1000
#define RAW_H     500

OOP_AttrBase HiddTouchScreenAttrBase;
OOP_AttrBase HiddTouchControllerAttrBase;
static OOP_AttrBase MetaAttrBase;
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static int passed, failed;

static void say(const char *format, ...)
{
    char text[200];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    printf("%s\n", text);
    bug("TOUCHTEST: %s\n", text);
}

static void check(BOOL ok, const char *what)
{
    if (ok)
        ++passed;
    else
        ++failed;
    say("%s: %s", ok ? "ok" : "FAILED", what);
}

/* --- The controller ---------------------------------------------------- */

#define REPORTS 64

struct Panel
{
    struct SignalSemaphore lock;
    struct HIDD_TouchFrame report[REPORTS];
    volatile ULONG put, got;

    ULONG poll_us;
    BOOL  stable;
    volatile ULONG errors;              /* reads that fail from now on */
    volatile ULONG not_yet, refuse;     /* starts that do */
    volatile ULONG starts, stops, disposed, late;
    BOOL  running;
    BOOL  silent;                       /* reports come without a call */
    HIDD_TouchNotify_t notify;
    APTR  notify_data;
};

static struct Panel panels[2];
static struct Panel *next_panel;        /* for the next object */

struct PanelObject
{
    struct Panel *panel;
};

static OOP_Object *Panel__New(OOP_Class *cl, OOP_Object *o,
                              struct pRoot_New *msg)
{
    o = (OOP_Object *)OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
    if (o)
        ((struct PanelObject *)OOP_INST_DATA(cl, o))->panel = next_panel;
    return o;
}

static VOID Panel__Dispose(OOP_Class *cl, OOP_Object *o, OOP_Msg msg)
{
    ++((struct PanelObject *)OOP_INST_DATA(cl, o))->panel->disposed;
    OOP_DoSuperMethod(cl, o, msg);
}

static VOID Panel__Get(OOP_Class *cl, OOP_Object *o, struct pRoot_Get *msg)
{
    struct Panel *p = ((struct PanelObject *)OOP_INST_DATA(cl, o))->panel;
    ULONG idx;

    if (IS_TOUCHCONTROLLER_ATTR(msg->attrID, idx))
        switch (idx)
        {
        case aoHidd_TouchController_RawWidth:
            *msg->storage = RAW_W;
            return;
        case aoHidd_TouchController_RawHeight:
            *msg->storage = RAW_H;
            return;
        case aoHidd_TouchController_PollInterval:
            *msg->storage = p->poll_us;
            return;
        case aoHidd_TouchController_StableIDs:
            *msg->storage = p->stable;
            return;
        case aoHidd_TouchController_ChipName:
            *msg->storage = (IPTR)"virtual";
            return;
        }
    OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
}

static ULONG Panel__Start(OOP_Class *cl, OOP_Object *o,
                          struct pHidd_TouchController_Start *msg)
{
    struct Panel *p = ((struct PanelObject *)OOP_INST_DATA(cl, o))->panel;

    ++p->starts;
    if (p->not_yet)
    {
        --p->not_yet;
        return vHidd_TouchStart_NotYet;
    }
    if (p->refuse)
    {
        --p->refuse;
        return vHidd_TouchStart_Failed;
    }
    ObtainSemaphore(&p->lock);
    p->notify = msg->notify;
    p->notify_data = msg->notifyData;
    p->running = TRUE;
    ReleaseSemaphore(&p->lock);
    return vHidd_TouchStart_OK;
}

static VOID Panel__Stop(OOP_Class *cl, OOP_Object *o,
                        struct pHidd_TouchController_Stop *msg)
{
    struct Panel *p = ((struct PanelObject *)OOP_INST_DATA(cl, o))->panel;

    ++p->stops;
    ObtainSemaphore(&p->lock);
    p->notify = NULL;
    p->running = FALSE;
    ReleaseSemaphore(&p->lock);
}

static ULONG Panel__ReadFrame(OOP_Class *cl, OOP_Object *o,
                              struct pHidd_TouchController_ReadFrame *msg)
{
    struct Panel *p = ((struct PanelObject *)OOP_INST_DATA(cl, o))->panel;
    ULONG result = vHidd_TouchRead_Nothing;

    if (!p->running)
        ++p->late;
    if (p->errors)
    {
        --p->errors;
        return vHidd_TouchRead_Error;
    }
    ObtainSemaphore(&p->lock);
    if (p->got != p->put)
    {
        *msg->frame = p->report[p->got % REPORTS];
        ++p->got;
        result = vHidd_TouchRead_Report;
    }
    ReleaseSemaphore(&p->lock);
    return result;
}

static OOP_Class *panel_class(void)
{
    static struct OOP_MethodDescr root[] =
    {
        {(OOP_MethodFunc)Panel__New,     moRoot_New},
        {(OOP_MethodFunc)Panel__Dispose, moRoot_Dispose},
        {(OOP_MethodFunc)Panel__Get,     moRoot_Get},
        {NULL, 0}
    };
    static struct OOP_MethodDescr controller[] =
    {
        {(OOP_MethodFunc)Panel__Start,     moHidd_TouchController_Start},
        {(OOP_MethodFunc)Panel__Stop,      moHidd_TouchController_Stop},
        {(OOP_MethodFunc)Panel__ReadFrame, moHidd_TouchController_ReadFrame},
        {NULL, 0}
    };
    static struct OOP_InterfaceDescr interfaces[] =
    {
        {root,       IID_Root,                 3},
        {controller, IID_Hidd_TouchController, NUM_TOUCHCONTROLLER_METHODS},
        {NULL, NULL, 0}
    };
    struct TagItem tags[] =
    {
        {aMeta_SuperID,        (IPTR)CLID_Hidd},
        {aMeta_InterfaceDescr, (IPTR)interfaces},
        {aMeta_InstSize,       sizeof(struct PanelObject)},
        {TAG_DONE,             0}
    };

    return OOP_NewObject(NULL, CLID_HiddMeta, tags);
}

static void panel_push(struct Panel *p, ULONG count, ULONG id0, ULONG x0,
                       ULONG y0, ULONG id1, ULONG x1, ULONG y1)
{
    struct HIDD_TouchFrame *f;

    ObtainSemaphore(&p->lock);
    f = &p->report[p->put % REPORTS];
    memset(f, 0, sizeof(*f));
    f->count = count;
    f->contact[0].id = id0;
    f->contact[0].x = x0;
    f->contact[0].y = y0;
    f->contact[1].id = id1;
    f->contact[1].x = x1;
    f->contact[1].y = y1;
    ++p->put;
    if (p->notify && !p->silent)
        p->notify(p->notify_data);
    ReleaseSemaphore(&p->lock);
}

static void touch(struct Panel *p, ULONG id, ULONG x, ULONG y)
{
    panel_push(p, 1, id, x, y, 0, 0, 0);
}

static void lift(struct Panel *p)
{
    panel_push(p, 0, 0, 0, 0, 0, 0, 0);
}

/* --- What arrives in the input stream ---------------------------------- */

#define EVENTS 256

struct Event
{
    UWORD code;
    WORD  x, y;
};

static struct Event event[EVENTS];
static volatile ULONG events;
static volatile BOOL swallow = TRUE;    /* keep the desktop out of it */

/* Absolute pointer events come from the touchscreen only: the emulated or
   real mouse is relative. */
AROS_UFH2(struct InputEvent *, watch,
          AROS_UFHA(struct InputEvent *, chain, A0),
          AROS_UFHA(APTR, data, A1))
{
    AROS_USERFUNC_INIT

    struct InputEvent *ie;

    (void)data;
    for (ie = chain; ie; ie = ie->ie_NextEvent)
        if (ie->ie_Class == IECLASS_RAWMOUSE
            && !(ie->ie_Qualifier & IEQUALIFIER_RELATIVEMOUSE))
        {
            if (events < EVENTS)
            {
                event[events].code = ie->ie_Code;
                event[events].x = ie->ie_X;
                event[events].y = ie->ie_Y;
                ++events;
            }
            if (swallow)
                ie->ie_Class = IECLASS_NULL;
        }
    return chain;

    AROS_USERFUNC_EXIT
}

static ULONG count(UWORD code)
{
    ULONG i, n = 0;

    for (i = 0; i < events; ++i)
        n += event[i].code == code;
    return n;
}

static BOOL near(LONG a, LONG b)
{
    return a - b <= 1 && b - a <= 1;
}

/* Exactly these button events in this order; motion is ignored. */
static BOOL buttons(ULONG n, const UWORD *codes)
{
    ULONG i, found = 0;

    for (i = 0; i < events; ++i)
        if (event[i].code != IECODE_NOBUTTON)
        {
            if (found >= n || event[i].code != codes[found])
                return FALSE;
            ++found;
        }
    return found == n;
}

/* Ticks of 20 ms. */
static void settle(void)
{
    Delay(15);
}

/* --- Drivers ----------------------------------------------------------- */

static OOP_Object *mouse_hw;
static OOP_Class *controller_class;

static OOP_Object *install(struct Panel *p, CONST_STRPTR name, IPTR width_mm,
                           IPTR height_mm)
{
    OOP_Class *driver_class = OOP_FindClass(CLID_Hidd_Mouse_TouchScreen);
    OOP_Object *controller, *driver;
    struct TagItem tags[] =
    {
        {aHidd_TouchScreen_Controller,  0},
        {aHidd_TouchScreen_Name,        (IPTR)name},
        {aHidd_TouchScreen_PanelWidth,  width_mm},
        {aHidd_TouchScreen_PanelHeight, height_mm},
        {TAG_DONE, 0}
    };

    next_panel = p;
    controller = OOP_NewObject(controller_class, NULL, NULL);
    if (!controller || !driver_class)
        return NULL;
    tags[0].ti_Data = (IPTR)controller;
    driver = HW_AddDriver(mouse_hw, driver_class, tags);
    if (!driver)
        OOP_DisposeObject(controller);
    return driver;
}

static void panel_reset(struct Panel *p, ULONG poll_us, BOOL stable)
{
    memset(p, 0, sizeof(*p));
    InitSemaphore(&p->lock);
    p->poll_us = poll_us;
    p->stable = stable;
}

static BOOL wait_running(struct Panel *p)
{
    int i;

    for (i = 0; i < 100 && !p->running; ++i)
        Delay(5);
    /* The preferences are read a little later than the start. */
    Delay(75);
    return p->running;
}

static ULONG get_long(OOP_Object *driver, ULONG attr)
{
    IPTR value = 0;

    OOP_GetAttr(driver, attr, &value);
    return (ULONG)value;
}

static void set_long(OOP_Object *driver, ULONG attr, IPTR value)
{
    struct TagItem tags[] = {{attr, value}, {TAG_DONE, 0}};

    OOP_SetAttrs(driver, tags);
}

static void tap(struct Panel *p, ULONG id, ULONG x, ULONG y)
{
    events = 0;
    touch(p, id, x, y);
    Delay(3);
    lift(p);
    settle();
}

static const UWORD click[] = {IECODE_LBUTTON, IECODE_LBUTTON | IECODE_UP_PREFIX};
static const UWORD menu[] = {IECODE_RBUTTON, IECODE_RBUTTON | IECODE_UP_PREFIX};

static BOOL last_at(LONG x, LONG y)
{
    return events && near(event[events - 1].x, x)
        && near(event[events - 1].y, y);
}

static BOOL write_prefs(const char *text)
{
    BPTR file, lock = CreateDir("ENV:Sys");
    LONG length = strlen(text);
    BOOL ok;

    if (lock)
        UnLock(lock);
    file = Open(PREFS, MODE_NEWFILE);
    if (!file)
        return FALSE;
    ok = Write(file, (APTR)text, length) == length;
    Close(file);
    return ok;
}

struct Visit
{
    ULONG named;
    ULONG stop_after;
};

AROS_UFH3S(BOOL, visit,
           AROS_UFHA(struct Hook *, hook, A0),
           AROS_UFHA(OOP_Object *, driver, A2),
           AROS_UFHA(struct Visit *, v, A1))
{
    AROS_USERFUNC_INIT

    IPTR name = 0;

    (void)hook;
    OOP_GetAttr(driver, aHidd_TouchScreen_Name, &name);
    if (name && !strncmp((const char *)name, "virtual", 7))
        ++v->named;
    return v->stop_after && v->named >= v->stop_after;

    AROS_USERFUNC_EXIT
}

static ULONG enumerate(ULONG stop_after)
{
    struct Hook hook = {{0}};
    struct Visit v = {0, stop_after};

    hook.h_Entry = (HOOKFUNC)visit;
    HW_EnumDrivers(mouse_hw, &hook, &v);
    return v.named;
}

static OOP_Object *to_remove;
static volatile BOOL removed;

static void remover(void)
{
    HW_RemoveDriver(mouse_hw, to_remove);
    removed = TRUE;
}

/* --- The tests --------------------------------------------------------- */

static void test_events(struct Panel *p, OOP_Object *driver)
{
    struct HIDD_TouchContact contact = {0};
    LONG w, h, i;

    /* This one goes on to Intuition. */
    swallow = FALSE;
    events = 0;
    touch(p, 1, RAW_W / 2, RAW_H / 2);
    Delay(3);
    w = get_long(driver, aHidd_TouchScreen_Width);
    h = get_long(driver, aHidd_TouchScreen_Height);
    say("picture %ldx%ld", (long)w, (long)h);
    check(w > 1 && h > 1, "the picture size follows the display");
    check(near(IntuitionBase->MouseX, w / 2)
          && near(IntuitionBase->MouseY, h / 2),
          "the pointer is where the finger is");
    touch(p, 1, RAW_W / 2 + 200, RAW_H / 2);
    lift(p);
    settle();
    swallow = TRUE;
    check(count(IECODE_LBUTTON) == 0, "a swipe does not click");

    tap(p, 2, 999, 499);
    check(buttons(2, click), "a tap is one click");
    check(last_at(w - 1, h - 1), "the last raw value is the last pixel");
    OOP_GetAttr(driver, aHidd_TouchScreen_LastContact, (IPTR *)&contact);
    check(contact.x == 999 && contact.y == 499 && contact.id == 2,
          "the last contact is there as reported");

    /* A single report, then silence: time alone has to do it. */
    events = 0;
    touch(p, 3, 100, 100);
    Delay(10);
    check(count(IECODE_LBUTTON) == 0, "no button before the hold time");
    Delay(20);
    check(count(IECODE_LBUTTON) == 1, "a resting finger presses the button");
    touch(p, 3, 300, 100);
    lift(p);
    settle();
    check(buttons(2, click) && last_at(300 * (w - 1) / 999, 100 * (h - 1) / 499),
          "the drag ends where the finger lifted");

    events = 0;
    panel_push(p, 2, 4, 100, 100, 5, 600, 300);
    Delay(3);
    touch(p, 5, 600, 300);
    Delay(3);
    lift(p);
    settle();
    check(buttons(2, menu) && last_at(100 * (w - 1) / 999, 100 * (h - 1) / 499),
          "two fingers are the menu button of the first one");

    /* More reports at once than the driver reads in one go. */
    events = 0;
    for (i = 0; i < 40; ++i)
        touch(p, 6, 100 + i * 10, 200);
    lift(p);
    settle();
    check(p->got == p->put && last_at(490 * (w - 1) / 999, 200 * (h - 1) / 499),
          "a burst of reports is read to the end");

    set_long(driver, aHidd_TouchScreen_Rotation, vHidd_TouchRotation_90);
    Delay(3);
    tap(p, 7, 999, 0);
    check(last_at(0, 0), "rotated by 90 degrees");
    set_long(driver, aHidd_TouchScreen_Rotation, 7);
    check(get_long(driver, aHidd_TouchScreen_Rotation)
          == vHidd_TouchRotation_90, "an invalid rotation is ignored");
    set_long(driver, aHidd_TouchScreen_Rotation, vHidd_TouchRotation_0);
    set_long(driver, aHidd_TouchScreen_Width, 200);
    set_long(driver, aHidd_TouchScreen_Height, 100);
    Delay(3);
    tap(p, 8, 999, 499);
    check(last_at(199, 99), "a fixed picture size");
    set_long(driver, aHidd_TouchScreen_Width, 0);
    set_long(driver, aHidd_TouchScreen_Height, 0);
    Delay(3);
    tap(p, 9, 999, 499);
    check(last_at(w - 1, h - 1), "and back to the display's");
}

static void test_calibration(struct Panel *p, OOP_Object *driver)
{
    struct HIDD_TouchCalibration cal = {0};
    LONG w = get_long(driver, aHidd_TouchScreen_Width);

    OOP_GetAttr(driver, aHidd_TouchScreen_DefaultCalibration, (IPTR *)&cal);
    check(cal.x_min == 0 && cal.x_max == RAW_W - 1 && cal.y_max == RAW_H - 1
          && !cal.flags, "the default is the controller's range");
    cal.flags = vHidd_TouchCal_MirrorX;
    set_long(driver, aHidd_TouchScreen_Calibration, (IPTR)&cal);
    Delay(3);
    tap(p, 10, 0, 0);
    check(last_at(w - 1, 0), "a new calibration applies");
    cal.x_min = cal.x_max;
    set_long(driver, aHidd_TouchScreen_Calibration, (IPTR)&cal);
    OOP_GetAttr(driver, aHidd_TouchScreen_Calibration, (IPTR *)&cal);
    check(cal.x_min == 0, "an invalid one is ignored");
}

static void test_prefs(struct Panel *p, OOP_Object *driver)
{
    struct HIDD_TouchCalibration cal = {0};

    if (!write_prefs("version=1\ncalibration.virtual=10,900,20,400,y\n"
                     "calibration.other=1,2,3,4,-\nmode=direct\n"))
    {
        check(FALSE, "cannot write " PREFS);
        return;
    }
    Delay(50);
    OOP_GetAttr(driver, aHidd_TouchScreen_Calibration, (IPTR *)&cal);
    check(cal.x_min == 10 && cal.x_max == 900 && cal.y_min == 20
          && cal.y_max == 400 && cal.flags == vHidd_TouchCal_MirrorY,
          "changed preferences apply");
    events = 0;
    touch(p, 11, 500, 200);
    Delay(3);
    check(count(IECODE_LBUTTON) == 1, "direct mode presses at once");
    lift(p);
    settle();
    check(buttons(2, click), "and releases");
    DeleteFile(PREFS);
    Delay(50);
    OOP_GetAttr(driver, aHidd_TouchScreen_Calibration, (IPTR *)&cal);
    check(cal.x_min == 0 && cal.x_max == RAW_W - 1 && !cal.flags,
          "without the file the default applies");
}

static void test_recovery(struct Panel *p)
{
    ULONG starts = p->starts, i;

    events = 0;
    touch(p, 12, 100, 100);
    Delay(25);
    p->errors = 3;
    lift(p);
    Delay(30);
    check(buttons(2, click), "an error releases the button");
    check(p->starts == starts + 1 && p->stops == 1 && p->running,
          "after three errors the controller is started again");
    tap(p, 13, 100, 100);
    check(buttons(2, click), "and works");

    /* What is there after a restart is read without another call. */
    events = 0;
    p->errors = 3;
    for (i = 0; i < 5; ++i)
        touch(p, 14, 100 + i * 10, 100);
    lift(p);
    Delay(40);
    check(p->got == p->put, "reports from before a restart are read");

    events = 0;
    touch(p, 15, 100, 100);
    Delay(25);
    p->errors = 1;
    touch(p, 15, 300, 100);
    Delay(10);
    check(count(IECODE_LBUTTON) == 1
          && count(IECODE_LBUTTON | IECODE_UP_PREFIX) == 0
          && event[events - 1].x > event[0].x,
          "a single error does not end a drag");
    lift(p);
    settle();
    check(buttons(2, click), "the lift does");

    starts = p->starts;
    p->errors = 100000;
    touch(p, 16, 100, 100);
    lift(p);
    Delay(150);
    check(p->starts - starts >= 1 && p->starts - starts <= 3,
          "restarts that do not help become rare");
    check(p->starts - p->stops <= 1, "each start is stopped once");
    p->errors = 0;
    Delay(300);
    tap(p, 17, 100, 100);
    check(p->got == p->put && buttons(2, click), "and it still recovers");
}

/* Like a chip whose interrupt line may or may not be wired: polled until it
   called for the first time. */
static void test_interrupt(void)
{
    struct Panel *p = &panels[0];
    OOP_Object *driver;
    ULONG i;

    panel_reset(p, 50000, FALSE);
    p->silent = TRUE;
    driver = install(p, "virtual", 0, 0);
    if (!driver || !wait_running(p))
    {
        check(FALSE, "a controller that is polled at first");
        return;
    }
    events = 0;
    touch(p, 1, 100, 100);
    Delay(10);
    lift(p);
    Delay(5);
    lift(p);
    settle();
    check(buttons(2, click), "without an interrupt it is polled");

    p->silent = FALSE;
    p->poll_us = 1000000;
    tap(p, 2, 100, 100);
    for (i = 0; i < 3; ++i)
    {
        tap(p, 3 + i, 100, 100);
        if (!buttons(2, click))
            break;
    }
    check(i == 3, "with one it need not be");

    events = 0;
    p->poll_us = 100000;
    touch(p, 6, 100, 100);
    Delay(25);
    p->silent = TRUE;
    lift(p);
    settle();
    check(buttons(2, click), "a lost interrupt leaves no button down");
    HW_RemoveDriver(mouse_hw, driver);
}

/* Board code may know the panel better than its default. */
static void test_early_calibration(void)
{
    struct HIDD_TouchCalibration cal = {5, 905, 6, 406, 0};
    struct Panel *p = &panels[0];
    OOP_Object *driver;

    panel_reset(p, 0, TRUE);
    driver = install(p, "virtual", 0, 0);
    if (driver)
    {
        set_long(driver, aHidd_TouchScreen_Calibration, (IPTR)&cal);
        wait_running(p);
        memset(&cal, 0, sizeof(cal));
        OOP_GetAttr(driver, aHidd_TouchScreen_Calibration, (IPTR *)&cal);
        HW_RemoveDriver(mouse_hw, driver);
    }
    check(cal.x_min == 5 && cal.y_max == 406,
          "a calibration set before the preferences stays without a file");
}

/* --- Two displays ------------------------------------------------------- */

#define SECOND_W 640
#define SECOND_H 480

static Object *monitor_of(ULONG mode)
{
    struct TagItem tags[] = {{GMLA_DisplayID, mode}, {TAG_DONE, 0}};
    Object **list = GetMonitorList(tags), *monitor = NULL;

    if (list)
    {
        monitor = list[0];
        FreeMonitorList(list);
    }
    return monitor;
}

/* Returns a mode of the second display, and what the display is called. */
static ULONG second_display(char *name, ULONG size)
{
    OOP_Class *driver;
    OOP_AttrBase base;
    Object *first, *other = NULL;
    ULONG mode = INVALID_ID;
    IPTR value = 0;
    struct TagItem tags[] = {{DDRV_KeepBootMode, TRUE}, {TAG_DONE, 0}};
    struct TagItem attrs[] =
    {
        {0, SECOND_W},
        {0, SECOND_H},
        {TAG_DONE, 0}
    };

    if (!OpenLibrary("SYS:Storage/Drivers/headlessgfx.hidd", 0)
        && !OpenLibrary("DEVS:Drivers/headlessgfx.hidd", 0))
        return INVALID_ID;
    /* During startup there may be no screen yet. */
    if (!IntuitionBase->FirstScreen && !OpenWorkBench())
        return INVALID_ID;
    driver = OOP_FindClass("hidd.gfx.headless");
    base = OOP_ObtainAttrBase("hidd.gfx.headless");
    if (!driver || !base)
        return INVALID_ID;
    /* Width and Height in headlessgfx_hidd.h, which is not installed. */
    attrs[0].ti_Tag = base + 2;
    attrs[1].ti_Tag = base + 3;
    if (AddDisplayDriverA(driver, attrs, tags))
        return INVALID_ID;
    first = monitor_of(GetVPModeID(&IntuitionBase->FirstScreen->ViewPort));
    while ((mode = NextDisplayInfo(mode)) != INVALID_ID)
    {
        other = monitor_of(mode);
        if (other && other != first)
            break;
    }
    if (mode == INVALID_ID)
        return INVALID_ID;
    GetAttr(MA_DriverName, other, &value);
    strncpy(name, value ? (const char *)value : "", size - 1);
    name[size - 1] = 0;
    say("second display \"%s\", mode 0x%08lx", name, (unsigned long)mode);
    return mode;
}

static BOOL pointer_on(struct Screen *screen, LONG x, LONG y)
{
    return near(IntuitionBase->MouseX, x) && near(IntuitionBase->MouseY, y)
        && near(screen->MouseX, x - screen->LeftEdge)
        && near(screen->MouseY, y - screen->TopEdge);
}

/* A swipe, so that nothing on the screens is clicked. */
static void swipe(struct Panel *p, ULONG id, ULONG x, ULONG y)
{
    events = 0;
    touch(p, id, RAW_W / 2, RAW_H / 2);
    Delay(2);
    touch(p, id, x, y);
    Delay(2);
    lift(p);
    settle();
}

static void test_monitors(void)
{
    char name[HIDD_TOUCH_MONITOR_MAX], now[HIDD_TOUCH_MONITOR_MAX];
    char text[128];
    struct Panel *p = &panels[0];
    struct Screen *first = IntuitionBase->FirstScreen, *second;
    OOP_Object *driver;
    ULONG mode = second_display(name, sizeof(name));
    LONG w, h;

    if (mode == INVALID_ID)
    {
        say("skipped: no headlessgfx.hidd for a second display");
        return;
    }
    panel_reset(p, 0, TRUE);
    driver = install(p, "virtual", 0, 0);
    if (!driver || !wait_running(p))
    {
        check(FALSE, "a touchscreen with two displays");
        return;
    }
    swallow = FALSE;
    swipe(p, 1, 999, 499);
    w = get_long(driver, aHidd_TouchScreen_Width);
    h = get_long(driver, aHidd_TouchScreen_Height);
    check(w == first->Width && h == first->Height
          && pointer_on(first, w - 1, h - 1),
          "by default a touch is on the frontmost screen's display");

    set_long(driver, aHidd_TouchScreen_Monitor, (IPTR)name);
    memset(now, 0, sizeof(now));
    OOP_GetAttr(driver, aHidd_TouchScreen_Monitor, (IPTR *)now);
    check(!strcmp(now, name), "a monitor is assigned");
    tap(p, 2, 100, 100);
    check(events == 0, "while it shows no screen, a touch does nothing");

    second = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Behind, TRUE,
                            SA_Title, (IPTR)"touchscreen test", TAG_DONE);
    if (second)
    {
        check(IntuitionBase->FirstScreen == first,
              "the other display's screen is in front");
        swipe(p, 3, 999, 499);
        check(get_long(driver, aHidd_TouchScreen_Width) == SECOND_W
              && get_long(driver, aHidd_TouchScreen_Height) == SECOND_H,
              "the picture is the assigned monitor's");
        check(pointer_on(second, SECOND_W - 1, SECOND_H - 1),
              "and the pointer goes there");
        swipe(p, 4, 0, 0);
        check(pointer_on(second, 0, 0), "and stays there");

        set_long(driver, aHidd_TouchScreen_Monitor, 0);
        swipe(p, 5, 999, 499);
        check(pointer_on(first, w - 1, h - 1),
              "without a monitor it comes back");

        snprintf(text, sizeof(text), "monitor.virtual=%s\n", name);
        write_prefs(text);
        Delay(50);
        swipe(p, 6, 999, 499);
        check(pointer_on(second, SECOND_W - 1, SECOND_H - 1),
              "the preferences assign it, too");
        write_prefs("monitor.virtual=not-there\n");
        Delay(50);
        swipe(p, 7, 999, 499);
        check(pointer_on(first, w - 1, h - 1),
              "one that does not exist counts as none");
        DeleteFile(PREFS);
        CloseScreen(second);
    }
    else
        check(FALSE, "a screen on the second display");
    swallow = TRUE;
    HW_RemoveDriver(mouse_hw, driver);
}

static void test_removal(struct Panel *p, OOP_Object *driver)
{
    int i;

    events = 0;
    touch(p, 14, 100, 100);
    Delay(25);
    to_remove = driver;
    removed = FALSE;
    CreateNewProcTags(NP_Entry, (IPTR)remover, NP_Name, (IPTR)"remover",
                      NP_StackSize, 32768, TAG_DONE);
    for (i = 0; i < 100 && !removed; ++i)
        Delay(5);
    check(removed && p->disposed == 1 && !p->running,
          "another process removes the driver");
    Delay(5);
    check(buttons(2, click), "a held button is released by that");
    check(!p->late, "nothing was read from a stopped controller");
}

static void test_life_cycle(void)
{
    OOP_Object *a, *b;
    struct Panel *p = &panels[0], *q = &panels[1];

    panel_reset(p, 0, TRUE);
    a = install(p, "virtual", 0, 0);
    if (a)
        HW_RemoveDriver(mouse_hw, a);
    check(a && p->disposed == 1, "removed before it started");

    panel_reset(p, 0, TRUE);
    a = install(p, "has space", 0, 0);
    check(!a && p->disposed == 1, "an unusable name is refused");

    panel_reset(p, 0, TRUE);
    p->not_yet = 7;
    p->refuse = 2;
    a = install(p, "virtual", 0, 0);
    Delay(100);
    check(a && !p->running && p->starts > 1, "waits for what is not there");
    Delay(400);
    check(p->running && p->starts == 10, "and starts when it is");

    /* The other one is polled and numbers its contacts anew every time. */
    panel_reset(q, 10000, FALSE);
    b = install(q, "virtual2", 0, 0);
    check(b && wait_running(q), "a second, polled touchscreen");
    check(enumerate(0) == 2, "both are found");
    check(enumerate(1) == 1, "the hook can stop the enumeration");
    events = 0;
    panel_push(q, 2, 0, 100, 100, 1, 600, 300);
    Delay(3);
    panel_push(q, 2, 0, 605, 300, 1, 105, 100);
    Delay(3);
    lift(q);
    settle();
    check(buttons(2, menu)
          && events && event[events - 1].x < 200,
          "contacts without lasting IDs are followed");
    tap(p, 1, 100, 100);
    check(buttons(2, click), "the first one still works");
    if (a)
        HW_RemoveDriver(mouse_hw, a);
    if (b)
        HW_RemoveDriver(mouse_hw, b);
    check(p->disposed == 1 && q->disposed == 1 && enumerate(0) == 0,
          "both are gone");

    /* Reports further apart than the release time. */
    panel_reset(p, 100000, FALSE);
    a = install(p, "virtual", 0, 0);
    if (a && wait_running(p))
    {
        events = 0;
        touch(p, 1, 100, 100);
        Delay(40);
        lift(p);
        touch(p, 1, 200, 100);
        Delay(20);
        check(count(IECODE_LBUTTON) == 1
              && count(IECODE_LBUTTON | IECODE_UP_PREFIX) == 0,
              "one empty report does not end a drag");
        lift(p);
        Delay(25);
        check(buttons(2, click), "the next one does");
    }
    if (a)
        HW_RemoveDriver(mouse_hw, a);

    panel_reset(p, 0, TRUE);
    p->refuse = 100;
    a = install(p, "virtual", 0, 0);
    Delay(350);
    check(p->starts == 5, "a dead controller is given up");
    if (a)
        HW_RemoveDriver(mouse_hw, a);
    check(p->disposed == 1, "and can be removed");
}

static void run_tests(void)
{
    OOP_Object *driver;

    panel_reset(&panels[0], 0, TRUE);
    driver = install(&panels[0], "virtual", 0, 0);
    check(driver && wait_running(&panels[0]), "the driver starts");
    if (!driver)
        return;
    test_events(&panels[0], driver);
    test_calibration(&panels[0], driver);
    test_prefs(&panels[0], driver);
    test_recovery(&panels[0]);
    test_removal(&panels[0], driver);
    test_life_cycle();
    test_interrupt();
    test_early_calibration();
    test_monitors();
}

/* Touches the targets of the calibration window like a finger would on a
   panel that is mounted with swapped axes, X mirrored. */
static void run_editor(ULONG x, ULONG y, BOOL monitors)
{
    struct Panel *p = &panels[0];
    struct HIDD_TouchCalibration cal = {0};
    char name[HIDD_TOUCH_MONITOR_MAX];
    ULONG mode = INVALID_ID;
    struct Screen *second = NULL;
    OOP_Object *driver;
    int i, step;

    panel_reset(p, 0, TRUE);
    driver = install(p, "virtual", 0, 0);
    check(driver && wait_running(p), "the driver starts");
    if (!driver)
        return;
    if (monitors)
    {
        mode = second_display(name, sizeof(name));
        if (mode != INVALID_ID)
            second = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Behind, TRUE,
                                    TAG_DONE);
        check(second != NULL, "a screen on the second display");
    }
    swallow = FALSE;
    for (i = 0; i < 600; ++i)
    {
        ULONG w = get_long(driver, aHidd_TouchScreen_Width);
        ULONG h = get_long(driver, aHidd_TouchScreen_Height);
        struct Window *win = IntuitionBase->ActiveWindow;

        if (win && (win->Flags & WFLG_BORDERLESS)
            && !(win->Flags & WFLG_BACKDROP)
            && win->Width == win->WScreen->Width)
            break;
        /* Known since the first contact. */
        if (i % 60 == 0)
        {
            /* The button is on the first display.  The editor looks for the
               touchscreen's monitor when the finger lifts. */
            set_long(driver, aHidd_TouchScreen_Monitor, 0);
            touch(p, 1, w ? x * (RAW_W - 1) / (w - 1) : 0,
                  h ? y * (RAW_H - 1) / (h - 1) : 0);
            Delay(3);
            if (second && w)
                set_long(driver, aHidd_TouchScreen_Monitor, (IPTR)name);
            lift(p);
            settle();
        }
        Delay(5);
    }
    check(i < 600, "the calibration window opens");
    if (i < 600 && second)
        check(GetVPModeID(&IntuitionBase->ActiveWindow->WScreen->ViewPort)
              == mode, "on the touchscreen's monitor");
    Delay(50);
    for (step = 0; step < 4; ++step)
    {
        /* In eighths of the picture, near enough to the crosses. */
        ULONG across = step == 1 || step == 2 ? 875 : 125;
        ULONG down = step >= 2 ? 875 : 125;

        touch(p, 20 + step, down * RAW_W / 1000,
              (1000 - across) * RAW_H / 1000);
        Delay(3);
        lift(p);
        Delay(50);
    }
    OOP_GetAttr(driver, aHidd_TouchScreen_Calibration, (IPTR *)&cal);
    say("calibration %lu..%lu %lu..%lu flags %lu",
        (unsigned long)cal.x_min, (unsigned long)cal.x_max,
        (unsigned long)cal.y_min, (unsigned long)cal.y_max,
        (unsigned long)cal.flags);
    check(cal.flags == (vHidd_TouchCal_SwapXY | vHidd_TouchCal_MirrorX)
          && cal.x_max > RAW_H * 98 / 100 && cal.x_max < RAW_H * 102 / 100
          && cal.y_max > RAW_W * 98 / 100 && cal.y_max < RAW_W * 102 / 100,
          "the editor finds the orientation and the range");
    say("waiting for Ctrl-C");
    Wait(SIGBREAKF_CTRL_C);
    if (second)
        CloseScreen(second);
    HW_RemoveDriver(mouse_hw, driver);
}

int main(int argc, char **argv)
{
    struct Library *hidd = NULL;
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(port,
                                                             sizeof(*io));
    static struct Interrupt handler;
    BOOL open = FALSE;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library",
                                                        36);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 36);
    hidd = OpenLibrary(TOUCHSCREEN_NAME, 0);
    HiddTouchScreenAttrBase = OOP_ObtainAttrBase(IID_Hidd_TouchScreen);
    HiddTouchControllerAttrBase =
        OOP_ObtainAttrBase(IID_Hidd_TouchController);
    MetaAttrBase = OOP_ObtainAttrBase(IID_Meta);
    mouse_hw = OOP_NewObject(NULL, CLID_HW_Mouse, NULL);
    if (hidd && MetaAttrBase)
        controller_class = panel_class();
    if (controller_class)
        OOP_AddClass(controller_class);
    if (io && !OpenDevice("input.device", 0, (struct IORequest *)io, 0))
        open = TRUE;

    if (!IntuitionBase || !GfxBase || !hidd || !mouse_hw || !controller_class || !open)
        check(FALSE, "setup: " TOUCHSCREEN_NAME " or something else missing");
    else
    {
        handler.is_Node.ln_Name = "touchscreen test";
        handler.is_Node.ln_Pri = 100;
        handler.is_Code = (VOID_FUNC)watch;
        io->io_Command = IND_ADDHANDLER;
        io->io_Data = &handler;
        DoIO((struct IORequest *)io);

        if (argc > 3 && !strcmp(argv[1], "EDITOR"))
            run_editor(strtoul(argv[2], NULL, 10), strtoul(argv[3], NULL, 10),
                       argc > 4);
        else
            run_tests();

        io->io_Command = IND_REMHANDLER;
        io->io_Data = &handler;
        DoIO((struct IORequest *)io);
    }
    say("done: %d passed, %d failed", passed, failed);

    if (open)
        CloseDevice((struct IORequest *)io);
    if (controller_class)
    {
        OOP_RemoveClass(controller_class);
        OOP_DisposeObject((OOP_Object *)controller_class);
    }
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    if (hidd)
        CloseLibrary(hidd);
    if (GfxBase)
        CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase)
        CloseLibrary((struct Library *)IntuitionBase);
    return failed ? RETURN_FAIL : RETURN_OK;
}
