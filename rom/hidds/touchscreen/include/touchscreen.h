/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Touchscreens: the generic driver and the controller interface.

    Installed as <hidd/touchscreen.h>.  Three parts meet here.

    A controller is anything that reports contacts on a surface: a chip on
    an I2C or SPI bus, a USB or Bluetooth digitizer, a hosted window.  Its
    driver implements IID_Hidd_TouchController: it starts the hardware and
    hands out reports.  It knows neither the display nor any gesture, and
    the interface does not know how it is connected; what a bus needs is
    in a header of its own, such as <hidd/touchi2c.h>.

    touchscreen.hidd provides CLID_Hidd_Mouse_TouchScreen, a pointing
    device driver (a subclass of CLID_Hidd_Mouse) for one controller.  It
    tracks the contacts, maps them to the picture, turns them into mouse
    events by gesture rules (tap, hold to drag, double-tap and drag, two
    fingers for the menu button) and applies ENV:Sys/touchscreen.prefs at
    start and whenever that changes.

    Whoever finds the hardware (board code, a USB class) creates the
    controller object and installs the driver.  Only the controller and a
    name are required:

        OOP_Object *hw = OOP_NewObject(NULL, CLID_HW_Mouse, NULL);
        struct TagItem tags[] =
        {
            { aHidd_TouchScreen_Controller, (IPTR)controller },
            { aHidd_TouchScreen_Name,       (IPTR)"mypanel"  },
            { TAG_DONE,                     0                }
        };
        driver = HW_AddDriver(hw, OOP_FindClass(CLID_Hidd_Mouse_TouchScreen),
                              tags);

    HW_RemoveDriver(hw, driver) takes it out again, at any time and from
    any task but input.device's.  HW_EnumDrivers(hw, ...) finds the installed ones; a driver
    of this class answers aHidd_TouchScreen_Name.  The drivers stay
    installed while the enumeration hook runs, and only then.
*/

#ifndef HIDD_TOUCHSCREEN_H
#define HIDD_TOUCHSCREEN_H

#ifndef EXEC_TYPES_H
#include <exec/types.h>
#endif

#ifndef DEVICES_TIMER_H
#include <devices/timer.h>
#endif

#ifndef OOP_OOP_H
#include <oop/oop.h>
#endif

#define TOUCHSCREEN_NAME            "touchscreen.hidd"

#define CLID_Hidd_Mouse_TouchScreen "hidd.mouse.touchscreen"
#define IID_Hidd_TouchScreen        "hidd.touchscreen"
#define IID_Hidd_TouchController    "hidd.touchcontroller"

/* ---------------------------------------------------------------------
   Reports
   --------------------------------------------------------------------- */

#define HIDD_TOUCH_MAX_CONTACTS 10

/* Contact flags */

/* Above the surface without touching it: moves the pointer only. */
#define vHidd_TouchContact_Hover     (1UL << 0)
/* Not meant as a touch, for example a palm: ignored. */
#define vHidd_TouchContact_Rejected  (1UL << 1)
/* A pen, not a finger. */
#define vHidd_TouchContact_Pen       (1UL << 2)
/* The fields of these names are filled in. */
#define vHidd_TouchContact_Pressure  (1UL << 8)
#define vHidd_TouchContact_Size      (1UL << 9)

struct HIDD_TouchContact
{
    /* Tells the contacts of one report apart.  If the controller also keeps
       it for as long as the finger stays down, it says so with
       aHidd_TouchController_StableIDs. */
    ULONG id;
    /* In the controller's own axes, 0 to 65535. */
    ULONG x, y;
    ULONG flags;                /* vHidd_TouchContact_* */
    ULONG pressure;             /* 0 to 65535 */
    ULONG width, height;        /* of the contact, in the units of x and y */
    ULONG reserved[1];
};

struct HIDD_TouchFrame
{
    /* System up time (timer.device/GetUpTime()) of the report, for a
       controller that knows it better than whoever reads it; else 0.  A
       time that is still to come counts as now. */
    struct timeval time;
    /* All contacts there are, up to HIDD_TOUCH_MAX_CONTACTS; 0 says that
       the surface is empty. */
    ULONG count;
    ULONG reserved[3];
    struct HIDD_TouchContact contact[HIDD_TOUCH_MAX_CONTACTS];
};

