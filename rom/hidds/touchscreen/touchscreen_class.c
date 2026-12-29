/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: touchscreen.hidd: the pointing device driver class.
*/

#include <aros/debug.h>
#include <proto/exec.h>
#include <proto/oop.h>
#include <proto/utility.h>
#include <utility/tagitem.h>

#include "touchscreen_intern.h"

#define SysBase ((struct ExecBase *)TSD(cl)->cs_SysBase)
#define OOPBase TSD(cl)->cs_OOPBase
#define UtilityBase TSD(cl)->cs_UtilityBase

#define TOUCH_SIZE_MAX 32768

static BOOL touch_cal_valid(const struct HIDD_TouchCalibration *cal)
{
    return cal && cal->x_min < cal->x_max && cal->y_min < cal->y_max
        && cal->x_max <= 65535 && cal->y_max <= 65535
        && !(cal->flags & ~(vHidd_TouchCal_SwapXY | vHidd_TouchCal_MirrorX
                            | vHidd_TouchCal_MirrorY));
}

static void touch_cal_in(struct TouchCal *out,
                         const struct HIDD_TouchCalibration *in)
{
    out->x_min = in->x_min;
    out->x_max = in->x_max;
    out->y_min = in->y_min;
    out->y_max = in->y_max;
    out->flags = in->flags;
}

static void touch_cal_out(struct HIDD_TouchCalibration *out,
                          const struct TouchCal *in)
{
    out->x_min = in->x_min;
    out->x_max = in->x_max;
    out->y_min = in->y_min;
    out->y_max = in->y_max;
    out->flags = in->flags;
}

/* It becomes a key in the preferences file. */
static BOOL touch_name_valid(CONST_STRPTR name)
{
    ULONG i;

    if (!name || !name[0])
        return FALSE;
    for (i = 0; name[i]; ++i)
        if (i >= TOUCH_NAME_MAX - 1 || name[i] <= ' ' || name[i] == '=')
            return FALSE;
    return TRUE;
}

/* "" for NULL; FALSE if it is too long. */
static BOOL touch_monitor_in(char *out, CONST_STRPTR name)
{
    ULONG i;

    for (i = 0; name && name[i]; ++i)
        if (i >= TOUCH_MONITOR_MAX - 1)
            return FALSE;
    for (i = 0; name && name[i]; ++i)
        out[i] = name[i];
    out[i] = 0;
    return TRUE;
}

static BOOL touch_find_methods(OOP_Class *cl, struct TouchData *data)
{
    data->midStart = OOP_GetMethodID(IID_Hidd_TouchController,
                                     moHidd_TouchController_Start);
    data->midStop = OOP_GetMethodID(IID_Hidd_TouchController,
                                    moHidd_TouchController_Stop);
    data->midReadFrame = OOP_GetMethodID(IID_Hidd_TouchController,
                                         moHidd_TouchController_ReadFrame);
    return data->midStart != (OOP_MethodID)-1
        && data->midStop != (OOP_MethodID)-1
        && data->midReadFrame != (OOP_MethodID)-1;
}

/* The attributes that may also change later.  Returns whether one was
   there and valid; the caller holds the lock or is alone. */
static BOOL touch_setting(OOP_Class *cl, struct TouchData *data,
                          const struct TagItem *tag)
{
    ULONG idx;

    if (!IS_TOUCHSCREEN_ATTR(tag->ti_Tag, idx))
        return FALSE;
    switch (idx)
    {
    case aoHidd_TouchScreen_Width:
        if (tag->ti_Data > TOUCH_SIZE_MAX)
            break;
        data->settings.width = tag->ti_Data;
        return TRUE;
    case aoHidd_TouchScreen_Height:
        if (tag->ti_Data > TOUCH_SIZE_MAX)
            break;
        data->settings.height = tag->ti_Data;
        return TRUE;
    case aoHidd_TouchScreen_Rotation:
        if (tag->ti_Data > vHidd_TouchRotation_270)
            break;
        data->settings.rotation = tag->ti_Data;
        return TRUE;
    case aoHidd_TouchScreen_Monitor:
        if (!touch_monitor_in(data->settings.monitor,
                              (CONST_STRPTR)tag->ti_Data))
            break;
        data->monitor_set = TRUE;
        return TRUE;
    default:
        return FALSE;
    }
    bug("[Touch] %s: attribute %lu: invalid value %lu ignored\n", data->name,
        (unsigned long)idx, (unsigned long)tag->ti_Data);
    return FALSE;
}

