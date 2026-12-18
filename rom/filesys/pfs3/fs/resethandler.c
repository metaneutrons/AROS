#define __USE_SYSBASE
#include <exec/types.h>
#include <exec/execbase.h>
#include <dos/dosextens.h>

#include "blocks.h"
#include "struct.h"

#include <proto/exec.h>

#if defined(__SASC)

ULONG __asm ResetHandler(register __a1 struct globaldata *g)
{
	Signal(&g->myproc->pr_Task, g->resethandlersignal);
	return 0;
}

#elif defined(__MORPHOS__)

#include <emul/emulregs.h>

static ULONG ResetHandler_native(void)
{
	struct globaldata *g = (void *) REG_A1;
	Signal(&g->myproc->pr_Task, g->resethandlersignal);
	return 0;
}

const struct EmulLibEntry ResetHandler __READONLY__ =
{
	TRAP_LIB,
	0,
	(void (*)(void)) ResetHandler_native
};

#elif __AROS__

#include <exec/interrupts.h>
#undef SysBase
AROS_INTH1(ResetHandler, struct globaldata *, g)
{
	AROS_INTFUNC_INIT

	Signal(&g->myproc->pr_Task, g->resethandlersignal);
	return 0;

	AROS_INTFUNC_EXIT
}

#elif __GNUC__

ULONG ResetHandler(register struct globaldata *g asm("a1"))
{
	Signal(&g->myproc->pr_Task, g->resethandlersignal);
	return 0;
}

#else

#warning "Add the implementation for your platform"

#endif
