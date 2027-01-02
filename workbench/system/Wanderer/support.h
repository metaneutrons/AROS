#ifndef _SUPPORT_H_
#define _SUPPORT_H_

/*
    Copyright © 2004-2026, The AROS Development Team. All rights reserved.
    $Id$
*/

#include <exec/types.h>
#include <dos/bptr.h>

/*** Prototypes *************************************************************/
STRPTR ExpandEnvName(CONST_STRPTR path);
BOOL ReadLine(BPTR fh, STRPTR buffer, ULONG size);

#endif /* _SUPPORT_H_ */
