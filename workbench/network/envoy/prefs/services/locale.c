/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Envoy Services preferences - strings.
*/

#include <exec/types.h>
#include <aros/text.h>
#include <proto/locale.h>

#include "locale.h"

#define CATALOG_NAME    "System/Prefs/Envoy/Services.catalog"
#define CATALOG_VERSION 1

static const CONST_STRPTR builtin[MSG_COUNT] =
{
    AROS_CONST_STRPTR("Envoy Services"),
    AROS_CONST_STRPTR("Configures the network services offered by this host"),
    AROS_CONST_STRPTR("Services offered to other hosts"),
    AROS_CONST_STRPTR("Service"),
    AROS_CONST_STRPTR("Library"),
    AROS_CONST_STRPTR("Active"),
    AROS_CONST_STRPTR("Add"),
    AROS_CONST_STRPTR("Remove"),
    AROS_CONST_STRPTR("Service name:"),
    AROS_CONST_STRPTR("Library:"),
    AROS_CONST_STRPTR("Active:"),
    AROS_CONST_STRPTR("Start the Envoy servers at boot"),
    AROS_CONST_STRPTR("New Service"),
    AROS_CONST_STRPTR("Yes"),
    AROS_CONST_STRPTR("No"),
    AROS_CONST_STRPTR("Select the service library")
};

static struct Catalog *catalog;

CONST_STRPTR _(ULONG id)
{
    if (id >= MSG_COUNT)
        return AROS_CONST_STRPTR("");
    if (LocaleBase && catalog)
        return GetCatalogStr(catalog, id, builtin[id]);
    return builtin[id];
}

VOID Locale_Initialize(VOID)
{
    catalog = LocaleBase ? OpenCatalog(NULL, CATALOG_NAME, OC_Version, CATALOG_VERSION, TAG_DONE) : NULL;
}

VOID Locale_Deinitialize(VOID)
{
    if (LocaleBase && catalog)
        CloseCatalog(catalog);
}
