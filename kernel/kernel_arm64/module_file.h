/* File acquisition may span interrupt-driven transactions; validation stays atomic. */
#include "module_storage.h"
struct module_file {
    uint64_t token;
    void *data;size_t allocation;
    uint32_t mode,path,stage,size,done,error;
    char name[256];
};
static void discard_module_file(struct process *p)
{
    struct module_file *f=p->module_file;if(!f) return;
    if(f->path!=UINT32_MAX) io.abandon(io_state,p->pid,f->path);
    if(f->data) system_release(f->data,f->allocation);
    p->module_file=0;system_release(f,sizeof(*f));
}
static uint32_t read_module_file(const char *name,uint32_t mode,void **data,size_t *allocation,uint32_t *size)
{
    struct module_file *f=current->module_file;
    if(f && f->token!=current->service_token) return Q9_ERR_MODBSY;
    if(!f) {
        f=system_allocate(sizeof(*f));if(!f) return Q9_ERR_MEMFUL;
        f->path=UINT32_MAX;f->mode=mode;f->token=current->service_token;
        unsigned int i=0;do { f->name[i]=name[i]; } while(name[i++] && i<sizeof(f->name));
        current->module_file=f;
    }
    for(;;) {
        struct q9a_io_request request={.pid=current->pid,.path=f->path};
        int64_t n;
        switch(f->stage) {
        case 0:
            request.service=Q9A_I_OPEN;request.buffer=(uintptr_t)f->name;request.argument=f->mode?f->mode:4;
            n=io_service(&request);if(n==Q9A_IO_AGAIN) return 256;
            if(n<0) { uint32_t error=(uint32_t)-n;discard_module_file(current);return error; }
            f->path=(uint32_t)n;f->stage=1;break;
        case 1:
            request.service=Q9A_I_GETSTT;request.argument=2;n=io_service(&request);
            if(n==Q9A_IO_AGAIN) return 256;
            if(n<0 || n<92 || n>MAX_MODULE_FILE) { f->error=n<0?(uint32_t)-n:Q9_ERR_BMID;f->stage=3;break; }
            f->size=(uint32_t)n;f->allocation=(size_t)n;
            f->error=module_file_allocate(&f->allocation,&f->data);
            f->stage=f->error?3:2;break;
        case 2:
            if(f->done==f->size) { f->stage=3;break; }
            request.service=Q9A_I_READ;request.buffer=(uintptr_t)f->data+f->done;
            request.count=f->size-f->done;if(request.count>4096) request.count=4096;
            n=io_service(&request);if(n==Q9A_IO_AGAIN) return 256;
            if(n<=0 || (uint64_t)n>request.count) { f->error=n<0?(uint32_t)-n:Q9_ERR_BMID;f->stage=3;break; }
            f->done+=(uint32_t)n;break;
        default:
            request.service=Q9A_I_CLOSE;n=io_service(&request);if(n==Q9A_IO_AGAIN) return 256;
            f->path=UINT32_MAX;if(!f->error && n<0) f->error=(uint32_t)-n;
            if(f->error) { uint32_t error=f->error;discard_module_file(current);return error; }
            *data=f->data;*allocation=f->allocation;*size=f->size;
            f->data=0;discard_module_file(current);return 0;
        }
    }
}
