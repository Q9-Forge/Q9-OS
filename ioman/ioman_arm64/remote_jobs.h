/* Queued, kernel-owned remote requests. No caller buffer survives a suspension. */
static struct q9a_rfm_job *remote_job(struct state *s,unsigned int operation,unsigned int path,
                                    const char *name,uint32_t count,uint32_t argument,uint32_t value,
                                    unsigned int mode,uint32_t permissions,uint32_t initial_size)
{
    if(count>4096) { s->error=-225;return 0; }
    struct process_paths *p=s->caller;
    if(!p) { s->error=-224;return 0; }
    struct q9a_rfm_job *j=p->pending;
    if(j) {
        if(j->token!=s->token || j->operation!=operation || j->path!=path) { s->error=-250;return 0; }
        return j;
    }
    size_t data_size=0;
    switch(operation) {
    case Q9R_READ:case Q9R_READLN:case Q9R_WRITE:case Q9R_WRITLN:
    case Q9R_INFO:case Q9R_DESCRIPTOR:data_size=count;break;
    default:break;
    }
    size_t name_size=0;
    if(name) {
        while(name_size<256 && name[name_size]) name_size++;
        if(name_size==256) { s->error=-215;return 0; }
        name_size++; /* Include the terminator in owned storage. */
    }
    j=s->deps.allocate(sizeof(*j)+data_size+name_size);
    if(!j) { s->error=-207;return 0; }
    j->data_size=data_size;j->data=data_size?(unsigned char *)(j+1):0;
    j->token=s->token;j->operation=operation;j->path=path;j->count=count;j->argument=argument;
    j->value=value;j->mode=mode;j->permissions=permissions;j->initial_size=initial_size;
    j->name_size=name_size;j->name=name_size?(char *)(j+1)+data_size:0;
    if(name_size) memcpy(j->name,name,name_size);
    if(count && (operation==Q9R_WRITE || operation==Q9R_WRITLN)) memcpy(j->data,s->buffer,count);
    p->pending=j;s->remote.submit(s->deps.remote_state,j);return j;
}
static int finish_remote(struct state *s,struct q9a_rfm_job *j,void *buffer,unsigned int count,uint32_t *value)
{
    if(!j) return s->error;
    if(!j->done) return Q9A_IO_AGAIN;
    int result=j->result;
    if(result>=0 && buffer && count) memcpy(buffer,j->data,count);
    if(result>=0 && value) *value=j->value;
    s->caller->pending=0;s->deps.release(j,sizeof(*j)+j->data_size+j->name_size);return result;
}
static void detached_close(struct state *s,unsigned int path)
{ s->deferred_closes|=1U<<path;s->remote_used[path]=2; }
static void flush_closes(struct state *s)
{
    if(!s->deferred_closes || (s->close_busy && !s->close_job.done)) return;
    struct q9a_rfm_job *j=&s->close_job;memset(j,0,sizeof(*j));
    j->operation=Q9R_CLOSE_MASK;j->value=s->deferred_closes;s->close_busy=1;
    s->deferred_closes=0;
    for(unsigned int i=0;i<32;i++) if(j->value&(1U<<i)) s->remote_used[i]=0;
    s->remote.submit(s->deps.remote_state,j);
}
static void cancel_remote(struct state *s,struct process_paths *p)
{
    struct q9a_rfm_job *j=p->pending;if(!j) return;
    s->remote.cancel(s->deps.remote_state,j);
    if(j->operation==Q9R_OPEN) {
        s->remote_used[j->path]=0;
        if(j->result==0 && j->done) detached_close(s,j->path);
    }
    p->pending=0;s->deps.release(j,sizeof(*j)+j->data_size+j->name_size);
}
static int remote_ready(void *ctx,uint32_t pid,uint64_t token)
{
    struct state *s=ctx;
    struct process_paths *p=pid && pid<=s->process_capacity?s->processes[pid-1]:0;
    return p && p->pending && p->pending->token==token?(int)p->pending->done:-1;
}
static void remote_poll(void *ctx)
{ struct state *s=ctx;if(s->remote_attached) { flush_closes(s);s->remote.poll(s->deps.remote_state); } }
static int remote_interrupt(void *ctx,uint32_t id)
{ struct state *s=ctx;return s->remote_attached?s->remote.interrupt(s->deps.remote_state,id):0; }
static int remote_path_job(struct state *s,unsigned int operation,const char *name,unsigned int mode,uint32_t permissions)
{
    struct q9a_rfm_job *j=remote_job(s,operation,0,name,0,0,0,mode,permissions,0);
    return finish_remote(s,j,0,0,0);
}
static Q9IOMAN_Status remote_open(void *ctx,const char *name,Q9IOMAN_u16 mode,Q9IOMAN_u16 *path)
{
    struct state *s=ctx;flush_closes(s);mode=(uint16_t)s->opening_mode;
    unsigned int access=(mode&3)|(mode&Q9A_MODE_EXEC?1U:0U);
    if(access&~s->remote_mode) return Q9IOMAN_E_WRONG_MODE;
    unsigned int i;
    if(s->caller->pending && s->caller->pending->operation==Q9R_OPEN) i=s->caller->pending->path;
    else { for(i=0;i<32 && s->remote_used[i];i++) { }if(i==32) return Q9IOMAN_E_NO_PATH_SLOTS; }
    struct q9a_rfm_job *j=remote_job(s,Q9R_OPEN,i,name,0,0,0,mode|(unsigned int)s->creating,s->create_permissions,s->create_size);
    if(j) s->remote_used[i]=1;
    int n=finish_remote(s,j,0,0,0);
    if(n<0) { if(n!=Q9A_IO_AGAIN && j) s->remote_used[i]=0;return status(s,n); }
    *path=(uint16_t)i;return Q9IOMAN_OK;
}
static Q9IOMAN_Status remote_close(void *ctx,Q9IOMAN_u16 path)
{
    struct state *s=ctx;
    if(s->exiting) { detached_close(s,path);return Q9IOMAN_OK; }
    struct q9a_rfm_job *j=remote_job(s,Q9R_CLOSE,path,0,0,0,0,0,0,0);
    int n=finish_remote(s,j,0,0,0);
    if(n==Q9A_IO_AGAIN || n==-250) return status(s,n);
    s->remote_used[path]=0;
    if(n==-207) detached_close(s,path);
    if(n<0) s->error=n;return Q9IOMAN_OK;
}
static Q9IOMAN_Status remote_operate(void *ctx,Q9IOMAN_u16 path,Q9IOMAN_Operation op,
    Q9IOMAN_u32 arg0,Q9IOMAN_u32 arg1,Q9IOMAN_u32 arg2,Q9IOMAN_Result *result)
{
    struct state *s=ctx;(void)arg2;unsigned int operation,count=0,argument=0;void *buffer=0;
    switch(op) {
    case Q9IOMAN_OP_READ:operation=Q9R_READ;count=arg0;buffer=s->buffer;break;
    case Q9IOMAN_OP_READ_LINE:operation=Q9R_READLN;count=arg0;buffer=s->buffer;break;
    case Q9IOMAN_OP_WRITE:operation=Q9R_WRITE;count=arg0;break;
    case Q9IOMAN_OP_WRITE_LINE:operation=Q9R_WRITLN;count=arg0;break;
    case Q9IOMAN_OP_SEEK:operation=Q9R_SEEK;argument=arg0;break;
    case Q9IOMAN_OP_SET_STATUS:operation=Q9R_SETSTAT;argument=arg0;break;
    case Q9IOMAN_OP_GET_STATUS:
        argument=arg0;operation=Q9R_STATUS;
        if(arg0==Q9A_SS_FDINFO) {
            if(arg1!=sizeof(struct q9a_fd_info) || !s->buffer) return status(s,-225);
            argument=q9a_desc_u32(s->buffer);operation=Q9R_INFO;count=256;buffer=(unsigned char *)s->buffer+4;
        } else if(arg0==Q9A_SS_FD) {
            if(arg1>256 || (arg1 && !s->buffer)) return status(s,-225);
            operation=Q9R_DESCRIPTOR;count=arg1;buffer=s->buffer;
        }
        break;
    default:return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    }
    struct q9a_rfm_job *j=remote_job(s,operation,path,0,count,argument,arg1,0,0,0);
    unsigned int copied=count;
    if(j && j->done && (operation==Q9R_READ || operation==Q9R_READLN)) copied=j->result>0?(unsigned int)j->result:0;
    uint32_t value=0;int n=finish_remote(s,j,buffer,copied,operation==Q9R_STATUS?&value:0);
    if(n>=0) { result->transferred=(uint32_t)n;result->value=value; }
    return status(s,n);
}
