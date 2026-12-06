/* PIPEMAN backend. Requests own their bytes until completion or cancellation. */
static int is_pipe(struct state *s,uint16_t system)
{ return system && s->paths[system-1].backend==&s->pipe_backend; }
static void pipe_reference(struct state *s,uint16_t system,int delta)
{
    if(is_pipe(s,system)) (void)s->pipe.reference(s->pipe_state,s->paths[system-1].backend_path,delta);
}
static void cancel_pipe(struct state *s,struct process_paths *p)
{
    struct q9_pipe_job *j=p->pipe_pending;
    if(j) { s->pipe.cancel(s->pipe_state,j);p->pipe_pending=0;s->deps.release(j,sizeof(*j)+j->count); }
}
static Q9IOMAN_Status pipe_open(void *ctx,const char *name,Q9IOMAN_u16 mode,Q9IOMAN_u16 *path)
{
    struct state *s=ctx;(void)mode;
    unsigned n=0;while(s->pipe_name[n] && s->pipe_name[n]==name[n]) n++;
    if(s->pipe_name[n] || (name[n] && name[n]!='/')) return status(s,-215);
    if(name[n]=='/') n++;
    uint32_t handle=0;
    int result=s->pipe.open(s->pipe_state,name+n,s->opening_mode,&handle);
    if(result<0) return status(s,result);
    *path=(uint16_t)handle;return Q9IOMAN_OK;
}
static Q9IOMAN_Status pipe_close(void *ctx,Q9IOMAN_u16 path)
{ struct state *s=ctx;return status(s,s->pipe.close(s->pipe_state,path)); }
static Q9IOMAN_Status pipe_operate(void *ctx,Q9IOMAN_u16 path,Q9IOMAN_Operation op,
    Q9IOMAN_u32 count,Q9IOMAN_u32 arg1,Q9IOMAN_u32 arg2,Q9IOMAN_Result *result)
{
    struct state *s=ctx;(void)arg2;
    if(op==Q9IOMAN_OP_GET_STATUS || op==Q9IOMAN_OP_SET_STATUS) {
        if(op==Q9IOMAN_OP_GET_STATUS && (count==Q9A_SS_FD || count==Q9A_SS_FDINFO)) {
            unsigned char fd[256];uint32_t id=0;void *output=s->buffer;size_t size=arg1;
            if(count==Q9A_SS_FDINFO) {
                if(arg1!=sizeof(struct q9a_fd_info) || !s->buffer) return status(s,-225);
                id=q9a_read32(s->buffer);output=(unsigned char *)s->buffer+4;size=256;
            }
            if(size>256 || (size && !output)) return status(s,-225);
            int n=s->pipe.info(s->pipe_state,path,id,fd);
            if(!n && size) memcpy(output,fd,size);
            return status(s,n);
        }
        int n=s->pipe.status(s->pipe_state,path,count,op==Q9IOMAN_OP_SET_STATUS,s->caller->pid,arg1);
        if(n>=0) { result->value=(uint32_t)n;result->transferred=(uint32_t)n; }
        return status(s,n);
    }
    unsigned operation;
    switch(op) {
    case Q9IOMAN_OP_READ:operation=Q9P_READ;break;
    case Q9IOMAN_OP_READ_LINE:operation=Q9P_READLN;break;
    case Q9IOMAN_OP_WRITE:operation=Q9P_WRITE;break;
    case Q9IOMAN_OP_WRITE_LINE:operation=Q9P_WRITLN;break;
    default:return status(s,-208);
    }
    if(count>4096) return status(s,-225);
    struct process_paths *p=s->caller;
    struct q9_pipe_job *j=p->pipe_pending;
    if(j && (j->token!=s->token || j->path!=path || j->operation!=operation || j->count!=count)) return status(s,-250);
    if(!j) {
        j=s->deps.allocate(sizeof(*j)+count);if(!j) return status(s,-207);
        j->token=s->token;j->pid=p->pid;j->path=path;j->operation=operation;j->count=count;
        j->data=(unsigned char *)(j+1);
        if(operation>=Q9P_WRITE && count) memcpy(j->data,s->buffer,count);
        p->pipe_pending=j;s->pipe.submit(s->pipe_state,j);
    }
    if(!j->done) return status(s,Q9A_IO_AGAIN);
    int n=j->result;
    if(n>0 && operation<=Q9P_READLN) memcpy(s->buffer,j->data,(size_t)n);
    cancel_pipe(s,p);
    if(n>=0) result->transferred=(uint32_t)n;
    return status(s,n);
}
