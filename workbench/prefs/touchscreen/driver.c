/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Touchscreen: access to the installed touchscreen drivers.
*/

#include <aros/asmcall.h>
#include <hidd/hidd.h>
#include <hidd/mouse.h>
#include <oop/oop.h>
#include <proto/exec.h>
#include <proto/oop.h>
#include <utility/hooks.h>
#include <utility/tagitem.h>

#include <string.h>

#include "touchscreen.h"

OOP_AttrBase HiddTouchScreenAttrBase;

static OOP_Object *mouse_hw;

struct DriverCall
{
    /* All of them if name is NULL, else what to do with that one. */
    const char *name;
    ULONG       attr;
    APTR        storage;            /* get */
    IPTR        value;              /* set if storage is NULL */
    BOOL        done;

    char      (*names)[DRIVER_NAME_MAX];
    ULONG       max, count;
};

/* The subsystem keeps the drivers installed while this runs. */
AROS_UFH3S(BOOL, driver_visit,
           AROS_UFHA(struct Hook *, hook, A0),
           AROS_UFHA(OOP_Object *, driver, A2),
           AROS_UFHA(struct DriverCall *, call, A1))
{
    AROS_USERFUNC_INIT

    IPTR value = 0;
    const char *name;

    (void)hook;
    /* Only a touchscreen has this attribute. */
    OOP_GetAttr(driver, aHidd_TouchScreen_Name, &value);
    name = (const char *)value;
    if (!name)
        return FALSE;
    if (!call->name)
    {
        if (call->count < call->max)
        {
            strncpy(call->names[call->count], name, DRIVER_NAME_MAX - 1);
            call->names[call->count][DRIVER_NAME_MAX - 1] = 0;
            ++call->count;
        }
        return FALSE;
    }
    if (call->done || strcmp(name, call->name))
        return FALSE;
    if (call->storage)
        OOP_GetAttr(driver, call->attr, (IPTR *)call->storage);
    else
    {
        struct TagItem tags[2] =
        {
            {call->attr, call->value},
            {TAG_DONE, 0}
        };

        OOP_SetAttrs(driver, tags);
    }
    call->done = TRUE;
    return TRUE;

    AROS_USERFUNC_EXIT
}

static void driver_call(struct DriverCall *call)
{
    struct Hook hook = {{0}};

    hook.h_Entry = (HOOKFUNC)driver_visit;
    HW_EnumDrivers(mouse_hw, &hook, call);
}

BOOL driver_get(const char *name, ULONG attr, APTR storage)
{
    struct DriverCall call = {0};

    call.name = name;
    call.attr = attr;
    call.storage = storage;
    driver_call(&call);
    return call.done;
}

BOOL driver_set(const char *name, ULONG attr, IPTR value)
{
    struct DriverCall call = {0};

    call.name = name;
    call.attr = attr;
    call.value = value;
    driver_call(&call);
    return call.done;
}

ULONG driver_names(char (*names)[DRIVER_NAME_MAX], ULONG max)
{
    struct DriverCall call = {0};

    call.names = names;
    call.max = max;
    driver_call(&call);
    return call.count;
}

BOOL driver_open(void)
{
    HiddTouchScreenAttrBase = OOP_ObtainAttrBase(IID_Hidd_TouchScreen);
    if (HiddTouchScreenAttrBase)
        mouse_hw = OOP_NewObject(NULL, CLID_HW_Mouse, NULL);
    return mouse_hw != NULL;
}

void driver_close(void)
{
    /* The subsystem object is the system's only one and stays. */
    if (HiddTouchScreenAttrBase)
        OOP_ReleaseAttrBase(IID_Hidd_TouchScreen);
    HiddTouchScreenAttrBase = 0;
    mouse_hw = NULL;
}
