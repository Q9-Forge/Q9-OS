/* PIPEMAN FIFO and lifetime logic, independent of CPU, kernel and IOMan layouts. */
#include "../../../include/q9errno.h"
#include "pipe.h"
#include "../../../include/q9directory.h"
#include "ring.h"
struct fifo {
    struct fifo *next;
    uint32_t head,tail,count,id;
    char name[Q9_PIPE_NAME+1];
    unsigned char data[];
};
struct endpoint {
    struct fifo *pipe;
    unsigned char *directory;uint32_t directory_size,directory_offset;
    uint32_t references,mode,signal_pid,signal,notify;
};
struct manager {
    struct q9_pipe_services services;
    uint32_t capacity,next_id;
    struct fifo *pipes;
    struct q9_pipe_job *jobs;
    struct endpoint paths[Q9_PIPE_PATHS];
};
_Static_assert(sizeof(struct manager)<=Q9_PIPE_STATE_SIZE,"PIPEMAN state capacity");
static void zero(void *p,size_t n) { unsigned char *b=p;while(n--) *b++=0; }
static int same(const char *a,const char *b)
{ while(*a && *a==*b) { a++;b++; }return *a==*b; }
static int name_copy(char out[Q9_PIPE_NAME+1],const char *in)
{
    unsigned i;
    for(i=0;in[i];i++) {
        unsigned char c=(unsigned char)in[i];
        if(i==Q9_PIPE_NAME || c<=32 || c>=127 || c=='/' || c=='\\') return -215;
        out[i]=(char)(c>='A'&&c<='Z'?c+'a'-'A':c);
    }
    out[i]=0;return 0;
}
static struct endpoint *endpoint(struct manager *m,uint32_t path)
{ return path<Q9_PIPE_PATHS && m->paths[path].references?&m->paths[path]:0; }
static void drop(struct manager *m,struct fifo *p)
{
    struct fifo **previous=&m->pipes;
    while(*previous && *previous!=p) previous=&(*previous)->next;
    if(*previous) { *previous=p->next;m->services.release(p,sizeof(*p)+m->capacity); }
}
static uint32_t users(struct manager *m,struct fifo *p,uint32_t mode)
{
    uint32_t count=0;
    for(unsigned i=0;i<Q9_PIPE_PATHS;i++)
        if(m->paths[i].pipe==p && (m->paths[i].mode&mode)) count+=m->paths[i].references;
    return count;
}
/* Read/write paths are usable from both sides, as with OS-9 /pipe. A user
   blocked reading cannot be the writer that satisfies another waiting reader. */
