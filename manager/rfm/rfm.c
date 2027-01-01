/* DriveWire RFM file protocol only. Byte transport is a separate Drvr module. */
#include "../../include/q9errno.h"
#include "rfm.h"
struct state {
    struct q9a_dwio_ops driver;struct q9a_rfm_config config;uint16_t open[32];unsigned int broken;
    struct q9a_rfm_job *head,*tail,*active;
    struct q9a_fiber caller,worker;
    uint64_t deadline;
    unsigned int blocked,cancelled,pumping;
    unsigned char stack[16384] __attribute__((aligned(16)));
};
_Static_assert(sizeof(struct state) <= Q9A_RFM_STATE_SIZE, "RFM state capacity");
static int failed(struct state *s) { s->broken = 1; s->driver.abort(s->driver.state); return -1; }
static int transmit(struct state *s, const void *buffer, unsigned int count)
{ return s->driver.write(s->driver.state, buffer, count) ? failed(s) : 0; }
static int receive(struct state *s, void *buffer, unsigned int count)
{ return s->driver.read(s->driver.state, buffer, count) ? failed(s) : 0; }
static int wire_path(struct state *s, const char *name, char wire_name[256])
{
    unsigned int n = 0;
    if (!name || name[0] != '/') return -215;
    while (name[n]) { if (n >= 255 || (unsigned char)name[n] < 32 || (unsigned char)name[n] > 126) return -1; n++; }
    unsigned int local = 0, root = 0;
    while (s->config.device[local]) { if (name[local] != s->config.device[local]) return -215; local++; }
    if (name[local] && name[local] != '/') return -215;
    while (s->config.root[root]) { wire_name[root] = s->config.root[root]; root++; }
    if (root + n - local >= 256) return -215;
    for (unsigned int i = local; i <= n; i++) wire_name[root+i-local] = name[i];
    return (int)(root + n - local);
}
static int path_operation(void *ctx, const char *name, unsigned char operation, unsigned int mode)
{
    struct state *s = ctx;
    char mapped[256]; unsigned char request[264], status;
    if (s->broken) return -1;
    int n = wire_path(s, name, mapped);
    if (n < 0) return n;
    /* Context path operation: absolute name, no cookie, write access. */
    request[0] = 0xd6; request[1] = operation; request[2] = 0; request[3] = 1;
    request[4] = request[5] = request[6] = 0; request[7] = (unsigned char)mode;
    for (int i = 0; i < n; i++) request[8+i] = (unsigned char)mapped[i];
    request[8+n] = 13;
    if (s->driver.begin(s->driver.state)) return failed(s);
    if (transmit(s, request, (unsigned int)n+9) || receive(s, &status, 1)) return -1;
    return -(int)status;
}
static int rfm_remove(void *ctx, const char *name, unsigned int mode) { return path_operation(ctx,name,0x15,2U|(mode&0x80U)); }
static int rfm_close(void *, unsigned int);
static int rfm_seek(void *, unsigned int, uint32_t);
static int wire_setstat(struct state *s, unsigned int path, unsigned int code, uint32_t value)
{
    unsigned char request[8]={0xd6,0x0c,(unsigned char)path,(unsigned char)code,
        (unsigned char)(value>>24),(unsigned char)(value>>16),(unsigned char)(value>>8),(unsigned char)value},status;
    if (s->driver.begin(s->driver.state)) return failed(s);
    if (transmit(s,request,sizeof(request)) || receive(s,&status,1)) return -1;
    return -(int)status;
}
static int rfm_setstat(void *ctx, unsigned int path, unsigned int code, uint32_t value)
{
    struct state *s=ctx;
    if (path>=32 || !s->open[path]) return -201;
    if (code!=2 && code!=0x1c) return -208;
    if (code==2 && !(s->open[path]&2)) return -Q9_ERR_BMODE;
    if (code==0x1c && (value&~0x8777U)) return -Q9_ERR_BMODE;
    return wire_setstat(s,path,code,value);
}
static int rfm_open(void *ctx, unsigned int path, const char *name, unsigned int mode, uint32_t permissions, uint32_t initial_size)
{
    struct state *s = ctx;
    unsigned char request[264], status;
    unsigned int n = 0;
    unsigned int allowed = mode & 0x100 ? (0x2100U | 0x10U | 0x20U | 0x40U | 7U) : (0x80U | 0x40U | 7U);
    if ((mode & ~allowed) ||
        path >= 32 || s->open[path] || !name || name[0] != '/') return -Q9_ERR_BMODE;
    char wire_name[256];
    int mapped = wire_path(s, name, wire_name);
    if (mapped < 0) return mapped;
    name = wire_name; n = (unsigned int)mapped;
    /* Context CREATE/OPEN: absolute name, no directory cookie. */
    request[0] = 0xd6; request[1] = mode & 0x100 ? 0x11 : 0x12; request[2] = (unsigned char)path;
    request[3] = 1; request[4] = request[5] = request[6] = 0; request[7] = (unsigned char)(mode | ((mode&0x2000)?2U:0U));
    for (unsigned int i = 0; i < n; i++) request[8+i] = (unsigned char)name[i];
    request[8+n] = 13;
    if (s->driver.begin(s->driver.state)) return failed(s);
    if (transmit(s, request, 9+n) || receive(s, &status, 1)) return -1;
    if (status) return -(int)status;
    s->open[path] = (uint16_t)((mode & 0xffU) | 0x100U);
    if (mode&0x100) {
        int error=0;
        if (mode&0x2000) error=wire_setstat(s,path,2,initial_size);
        if (!error && (mode&0x2020)==0x2020) error=rfm_seek(ctx,path,initial_size);
        if (!error) error=wire_setstat(s,path,0x1c,permissions);
        if (error) { (void)rfm_close(ctx,path); return error; }
    }
    return 0;
}
static int rfm_mkdir(void *ctx, const char *name, uint32_t permissions)
{
    struct state *s=ctx;
    unsigned int path=0;
    while (path<32 && s->open[path]) path++;
    if (path==32) return -200;
    int error=path_operation(ctx,name,0x13,2);
    if (error) return error;
    error=rfm_open(ctx,path,name,0x80,0,0);
    if (error) return error;
    error=wire_setstat(s,path,0x1c,permissions|0x8000U);
    int closed=rfm_close(ctx,path);
    return error?error:closed;
}
static int read_data(void *ctx, unsigned int path, void *buffer, unsigned int count, unsigned char operation)
{
    struct state *s = ctx;
    unsigned char request[5] = {0xd6, operation, (unsigned char)path, (unsigned char)(count >> 8), (unsigned char)count}, size[3];
    if (path >= 32 || !s->open[path] || s->broken || count > 4096) return -1;
    if (!(s->open[path] & 5)) return -Q9_ERR_BMODE;
    if (!count) return 0;
    if (s->driver.begin(s->driver.state)) return failed(s);
    if (transmit(s, request, sizeof(request)) || receive(s, size, 3)) return -1;
    unsigned int actual = (unsigned int)size[1] << 8 | size[2];
    if (actual > count || (size[0] && actual)) return failed(s);
    if (receive(s, buffer, actual)) return -1;
    return size[0] ? -(int)size[0] : (int)actual;
}
static int rfm_read(void *ctx, unsigned int path, void *buffer, unsigned int count)
{ return read_data(ctx, path, buffer, count, 0x07); }
static int rfm_readln(void *ctx, unsigned int path, void *buffer, unsigned int count)
{ return read_data(ctx, path, buffer, count, 0x09); }
/* Existing WRITE/WRITLN return one completion status byte. */
static int rfm_write(void *ctx, unsigned int path, const void *buffer, unsigned int count, int line)
{
    struct state *s = ctx;
    if (path >= 32 || !(s->open[path] & 2) || (s->open[path]&0x80) || s->broken || count > 4096) return -Q9_ERR_BMODE;
    if (!count) return 0;
    unsigned char status, request[5] = {0xd6, line ? 10 : 8, (unsigned char)path, count >> 8, count};
    if (s->driver.begin(s->driver.state)) return failed(s);
    if(s->driver.writev(s->driver.state,request,sizeof(request),buffer,count)) return failed(s);
    if(receive(s,&status,1)) return -1;
    return status ? -(int)status : (int)count;
}
static int rfm_seek(void *ctx, unsigned int path, uint32_t position)
{
    struct state *s = ctx; unsigned char status;
    if (path >= 32 || !s->open[path] || s->broken) return -1;
    unsigned char request[7] = {0xd6, 6, (unsigned char)path, position >> 24, position >> 16, position >> 8, position};
    if (s->driver.begin(s->driver.state)) return failed(s);
    if (transmit(s, request, sizeof(request)) || receive(s, &status, 1)) return -1;
    return -(int)status;
}
static int rfm_status(void *ctx, unsigned int path, unsigned int code, uint32_t *value)
{
    struct state *s = ctx; unsigned char reply[4];
    if (path >= 32 || !s->open[path] || s->broken) return -1;
    if (code != 2 && code != 5 && code != 6) return -208; /* unknown codes have no wire reply */
    unsigned char request[4] = {0xd6, 11, (unsigned char)path, (unsigned char)code};
    if (s->driver.begin(s->driver.state)) return failed(s);
    if (transmit(s, request, sizeof(request)) || receive(s, reply, code == 6 ? 1 : 4)) return -1;
    if (code == 6) { *value = reply[0]; return 0; }
    *value = (uint32_t)reply[0] << 24 | (uint32_t)reply[1] << 16 | (uint32_t)reply[2] << 8 | reply[3];
    return 0;
}
static int rfm_descriptor(void *ctx, unsigned int path, void *buffer, unsigned int count)
{
    struct state *s=ctx;
    if (path>=32 || !s->open[path] || s->broken) return -201;
    if (count>256) return -225;
    if (!count) return 0;
    unsigned char request[6]={0xd6,0x0b,(unsigned char)path,0x0f,(unsigned char)(count>>8),(unsigned char)count};
    if (s->driver.begin(s->driver.state)) return failed(s);
    return transmit(s,request,sizeof(request)) || receive(s,buffer,count)?-1:0;
}
static int rfm_info(void *ctx, unsigned int path, uint32_t id, void *buffer)
{
    struct state *s = ctx;
    if (path >= 32 || !s->open[path] || s->broken) return -201;
    if (!(s->open[path] & 0x80)) return -Q9_ERR_BMODE;
    if (!id || id > 0xffffffU || !buffer) return -225;
    unsigned char request[8] = {0xd6, 11, (unsigned char)path, 0x20,
        (unsigned char)(id >> 16), 0, (unsigned char)(id >> 8), (unsigned char)id};
    if (s->driver.begin(s->driver.state)) return failed(s);
    if (transmit(s, request, sizeof(request)) || receive(s, buffer, 256)) return -1;
    return 0;
}
static int rfm_close(void *ctx, unsigned int path)
{
    struct state *s = ctx;
    unsigned char request[3] = {0xd6, 13, (unsigned char)path}, status;
    if (path >= 32 || !s->open[path]) return -1;
    s->open[path] = 0;
    if (s->broken) return -1;
    if (s->driver.begin(s->driver.state)) return failed(s);
    if (transmit(s, request, sizeof(request)) || receive(s, &status, 1)) return -1;
    return -(int)status;
}
/* Translate the native bounded rename job into the DriveWire SS.Rename record. */
static int rfm_rename(struct state *s,const struct q9a_rfm_job *j)
{
    if(j->path>=32 || !s->open[j->path]) return -201;
    if((s->open[j->path]&0x82)!=0x82) return -Q9_ERR_BMODE;
    if(j->data_size!=128 || !j->data) return -225;
    unsigned char request[64],reply;
    for(unsigned i=0;i<sizeof(request);i++) ((volatile unsigned char *)request)[i]=0;
    request[0]=0xd6;request[1]=0x0c;request[2]=(unsigned char)j->path;request[3]=0x2d;
    for(unsigned part=0;part<2;part++) {
        const unsigned char *name=j->data+64*part;unsigned n=0;
        while(n<64 && name[n]) {
            if(n==29 || name[n]<=32 || name[n]>=127 || name[n]=='/' || name[n]=='\\' || name[n]==':') return -215;
            request[4+30*part+n]=name[n];n++;
        }
        if(!n || (n==1 && name[0]=='.') || (n==2 && name[0]=='.' && name[1]=='.')) return -215;
    }
    unsigned char probe[4]={0xd6,0x0b,(unsigned char)j->path,0x2d};
    if(s->driver.begin(s->driver.state)) return failed(s);
    if(transmit(s,probe,sizeof(probe)) || receive(s,&reply,1)) return -1;
    if(reply) return -(int)reply;
    if(s->driver.begin(s->driver.state)) return failed(s);
    if(transmit(s,request,sizeof(request)) || receive(s,&reply,1)) return -1;
    return -(int)reply;
}
/* Only this continuation accesses the wire. Jobs own all request/reply storage. */
static int run_job(struct state *s,struct q9a_rfm_job *j)
{
    switch(j->operation) {
    case Q9R_OPEN:return rfm_open(s,j->path,j->name,j->mode,j->permissions,j->initial_size);
    case Q9R_CLOSE:return rfm_close(s,j->path);
    case Q9R_CLOSE_MASK:
        for(unsigned int i=0;i<32;i++) if(j->value&(1U<<i)) (void)rfm_close(s,i);
        return 0;
    case Q9R_READ:return rfm_read(s,j->path,j->data,j->count);
    case Q9R_READLN:return rfm_readln(s,j->path,j->data,j->count);
    case Q9R_WRITE:case Q9R_WRITLN:return rfm_write(s,j->path,j->data,j->count,j->operation==Q9R_WRITLN);
    case Q9R_SEEK:return rfm_seek(s,j->path,j->argument);
    case Q9R_STATUS:return rfm_status(s,j->path,j->argument,&j->value);
    case Q9R_INFO:return rfm_info(s,j->path,j->argument,j->data);
    case Q9R_DESCRIPTOR:return rfm_descriptor(s,j->path,j->data,j->count);
    case Q9R_REMOVE:return rfm_remove(s,j->name,j->mode);
    case Q9R_MKDIR:return rfm_mkdir(s,j->name,j->permissions);
    case Q9R_SETSTAT:return j->argument==0x5139U?rfm_rename(s,j):rfm_setstat(s,j->path,j->argument,j->value);
    }
    return -225;
}
static void worker(void *ctx)
{
    struct state *s=ctx;
    for(;;) {
        s->active->result=run_job(s,s->active);s->active->done=1;
        s->config.switch_fiber(&s->worker,&s->caller);
    }
}
static int wait_for_event(void *ctx,uint64_t deadline)
{
    struct state *s=ctx;s->blocked=1;s->deadline=deadline;
    s->config.switch_fiber(&s->worker,&s->caller);
    s->blocked=0;return s->cancelled?-1:0;
}
static void pump(struct state *s)
{
    if(s->pumping) return;
    s->pumping=1;
    while(s->head) {
        s->active=s->head;
        s->config.switch_fiber(&s->caller,&s->worker);
        if(!s->active->done) break;
        struct q9a_rfm_job *j=s->head;
        s->head=j->next;if(!s->head) s->tail=0;
        s->active=0;s->cancelled=0;
    }
    s->pumping=0;
}
static void submit(void *ctx,struct q9a_rfm_job *j)
{
    struct state *s=ctx;j->next=0;j->done=0;
    if(s->tail) s->tail->next=j;else s->head=j;s->tail=j;
    if(!s->active) pump(s);
}
static void cancel_job(void *ctx,struct q9a_rfm_job *job)
{
    struct state *s=ctx;
    if(job->done) return;
    if(s->active==job) {
        s->cancelled=1;(void)failed(s);pump(s);return;
    }
    struct q9a_rfm_job **p=&s->head,*previous=0;
    while(*p && *p!=job) { previous=*p;p=&(*p)->next; }
    if(*p) { *p=job->next;if(s->tail==job) s->tail=previous;job->result=-233;job->done=1; }
}
static void poll(void *ctx)
{
    struct state *s=ctx;
    if(s->active && s->blocked && s->config.counter()>=s->deadline) pump(s);
    else if(!s->active && s->head) pump(s);
}
static int interrupt(void *ctx,uint32_t id)
{
    struct state *s=ctx;
    if(!s->driver.interrupt(s->driver.state,id)) return 0;
    if(s->active) pump(s);return 1;
}
int q9a_rfm_start(void *ctx, size_t size, const struct q9a_dwio_ops *driver,
    const struct q9a_rfm_config *config, struct q9a_rfm_ops *ops)
{
    if (size < sizeof(struct state) || !driver || driver->abi != Q9A_DWIO_ABI || !driver->begin || !driver->write || !driver->writev || !driver->read || !driver->abort || !config) return -1;
    unsigned char *p = ctx; for (size_t i = 0; i < sizeof(struct state); i++) p[i] = 0;
    struct state *s = ctx;
    /* Byte copies keep this reentrant module independent of a C runtime. */
    const unsigned char *from = (const unsigned char *)driver; p = (unsigned char *)&s->driver;
    /* stop belongs to IOMan and is outside the original transport prefix. */
    for (size_t i = 0; i < offsetof(struct q9a_dwio_ops,stop); i++) p[i] = from[i];
    from = (const unsigned char *)config; p = (unsigned char *)&s->config;
    for (size_t i = 0; i < sizeof(*config); i++) p[i] = from[i];
    if(config->switch_fiber) {
        if(!driver->set_wait || !driver->interrupt || !config->counter) return -1;
        s->worker.sp=((uintptr_t)s->stack+sizeof(s->stack))&~(uintptr_t)15;
        s->worker.saved[11]=(uintptr_t)worker;s->worker.argument=(uintptr_t)s;
        s->driver.set_wait(s->driver.state,wait_for_event,s);
    }
    ops->submit=submit;ops->cancel=cancel_job;ops->poll=poll;ops->interrupt=interrupt;
    ops->descriptor=rfm_descriptor; ops->mkdir=rfm_mkdir; ops->setstat=rfm_setstat;
    ops->abi = Q9A_RFM_ABI; ops->open = rfm_open; ops->read = rfm_read; ops->readln = rfm_readln;
    ops->remove = rfm_remove; ops->write = rfm_write; ops->info = rfm_info; ops->seek = rfm_seek; ops->status = rfm_status; ops->close = rfm_close;
    return 0;
}
