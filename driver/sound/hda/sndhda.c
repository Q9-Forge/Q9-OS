/* Intel HD Audio, one 48 kHz stereo output stream. The PC port maps RAM
 * identically for CPU and PCI DMA. Never retain an application buffer. */
#include "../../../manager/sound/audio.h"
#include "hda_bus.h"
#define REG(t,o) (*(volatile t *)(base_address+(o)))
#define B(o) REG(uint8_t,o)
#define W(o) REG(uint16_t,o)
#define L(o) REG(uint32_t,o)
enum { PERIODS=16, BYTES=sizeof(struct audio_block), FORMAT=0x11 };
struct commands {
    volatile uint32_t corb[256], rirb[256][2];
};
enum { MAX_HDA=4 };
struct dma {
    struct commands commands[MAX_HDA];
    uint32_t bdl[PERIODS][4];
    struct audio_block pcm[PERIODS];
};
static unsigned char arena[sizeof(struct dma)+127];
static struct dma *dma;
static struct hda_bus buses[MAX_HDA];
static struct engine { unsigned stream, write, read, error, enabled; } engines[MAX_HDA];
static unsigned current, active, codec, group;
#define base_address (buses[current].base)
#define sd (engines[current].stream)
#define wp (engines[current].write)
#define rp (engines[current].read)
#define failed (engines[current].error)
static unsigned running, head, queued, last_move, last_poll;
static int wait_bit(unsigned offset, unsigned mask, unsigned wanted)
{
    for (unsigned i=0;i<100000;i++)
        if ((B(offset)&mask)==wanted) return 1;
    return 0;
}
static void delay_us(unsigned us)
{
    unsigned start=L(0x30);
    for (unsigned n=0;n<1000000 && L(0x30)-start < us*24;n++) {}
}
static unsigned verb(unsigned node, unsigned value)
{
    if (failed) return ~0u;
    wp=(wp+1)&255;
    dma->commands[current].corb[wp]=(codec<<28)|(node<<20)|value;
    W(0x48)=wp;
    for (unsigned i=0;i<100000;i++) {
        if (rp==(W(0x58)&255)) continue;
        rp=(rp+1)&255;
        unsigned ext=dma->commands[current].rirb[rp][1];
        B(0x5d)=5;
        if ((ext&31)==codec) return dma->commands[current].rirb[rp][0];
    }
    failed=1;
    return ~0u;
}
static unsigned param(unsigned n, unsigned id) { return verb(n,0xf0000|id); }
static int rings(void)
{
    L(0x20)=0;
    B(0x4c)=B(0x5c)=0;
    L(8)=0;
    if (!wait_bit(8,1,0)) return 0;
    /* Hold reset for at least 100 us even when WALLCLK is stopped. */
    for (unsigned i=0;i<4096;i++) (void)L(8);
    L(8)=1;
    if (!wait_bit(8,1,1)) return 0;
    delay_us(1000);
    if (!(W(0)&0xf000) || !(B(0x4e)&64) || !(B(0x5e)&64)) return 0;
    dma=(void *)(((uintptr_t)arena+127)&~(uintptr_t)127);
    B(0x4e)=B(0x5e)=2;
    L(0x44)=L(0x54)=0;
    L(0x40)=bus_address(dma->commands[current].corb);
    L(0x50)=bus_address(dma->commands[current].rirb);
    W(0x48)=0;
    W(0x4a)=0x8000;
    W(0x4a)=0;
    W(0x58)=0x8000;
    W(0x5a)=1;
    wp=rp=0;
    B(0x5d)=5;
    /* Acknowledge each response locally. Global interrupts stay masked. */
    B(0x5c)=3;
    B(0x4c)=2;
    return 1;
}
static void amp(unsigned n,unsigned caps,unsigned index)
{
    if (caps&4) {
        unsigned gain=param((caps&8)?n:group,18)&127;
        verb(n,0x3b000|gain);
    }
    if ((caps&2) && index<16) {
        unsigned gain=param((caps&8)?n:group,13)&127;
        verb(n,0x37000|(index<<8)|gain);
    }
}
/* Follow short-form connection lists through selectors and mixers to a DAC. */
static int route(unsigned n,unsigned depth)
{
    if (!n || n>127 || depth>5 || failed) return 0;
    unsigned caps=param(n,9), type=(caps>>20)&15;
    if (caps&0x400) verb(n,0x70500);
    if (type==0 && (caps&1)) {
        verb(n,0x20000|FORMAT);
        verb(n,0x70610);
        if (caps&0x200) {
            verb(n,0x72d01); /* Two converter channels. */
            verb(n,0x70d01);
        }
        amp(n,caps,16);
        return !failed;
    }
    if (type!=2 && type!=3 && type!=4) return 0;
    unsigned count=param(n,14)&255;
    if (count>32) return 0;
    unsigned list=0;
    for (unsigned i=0;i<count;i++) {
        if (!(i%4)) list=verb(n,0xf0200|i);
        unsigned child=(list>>((i%4)*8))&255;
        if (route(child,depth+1)) {
            if (type!=2 && count>1) verb(n,0x70100|i);
            amp(n,caps,i);
            return !failed;
        }
    }
    return 0;
}
/* Program stereo slots and an audio infoframe only on a live display pin.
 * The firmware must already have enabled the display link. */