OOP_Object *Touch__Root__New(OOP_Class *cl, OOP_Object *o,
                             struct pRoot_New *msg)
{
    OOP_Object *controller;
    const struct HIDD_TouchCalibration *cal;
    CONST_STRPTR name;
    struct TouchData *data;
    struct TagItem *tag, *state;
    ULONG i;

    controller = (OOP_Object *)GetTagData(aHidd_TouchScreen_Controller, 0,
                                          msg->attrList);
    name = (CONST_STRPTR)GetTagData(aHidd_TouchScreen_Name, 0, msg->attrList);
    cal = (const struct HIDD_TouchCalibration *)
        GetTagData(aHidd_TouchScreen_DefaultCalibration, 0, msg->attrList);
    if (!controller || !touch_name_valid(name)
        || (cal && !touch_cal_valid(cal)))
    {
        bug("[Touch] refused: controller %p, name %s, calibration %s\n",
            controller, touch_name_valid(name) ? (const char *)name
                                               : "missing or invalid",
            !cal ? "of the controller" : touch_cal_valid(cal) ? "ok"
                                                              : "invalid");
        return NULL;
    }

    o = (OOP_Object *)OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
    if (!o)
        return NULL;

    data = OOP_INST_DATA(cl, o);
    data->tsd = TSD(cl);
    data->controller = controller;
    for (i = 0; name[i]; ++i)
        data->name[i] = name[i];
    data->name[i] = 0;
    data->panel_width = GetTagData(aHidd_TouchScreen_PanelWidth, 0,
                                   msg->attrList);
    data->panel_height = GetTagData(aHidd_TouchScreen_PanelHeight, 0,
                                    msg->attrList);
    data->width = data->height = 0;
    InitSemaphore(&data->lock);
    data->settings = (struct TouchSettings){{0}};
    data->default_cal = (struct TouchCal){0};
    data->last_contact = (struct HIDD_TouchContact){0};
    data->cal_set = FALSE;
    data->monitor_set = FALSE;
    data->notified = FALSE;
    if (cal)
    {
        touch_cal_in(&data->default_cal, cal);
        data->settings.calibration = data->default_cal;
    }
    touch_params_default(&data->settings.params);
    data->settings.mode = TOUCH_TAP;
    data->generation = 1;
    data->worker = data->waiter = NULL;
    data->notify_task = NULL;
    data->callback = NULL;
    data->callbackdata = NULL;

    state = msg->attrList;
    while ((tag = NextTagItem(&state)))
    {
        ULONG idx;

        if (IS_HIDDINPUT_ATTR(tag->ti_Tag, idx)
            && idx == aoHidd_Input_IrqHandler)
            data->callback = (InputIrqCallBack_t)tag->ti_Data;
        else
            touch_setting(cl, data, tag);
    }
    /* What was given here is the default. */
    data->monitor_set = FALSE;
    touch_monitor_in(data->default_monitor,
                     (CONST_STRPTR)data->settings.monitor);
    OOP_GetAttr(o, aHidd_Input_IrqHandlerData, (IPTR *)&data->callbackdata);

    if (!data->callback || !touch_find_methods(cl, data)
        || !Touch_StartWorker(data))
    {
        OOP_MethodID dispose = OOP_GetMethodID(IID_Root, moRoot_Dispose);

        bug("[Touch] %s: no input callback, no class for %s or no worker\n",
            data->name, IID_Hidd_TouchController);
        /* The controller stays the caller's. */
        OOP_DoSuperMethod(cl, o, (OOP_Msg)&dispose);
        return NULL;
    }
    return o;
}

