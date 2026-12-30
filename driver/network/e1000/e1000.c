/* Polled legacy descriptors, 32-bit coherent DMA. No IRQs or EEPROM writes. */
#include "q9driver.h"
#include "q9k_string.h"
#include "pci_config.h"
#ifdef Q9_NATIVE_DRIVER
#include "pc_clock.h"
static uint64_t epoch;
static uint32_t cycles_ms;
#endif

enum {
    CTRL=0, STATUS=8, CTRL_EXT=0x18, TARC0=0x3840, TARC1=0x3940, IMC=0xd8, RCTL=0x100, TCTL=0x400, TIPG=0x410,
    RX=0x2800, TX=0x3800, RAL=0x5400, RAH=0x5404,
    HEAD=0x10, TAIL=0x18, COUNT=32, BUFFER=2048
};
struct descriptor {
    uint32_t buffer, high, control, status;
};
static volatile uint32_t *regs;
static volatile struct descriptor *rx, *tx;
static unsigned next_rx,next_tx;
static unsigned char rx_ring[COUNT*16+127],tx_ring[COUNT*16+127];
static unsigned char packets[2*COUNT][BUFFER];
static uint8_t mac[6];
static int pch;
static void (*trace)(const char *,...);
static unsigned received,discarded,sent;

static uint32_t get(unsigned reg) { return regs[reg/4]; }
static void put(unsigned reg,uint32_t value) { regs[reg/4]=value; }
static void barrier(void) { __asm__ volatile("" ::: "memory"); }

#ifdef Q9_NATIVE_DRIVER
enum {
    CTRL_MASTER_DISABLE=1U<<2, CTRL_RESET=1U<<26, STATUS_MASTER_PENDING=1U<<19,
    CTRL_EXT_ORDERED_DMA=1U<<17, EXTCNF_CTRL=0x0f00, EXTCNF_SWFLAG=1U<<5
};

static void delay_ms(unsigned ms)
{
    uint64_t started=pc_cycles();
    while(pc_cycles()-started<(uint64_t)ms*cycles_ms)
        __asm__ volatile("pause");
}

static int reset_pch_mac(uint32_t address_low,uint32_t address_high)
{
    /* UEFI can leave the 82579 MAC configured for its network driver.
     * Stop DMA before resetting the MAC. Keep the negotiated PHY link. */
    uint32_t control=get(CTRL);
    uint32_t transmit=get(TCTL);
    put(IMC,~0U);
    put(RCTL,0);
    put(TCTL,1U<<3);
    (void)get(STATUS);
    delay_ms(10);
    put(CTRL,control|CTRL_MASTER_DISABLE);
    uint64_t started=pc_cycles();
    while((get(STATUS)&STATUS_MASTER_PENDING) && pc_cycles()-started<20ULL*cycles_ms)
        __asm__ volatile("pause");
    if(get(STATUS)&STATUS_MASTER_PENDING) goto resume;

    started=pc_cycles();
    uint32_t config;
    while((config=get(EXTCNF_CTRL))&EXTCNF_SWFLAG) {
        if(pc_cycles()-started>=20ULL*cycles_ms) goto resume;
        __asm__ volatile("pause");
    }
    put(EXTCNF_CTRL,config|EXTCNF_SWFLAG);
    if(!(get(EXTCNF_CTRL)&EXTCNF_SWFLAG)) goto resume;
    put(CTRL,control|CTRL_MASTER_DISABLE|CTRL_RESET);
    /* Register access must wait until the controller has reset. */
    delay_ms(25);
    uint32_t reset_control=get(CTRL);
    if(reset_control==UINT32_MAX || (reset_control&CTRL_RESET)) return -1;
    put(CTRL,reset_control&~CTRL_MASTER_DISABLE);
    put(CTRL_EXT,get(CTRL_EXT)|CTRL_EXT_ORDERED_DMA);
    put(RAL,address_low);
    put(RAH,address_high);
    return 0;

resume:
    /* If firmware still owns the controller, keep the existing handoff. */
    put(CTRL,control);
    put(TCTL,transmit&~2U);
    return 0;
}
#endif

static int find(void)
{
    uint32_t saved=pci_port_read(0xcf8);
    for(unsigned slot=0;slot<32;slot++) {
        unsigned addr=slot<<11;
        uint32_t id=pci_config(addr);
        /* 82540EM and the 82579LM integrated LAN controller. */
        if(id!=0x100e8086 && id!=0x15028086) continue;
        if(pci_config(addr+8)>>16!=0x0200) continue;
        unsigned bar=pci_config(addr+16);
        if(!bar || (bar&15) || bar>0xfffe0000U) continue;
        uint16_t cmd=pci_config(addr+4);
        if(cmd==0xffff) continue;
        /* Enable memory decoding before probing the controller. Leave
         * bus mastering off until its receive address is validated. */
        if(!(cmd&2)) {
            __asm__ volatile("outw %0,%1" :: "a"((uint16_t)(cmd|2)), "d"((uint16_t)0xcfc));
            cmd=pci_config(addr+4);
            if(!(cmd&2)) continue;
        }
        volatile uint32_t *mmio=(volatile uint32_t *)(uintptr_t)bar;
        uint32_t lo=mmio[RAL/4],hi=mmio[RAH/4];
        if(!(hi>>31) || (lo&1) || !(lo|(hi&65535))) {
            pci_select(saved);
            return -2;
        }
        if(!(cmd&4))
            __asm__ volatile("outw %0,%1" :: "a"((uint16_t)(cmd|4)), "d"((uint16_t)0xcfc));
        pch=id==0x15028086;
        regs=mmio;
        break;
    }
    pci_select(saved);
    return regs?0:-1;
}

