/* Queued, kernel-owned remote requests. No caller buffer survives a suspension.
   Each request goes to the drive r; a process has at most one pending request. */
static struct q9a_rfm_job *remote_job(struct remote_device *r,unsigned int operation,unsigned int path,
                                    const char *name,uint32_t count,uint32_t argument,uint32_t value,
                                    unsigned int mode,uint32_t permissions,uint32_t initial_size)
{
    struct state *s=r->owner;
    if(count>4096) { s->error=-225;return 0; }
    struct process_paths *p=s->caller;
    if(!p) { s->error=-224;return 0; }
    struct q9a_rfm_job *j=p->pending;
    if(j) {
        if(j->token!=s->token || j->operation!=operation || j->path!=path || p->pending_device!=r) { s->error=-250;return 0; }
        return j;
    }
    size_t data_size=0;
    switch(operation) {
    case Q9R_READ:case Q9R_READLN:case Q9R_WRITE:case Q9R_WRITLN:
    case Q9R_INFO:case Q9R_DESCRIPTOR:data_size=count;break;
    case Q9R_STATUS:case Q9R_SETSTAT:data_size=count;break;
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
    j->owner=s->deps.owner?s->deps.owner(p->pid):0xFFFFFFFFU;
    if(name_size) memcpy(j->name,name,name_size);
    if(count && operation==Q9R_STATUS) memset(j->data,0,count);
    if(count && (operation==Q9R_WRITE || operation==Q9R_WRITLN || operation==Q9R_SETSTAT)) memcpy(j->data,s->buffer,count);
    p->pending=j;p->pending_device=r;r->ops.submit(r->manager_state,j);return j;
}
static int finish_remote(struct state *s,struct q9a_rfm_job *j,void *buffer,unsigned int count,uint32_t *value)
{
    if(!j) return s->error;
    if(!j->done) return Q9A_IO_AGAIN;
    int result=j->result;
    if(result>=0 && buffer && count) memcpy(buffer,j->data,count);
    if(result>=0 && value) *value=j->value;
    if((j->operation==Q9R_STATUS || j->operation==Q9R_SETSTAT) && j->data_size) {
        volatile unsigned char *bytes=j->data;
        for(size_t i=0;i<j->data_size;i++) bytes[i]=0;
    }
    s->caller->pending=0;s->caller->pending_device=0;
    s->deps.release(j,sizeof(*j)+j->data_size+j->name_size);return result;
}
static void detached_close(struct remote_device *r,unsigned int path)
{ r->deferred_closes|=1U<<path;r->used[path]=2; }
static void flush_closes(struct remote_device *r)
{
    if(!r->deferred_closes || (r->close_busy && !r->close_job.done)) return;
    struct q9a_rfm_job *j=&r->close_job;memset(j,0,sizeof(*j));
    j->operation=Q9R_CLOSE_MASK;j->value=r->deferred_closes;r->close_busy=1;
    r->deferred_closes=0;
    for(unsigned int i=0;i<32;i++) if(j->value&(1U<<i)) r->used[i]=0;
    r->ops.submit(r->manager_state,j);
}
static void cancel_remote(struct state *s,struct process_paths *p)
{
    struct q9a_rfm_job *j=p->pending;struct remote_device *r=p->pending_device;
    if(!j || !r) return;
    r->ops.cancel(r->manager_state,j);
    if(j->operation==Q9R_OPEN) {
        r->used[j->path]=0;
        if(j->result==0 && j->done) detached_close(r,j->path);
    }
    p->pending=0;p->pending_device=0;s->deps.release(j,sizeof(*j)+j->data_size+j->name_size);
}
/* The attached drive that owns a backend, or 0 for the console backend. */
static struct remote_device *remote_of(struct state *s,const Q9IOMAN_BackendOps *backend)
{
    for(struct remote_device *r=s->locals;r;r=r->next_local)
        if(backend==&r->backend) return r;
    for(unsigned int i=0;i<s->remote_count;i++)
        if(s->remotes[i].attached && backend==&s->remotes[i].backend) return &s->remotes[i];
    return 0;
}
/* The attached drive whose device name or alias starts the resolved path name, or 0. */
static int same_device(const char *, const char *);
static struct remote_device *remote_named(struct state *s,const char *name)
{
    for(struct remote_device *r=s->locals;r;r=r->next_local)
        if(same_device(r->name,name)) return r;
    for(unsigned int i=0;i<s->remote_count;i++)
        if(s->remotes[i].attached && same_device(s->remotes[i].name,name)) return &s->remotes[i];
    for(unsigned int i=0;i<Q9A_REMOTE_DEVICES;i++)
        if(s->aliases[i].device && same_device(s->aliases[i].name,name)) return s->aliases[i].device;
    return 0;
}
/* The path name with the drive's own device name in front: managers such as RFM accept only
   the name they were attached with. Returns 0, or -215 when the result is too long. */
static int drive_path(const struct remote_device *r,const char *name,char out[256])
{
    unsigned int used=0,i=1;
    while(name[i] && name[i]!='/' && name[i]!='@') i++;   /* keep a raw-device "@" */
    for(unsigned int k=0;r->name[k];k++) out[used++]=r->name[k];
    while(name[i]) { if(used>=255) return -215; out[used++]=name[i++]; }
    out[used]=0;return 0;
}
static int remote_ready(void *ctx,uint32_t pid,uint64_t token)
{
    struct state *s=ctx;
    struct process_paths *p=pid && pid<=s->process_capacity?s->processes[pid-1]:0;
    if(p && p->pipe_pending && p->pipe_pending->token==token) return (int)p->pipe_pending->done;
    return p && p->pending && p->pending->token==token?(int)p->pending->done:-1;
}
/* Drivers own UI policy. Only IOMan knows which process inherited a
 * terminal. Deliver a request only to the current foreground process. */
static void poll_sessions(struct state *s)
{
    struct process_paths *front[CONSOLES]={0};
    for(unsigned i=0;i<s->process_capacity;i++) {
        struct process_paths *p=s->processes[i];
        if(!p || !p->terminal || !p->paths[0]) continue;
        unsigned slot=p->terminal-1;
        if(s->paths[p->paths[0]-1].backend!=&s->consoles[slot].backend) continue;
        if(!front[slot] || front[slot]->born<p->born) front[slot]=p;
    }
    for(unsigned i=0;i<s->console_count;i++) {
        struct console_device *c=&s->consoles[i];
        if(!c->attached || !c->session) continue;
        unsigned pid=front[i]?front[i]->pid:0;
        struct q9a_session info={pid && s->deps.program?s->deps.program(pid):0,pid,c->gain,0,front[i]?front[i]->born:0};
        c->session(c->chars.state,&info);
        if(info.volume<=100 && c->gain!=info.volume) {
            c->gain=info.volume;
            if(s->sound.entry) q9a_driver_call(&s->sound,AUDIO_GAIN,i+1,c->gain);
        }
        if(info.signal==Q9A_S_QUIT && pid>1 && s->deps.send_signal)
            (void)s->deps.send_signal(pid,info.signal);
    }
}
/* Follows a chain such as script, command, command's own child. */
static struct process_paths *youngest_child(struct state *s,const struct process_paths *parent)
{
    struct process_paths *child=0;
    for(unsigned i=0;i<s->process_capacity;i++) {
        struct process_paths *p=s->processes[i];
        if(p && p->parent==parent->born && (!child || child->born<p->born)) child=p;
    }
    return child;
}
/* Interrupt and quit characters must work while nobody reads the terminal. The last reader owns
 * the terminal: the commands it started since that read run in the foreground, older children in
 * the background. A reader without children is itself the foreground program. A shell between
 * two commands is left alone, the character waits for its next read. */
static void signal_foreground(struct state *s,struct process_paths *owner,uint32_t signal)
{
    struct console_device *c=console_for_backend(s,s->paths[owner->read_path-1].backend);
    uint32_t targets[32];unsigned count=0;
    for(unsigned i=0;i<s->process_capacity && count<sizeof(targets)/sizeof(*targets);i++) {
        struct process_paths *p=s->processes[i],*next;
        if(!p || p->parent!=owner->born || p->born<owner->read_at) continue;
        while((next=youngest_child(s,p))) p=next;
        targets[count++]=p->pid;
    }
    if(!owner->forked) targets[count++]=owner->pid;
    if(!count) return;
    (void)c->binding->ops.getstat(c->manager_state,s->paths[owner->read_path-1].backend_path,Q9A_SCF_FLUSH,0,0);
    while(count) (void)s->deps.send_signal(targets[--count],signal);
}
static void poll_keyboard_signals(struct state *s)
{
    struct process_paths *owner[CONSOLES]={0};
    if(!s->deps.send_signal) return;
    for(unsigned i=0;i<s->process_capacity;i++) {
        struct process_paths *p=s->processes[i];
        if(!p || !p->read_at || !s->references[p->read_path]) continue;
        struct console_device *c=console_for_backend(s,s->paths[p->read_path-1].backend);
        if(!c) continue;
        unsigned slot=(unsigned)(c-s->consoles);
        if(!owner[slot] || owner[slot]->read_at<p->read_at) owner[slot]=p;
    }
    /* A waiting reader sees the character itself. */
    for(unsigned i=1;i<=PATHS;i++) if(s->reader[i]) {
        struct console_device *c=console_for_backend(s,s->paths[i-1].backend);
        if(c) owner[c-s->consoles]=0;
    }
    for(unsigned i=0;i<CONSOLES;i++) if(owner[i]) {
        struct console_device *c=&s->consoles[i];
        int signal=c->binding->ops.getstat(c->manager_state,
            s->paths[owner[i]->read_path-1].backend_path,Q9A_SCF_SIGNAL,0,0);
        if(signal>0) signal_foreground(s,owner[i],(uint32_t)signal);
    }
}
static void remote_poll(void *ctx)
{
    struct state *s=ctx;
    if(s->sound.entry) q9a_driver_call(&s->sound,Q9D_POLL,0,0);
    /* Service keyboard shortcuts even if no process has a pending read. */
    if(s->console_count && s->consoles[0].chars.control)
        s->consoles[0].chars.control(s->consoles[0].chars.state,Q9A_CONSOLE_POLL);
    if(s->console_count && s->consoles[0].session) poll_sessions(s);
    poll_keyboard_signals(s);
    if(s->pipe_attached) {
        s->pipe.poll(s->pipe_state);
        uint32_t pid,signal;
        while(s->pipe.notification(s->pipe_state,&pid,&signal))
            if(s->deps.send_signal) (void)s->deps.send_signal(pid,signal);
    }
    for(struct remote_device *r=s->locals;r;r=r->next_local) {
        flush_closes(r);
        r->ops.poll(r->manager_state);
    }
    for(unsigned int i=0;i<s->remote_count;i++) {
        struct remote_device *r=&s->remotes[i];
        if(r->attached) { flush_closes(r);r->ops.poll(r->manager_state); }
    }
}
/* An interrupt may belong to any attached drive; it is handled if one of them claims it. */
static int remote_interrupt(void *ctx,uint32_t id)
{
    struct state *s=ctx;int handled=0;
    for(struct remote_device *r=s->locals;r;r=r->next_local)
        if(r->ops.interrupt(r->manager_state,id)) handled=1;
    for(unsigned int i=0;i<s->remote_count;i++) {
        struct remote_device *r=&s->remotes[i];
        if(r->attached && r->ops.interrupt(r->manager_state,id)) handled=1;
    }
    return handled;
}
static int remote_path_job(struct remote_device *r,unsigned int operation,const char *name,unsigned int mode,uint32_t permissions)
{
    char own[256];
    if(drive_path(r,name,own)) return -215;
    struct q9a_rfm_job *j=remote_job(r,operation,0,own,0,0,0,mode,permissions,0);
    return finish_remote(r->owner,j,0,0,0);
}
static Q9IOMAN_Status remote_open(void *ctx,const char *name,Q9IOMAN_u16 mode,Q9IOMAN_u16 *path)
{
    struct remote_device *r=ctx;struct state *s=r->owner;char own[256];
    if(drive_path(r,name,own)) return status(s,-215);
    flush_closes(r);mode=(uint16_t)s->opening_mode;
    unsigned int access=(mode&3)|(mode&Q9A_MODE_EXEC?1U:0U);
    if(access&~r->mode) return Q9IOMAN_E_WRONG_MODE;
    unsigned int i;
    if(s->caller->pending && s->caller->pending->operation==Q9R_OPEN && s->caller->pending_device==r)
        i=s->caller->pending->path;
    else { for(i=0;i<32 && r->used[i];i++) { }if(i==32) return Q9IOMAN_E_NO_PATH_SLOTS; }
    struct q9a_rfm_job *j=remote_job(r,Q9R_OPEN,i,own,0,0,0,mode|(unsigned int)s->creating,s->create_permissions,s->create_size);
    if(j) r->used[i]=1;
    int n=finish_remote(s,j,0,0,0);
    if(n<0) { if(n!=Q9A_IO_AGAIN && j) r->used[i]=0;return status(s,n); }
    *path=(uint16_t)i;return Q9IOMAN_OK;
}
static Q9IOMAN_Status remote_close(void *ctx,Q9IOMAN_u16 path)
{
    struct remote_device *r=ctx;struct state *s=r->owner;
    if(s->exiting) { detached_close(r,path);return Q9IOMAN_OK; }
    struct q9a_rfm_job *j=remote_job(r,Q9R_CLOSE,path,0,0,0,0,0,0,0);
    int n=finish_remote(s,j,0,0,0);
    if(n==Q9A_IO_AGAIN || n==-250) return status(s,n);
    r->used[path]=0;
    if(n==-207) detached_close(r,path);
    if(n<0) s->error=n;return Q9IOMAN_OK;
}
static Q9IOMAN_Status remote_operate(void *ctx,Q9IOMAN_u16 path,Q9IOMAN_Operation op,
    Q9IOMAN_u32 arg0,Q9IOMAN_u32 arg1,Q9IOMAN_u32 arg2,Q9IOMAN_Result *result)
{
    struct remote_device *r=ctx;struct state *s=r->owner;
    (void)arg2;unsigned int operation,count=0,argument=0;void *buffer=0;
    switch(op) {
    case Q9IOMAN_OP_READ:operation=Q9R_READ;count=arg0;buffer=s->buffer;break;
    case Q9IOMAN_OP_READ_LINE:operation=Q9R_READLN;count=arg0;buffer=s->buffer;break;
    case Q9IOMAN_OP_WRITE:operation=Q9R_WRITE;count=arg0;break;
    case Q9IOMAN_OP_WRITE_LINE:operation=Q9R_WRITLN;count=arg0;break;
    case Q9IOMAN_OP_SEEK:operation=Q9R_SEEK;argument=arg0;break;
    case Q9IOMAN_OP_SET_STATUS:
        operation=Q9R_SETSTAT;argument=arg0;
        if(arg0==Q9A_SS_RENAME) {
            if(arg1!=sizeof(struct q9a_rename) || !s->buffer) return status(s,-225);
            count=arg1;
        }
        break;
    case Q9IOMAN_OP_GET_STATUS:
        argument=arg0;operation=Q9R_STATUS;
        if(arg0==Q9A_SS_FDINFO) {
            if(arg1!=sizeof(struct q9a_fd_info) || !s->buffer) return status(s,-225);
            argument=q9a_read32(s->buffer);operation=Q9R_INFO;count=256;buffer=(unsigned char *)s->buffer+4;
        } else if(arg0==Q9A_SS_FD) {
            if(arg1>256 || (arg1 && !s->buffer)) return status(s,-225);
            operation=Q9R_DESCRIPTOR;count=arg1;buffer=s->buffer;
        }
        break;
    default:return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    }
    if((operation==Q9R_STATUS || operation==Q9R_SETSTAT) && Q9A_SS_BUFFERED(argument)) {
        if(!arg1 || arg1>Q9A_SS_BUFFER_MAX || !s->buffer) return status(s,-225);
        count=arg1;
        if(operation==Q9R_STATUS) buffer=s->buffer;
    }
    struct q9a_rfm_job *j=remote_job(r,operation,path,0,count,argument,arg1,0,0,0);
    unsigned int copied=count;
    if(j && j->done && (operation==Q9R_READ || operation==Q9R_READLN)) copied=j->result>0?(unsigned int)j->result:0;
    uint32_t value=0;int n=finish_remote(s,j,buffer,copied,operation==Q9R_STATUS?&value:0);
    if(n>=0) { result->transferred=(uint32_t)n;result->value=value; }
    return status(s,n);
}