static uint32_t possible(struct manager *m,struct fifo *p,uint32_t mode)
{
    uint32_t count=users(m,p,mode);
    for(struct q9_pipe_job *j=m->jobs;j;j=j->next) {
        struct endpoint *e=endpoint(m,j->path);
        int opposite=mode==2?j->operation<=Q9P_READLN:j->operation>=Q9P_WRITE;
        if(!j->done && j->waiting && e && e->pipe==p && (e->mode&mode) && opposite && count) count--;
    }
    return count;
}
static void complete(struct q9_pipe_job *j,int result)
{ j->result=result;j->done=1;j->waiting=0; }
static int process(struct manager *m,struct q9_pipe_job *j)
{
    if(j->done) return 0;
    struct endpoint *e=endpoint(m,j->path);
    if(!e) { complete(j,-201);return 1; }
    if(e->mode&0x80U) {
        if(j->operation>Q9P_READLN) { complete(j,-Q9_ERR_BMODE);return 1; }
        uint32_t n=e->directory_size-e->directory_offset;
        if(n>j->count) n=j->count;
        for(uint32_t i=0;i<n;i++) j->data[i]=e->directory[e->directory_offset+i];
        e->directory_offset+=n;complete(j,n?(int)n:j->count?-211:0);return 1;
    }
    struct fifo *p=e->pipe;
    int reading=j->operation<=Q9P_READLN,line=j->operation==Q9P_READLN || j->operation==Q9P_WRITLN;
    if(!(e->mode&(reading?1U:2U))) { complete(j,-Q9_ERR_BMODE);return 1; }
    uint32_t before=j->progress;
    j->waiting=0;
    while(j->progress<j->count && (reading?p->count!=0:p->count<m->capacity)) {
        unsigned char c;
        if(reading) {
            c=p->data[p->head];p->head=q9_pipe_next(p->head,m->capacity);p->count--;
            j->data[j->progress++]=c;
        } else {
            c=j->data[j->progress++];p->data[p->tail]=c;
            p->tail=q9_pipe_next(p->tail,m->capacity);p->count++;
        }
        if(line && c=='\r') { complete(j,(int)j->progress);break; }
    }
    if(!j->done && (j->progress==j->count || (reading && !line && j->progress))) complete(j,(int)j->progress);
    if(!j->done) {
        j->waiting=1;
        if(reading && !possible(m,p,2)) complete(j,j->progress?(int)j->progress:-211);
        /* Named pipes wait for future readers, even with no open reader yet. */
        else if(!reading && !p->name[0] && !possible(m,p,1)) complete(j,-245);
    }
    return j->done || j->progress!=before;
}
static void poll(void *ctx)
{
    struct manager *m=ctx;int changed;
    do {
        changed=0;
        for(struct q9_pipe_job *j=m->jobs;j;j=j->next) if(!j->done) changed|=process(m,j);
    } while(changed);
    for(unsigned i=0;i<Q9_PIPE_PATHS;i++) {
        struct endpoint *e=&m->paths[i];
        if(e->references && e->pipe && e->signal_pid && e->pipe->count) e->notify=1;
    }
}
static int open_pipe(void *ctx,const char *text,uint32_t mode,uint32_t *path)
{
    struct manager *m=ctx;char name[Q9_PIPE_NAME+1]={0};
    int error=name_copy(name,text);if(error) return error;
    if(!mode || (mode&~3U && (mode!=0x81U || name[0]))) return -Q9_ERR_BMODE;
    unsigned i;for(i=0;i<Q9_PIPE_PATHS && m->paths[i].references;i++) { }
    if(i==Q9_PIPE_PATHS) return -200;
    if(mode==0x81U) {
        uint32_t count=0;for(struct fifo *f=m->pipes;f;f=f->next) if(f->name[0]) count++;
        if(count>UINT32_MAX/32) return -207;
        struct endpoint *e=&m->paths[i];zero(e,sizeof(*e));
        if(count) {
            e->directory=m->services.allocate((size_t)count*32);if(!e->directory) return -207;
            zero(e->directory,(size_t)count*32);uint32_t at=0;
            for(struct fifo *f=m->pipes;f;f=f->next) if(f->name[0]) {
                unsigned char *record=e->directory+at++*32;unsigned n=0;
                while(f->name[n]) ++n;
                q9_directory_record(record,f->name,n,f->id);
            }
        }
        e->directory_size=count*32;e->mode=mode;e->references=1;*path=i;return 0;
    }
    struct fifo *p=0;
    if(name[0]) for(p=m->pipes;p && !same(p->name,name);p=p->next) { }
    if(!p) {
        p=m->services.allocate(sizeof(*p)+m->capacity);if(!p) return -207;
        zero(p,sizeof(*p));
        do {
            if(++m->next_id>0xffffffU) m->next_id=1;
            struct fifo *used;for(used=m->pipes;used && used->id!=m->next_id;used=used->next) { }
            if(!used) break;
        } while(1);
        p->id=m->next_id;
        for(unsigned n=0;n<=Q9_PIPE_NAME;n++) p->name[n]=name[n];
        p->next=m->pipes;m->pipes=p;
    }
    struct endpoint *e=&m->paths[i];zero(e,sizeof(*e));e->pipe=p;e->mode=mode;e->references=1;
    *path=i;poll(ctx);return 0;
}
static int reference(void *ctx,uint32_t path,int delta)
{
    struct manager *m=ctx;struct endpoint *e=endpoint(m,path);
    if(!e || (delta!=1 && delta!=-1) || (delta<0 && e->references==1) || (delta>0 && e->references==UINT32_MAX)) return -225;
    if(delta>0) e->references++;else e->references--;
    poll(ctx);return 0;
}
static int close_pipe(void *ctx,uint32_t path)
{
    struct manager *m=ctx;struct endpoint *e=endpoint(m,path);
    if(!e || e->references!=1) return -201;
    if(e->mode&0x80U) {
        if(e->directory) m->services.release(e->directory,e->directory_size);
        zero(e,sizeof(*e));return 0;
    }
    struct fifo *p=e->pipe;zero(e,sizeof(*e));
    if(!users(m,p,3) && (!p->name[0] || !p->count)) drop(m,p);
    poll(ctx);return 0;
}
static int remove_pipe(void *ctx,const char *text)
{
    struct manager *m=ctx;char name[Q9_PIPE_NAME+1]={0};int error=name_copy(name,text);
    if(error || !name[0]) return error?error:-Q9_ERR_BMODE;
    struct fifo *p;for(p=m->pipes;p && !same(p->name,name);p=p->next) { }
    if(!p) return -216;
    if(users(m,p,3)) return -250;
    drop(m,p);return 0;
}
static void submit(void *ctx,struct q9_pipe_job *job)
{
    struct manager *m=ctx;
    job->progress=job->waiting=job->done=0;job->result=0;job->next=0;
    struct q9_pipe_job **tail=&m->jobs;while(*tail) tail=&(*tail)->next;*tail=job;
    poll(ctx);
}
static void cancel(void *ctx,struct q9_pipe_job *job)
{
    struct manager *m=ctx;struct q9_pipe_job **previous=&m->jobs;
    while(*previous && *previous!=job) previous=&(*previous)->next;
    if(*previous) *previous=job->next;
    poll(ctx);
}
int q9_pipe_users(void *ctx, uint32_t path, uint32_t count)
{
    struct manager *m=ctx;struct endpoint *e=endpoint(m,path);
    if(!e || !count) return -201;
    e->references=count;
    return 0;
}
int q9_pipe_try(void *ctx, struct q9_pipe_job *job)
{
    submit(ctx,job);
    cancel(ctx,job);
    return job->done ? job->result : Q9_PIPE_AGAIN;
}

