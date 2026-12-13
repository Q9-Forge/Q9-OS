#!/usr/bin/env python3
"""RFM WRITE/WRITLN keep their exact wire framing and status behavior."""
import os,subprocess
from pathlib import Path
root=Path(__file__).resolve().parents[1]
out=root/'build/rfm-wire-test';out.mkdir(parents=True,exist_ok=True)
source=out/'check.c'
source.write_text(r'''
#include <assert.h>
#include <string.h>
#include "rfm.h"
int q9a_rfm_start(void *,size_t,const struct q9a_dwio_ops *,const struct q9a_rfm_config *,struct q9a_rfm_ops *);
static unsigned char wire[8192],reply,payload[4096];
static unsigned int used,starts,writes,vectors,reads,aborts;
static int fail_start,fail_vector;
static int begin(void *ctx) { (void)ctx;starts++;return fail_start; }
static int write(void *ctx,const void *p,unsigned int n) { (void)ctx;writes++;assert(used+n<=sizeof(wire));memcpy(wire+used,p,n);used+=n;return 0; }
static int writev(void *ctx,const void *h,unsigned int hn,const void *p,unsigned int n) {
    (void)ctx;vectors++;if(fail_vector) return -1;
    assert(used+hn+n<=sizeof(wire));memcpy(wire+used,h,hn);memcpy(wire+used+hn,p,n);used+=hn+n;return 0;
}
static int read(void *ctx,void *p,unsigned int n) { (void)ctx;reads++;assert(n==1);*(unsigned char *)p=reply;return 0; }
static void abort_stream(void *ctx) { (void)ctx;aborts++; }
static void reset_counts(void) { used=starts=writes=vectors=reads=aborts=0; }
int main(void) {
    unsigned char state[Q9A_RFM_STATE_SIZE] __attribute__((aligned(16)));
    struct q9a_rfm_config config={.device="/dd",.root="/DD"};struct q9a_rfm_ops ops;
    struct q9a_dwio_ops driver={.abi=Q9A_DWIO_ABI,.begin=begin,.write=write,.read=read,.abort=abort_stream,.writev=writev};
    for(unsigned int i=0;i<4096;i++) payload[i]=(unsigned char)(i*37+11);
    assert(!q9a_rfm_start(state,sizeof(state),&driver,&config,&ops));
    assert(!ops.open(state,7,"/dd/test",2,0,0));reset_counts();
    const unsigned int sizes[]={1,511,512,513,4095,4096};
    for(unsigned int mode=0;mode<2;mode++) for(unsigned int i=0;i<sizeof(sizes)/sizeof(*sizes);i++) {
        reset_counts();unsigned int n=sizes[i];
        assert(ops.write(state,7,payload,n,mode)==(int)n);
        assert(starts==1 && vectors==1 && !writes && reads==1 && !aborts && used==n+5);
        const unsigned char header[]={0xd6,mode?10:8,7,n>>8,n};
        assert(!memcmp(wire,header,5) && !memcmp(wire+5,payload,n));
    }
    reset_counts();reply=203;
    assert(ops.write(state,7,payload,4096,0)==-203 && reads==1 && vectors==1 && !aborts);
    reply=0;reset_counts();assert(!ops.write(state,7,payload,0,0) && !starts && !vectors);
    assert(ops.write(state,7,payload,4097,0)==-203 && !starts && !vectors);
    fail_vector=1;assert(ops.write(state,7,payload,1,0)==-1 && aborts==1);
    reset_counts();assert(ops.write(state,7,payload,1,0)==-203 && !starts && !vectors);
    fail_vector=0;assert(!q9a_rfm_start(state,sizeof(state),&driver,&config,&ops));
    assert(!ops.open(state,7,"/dd/test",2,0,0));reset_counts();fail_start=1;
    assert(ops.write(state,7,payload,1,0)==-1 && starts==1 && !vectors && !reads && aborts==1);
    fail_start=0;driver.abi=1;assert(q9a_rfm_start(state,sizeof(state),&driver,&config,&ops));
    driver.abi=Q9A_DWIO_ABI;driver.writev=0;assert(q9a_rfm_start(state,sizeof(state),&driver,&config,&ops));
    return 0;
}
''')
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
 '-fsanitize=address,undefined','-g','-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),str(source),str(root.parents[2]/'manager/rfm/rfm.c'),'-o',str(out/'check')],check=True)
subprocess.run([str(out/'check')],check=True)
print('PASS RFM WRITE/WRITLN framing, 4096-byte payloads, single status replies, errors and transport ABI rejection; ASan/UBSan')
