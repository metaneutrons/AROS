/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: envoy.library - the built-in English strings and the catalog
          lookup (re/spec/envoy-library.md §10).
*/

#include <proto/locale.h>
#include <aros/text.h>

#include "envoy_intern.h"

static const struct { ULONG id; CONST_STRPTR text; } builtin[] =
{
    { MSG_CANCEL_GAD,            AROS_CONST_STRPTR("Cancel") },
    { MSG_OK_GAD,                AROS_CONST_STRPTR("OK") },
    { MSG_ELIB_HOST,             AROS_CONST_STRPTR("Host:") },
    { MSG_ELIB_HOST_REQUEST,     AROS_CONST_STRPTR("Host Request") },
    { MSG_ELIB_USERNAME,         AROS_CONST_STRPTR("Name:") },
    { MSG_ELIB_PASSWORD,         AROS_CONST_STRPTR("Password:") },
    { MSG_ELIB_LOGIN_REQUEST,    AROS_CONST_STRPTR("Login Request") },
    { MSG_ELIB_GROUPTAG,         AROS_CONST_STRPTR(" <Group>") },
    { MSG_ELIB_GROUPLISTFMT,     AROS_CONST_STRPTR("%%-%ld.%lds <Group>") },
    { MSG_ELIB_USER_REQUEST,     AROS_CONST_STRPTR("User Request") },
    { MSG_ELIB_REALMS,           AROS_CONST_STRPTR("Realms") },
    { MSG_ELIB_PASSWORD_REQUEST, AROS_CONST_STRPTR("Password Request") },
    { MSG_ELIB_OLDPASSWORD,      AROS_CONST_STRPTR("Old Password:") },
    { MSG_ELIB_PASSWORD1,        AROS_CONST_STRPTR("New Password:") },
    { MSG_ELIB_PASSWORD2,        AROS_CONST_STRPTR("Repeat it:") },
    { 0, NULL }
};

CONST_STRPTR EnvoyStr(struct EnvoyBase *EnvoyBase, ULONG id)
{
    CONST_STRPTR def = AROS_CONST_STRPTR("");
    int i;

    for (i = 0; builtin[i].text; i++)
    {
        if (builtin[i].id == id)
        {
            def = builtin[i].text;
            break;
        }
    }
    if (LocaleBase && EnvoyBase->eb_Catalog)
        return GetCatalogStr(EnvoyBase->eb_Catalog, id, def);
    return def;
}