VOID Touch__Root__Dispose(OOP_Class *cl, OOP_Object *o, OOP_Msg msg)
{
    struct TouchData *data = OOP_INST_DATA(cl, o);

    TOUCH_DIAG("[Touch] %s: disposed\n", data->name);
    Touch_StopWorker(data);
    OOP_DisposeObject(data->controller);
    OOP_DoSuperMethod(cl, o, msg);
}

VOID Touch__Root__Get(OOP_Class *cl, OOP_Object *o, struct pRoot_Get *msg)
{
    struct TouchData *data = OOP_INST_DATA(cl, o);
    ULONG idx;

    if (IS_TOUCHSCREEN_ATTR(msg->attrID, idx))
    {
        BOOL known = TRUE;

        ObtainSemaphoreShared(&data->lock);
        switch (idx)
        {
        case aoHidd_TouchScreen_Controller:
            *msg->storage = (IPTR)data->controller;
            break;
        case aoHidd_TouchScreen_Name:
            *msg->storage = (IPTR)data->name;
            break;
        case aoHidd_TouchScreen_Width:
            *msg->storage = data->width;
            break;
        case aoHidd_TouchScreen_Height:
            *msg->storage = data->height;
            break;
        case aoHidd_TouchScreen_Rotation:
            *msg->storage = data->settings.rotation;
            break;
        case aoHidd_TouchScreen_Monitor:
            touch_monitor_in((char *)msg->storage,
                             (CONST_STRPTR)data->settings.monitor);
            break;
        case aoHidd_TouchScreen_PanelWidth:
            *msg->storage = data->panel_width;
            break;
        case aoHidd_TouchScreen_PanelHeight:
            *msg->storage = data->panel_height;
            break;
        case aoHidd_TouchScreen_DefaultCalibration:
            touch_cal_out((struct HIDD_TouchCalibration *)msg->storage,
                          &data->default_cal);
            break;
        case aoHidd_TouchScreen_Calibration:
            touch_cal_out((struct HIDD_TouchCalibration *)msg->storage,
                          &data->settings.calibration);
            break;
        case aoHidd_TouchScreen_LastContact:
            *(struct HIDD_TouchContact *)msg->storage = data->last_contact;
            break;
        default:
            known = FALSE;
            break;
        }
        ReleaseSemaphore(&data->lock);
        if (known)
            return;
    }
    if (IS_HIDDMOUSE_ATTR(msg->attrID, idx))
    {
        switch (idx)
        {
        case aoHidd_Mouse_RelativeCoords:
            *msg->storage = FALSE;
            return;
        case aoHidd_Mouse_Extended:
            *msg->storage = FALSE;
            return;
        }
    }
    OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
}

VOID Touch__Root__Set(OOP_Class *cl, OOP_Object *o, struct pRoot_Set *msg)
{
    struct TouchData *data = OOP_INST_DATA(cl, o);
    struct TagItem *tag, *state = msg->attrList;
    BOOL changed = FALSE;

    ObtainSemaphore(&data->lock);
    while ((tag = NextTagItem(&state)))
    {
        ULONG idx;

        if (IS_TOUCHSCREEN_ATTR(tag->ti_Tag, idx)
            && idx == aoHidd_TouchScreen_Calibration)
        {
            const struct HIDD_TouchCalibration *cal =
                (const struct HIDD_TouchCalibration *)tag->ti_Data;

            if (!touch_cal_valid(cal))
            {
                bug("[Touch] %s: invalid calibration ignored\n", data->name);
                continue;
            }
            touch_cal_in(&data->settings.calibration, cal);
            data->cal_set = TRUE;
            changed = TRUE;
        }
        else if (touch_setting(cl, data, tag))
            changed = TRUE;
    }
    if (changed)
        ++data->generation;
    ReleaseSemaphore(&data->lock);
    OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
}
