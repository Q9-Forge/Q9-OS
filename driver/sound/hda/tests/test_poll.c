#include <assert.h>
#include <string.h>
#include "../sndhda.c"

static uint32_t regs[256];
static struct dma memory;

static void delayed_poll(unsigned elapsed_ms, unsigned pos)
{
    memset(dma->pcm, 1, sizeof dma->pcm);
    queued=6;
    L(sd+4)=BYTES*pos;
    L(0x30)+=24000*elapsed_ms;
    assert(!poll() && head==pos && queued==0);
    for (unsigned j=0;j<sizeof dma->pcm;j++)
        assert(!((unsigned char *)dma->pcm)[j]);
}

int main(void)
{
    buses[0].base=(uintptr_t)regs;
    sd=128;
    dma=&memory;
    running=1;
    queued=6;
    L(sd+4)=BYTES*2;
    L(0x30)=24000*20;
    assert(!poll() && head==2 && queued==4);
    delayed_poll(160, 2);  /* A whole lap returns to the same offset. */
    delayed_poll(130, 15);
    for (unsigned i=0;i<12;i++) {
        L(0x30)+=240000;
        assert(!poll());
    }
    L(0x30)+=240000;
    assert(poll()==-205);
    B(sd+3)=8;
    L(sd+4)=0;
    assert(poll()==-205);
    assert(q9a_driver_dispatch(NULL,Q9D_CONTROL,0,0)<0);
    engines[0].enabled=1;
    selected=Q9A_SND_SPEAKER;
    memset(dma->pcm,1,sizeof dma->pcm);
    queued=5;
    assert(!q9a_driver_dispatch(NULL,Q9D_CONTROL,0,0));
    assert(!running && !head && !queued && W(sd+18)==FORMAT);
    for (unsigned i=0;i<sizeof dma->pcm;i++) assert(!((unsigned char *)dma->pcm)[i]);
    B(sd+3)=0; /* Hardware clears the acknowledged error flags. */
    struct audio_block block={0};
    assert(q9a_driver_dispatch(NULL,Q9D_TX_WRITE,(uintptr_t)&block,BYTES)==BYTES);
    assert(running && queued==3 && !poll());
}
