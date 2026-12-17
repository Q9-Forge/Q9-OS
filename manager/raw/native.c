/* Unprocessed byte paths, optionally addressed as /device/unit. */
#include "q9filejob.h"
#include "q9raw.h"
#include "q9errno.h"
static struct q9a_driver_instance device;
static unsigned units[32];
static void release(unsigned path)
{
    if(units[path]) q9a_driver_call(&device,Q9_RAW_CLOSE,units[path]-1,0);
    units[path]=0;
}
static int operate(struct q9a_rfm_job *j)
{
    if(j->operation==Q9R_CLOSE_MASK) {
        for(unsigned i=0;i<32;i++) if(j->value&(1U<<i)) release(i);
        return 0;
    }
    unsigned path=j->path;
    if(path>=32) return -Q9_ERR_BPNUM;
    if(j->operation==Q9R_OPEN) {
        if(!j->name || j->name_size<3 || j->mode>3) return -Q9_ERR_BPNAM;
        unsigned unit=0,i=1;
        while(i<j->name_size && j->name[i] && j->name[i]!='/') i++;
        if(i+1!=j->name_size) {
            if(i+3!=j->name_size || j->name[i]!='/' || j->name[i+1]<'0' || j->name[i+1]>'9')
                return -Q9_ERR_BPNAM;
            unit=j->name[i+1]-'0';
        }
        int rc=q9a_driver_call(&device,Q9_RAW_OPEN,unit,j->mode);
        if(!rc) units[path]=unit+1;
        return rc;
    }
    if(j->operation==Q9R_CLOSE) { release(path);return 0; }
    if(!units[path]) return -Q9_ERR_BPNUM;
    if(j->operation!=Q9R_READ && j->operation!=Q9R_WRITE) return -Q9_ERR_UNKSVC;
    struct q9_raw_span span={j->data,j->data_size};
    int rc=q9a_driver_call(&device,j->operation==Q9R_READ?Q9D_READ:Q9D_WRITE,
                           units[path]-1,(uintptr_t)&span);
    return rc>0 && (unsigned)rc>j->data_size?-Q9_ERR_PARAM:rc;
}
int64_t q9a_driver_dispatch(void *state,uint64_t op,uintptr_t a,uintptr_t n)
{
    (void)state;
    if(op==Q9D_START && a && n==sizeof(struct q9_local_manager_config)) {
        const struct q9_local_manager_config *c=(void *)a;
        if(c->abi!=Q9_LOCAL_MANAGER_ABI || !c->driver.entry) return -1;
        device=c->driver;return 0;
    }
    if(op==Q9D_FILE_JOB && a && n==sizeof(struct q9a_rfm_job)) {
        struct q9a_rfm_job *j=(void *)a;
        j->result=operate(j);j->done=1;return 0;
    }
    return op==Q9D_POLL?0:-Q9_ERR_UNKSVC;
}
