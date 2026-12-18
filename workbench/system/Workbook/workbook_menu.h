/*
 * Copyright (C) 2011-2026, The AROS Development Team.  All rights reserved.
 *
 * Licensed under the AROS PUBLIC LICENSE (APL) Version 1.1
 */

#ifndef WORKBOOK_MENU_H
#define WORKBOOK_MENU_H

#include <aros/text.h>

#define Broken NM_ITEMDISABLED |

/* Handy macros */
#define WBMENU_ID_(id, name, cmd, flags, mutex) ((IPTR)id)
#define WBMENU_ITEM_(id, name, cmd, flags, mutex) { NM_ITEM, name, cmd, flags, 0, (APTR)id }
#define WBMENU_SUBITEM_(id, name, cmd, flags, mutex) { NM_SUB, name, cmd, flags, 0, (APTR)id }

#define WBMENU_ID(x)                     WBMENU_ID_(x)
#define WBMENU_TITLE(name)               { NM_TITLE, name, NULL, 0, 0, NULL }
#define WBMENU_ITEM(x)                   WBMENU_ITEM_(x)
#define WBMENU_BAR                       { NM_ITEM, NM_BARLABEL, NULL, 0, 0, NULL }
#define WBMENU_SUBTITLE(name)            { NM_ITEM, name, NULL, 0, 0, NULL }
#define WBMENU_SUBITEM(x)                WBMENU_SUBITEM_(x)
#define WBMENU_SUBBAR                    { NM_SUB, NM_BARLABEL, NULL, 0, 0, NULL }

#define WBMENU_ITEM_ID(item) ((IPTR)GTMENUITEM_USERDATA(item))

/* Workbench Menu */
#define WBMENU_WB               "Workbook"
#define WBMENU_WB_BACKDROP	0, AROS_CONST_STRPTR("Backdrop"),  AROS_CONST_STRPTR("B"), Broken 0, 0
#define WBMENU_WB_EXECUTE	1, AROS_CONST_STRPTR("Execute"),   AROS_CONST_STRPTR("E"), Broken 0, 0
#define WBMENU_WB_SHELL		2, AROS_CONST_STRPTR("Shell"),     AROS_CONST_STRPTR("W"), 0, 0
#define WBMENU_WB_ABOUT		3, AROS_CONST_STRPTR("About..."),    0, Broken 0, 0
#define WBMENU_WB_QUIT		4, AROS_CONST_STRPTR("Quit"),      AROS_CONST_STRPTR("Q"), 0, 0
#define WBMENU_WB_SHUTDOWN	5, AROS_CONST_STRPTR("Shutdown"),    0, 0, 0

/* Window Menu */
#define WBMENU_WN               "Window"
#define WBMENU_WN_NEW_DRAWER	20, AROS_CONST_STRPTR("New drawer"),      AROS_CONST_STRPTR("N"), Broken 0, 0
#define WBMENU_WN_OPEN_PARENT	21, AROS_CONST_STRPTR("Open parent"),     AROS_CONST_STRPTR("K"), 0, 0
#define WBMENU_WN_UPDATE	22, AROS_CONST_STRPTR("Update"),            0, Broken 0, 0
#define WBMENU_WN_SELECT_ALL	23, AROS_CONST_STRPTR("Select contents"), AROS_CONST_STRPTR("A"), Broken 0, 0
#define WBMENU_WN_SELECT_NONE	24, AROS_CONST_STRPTR("Unselect all"),      0, Broken 0, 0
#define WBMENU_WN__SNAP		"Snapshot"
#define WBMENU_WN__SNAP_WINDOW	40, AROS_CONST_STRPTR("Window"),            0, Broken 0, 0
#define WBMENU_WN__SNAP_ALL	41, AROS_CONST_STRPTR("All"),               0, Broken 0, 0
#define WBMENU_WN__SHOW		"Show"
#define WBMENU_WN__SHOW_ICONS	45, AROS_CONST_STRPTR("Only icons"),      AROS_CONST_STRPTR("-"), CHECKIT|CHECKED, ~((1 << 0))
#define WBMENU_WN__SHOW_ALL	46, AROS_CONST_STRPTR("All files"),       AROS_CONST_STRPTR("+"), CHECKIT, ~((1 << 1))
#define WBMENU_WN__VIEW		"View by"
#define WBMENU_WN__VIEW_ICON	50, AROS_CONST_STRPTR("Icon"),            AROS_CONST_STRPTR("1"), Broken CHECKIT|CHECKED, ~((1 << 0))
#define WBMENU_WN__VIEW_DETAILS	51, AROS_CONST_STRPTR("Details"),           0, Broken CHECKIT, ~((1 << 1))

/* Icon Menu */
#define WBMENU_IC               "Icons"
#define WBMENU_IC_OPEN          60, AROS_CONST_STRPTR("Open"),            AROS_CONST_STRPTR("O"), 0, 0
#define WBMENU_IC_COPY          61, AROS_CONST_STRPTR("Copy"),            AROS_CONST_STRPTR("C"), Broken 0, 0
#define WBMENU_IC_RENAME        62, AROS_CONST_STRPTR("Rename..."),       AROS_CONST_STRPTR("R"), Broken 0, 0
#define WBMENU_IC_INFO          63, AROS_CONST_STRPTR("Information..."),  AROS_CONST_STRPTR("I"), 0, 0
#define WBMENU_IC_SNAPSHOT      64, AROS_CONST_STRPTR("Snapshot"),        AROS_CONST_STRPTR("S"), Broken 0, 0
#define WBMENU_IC_UNSNAPSHOT    65, AROS_CONST_STRPTR("Unsnapshot"),      AROS_CONST_STRPTR("U"), Broken 0, 0
#define WBMENU_IC_LEAVE_OUT     66, AROS_CONST_STRPTR("Leave out"),       AROS_CONST_STRPTR("L"), Broken 0, 0
#define WBMENU_IC_PUT_AWAY      67, AROS_CONST_STRPTR("Put away"),        AROS_CONST_STRPTR("P"), Broken 0, 0
#define WBMENU_IC_DELETE        70, AROS_CONST_STRPTR("Delete..."),         0, Broken 0, 0
#define WBMENU_IC_FORMAT        71, AROS_CONST_STRPTR("Format..."),         0, Broken 0, 0
#define WBMENU_IC_EMPTY_TRASH   72, AROS_CONST_STRPTR("Empty trash"),       0, Broken 0, 0

#endif /* WORKBOOK_MENU_H */