static void display_audio(unsigned pin)
{
    verb(pin,0x73000);
    verb(pin,0x73200);
    for (unsigned i=0;i<8;i++)
        verb(pin,0x73400|((i<2 ? i : 15)<<4)|i);
    /* ELD byte 5, bits 3:2 describe the transport. */
    unsigned eld=verb(pin,0xf2f05);
    int dp=(eld&0x8000000c)==0x80000004;
    const unsigned char hdmi[14]={0x84,1,10,0x70,1};
    const unsigned char displayport[14]={0x84,0x1b,0x44,1};
    verb(pin,0x73000);
    for (unsigned i=0;i<sizeof hdmi;i++)
        verb(pin,0x73100|(dp ? displayport[i] : hdmi[i]));
    verb(pin,0x73000);
    verb(pin,0x732c0);
}
struct endpoint {
    unsigned controller, codec, group, node, caps, output;
};
static struct endpoint pins[32];
static unsigned count, available, connected, selected;
/* The early ALC269VB needs its volatile analog coefficients initialized
 * after D0. Restrict this to the revision and subsystem verified on the
 * OptiPlex. Register reference: Linux v6.8 patch_realtek.c, alc269_fill_coef. */
static void realtek_power(void)
{
    if (param(0,0)!=0x10ec0269 || verb(group,0xf2000)!=0x1028052c) return;
    verb(0x20,0x50000);
    if (verb(0x20,0xc0000)!=0x13) return;
    verb(0x20,0x5000f);
    verb(0x20,0x4960b);
    verb(0x20,0x5000e);
    verb(0x20,0x48817);
    verb(0x20,0x50004);
    unsigned power=verb(0x20,0xc0000);
    if (power<=0xffff) verb(0x20,0x40000|power|0x800);
}
static int discover(void)
{
    unsigned present=W(14)&0x7fff;
    for (codec=0;codec<15;codec++) {
        if (!(present&(1u<<codec))) continue;
        unsigned groups=param(0,4);
        if (failed) break;
        for (group=groups>>16;group<(groups>>16)+(groups&255);group++) {
            if ((param(group,5)&255)!=1) continue;
            verb(group,0x70500);
            delay_us(1000);
            realtek_power();
            unsigned nodes=param(group,4);
            if (failed) break;
            for (unsigned n=nodes>>16;n<(nodes>>16)+(nodes&255);n++) {
                if (((param(n,9)>>20)&15)!=4) continue;
                unsigned pin=param(n,12), cfg=verb(n,0xf1c00), kind=(cfg>>20)&15;
                if (!(pin&16) || (cfg>>30)==1 || count>=32) continue;
                unsigned output=(pin&0x80) ? Q9A_SND_HDMI : kind==0 ? Q9A_SND_LINEOUT :
                                kind==1 ? Q9A_SND_SPEAKER : kind==2 ? Q9A_SND_PHONES : 0;
                if (!output) continue;
                pins[count++]=(struct endpoint){current,codec,group,n,pin,output};
                available|=output;
            }
        }
    }
    return available && !failed;
}
static struct endpoint *choose(unsigned wanted)
{
    struct endpoint *choice=0;
    unsigned best=0;
    connected=0;
    for (unsigned i=0;i<count;i++) {
        struct endpoint *p=pins+i;
        current=p->controller;
        codec=p->codec;
        unsigned out=p->output;
        int sensed=(p->caps&4) && (verb(p->node,0xf0900)&0x80000000);
        if (sensed) connected|=out;
        if ((wanted && wanted!=out) || (out==Q9A_SND_HDMI && !sensed)) continue;
        unsigned rank=out==Q9A_SND_HDMI ? 6 : out==Q9A_SND_PHONES ? (sensed ? 5 : 1) :
                      out==Q9A_SND_LINEOUT ? (sensed ? 4 : (p->caps&4) ? 1 : 3) : 2;
        if (rank>best) { best=rank; choice=p; }
    }
    current=active;
    return choice;
}
static int select_output(unsigned wanted)
{
    struct endpoint *choice=choose(wanted);
    if (!choice) return -246;
    current=choice->controller;
    if (running && current!=active) {
        current=active;
        B(sd)=0;
        if (!wait_bit(sd,2,0)) return -205;
        running=head=queued=0;
        current=choice->controller;
    }
    codec=choice->codec;
    group=choice->group;
    if (!route(choice->node,0)) { current=active; return -246; }
    if (choice->output==Q9A_SND_HDMI) display_audio(choice->node);
    verb(choice->node,0x70740|((choice->output==Q9A_SND_PHONES && (choice->caps&8))?128:0));
    if (choice->caps&65536) verb(choice->node,0x70c02);
    if (failed) { current=active; return -205; }
    active=current;
    for (unsigned i=0;i<count;i++) {
        if (pins+i==choice) continue;
        current=pins[i].controller;
        codec=pins[i].codec;
        verb(pins[i].node,0x70700);
    }
    current=active;
    selected=choice->output;
    return failed ? -205 : 0;
}
static int reset_stream(void)
{
    B(sd)=0;
    if (!wait_bit(sd,2,0)) return -246;
    B(sd)=1;
    if (!wait_bit(sd,1,1)) return -246;
    B(sd)=0;
    if (!wait_bit(sd,1,0)) return -246;
    return 0;
}
static void configure_stream(void)
{
    for (unsigned i=0;i<PERIODS;i++) {
        dma->bdl[i][0]=bus_address(&dma->pcm[i]);
        dma->bdl[i][2]=BYTES;
    }
    L(sd+28)=0;
    L(sd+24)=bus_address(dma->bdl);
    L(sd+8)=BYTES*PERIODS;
    W(sd+12)=PERIODS-1;
    W(sd+18)=FORMAT;
    B(sd+2)=0x10;
    B(sd+3)=0x1c;
}
/* sndfm retries a failed sink on the next open. Reset just the output
 * stream, retaining the selected codec route and the command rings. */