/* ---------------------------------------------------------------------
   Calibration and rotation

   The calibration describes how the controller's axes lie on the panel:
   swap first, then each axis maps its inclusive raw bounds onto the whole
   panel, mirrored if its flag is set.  The rotation describes how the
   picture is turned on the panel.  They are independent of each other.
   --------------------------------------------------------------------- */

#define vHidd_TouchCal_SwapXY   (1UL << 0)
#define vHidd_TouchCal_MirrorX  (1UL << 1)
#define vHidd_TouchCal_MirrorY  (1UL << 2)

struct HIDD_TouchCalibration
{
    ULONG x_min, x_max;         /* across the panel */
    ULONG y_min, y_max;         /* down the panel */
    ULONG flags;
};

/* The picture is turned clockwise on the panel by */
enum
{
    vHidd_TouchRotation_0,
    vHidd_TouchRotation_90,
    vHidd_TouchRotation_180,
    vHidd_TouchRotation_270
};

/* ---------------------------------------------------------------------
   The controller interface
   --------------------------------------------------------------------- */

#define HiddTouchControllerAttrBase __IHidd_TouchController
#ifndef __OOP_NOATTRBASES__
extern OOP_AttrBase HiddTouchControllerAttrBase;
#endif

/* All of them have to be valid once Start succeeded.  A controller that
   cannot say what range it reports needs a DefaultCalibration from whoever
   installs it. */
enum
{
    /* The number of values each axis has: x is reported from 0 to
       RawWidth - 1. At most 65536. [..G] */
    aoHidd_TouchController_RawWidth,
    aoHidd_TouchController_RawHeight,
    /* Microseconds between two reads, for a controller that has to be
       asked. 0 if it calls the notification of Start instead; one that does
       both is also read when it called. May change from one read to the
       next: a driver can keep asking until its interrupt has proved to
       work, or ask only while something touches. [..G] */
    aoHidd_TouchController_PollInterval,
    /* BOOL: a contact keeps its ID for as long as it stays down, and the
       next contact in its place gets another one. [..G] */
    aoHidd_TouchController_StableIDs,
    /* "GT911" and the like. [..G] */
    aoHidd_TouchController_ChipName,

    num_Hidd_TouchController_Attrs
};

#define aHidd_TouchController_RawWidth \
    (HiddTouchControllerAttrBase + aoHidd_TouchController_RawWidth)
#define aHidd_TouchController_RawHeight \
    (HiddTouchControllerAttrBase + aoHidd_TouchController_RawHeight)
#define aHidd_TouchController_PollInterval \
    (HiddTouchControllerAttrBase + aoHidd_TouchController_PollInterval)
#define aHidd_TouchController_StableIDs \
    (HiddTouchControllerAttrBase + aoHidd_TouchController_StableIDs)
#define aHidd_TouchController_ChipName \
    (HiddTouchControllerAttrBase + aoHidd_TouchController_ChipName)

#define IS_TOUCHCONTROLLER_ATTR(attr, idx) \
    (((idx) = (attr) - HiddTouchControllerAttrBase) \
     < num_Hidd_TouchController_Attrs)

enum
{
    moHidd_TouchController_Start,
    moHidd_TouchController_Stop,
    moHidd_TouchController_ReadFrame,

    NUM_TOUCHCONTROLLER_METHODS
};

/*
 * All three are called by one process, one at a time.  They may sleep and
 * use dos.library.
 */

/* Says that ReadFrame has something new.  May be called from any task and
   from interrupts, and any number of times. */
typedef VOID (*HIDD_TouchNotify_t)(APTR data);

/*
 * Start makes the hardware report, from whatever state it is in; it is
 * called again after errors.  Between Start and Stop the controller may
 * call notify(notifyData).  Stop follows each Start that returned OK, once,
 * and no other: a Start that returns something else has cleaned up and does
 * not notify any more.
 */
struct pHidd_TouchController_Start
{
    OOP_MethodID       mID;
    HIDD_TouchNotify_t notify;
    APTR               notifyData;
};

/* What Start returns (ULONG) */
enum
{
    vHidd_TouchStart_Failed,    /* tried again a few times */
    vHidd_TouchStart_OK,
    /* Something is not there yet that will come, such as a firmware file
       on a volume that is not mounted: tried again until it is. */
    vHidd_TouchStart_NotYet
};

/* When Stop returns, notify is not running and is not called any more. */
struct pHidd_TouchController_Stop
{
    OOP_MethodID mID;
};

