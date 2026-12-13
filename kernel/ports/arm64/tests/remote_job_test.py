#!/usr/bin/env python3
"""Measure pending-job storage and check ownership on completion/cancellation, per remote drive."""
import os
import subprocess
from pathlib import Path

root = Path(__file__).resolve().parents[1]
repo = root.parents[2]
out = root/'build/remote-job-test'
out.mkdir(parents=True, exist_ok=True)
source = out/'check.c'
source.write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ioman/native/ioman.c"
static void *live;
static size_t live_size, requested;
static unsigned int submissions, cancellations, allocations;
static int fail;
static void *allocate(size_t size) {
    requested=size;
    if(fail) return 0;
    assert(!live);allocations++;
    live=calloc(1,size);assert(live);live_size=size;return live;
}
static void release(void *p,size_t size) {
    assert(p==live && size==live_size);free(p);live=0;live_size=0;
}
static void *submitted_to;
static void submit(void *ctx,struct q9a_rfm_job *j) {
    assert(j==live && !j->done);submissions++;submitted_to=ctx;
}
static void cancel(void *ctx,struct q9a_rfm_job *j) {
    (void)ctx;assert(j==live);j->done=1;j->result=-233;cancellations++;
}
int main(void) {
    struct state s={0};struct process_paths p={0};
    s.caller=&p;s.token=7;s.deps.allocate=allocate;s.deps.release=release;
    static unsigned char drive_state[2];
    s.remote_count=2;
    for(unsigned int d=0;d<2;d++) {
        struct remote_device *drive=&s.remotes[d];
        drive->owner=&s;drive->attached=1;drive->manager_state=&drive_state[d];
        drive->ops.submit=submit;drive->ops.cancel=cancel;
    }
    strcpy(s.remotes[0].name,"/dd");strcpy(s.remotes[1].name,"/h0");
    strcpy(s.aliases[0].name,"/h1");s.aliases[0].device=&s.remotes[0];
    struct remote_device *r=&s.remotes[0];
    /* Names and aliases select the drive; requests carry the drive's own device name. */
    char own[256];
    assert(remote_named(&s,"/h1/x")==r && remote_named(&s,"/dd")==r && remote_named(&s,"/h0/y")==&s.remotes[1]);
    assert(!remote_named(&s,"/h2/x") && !remote_named(&s,"/h10"));
    assert(!drive_path(r,"/h1/CMDS/x",own) && !strcmp(own,"/dd/CMDS/x"));
    assert(!drive_path(r,"/h1",own) && !strcmp(own,"/dd"));
    assert(remote_of(&s,&s.remotes[1].backend)==&s.remotes[1] && !remote_of(&s,&s.consoles[0].backend));
    /* A request goes to the state block of its own drive and is remembered with it. */
    assert(remote_job(&s.remotes[1],Q9R_SEEK,3,0,0,0,0,0,0,0) && submitted_to==&drive_state[1]);
    assert(p.pending_device==&s.remotes[1]);
    assert(!remote_job(r,Q9R_SEEK,3,0,0,0,0,0,0,0) && s.error==-250);
    cancel_remote(&s,&p);assert(!live && !p.pending && !p.pending_device);
    unsigned char input[4096],output[4096];memset(input,0x5a,sizeof(input));s.buffer=input;
    const unsigned int controls[]={Q9R_OPEN,Q9R_CLOSE,Q9R_SEEK,Q9R_STATUS,Q9R_REMOVE,Q9R_MKDIR,Q9R_SETSTAT};
    for(unsigned int i=0;i<sizeof(controls)/sizeof(*controls);i++) {
        int named=controls[i]==Q9R_OPEN || controls[i]==Q9R_REMOVE || controls[i]==Q9R_MKDIR;
        char name[]="/dd/example";
        struct q9a_rfm_job *j=remote_job(r,controls[i],2,named?name:0,0,0,0,0,0,0);
        assert(j && requested==sizeof(*j)+(named?sizeof(name):0) && !j->data && !j->data_size);
        assert(j->name_size==(named?sizeof(name):0));
        if(named) {
            name[1]='X';assert(!strcmp(j->name,"/dd/example"));
            assert(j->name==(char *)(j+1));
        } else assert(!j->name);
        unsigned int before=allocations;
        assert(remote_job(r,controls[i],2,0,0,0,0,0,0,0)==j && allocations==before);
        assert(finish_remote(&s,j,0,0,0)==Q9A_IO_AGAIN && live);
        j->done=1;j->result=0;assert(!finish_remote(&s,j,0,0,0) && !live && !p.pending);
    }
    const unsigned int ops[]={Q9R_READ,Q9R_READLN,Q9R_WRITE,Q9R_WRITLN,Q9R_INFO,Q9R_DESCRIPTOR};
    const unsigned int sizes[]={0,1,256,4096};
    for(unsigned int i=0;i<sizeof(ops)/sizeof(*ops);i++) {
        for(unsigned int k=0;k<sizeof(sizes)/sizeof(*sizes);k++) {
            unsigned int n=sizes[k];
            if((ops[i]==Q9R_INFO && n!=256) || (ops[i]==Q9R_DESCRIPTOR && n>256)) continue;
            struct q9a_rfm_job *j=remote_job(r,ops[i],2,0,n,0,0,0,0,0);
            assert(j && live_size==sizeof(*j)+n && j->data_size==n && !j->name && !j->name_size);
            assert(j->data==(n?(unsigned char *)(j+1):0));
            if(n && (ops[i]==Q9R_WRITE || ops[i]==Q9R_WRITLN)) {
                input[0]=0;assert(j->data[0]==0x5a);input[0]=0x5a;
            }
            if(n) memset(j->data,0x67,n);
            memset(output,0x11,sizeof(output));j->done=1;j->result=(int)n;
            assert(finish_remote(&s,j,output,n,0)==(int)n && !live && !p.pending);
            for(unsigned int b=0;b<n;b++) assert(output[b]==0x67);
            if(n<sizeof(output)) assert(output[n]==0x11);
        }
    }
    /* A short read must not overwrite the rest of the caller's buffer. */
    Q9IOMAN_Result result={0};s.buffer=output;memset(output,0x11,sizeof(output));
    assert(remote_operate(r,2,Q9IOMAN_OP_READ,4096,0,0,&result)!=Q9IOMAN_OK);
    assert(s.error==Q9A_IO_AGAIN && p.pending && p.pending->data_size==4096);
    memset(p.pending->data,0x67,7);p.pending->done=1;p.pending->result=7;
    assert(remote_operate(r,2,Q9IOMAN_OP_READ,4096,0,0,&result)==Q9IOMAN_OK);
    assert(result.transferred==7 && output[6]==0x67 && output[7]==0x11 && !live);
    s.buffer=input;
    /* Cancellation releases the same sized block for both queued and completed jobs. */
    for(unsigned int n=0;n<=4096;n+=4096) {
        assert(remote_job(r,Q9R_WRITE,2,0,n,0,0,0,0,0));
        cancel_remote(&s,&p);assert(!live && !p.pending);
    }
    assert(cancellations==3);   /* two here, one in the per-drive check above */
    /* Path boundaries include the terminator; overlong input allocates nothing. */
    char longest[257];memset(longest,'a',sizeof(longest));longest[255]=0;
    struct q9a_rfm_job *j=remote_job(r,Q9R_REMOVE,2,longest,0,0,0,0,0,0);
    assert(j && j->name_size==256 && live_size==sizeof(*j)+256 && !strcmp(j->name,longest));
    cancel_remote(&s,&p);assert(!live && !p.pending);
    unsigned int before=submissions;
    longest[255]='a';longest[256]=0;
    assert(!remote_job(r,Q9R_REMOVE,2,longest,0,0,0,0,0,0));
    assert(s.error==-215 && !live && !p.pending && submissions==before);
    fail=1;assert(!remote_job(r,Q9R_READ,2,0,4096,0,0,0,0,0));
    assert(s.error==-207 && !p.pending && !live && submissions==before);
    assert(!remote_job(r,Q9R_OPEN,2,"/dd/example",0,0,0,0,0,0));
    assert(s.error==-207 && !p.pending && !live && submissions==before);
    fail=0;assert(!remote_job(r,Q9R_READ,2,0,4097,0,0,0,0,0));
    assert(s.error==-225 && !p.pending && submissions==before);
    assert(submitted_to==&drive_state[0]);
    printf("PASS remote jobs: unnamed header %zu bytes (was 328), exact pathname/payload storage, ownership, cancellation, allocation failure, per-drive routing and aliases; ASan/UBSan\n",sizeof(struct q9a_rfm_job));
    return 0;
}
''')
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
               '-fsanitize=address,undefined','-g','-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),'-I'+str(repo),str(source),
               str(repo/'ioman/core/q9ioman.c'),'-o',str(out/'check')],check=True)
subprocess.run([str(out/'check')],check=True)