static int recover_stream(void)
{
    current=active;
    if (!dma || !selected || !sd || !engines[current].enabled) return -246;
    if (reset_stream()) return -205;
    running=head=queued=0;
    volatile struct audio_block *pcm=dma->pcm;
    for (unsigned i=0;i<PERIODS;i++)
        for (unsigned j=0;j<AUDIO_FRAMES;j++)
            pcm[i].samples[j][0]=pcm[i].samples[j][1]=0;
    configure_stream();
    return 0;
}
static int prepare(void)
{
    enable_controller(&buses[current]);
    engines[current].enabled=1;
    if (!rings()) return -246;
    sd=0x80+32*((W(0)>>8)&15);
    if (reset_stream() || !discover()) return -246;
    configure_stream();
    return 0;
}
static int halt(void)
{
    if (!engines[current].enabled) return 0;
    if (sd) B(sd)=0;
    B(0x4c)=B(0x5c)=0;
    int ok=(!sd || wait_bit(sd,2,0)) && wait_bit(0x4c,2,0) && wait_bit(0x5c,2,0);
    release_controller(&buses[current],ok);
    engines[current].enabled=0;
    return ok ? 0 : -205;
}
static int stop(void)
{
    int error=0;
    for (current=0;current<MAX_HDA;current++)
        if (halt()) error=-205;
    current=0;
    return error;
}
static int start(void)
{
    if (bus_address(arena) > UINT32_MAX - (sizeof arena - 1)) return -246;
    unsigned total=controllers(buses,MAX_HDA);
    for (current=0;current<total;current++) {
        unsigned old=count, mask=available;
        if (prepare()) {
            count=old;
            available=mask;
            halt();
        }
    }
    if (!count) return -246;
    current=active=pins[0].controller;
    /* Pin sense can lag D0 by tens of milliseconds on the ALC269.
     * Bound the cold-open wait and stop early once a jack is detected. */
    if (available & Q9A_SND_PHONES) {
        for (unsigned retry=0;retry<12;retry++) {
            choose(0);
            if (connected & Q9A_SND_PHONES) break;
            delay_us(5000);
        }
    }
    if (choose(0) && select_output(0)) return -246;
    return 0;
}
static int poll(void)
{
    if (!running) return 0;
    unsigned pos=L(sd+4)/BYTES;
    if (pos>=PERIODS || (B(sd+3)&24)) return -205;
    /* WALLCLK runs at 24 MHz. After a long scheduling gap even an
     * unchanged position can mean a full lap of the DMA ring. All six
     * queued periods have expired. Silence stale samples and resync. */
    unsigned now=L(0x30);
    unsigned consumed=(pos+PERIODS-head)%PERIODS;
    if (now-last_poll > 24*120000) {
        consumed+=PERIODS;
        last_move=now;
    } else if (pos!=head) last_move=now;
    else if (now-last_move > 24*120000) return -205;
    last_poll=now;
    while (consumed--) {
        /* Erase consumed periods so idle or delayed writers produce silence. */
        volatile struct audio_block *period=&dma->pcm[head];
        for (unsigned i=0;i<AUDIO_FRAMES;i++)
            period->samples[i][0]=period->samples[i][1]=0;
        head=(head+1)%PERIODS;
        if (queued) --queued;
    }
    return 0;
}
int64_t q9a_driver_dispatch(void *ctx,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)ctx;
    switch (op) {
    case Q9D_START: return start();
    case AUDIO_GET:
        if (a==Q9A_SS_SND_OUTPUTS) return available;
        if (a==Q9A_SS_SND_OUTPUT) return selected;
        if (a==Q9A_SS_SND_CONNECTED) {
            choose(0);
            if (failed) return -205;
            return connected;
        }
        return -208;
    case AUDIO_SET: return a==Q9A_SS_SND_OUTPUT ? select_output(b) : -208;
    case Q9D_STOP: return stop();
    case Q9D_CONTROL: return (a || b) ? -225 : recover_stream();
    case Q9D_POLL: return poll();
    case Q9D_TX_FLUSH: return queued;
    case Q9D_TX_SPACE: return selected ? queued<6 : -246;
    case Q9D_TX_WRITE: {
        if (!a || b!=BYTES || queued>=6) return -225;
        if (queued<2) queued=2;
        unsigned i=(head+queued)%PERIODS;
        const struct audio_block *src=(const void *)a;
        volatile struct audio_block *dst=&dma->pcm[i];
        for (unsigned k=0;k<AUDIO_FRAMES;k++) {
            dst->samples[k][0]=src->samples[k][0];
            dst->samples[k][1]=src->samples[k][1];
        }
        ++queued;
        if (!running) {
            running=1;
            last_move=last_poll=L(0x30);
            B(sd)=2;
        }
        return BYTES;
    }
    default: return -208;
    }
}
