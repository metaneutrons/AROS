/*
 * This file implements the runtime module function, RemoveModule.
 */

//#define DEBUG 1
#include <aros/debug.h>

#include "dynmodule_modules.h"

#include <proto/dos.h>
#include <proto/exec.h>

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

int dynmoduleRemoveModule(const char *ifport)
{
    struct MsgPort      *replyport;
    struct MsgPort      *dmmport;

    D(bug("[DynLink] %s('%s')\n", __func__, ifport));

    replyport = CreateMsgPort();
    if (!replyport) {
        DYNMODULE_Exit(0);
        return 0;
    }

    __dynmodulemsg_t msg = { 0 };
    msg.Message.mn_ReplyPort = replyport;
    msg.IFMsgType = DMIFMSG_Dispose;

    /* Keep the public port alive between lookup and message delivery. */
    Forbid();
    dmmport = FindPort((CONST_STRPTR)ifport);
    if (dmmport)
        PutMsg(dmmport, (struct Message *)&msg);
    Permit();

    if (dmmport) {
        /* The receiver must release the stack message before we return. */
        WaitPort(replyport);
        GetMsg(replyport);
    }
    DeleteMsgPort(replyport);
    return dmmport != NULL;
}
