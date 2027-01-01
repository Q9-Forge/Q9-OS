/* Writes to a device with a small buffer and a slow reader lose nothing. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../scf_common/native.c"

enum { INPUT=60000 };
static struct state device;
static struct q9a_file_ops ops;
static struct q9a_scf_path_options opt={.pd_optsize=sizeof opt,.pd_eorch=13,.pd_alf=1};
static struct q9a_scf_lu_options unit={.v_optsize=sizeof unit,.v_stopbits=1,.v_wordsize=8};
static unsigned char queue[Q9A_IO_SPAN],got[2*INPUT],data[INPUT],expected[2*INPUT];
static unsigned queued,received,refused;
static int no_byte(void *unused) { (void)unused;return Q9A_IO_AGAIN; }
static void put_byte(void *unused,unsigned char c)
{
    (void)unused;
    assert(queued<sizeof queue);
    queue[queued++]=c;
}
static int accepts(void *unused,unsigned count)
{
    (void)unused;
    assert(count<=sizeof queue);
    return count<=sizeof queue-queued;
}
static void drain(unsigned n)
{
    if(n>queued) n=queued;
    assert(received+n<=sizeof got);
    memcpy(got+received,queue,n);
    received+=n;queued-=n;
    memmove(queue,queue+n,queued);
}
static void start(void)
{
    struct q9a_char_ops driver={.abi=Q9A_IO_ABI,.read=no_byte,.write=put_byte,.accepts=accepts};
    assert(!q9a_scf_start(&device,sizeof device,&driver,&opt,&unit,&ops));
    assert(!ops.open(&device,0,3));
    queued=received=refused=0;
}
/* The kernel repeats a refused request, a program continues after a short count. */
static void send(unsigned span,int line,unsigned credit)
{
    for(unsigned at=0;at<INPUT;) {
        unsigned n=INPUT-at<span?INPUT-at:span,before=queued;
        int r=ops.write(&device,0,data+at,n,line);
        if(r==Q9A_IO_AGAIN) { assert(queued==before);refused++;drain(credit);continue; }
        assert(r>0 && (unsigned)r<=n);
        at+=r;
    }
    drain(sizeof queue);
}
int main(void)
{
    opt.pd_inmap[12].type=Q9A_MAP_EDIT;opt.pd_inmap[12].func_code=Q9A_EDIT_ENDOREC;
    for(unsigned i=0;i<INPUT;i++) data[i]=i%97==96?13:33+i*7%90;
    static const unsigned spans[]={1,80,256,512,4095,4096};
    for(unsigned i=0;i<sizeof spans/sizeof *spans;i++) for(unsigned credit=1;credit<=4096;credit=credit*8+1) {
        start();
        send(spans[i],0,credit);
        assert(refused && received==INPUT && !memcmp(got,data,INPUT));
    }
    for(unsigned nulls=0;nulls<4;nulls+=3) {
        opt.pd_nulls=nulls;
        unsigned size=0;
        for(unsigned i=0;i<INPUT;i++) {
            expected[size++]=data[i];
            if(data[i]!=13) continue;
            expected[size++]=10;
            for(unsigned j=0;j<nulls;j++) expected[size++]=0;
        }
        for(unsigned i=0;i<sizeof spans/sizeof *spans;i++) for(unsigned credit=1;credit<=4096;credit=credit*8+1) {
            start();
            send(spans[i],1,credit);
            assert(refused && received==size && !memcmp(got,expected,size));
        }
    }
    /* One line that expands beyond the buffer is taken in parts. */
    memset(data,'x',4095);data[4095]=13;
    start();
    assert(ops.write(&device,0,data,4096,1)==4095 && queued==4095);
    assert(ops.write(&device,0,data+4095,1,1)==Q9A_IO_AGAIN && queued==4095);
    drain(4);
    assert(ops.write(&device,0,data+4095,1,1)==1 && queued==4096);
    assert(!ops.write(&device,0,data,0,1));
    puts("PASS terminal writes wait for space without loss or repetition");
}
