/* Bootstrap the PC's optional resident network modules after IOMan starts. */
#include "../../core/boot_output.h"
#include "q9_port.h"
#include "q9k_sysglob.h"
#include "q9k_string.h"
#include "../../../manager/network/paramblock/net.h"

#include "q9k_syscall.h"
#include "q9k_osproc.h"
#include "q9k_svcnum.h"

static uint32_t socket_job(uint8_t *pb,void *context)
{
    (void)context;
    if (Q9X_PbGet32(pb,Q9X_PB_PARAMSIZE)<24) return Q9_ERR_PARAM;
    int result=q9_socket_path((void *)Q9X_PbGet32(pb,Q9X_PB_P0),
                              (void *)Q9X_PbGet32(pb,Q9X_PB_P1));
    Q9X_PbPut32(pb,Q9X_PB_P2,(uint32_t)result);
    return 0;
}

static uint32_t millis(void)
{
    uint32_t ticks=Q9X_g.sched.ticks, hz=Q9X_g.init.ticks_per_second;
    return (ticks/hz)*1000U+(ticks%hz)*1000U/hz;
}

/* The .text image and zero-filled .bss share one PIC base on i386. */
static uintptr_t instantiate(const char *name, unsigned type, void **image)
{
    Q9X_ModDirEntry *m;
    if (Q9X_ModDirLink(&Q9X_g.moddir,name,type,&m)) return 0;
    if (m->info.data_size < m->info.size-4 || !m->info.exec_offset ||
        m->info.exec_offset >= m->info.size-4 || !(*image=Q9X_KAlloc(m->info.data_size))) {
        Q9X_ModDirUnlink(&Q9X_g.moddir,m);
        return 0;
    }
    memset(*image,0,m->info.data_size);
    memcpy(*image,m->module,m->info.size-4);
    return (uintptr_t)*image+m->info.exec_offset;
}

static uint32_t start_network(void)
{
    static uint32_t status_code;
    static int attempted;
    if (attempted) return status_code;
    attempted=1;
    status_code=Q9_ERR_NOTRDY;
    struct q9a_driver_instance dev={0};
    void *data=NULL;
    dev.entry=(q9a_driver_entry)instantiate("e1000",Q9X_MT_DRIVER,&dev.data);
    int status=dev.entry?(int)q9a_driver_call(&dev,Q9D_START,0,0):-3;
    if (status==-2) {
        Q9X_KPrintf("Ethernet: receive address unavailable\n");
        return status_code;
    }
    if (status) {
        Q9X_KPrintf("Ethernet: no supported adapter ready\n");
        return status_code;
    }
    if (Q9_BOOT_DEBUG) Q9X_KPrintf("Ethernet: initial link %s\n",
                q9a_driver_call(&dev,Q9D_CONNECTED,0,0)?"up":"down");
    q9_net_entry entry=(q9_net_entry)instantiate("netip",Q9X_MT_SYSTEM,&data);
    if (!entry || q9_net_start_worker(dev,millis,entry,data,NULL) ||
        Q9X_SvcSet(&Q9X_g.svc,Q9X_SVC_SYSTEM,Q9_SVC_Q9_SOCKET,
                   (uint32_t)socket_job,0,Q9X_KERNEL_SERVICE_TAG,Q9X_SVC_EDITION,Q9X_SVC_EDITION))
        Q9X_KPrintf("Ethernet: service unavailable\n");
    else {
        status_code=0;
        if (Q9_BOOT_DEBUG) Q9X_KPrintf("Ethernet: netd started\n");
    }
    return status_code;
}

static uint32_t activate(uint8_t *pb,void *context)
{
    (void)pb;
    (void)context;
    Q9X_Process *caller=Q9X_g.sched.current;
    if (!caller || !caller->os_data || Q9X_PbGet32(caller->os_data,Q9X_PDA_USER))
        return Q9_ERR_PERMIT;
    Q9X_ModDirEntry *module;
    if (Q9X_ModDirFind(&Q9X_g.moddir,"e1000",Q9X_MT_DRIVER,&module) ||
        Q9X_ModDirFind(&Q9X_g.moddir,"netip",Q9X_MT_SYSTEM,&module))
        return Q9_ERR_MNF;
    return start_network();
}

void q9_pc_ethernet_start(void)
{
    Q9X_ModDirEntry *module;
    if (!Q9X_ModDirFind(&Q9X_g.moddir,"e1000",Q9X_MT_DRIVER,&module))
        (void)start_network();
    else
        Q9X_SvcSet(&Q9X_g.svc,Q9X_SVC_USER,Q9_SVC_Q9_NETSTART,
                   (uint32_t)activate,0,Q9X_KERNEL_SERVICE_TAG,Q9X_SVC_EDITION,Q9X_SVC_EDITION);
}
