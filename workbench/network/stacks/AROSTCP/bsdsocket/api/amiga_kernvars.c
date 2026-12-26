#include <conf.h>

#include <exec/types.h>
#include <aros/text.h>
#include <sys/types.h>
#include <api/amiga_kernvars.h>
#include <kern/amiga_netdb.h>
#include <net/pfil.h>
#include <net/netmodule.h>
#include <kern/netdiag.h>
#include <sys/synch.h>
#include <api/amiga_api.h>      /* syscall_semaphore */

extern struct rtstat rtstat;
extern struct radix_node_head *rt_tables[];
extern struct SignalSemaphore spl_semaphore;
extern spl_t spl_level;
extern ULONG netisr;

static UBYTE kvname_mbstat[] = "_mbstat";
static UBYTE kvname_ifnet[] = "_ifnet";
static UBYTE kvname_rtstat[] = "_rtstat";
static UBYTE kvname_rt_tables[] = "_rt_tables";
static UBYTE kvname_netdiag[] = "_netdiag";
static UBYTE kvname_spl_semaphore[] = "_spl_semaphore";
static UBYTE kvname_spl_level[] = "_spl_level";
static UBYTE kvname_syscall_semaphore[] = "_syscall_semaphore";
static UBYTE kvname_netisr[] = "_netisr";

/*
 * The core's own. What belongs to a module - the statistics of a family
 * ("_ipstat", "_icmpstat", "_ip6stat", "_icmp6stat", ...), the transports'
 * statistics and lists of PCBs ("_tcpstat", "_udpstat", "_tcb", "_udb") -
 * is not listed: the module registers it (net/netmodule.h) and
 * FindKernelVar() looks it up, so what belongs to a module that is not
 * part of the running stack is not found.
 */
struct kernel_var kvars[] = {
    { kvname_mbstat, &mbstat },
    { kvname_ifnet, &ifnet },
    { kvname_rtstat, &rtstat },
    { kvname_rt_tables, &rt_tables },
    /*
     * What a program reads in place when the stack has stopped serving
     * (kern/netdiag.h): addresses only, so a stuck stack need not answer.
     */
    { kvname_netdiag, &netdiag },
    { kvname_spl_semaphore, &spl_semaphore },
    { kvname_spl_level, &spl_level },
    { kvname_syscall_semaphore, &syscall_semaphore },
    { kvname_netisr, &netisr },
    { NULL, NULL }
};

struct MiamiBase;

AROS_LH1(void *, FindKernelVar,
         AROS_LHA(STRPTR, name, A0),
         struct MiamiBase *, MiamiBase, 59, Miami
        )
{
    AROS_LIBFUNC_INIT

    struct kernel_var *kvar;

    for(kvar = kvars; kvar->v_name; kvar++)
        if(!strcmp(AROS_CSTR(name), AROS_CSTR(kvar->v_name)))
            return kvar->v_addr;
    /* a module's block (statistics, a list of PCBs), under its C name
     * with the underscore */
    if(name[0] == '_') {
        const struct netvar *nv = netvar_find(AROS_CSTR(name + 1));

        if(nv != NULL && nv->nv_type == NVT_STATS)
            return nv->nv_addr;
    }
    return NULL;

    AROS_LIBFUNC_EXIT
}