/* A manager whose last binding is being released cannot retain named
 * data. Leave other devices' live endpoints and allocations untouched. */
void q9_pipe_discard_unused(void *ctx)
{
    struct manager *m=ctx;
    for(struct fifo *p=m->pipes,*next;p;p=next) {
        next=p->next;
        if(!users(m,p,3)) drop(m,p);
    }
}

/* SS_Ready=1, SS_Size=2, SS_EOF=6; SS_SSig=26 and SS_Relea=27. */
static int status(void *ctx,uint32_t path,uint32_t code,uint32_t set,uint32_t pid,uint32_t value)
{
    struct manager *m=ctx;struct endpoint *e=endpoint(m,path);if(!e) return -201;
    if(e->mode&0x80U) {
        uint32_t left=e->directory_size-e->directory_offset;
        if(!set && code==1) return left?(int)left:-246;
        if(!set && code==2) return (int)e->directory_size;
        if(!set && code==6) return left?0:-211;
        return -208;
    }
    if(set) {
        if(code==26) { if(!value) return -225;e->signal_pid=pid;e->signal=value;poll(ctx);return 0; }
        if(code==27) { if(e->signal_pid && e->signal_pid!=pid) return -164;e->signal_pid=e->signal=e->notify=0;return 0; }
        if(code==2) {
            if(!value) { e->pipe->head=e->pipe->tail=e->pipe->count=0;poll(ctx); }
            return 0;
        }
        return -208;
    }
    if(code==1) return e->pipe->count?(int)e->pipe->count:-246;
    if(code==2) return (int)m->capacity;
    if(code==6) return !e->pipe->count && possible(m,e->pipe,2)<=(e->mode&2U?1U:0U)?-211:0;
    return -208;
}
static int notification(void *ctx,uint32_t *pid,uint32_t *signal)
{
    struct manager *m=ctx;
    for(unsigned i=0;i<Q9_PIPE_PATHS;i++) if(m->paths[i].notify) {
        struct endpoint *e=&m->paths[i];*pid=e->signal_pid;*signal=e->signal;
        e->signal_pid=e->signal=e->notify=0;return 1;
    }
    return 0;
}
static void exit_pipe(void *ctx,uint32_t pid)
{
    struct manager *m=ctx;
    for(unsigned i=0;i<Q9_PIPE_PATHS;i++) if(m->paths[i].signal_pid==pid)
        m->paths[i].signal_pid=m->paths[i].signal=m->paths[i].notify=0;
}
static int info(void *ctx,uint32_t path,uint32_t id,unsigned char fd[256])
{
    struct manager *m=ctx;struct endpoint *e=endpoint(m,path);if(!e) return -201;
    struct fifo *p=e->pipe;
    if(id) { for(p=m->pipes;p && p->id!=id;p=p->next) { }if(!p) return -216; }
    zero(fd,256);fd[0]=p?0x3f:0xbf;
    uint32_t size=p?p->count:e->directory_size;
    fd[9]=(unsigned char)(size>>24);fd[10]=(unsigned char)(size>>16);
    fd[11]=(unsigned char)(size>>8);fd[12]=(unsigned char)size;
    return 0;
}
int q9_pipe_init(void *ctx,size_t size,uint32_t capacity,const struct q9_pipe_services *services,struct q9_pipe_ops *ops)
{
    int want_discard=(capacity&Q9_PIPE_WANT_DISCARD)!=0;
    capacity&=~Q9_PIPE_WANT_DISCARD;
    if(!ctx || size<sizeof(struct manager) || !services || !services->allocate || !services->release ||
       capacity<64 || capacity>65536 || !ops) return -225;
    struct manager *m=ctx;zero(m,sizeof(*m));m->services=*services;m->capacity=capacity;
    ops->abi=Q9_PIPE_ABI;ops->open=open_pipe;ops->reference=reference;ops->close=close_pipe;
    ops->remove=remove_pipe;ops->submit=submit;ops->cancel=cancel;ops->poll=poll;
    ops->status=status;ops->notification=notification;ops->exit=exit_pipe;ops->info=info;
    if(want_discard) ops->discard_unused=q9_pipe_discard_unused;
    return 0;
}
