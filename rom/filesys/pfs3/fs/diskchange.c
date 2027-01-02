#define __USE_SYSBASE
#include <exec/types.h>
#include <exec/execbase.h>
#include <dos/dosextens.h>

#include "blocks.h"
#include "struct.h"

#include <proto/exec.h>

#ifdef __MORPHOS__

#include <emul/emulregs.h>

static ULONG DiskChangeHandler_native(void)
{
	struct globaldata *g = (void *) REG_A1;
	Signal(&g->myproc->pr_Task, g->diskchangesignal);
	return 0;
}

const struct EmulLibEntry DiskChangeHandler __READONLY__ =
{
	TRAP_LIB,
	0,
	(void (*)(void)) DiskChangeHandler_native
};

#elif __AROS__

#include <exec/interrupts.h>
#undef SysBase
AROS_INTH1(DiskChangeHandler, struct globaldata *, g)
{
	AROS_INTFUNC_INIT

	Signal(&g->myproc->pr_Task, g->diskchangesignal);
	return 0;

	AROS_INTFUNC_EXIT
}

#elif __GNUC__

ULONG DiskChangeHandler(register struct globaldata *g asm("a1"))
{
	Signal(&g->myproc->pr_Task, g->diskchangesignal);
	return 0;
}


#else

#warning "Add the implementation for your platform"

#endif