static volatile struct descriptor *ring(unsigned base, unsigned char *storage, unsigned first)
{
    volatile struct descriptor *r=(void *)(((uintptr_t)storage+127)&~(uintptr_t)127);
    for(unsigned i=0;i<COUNT;i++)
        r[i]=(struct descriptor){(uintptr_t)packets[first+i],0,0,base==TX?1U:0U};
    barrier();
    put(base,(uintptr_t)r);
    put(base+4,0);
    put(base+8,COUNT*sizeof(*r));
    put(base+HEAD,0);
    put(base+TAIL,base==TX?0:COUNT-1);
    return r;
}

static int start(void)
{
    int result=find();
    if(result) return result;
    uint32_t lo=get(RAL),hi=get(RAH);
#ifdef Q9_NATIVE_DRIVER
    if(pch && reset_pch_mac(lo,hi)) return -1;
#endif

    for(unsigned i=0;i<6;i++) mac[i]=(i<4?lo:hi)>>(8*(i%4));
    put(IMC,~0U);
    put(RCTL,0);
    uint32_t tctl=pch?get(TCTL)&~(2U|(255U<<4)|(1023U<<12)):0;
    put(TCTL,tctl);
    (void)get(STATUS);
    put(CTRL,(get(CTRL)&~((1U<<11)|(1U<<12)))|(1U<<6));
    rx=ring(RX,rx_ring,0);
    tx=ring(TX,tx_ring,COUNT);
    if(pch) {
        /* Integrated LAN arbitration and descriptor fetch policy.
         * Queue 1 stays idle but participates in the shared arbiter. */
        put(CTRL_EXT,get(CTRL_EXT)|(1U<<22)|(1U<<28));
        put(TARC0,get(TARC0)|(1U<<23)|(1U<<24)|(1U<<26)|(1U<<27));
        uint32_t arb=get(TARC1)|(1U<<24)|(1U<<26)|(1U<<30);
        put(TARC1,tctl&(1U<<28)?arb&~(1U<<28):arb|(1U<<28));
        tctl|=1U<<24; /* retransmit on late collision */
        /* Report completed descriptors individually on low-volume rings. */
        uint32_t txctl=(get(TX+0x28)&~0x3f3f3fU)|(1U<<24)|(1U<<22)|(1U<<16)|(1U<<8)|31U;
        put(TX+0x28,txctl);
        put(TX+0x128,txctl);
        put(RX+0x28,(get(RX+0x28)&~0x3f3f3fU)|(1U<<24)|(1U<<16)|(4U<<8)|8U);
    }
    put(TIPG,10|(8<<10)|(6<<20));
    put(TCTL,tctl|2|8|(15<<4)|(64<<12));
    if(pch && trace)
        trace("Ethernet: TCTL %08x TXDCTL %08x TARC %08x STATUS %08x\n",
              get(TCTL),get(TX+0x28),get(TARC0),get(STATUS));
    put(RCTL,2|(1U<<15)|(1U<<26)); /* broadcast, strip FCS */
    return 0;
}

int64_t q9a_driver_dispatch(void *state,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)state;
    if(op==Q9D_START) {
#ifdef Q9_NATIVE_DRIVER
        /* Native START supplies services, never a printf callback. */
        if ((uintptr_t)(packets+2*COUNT)-1>UINT32_MAX ||
            (uintptr_t)(rx_ring+sizeof rx_ring)-1>UINT32_MAX ||
            (uintptr_t)(tx_ring+sizeof tx_ring)-1>UINT32_MAX ||
            pc_calibrate(&epoch,&cycles_ms)) return -1;
#else
        trace=(void (*)(const char *,...))a;
#endif
        return start();
    }
    if(!regs || !rx || !tx) return -1;
    switch(op) {
#ifdef Q9_NATIVE_DRIVER
    case Q9D_MILLIS: return (uint32_t)((pc_cycles()-epoch)/cycles_ms);
#endif
    case Q9D_CONNECTED: return (get(STATUS)>>1)&1;
    case Q9D_RECONNECT: return get(STATUS)&2?0:-1;
    case Q9D_STATUS:
        if(b!=6) return -1;
        memcpy((void *)a,mac,6);
        return 0;
    case Q9D_NET_MTU: return 1500;
    case Q9D_NET_RX_BURST: return 8;
    case Q9D_READ: {
        unsigned i=next_rx,flags=rx[i].status;
        if(!(flags&1)) return 0;
        barrier();
        unsigned n=rx[i].control&65535;
        if(!(flags&2) || (flags&0x9f00) || n>b || n>BUFFER) n=0;
        if(n) {
            received++;
            memcpy((void *)a,packets[i],n);
        } else discarded++;
        rx[i].status=0;
        barrier();
        put(RX+TAIL,i);
        next_rx=(i+1)%COUNT;
        return n;
    }
    case Q9D_WRITE: {
        if(trace && sent<5)
            trace("Ethernet: TX %u head %u tail %u done %u RX %u head %u discarded %u link %u\n",
                  sent,get(TX+HEAD),get(TX+TAIL),tx[0].status&1,received,get(RX+HEAD),discarded,(get(STATUS)>>1)&1);
        unsigned i=next_tx;
        if(b<14 || b>1514 || !(tx[i].status&1)) return -1;
        barrier();
        memcpy(packets[COUNT+i],(void *)a,b);
        tx[i].control=b|(11U<<24); /* EOP, IFCS, report status */
        tx[i].status=0;
        barrier();
        next_tx=(i+1)%COUNT;
        sent++;
        put(TX+TAIL,next_tx);
        return 0;
    }
    default: return -1;
    }
}
