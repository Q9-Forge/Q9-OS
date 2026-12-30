#include <assert.h>
#include <stdio.h>
#include "../native/device.c"
static int action(unsigned op,unsigned unit,uintptr_t value)
{ return q9a_driver_dispatch(NULL,op,unit,value); }
int main(void)
{
    uint8_t b[]={0,13,255};
    struct q9_raw_span span={b,sizeof b};
    assert(action(Q9_TTY_OPEN,0,0)<0);
    for(unsigned i=0;i<2;i++) {
        assert(!action(Q9_RAW_OPEN,i,3));
        assert(action(Q9_RAW_OPEN,i,3)<0);
        assert(!action(Q9_TTY_OPEN,i,0));
        assert(action(Q9D_READ,i,(uintptr_t)&span)==-Q9_ERR_EAGAIN);
    }
    assert(action(Q9D_WRITE,0,(uintptr_t)&span)==3);
    assert(action(Q9_TTY_READY,0,0)==3 && action(Q9_TTY_READY,1,0)<0);
    for(unsigned i=0;i<3;i++) assert(action(Q9_TTY_INPUT,0,0)==b[i]);
    assert(!action(Q9_TTY_OUTPUT,1,42));
    /* A full terminal says so before it would lose a byte. */
    assert(action(Q9_TTY_ACCEPTS,1,Q9_PTY_CAP-1) && !action(Q9_TTY_ACCEPTS,1,Q9_PTY_CAP));
    assert(!action(Q9_TTY_CLOSE,1,0));
    assert(action(Q9D_READ,1,(uintptr_t)&span)==1 && b[0]==42);
    assert(action(Q9D_READ,1,(uintptr_t)&span)==-Q9_ERR_EOF);
    assert(!action(Q9_RAW_CLOSE,0,0));
    assert(action(Q9_TTY_INPUT,0,0)==-Q9_ERR_EOF);
    assert(action(Q9_TTY_ACCEPTS,0,Q9_PTY_CAP));
    assert(action(Q9_RAW_OPEN,0,3)<0);
    assert(!action(Q9_TTY_CLOSE,0,0) && !action(Q9_RAW_OPEN,0,3));
    puts("PASS independent PTYs, binary transfer, final drain, hangup and reuse");
}
