#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static volatile uint32_t registers[3];
#define Q9_RNG_BASE ((uintptr_t)registers)
#include "bcmrng.c"
int main(void)
{
    struct rng r={0};
    Q9_DevList dev={0};
    assert(!rng_driver(&r));
    assert(r.ops.getstat(&r,&dev,0xffff,NULL)==Q9_ERR_UNKSVC);
    assert(start(&r,&dev)==Q9_ERR_NOTRDY);
    dev.port=(void*)registers;
    assert(!start(&r,&dev));
    assert(registers[1]==0x40000 && registers[0]==1);
    assert(!ready(&r,&dev));
    assert(read_byte(&r,&dev)==Q9_SCFDRV_EOF);
    registers[1]=1U<<24;
    assert(read_byte(&r,&dev)==Q9_SCFDRV_EOF);
    assert(!start(&r,&dev));
    registers[2]=0xff800300;
    assert(ready(&r,&dev)==4 && !read_byte(&r,&dev));
    assert(read_byte(&r,&dev)==3 && read_byte(&r,&dev)==128 && read_byte(&r,&dev)==255);
    assert(read_byte(&r,&dev)==Q9_SCFDRV_EOF);
    assert(!stop(&r,&dev) && !r.last);
    puts("PASS RNG register simulation, warmup, binary input, stall and repetition");
}
