/* Host checks for FIFO lifetime, blocked jobs and cancellation, with ASan/UBSan. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "../pipe_common/pipe.h"
static size_t bytes,allocations;
static void *allocate(size_t n)
{ size_t *p=calloc(1,n+sizeof(size_t));if(!p) return 0;*p=n;bytes+=n;allocations++;return p+1; }
static void release(void *v,size_t n)
{ size_t *p=(size_t *)v-1;assert(*p==n);bytes-=n;allocations--;free(p); }
static struct q9_pipe_job job(uint32_t path,uint32_t op,unsigned char *data,uint32_t count)
{ struct q9_pipe_job j={0};j.path=path;j.operation=op;j.data=data;j.count=count;j.pid=1;return j; }
int main(void)
{
    void *state=calloc(1,Q9_PIPE_STATE_SIZE);struct q9_pipe_services services={allocate,release};struct q9_pipe_ops ops;
    assert(q9_pipe_init(state,Q9_PIPE_STATE_SIZE,64,&services,&ops)==0);
    uint32_t path,reader;unsigned char input[128],output[128];
    for(unsigned i=0;i<128;i++) input[i]=(unsigned char)i;
    assert(!ops.open(state,"",3,&path) && !ops.reference(state,path,1));
    struct q9_pipe_job write=job(path,Q9P_WRITE,input,128);ops.submit(state,&write);
    assert(!write.done && write.progress==64);
    struct q9_pipe_job read=job(path,Q9P_READ,output,128);ops.submit(state,&read);
    assert(read.done && read.result==64 && write.done && write.result==128);
    ops.cancel(state,&read);
    read=job(path,Q9P_READ,output+64,64);ops.submit(state,&read);
    assert(read.done && read.result==64 && !memcmp(input,output,128));
    ops.cancel(state,&write);ops.cancel(state,&read);
    assert(!ops.reference(state,path,-1));
    read=job(path,Q9P_READ,output,1);ops.submit(state,&read);assert(read.result==-211);
    ops.cancel(state,&read);assert(!ops.close(state,path));assert(!bytes && !allocations);
    assert(!ops.open(state,"",3,&path));
    write=job(path,Q9P_WRITE,input,8);ops.submit(state,&write);assert(write.result==8);
    assert(ops.status(state,path,6,0,1,0)==0 && ops.status(state,path,2,1,1,99)==0);
    assert(ops.status(state,path,1,0,1,0)==8 && ops.status(state,path,2,0,1,0)==64);
    assert(ops.status(state,path,2,1,1,0)==0 && ops.status(state,path,1,0,1,0)==-246);
    assert(ops.status(state,path,6,0,1,0)==-211);
    ops.cancel(state,&write);assert(!ops.close(state,path) && !bytes && !allocations);
    assert(!ops.open(state,"Case",2,&path));
    write=job(path,Q9P_WRITE,input,128);ops.submit(state,&write);
    assert(!write.done && write.progress==64); /* named pipe waits for future reader */
    ops.cancel(state,&write);assert(!ops.close(state,path) && bytes);
    assert(!ops.open(state,"case",1,&reader));
    read=job(reader,Q9P_READ,output,128);ops.submit(state,&read);
    assert(read.result==64 && !memcmp(input,output,64));ops.cancel(state,&read);
    assert(!ops.close(state,reader) && !bytes && !allocations);
    assert(!ops.open(state,"cancel",3,&path));
    unsigned char *temporary=malloc(32);
    read=job(path,Q9P_READLN,temporary,32);assert(!ops.reference(state,path,1));
    ops.submit(state,&read);assert(!read.done);ops.cancel(state,&read);free(temporary);
    write=job(path,Q9P_WRITE,input,32);ops.submit(state,&write);assert(write.result==32);
    ops.cancel(state,&write);assert(!ops.reference(state,path,-1) && !ops.close(state,path));
    assert(ops.remove(state,"cancel")==0 && !bytes && !allocations);
    assert(!ops.open(state,"",3,&path));
    assert(!ops.status(state,path,26,1,123,200));
    write=job(path,Q9P_WRITE,input,1);ops.submit(state,&write);assert(write.result==1);
    uint32_t pid,signal;assert(ops.notification(state,&pid,&signal)==1 && pid==123 && signal==200);
    assert(!ops.notification(state,&pid,&signal));ops.cancel(state,&write);assert(!ops.close(state,path));
    assert(!bytes && !allocations);
    assert(ops.open(state,"abcdefghijklmnopqrstuvwxyz123",3,&path)==-215);
    assert(ops.open(state,"bad/name",3,&path)==-215);
    assert(ops.open(state,"name",0x81,&path)==-203);
    assert(!ops.open(state,"retry",3,&path));
    assert(!ops.reference(state,path,1));
    read=job(path,Q9P_READ,output,1);
    assert(q9_pipe_try(state,&read)==Q9_PIPE_AGAIN);
    q9_pipe_discard_unused(state);
    write=job(path,Q9P_WRITE,input,32);
    assert(q9_pipe_try(state,&write)==32 && !read.done);
    assert(q9_pipe_try(state,&read)==1 && output[0]==input[0]);
    assert(!ops.reference(state,path,-1) && !ops.close(state,path) && bytes);
    /* A path shared by two processes (a shell and the child it started with the pipe as its
     * input): the reader waits while the other image is still open; when the I/O manager has
     * only lowered its image count (Q9_PD_LAST_CLOSE), the next request with the new count
     * sees end of file. */
    {
        uint32_t shared;unsigned char byte;
        assert(!ops.open(state,"",3,&shared) && !q9_pipe_users(state,shared,2));
        struct q9_pipe_job wait=job(shared,Q9P_READ,&byte,1);
        assert(q9_pipe_try(state,&wait)==Q9_PIPE_AGAIN);
        assert(!q9_pipe_users(state,shared,1));
        wait=job(shared,Q9P_READ,&byte,1);
        assert(q9_pipe_try(state,&wait)==-211);
        assert(q9_pipe_users(state,shared,0)==-201 && q9_pipe_users(state,Q9_PIPE_PATHS,1)==-201);
        assert(!ops.close(state,shared));
    }
    q9_pipe_discard_unused(state);
    assert(!bytes && !allocations);
    free(state);return 0;
}