/*
 * ReadFrame fills in the oldest report not read yet.  The caller has
 * cleared the frame, so a driver only sets what it knows.  A controller
 * that notifies is read until there is no report left; if it drops reports
 * because nobody reads them, it has to keep the last one.  One that only has
 * a poll interval is read once each time and should then report the state
 * it is in, not one of a queue.
 */
struct pHidd_TouchController_ReadFrame
{
    OOP_MethodID            mID;
    struct HIDD_TouchFrame *frame;
};

/* What ReadFrame returns (ULONG) */
enum
{
    vHidd_TouchRead_Error,      /* the hardware did not answer */
    vHidd_TouchRead_Report,
    vHidd_TouchRead_Nothing     /* the contacts are as in the last report */
};

/* ---------------------------------------------------------------------
   The touchscreen driver's attributes

   Get of a structure copies it: the storage is the structure.
   --------------------------------------------------------------------- */

#define HiddTouchScreenAttrBase __IHidd_TouchScreen
#ifndef __OOP_NOATTRBASES__
extern OOP_AttrBase HiddTouchScreenAttrBase;
#endif

enum
{
    /* The controller object. The driver disposes of it with itself; if the
       driver cannot be created, it stays the caller's. [I.G] */
    aoHidd_TouchScreen_Controller,
    /* Names this panel and controller; the calibration is stored under it,
       so no two touchscreens should share one. Up to 31 characters without '=' or white space. Copied. [I.G] */
    aoHidd_TouchScreen_Name,
    /* The picture under the touch surface, in the pixels that the pointer
       moves in. 0, the default, follows the display. Get returns the size in
       effect, 0 if it is not known yet. [ISG] */
    aoHidd_TouchScreen_Width,
    aoHidd_TouchScreen_Height,
    /* vHidd_TouchRotation_*, default 0. [ISG] */
    aoHidd_TouchScreen_Rotation,
    /* The panel's size in millimetres, not rotated. If given, the distances
       of the gesture rules are the same on every pixel density. [I.G] */
    aoHidd_TouchScreen_PanelWidth,
    aoHidd_TouchScreen_PanelHeight,
    /* struct HIDD_TouchCalibration *: what applies without preferences.
       By default the controller's whole range. Copied. [I.G] */
    aoHidd_TouchScreen_DefaultCalibration,
    /* struct HIDD_TouchCalibration *: the one in effect. Preferences
       replace it when they change. Copied. [.SG] */
    aoHidd_TouchScreen_Calibration,
    /* struct HIDD_TouchContact *: the contact the pointer followed last, as
       the controller reported it; for calibration. [..G] */
    aoHidd_TouchScreen_LastContact,
    /* STRPTR: the monitor behind the touch surface, by the name of its
       graphics driver, with "#2" and so on for the further monitors of the
       same driver. NULL or "", the default, is the one with the frontmost
       screen. A touch gives the pointer to this monitor; while no screen is
       open there it does nothing. A monitor that does not exist counts as
       not given. Preferences replace it when they change. Copied; for Get
       the storage is an array of HIDD_TOUCH_MONITOR_MAX characters. [ISG] */
    aoHidd_TouchScreen_Monitor,

    num_Hidd_TouchScreen_Attrs
};

#define aHidd_TouchScreen_Controller \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_Controller)
#define aHidd_TouchScreen_Name \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_Name)
#define aHidd_TouchScreen_Width \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_Width)
#define aHidd_TouchScreen_Height \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_Height)
#define aHidd_TouchScreen_Rotation \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_Rotation)
#define aHidd_TouchScreen_PanelWidth \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_PanelWidth)
#define aHidd_TouchScreen_PanelHeight \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_PanelHeight)
#define aHidd_TouchScreen_DefaultCalibration \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_DefaultCalibration)
#define aHidd_TouchScreen_Calibration \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_Calibration)
#define aHidd_TouchScreen_LastContact \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_LastContact)

#define aHidd_TouchScreen_Monitor \
    (HiddTouchScreenAttrBase + aoHidd_TouchScreen_Monitor)

#define HIDD_TOUCH_MONITOR_MAX 64

#define IS_TOUCHSCREEN_ATTR(attr, idx) \
    (((idx) = (attr) - HiddTouchScreenAttrBase) < num_Hidd_TouchScreen_Attrs)

#endif /* HIDD_TOUCHSCREEN_H */
