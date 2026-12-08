/* Shell pipelines use ordinary /pipe paths and inherit only stdin/out/err. */
#define PIPE_STAGES 8U
static int pipeline_split(char *line,char *stages[PIPE_STAGES])
{
    unsigned count=1;char quote=0;stages[0]=line;
    for(char *p=line;*p;p++) {
        if(quote) { if(*p==quote) quote=0;continue; }
        if(*p=='\'' || *p=='"') { quote=*p;continue; }
        if(*p=='!' || *p=='|') {
            if(count==PIPE_STAGES) return -1;
            *p=0;stages[count++]=p+1;
        }
    }
    if(count==1) return 1;
    if(quote) return -1;
    for(unsigned i=0;i<count;i++) {
        while(*stages[i]==' ' || *stages[i]=='\t') stages[i]++;
        if(!*stages[i]) return -1;
    }
    return (int)count;
}
static int replace_path(unsigned target,int64_t source)
{
    if(source<0 || call(Q9A_I_CLOSE,target,0).value<0) return -1;
    return call(Q9A_I_DUP,(uint64_t)source,0).value==(int64_t)target?0:-1;
}
static void standard_paths(const int64_t saved[3])
{ for(unsigned i=0;i<3;i++) if(saved[i]>=0) (void)replace_path(i,saved[i]); }
static int pipeline(char *stages[PIPE_STAGES],unsigned count,int background)
{
    struct redirects redirs[PIPE_STAGES];char *names[PIPE_STAGES],*args[PIPE_STAGES];
    int64_t pipes[PIPE_STAGES-1],saved[3];uint32_t children[PIPE_STAGES];unsigned started=0;
    for(unsigned i=0;i<PIPE_STAGES-1;i++) pipes[i]=-1;
    for(unsigned i=0;i<3;i++) saved[i]=-1;
    /* Validate all stages before any redirection can create a file. */
    for(unsigned i=0;i<count;i++) {
        if(redirections(stages[i],&redirs[i])) { put("Invalid pipeline redirection.\r\n");return -1; }
        names[i]=stages[i];while(*names[i]==' ' || *names[i]=='\t') names[i]++;
        args[i]=names[i];while(*args[i] && *args[i]!=' ' && *args[i]!='\t') args[i]++;
        if(*args[i]) *args[i]++=0;
        while(*args[i]==' ' || *args[i]=='\t') args[i]++;
        if(!*names[i] || equal(names[i],"chd") || equal(names[i],"chx") || equal(names[i],"wait") ||
           equal(names[i],"kill") || equal(names[i],"exit") || equal(names[i],"help")) {
            put("Pipeline stages must be external commands.\r\n");return -1;
        }
        if(equal(names[i],"mem")) names[i]="mfree";
    }
    int error=0;
    for(unsigned i=0;i<3;i++) {
        saved[i]=call(Q9A_I_DUP,i,0).value;if(saved[i]<0) { error=1;break; }
    }
    for(unsigned i=0;!error && i+1<count;i++) {
        pipes[i]=call(Q9A_I_OPEN,(uintptr_t)"/pipe",3).value;if(pipes[i]<0) error=1;
    }
    for(unsigned i=0;!error && i<count;i++) {
        if((i && replace_path(0,pipes[i-1])) || (i+1<count && replace_path(1,pipes[i]))) { error=1;break; }
        if(redirect_paths(&redirs[i])<0) error=1;
        else {
            struct result child=fork_program_paths(names[i],args[i],3);
            if(child.value<0) error=1;else children[started++]=(uint32_t)child.value;
        }
        restore_paths(&redirs[i]);standard_paths(saved);
    }
    standard_paths(saved);
    for(unsigned i=0;i+1<count;i++) if(pipes[i]>=0) (void)call(Q9A_I_CLOSE,(uint64_t)pipes[i],0);
    for(unsigned i=0;i<3;i++) if(saved[i]>=0) (void)call(Q9A_I_CLOSE,(uint64_t)saved[i],0);
    if(error) {
        for(unsigned i=0;i<started;i++) (void)call(Q9A_SEND,children[i],Q9A_S_KILL);
        put("Cannot start pipeline.\r\n");
    }
    for(unsigned i=0;i<started;i++) {
        if(background && !error) {
            put("[");number(children[i]);put("]\r\n");
            (void)call3(Q9A_WAITID,children[i],CHILD_SIGNAL,Q9A_WT_SIGNAL);
        } else {
            struct result status;do { status=call(Q9A_WAIT,children[i],0); } while(!status.value);
            if(!error && status.value>=0 && status.extra) { put("Exit status ");number(status.extra);put("\r\n"); }
        }
    }
    return error?-1:0;
}
