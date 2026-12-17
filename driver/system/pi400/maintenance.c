/* Optional descriptor-selected maintenance service. The kernel does not know
 * this module's name, USB transport, input source or diagnostic device. */
#include "maintenance.h"
#ifdef Q9A_WIFI_PROBE
extern int64_t q9_trial_transport(uint64_t,uintptr_t,uintptr_t);
extern int q9_pi_radio_trial(const struct q9a_control_config *,int);
#endif
static struct q9a_control_config config;
static int64_t invoke_serial(uint64_t op,uintptr_t a,uintptr_t b)
{ return q9a_driver_call(&config.console.mirror,op,a,b); }
static void diagnostic(unsigned char c)
{ (void)q9a_driver_call(&config.console.output,Q9D_WRITE,c,0); }
void q9_pi_put(unsigned char c)
{ diagnostic(c);(void)invoke_serial(Q9D_WRITE,c,0); }
int q9_pi_keyboard_getchar(void)
{ return (int)q9a_driver_call(&config.console.input,Q9D_READ,0,0); }
int q9_pi_keyboard_stop(void)
{ return config.quiesce?config.quiesce(config.context):-1; }
uint32_t q9_pi_millis(void)
{
    uint64_t counter,frequency;
    __asm__ volatile("mrs %0,cntpct_el0":"=r"(counter));
    __asm__ volatile("mrs %0,cntfrq_el0":"=r"(frequency));
    return (uint32_t)(counter/(frequency/1000));
}
int q9_pi_usb_ready(void) { return config.console.mirror.entry!=0; }
void q9_pi_usb_update_poll(void) { (void)invoke_serial(Q9D_POLL,0,0); }
void q9_pi_usb_quiet(int enabled) { (void)invoke_serial(Q9D_QUIET,(uintptr_t)enabled,0); }
int q9_pi_cdc_connected(void) { return invoke_serial(Q9D_CONNECTED,0,0)>0; }
unsigned q9_pi_cdc_available(void) { return (unsigned)invoke_serial(Q9D_RX_COUNT,0,0); }
unsigned q9_pi_cdc_read(void *p,unsigned n) { return (unsigned)invoke_serial(Q9D_RX_READ,(uintptr_t)p,n); }
unsigned q9_pi_cdc_write_available(void) { return (unsigned)invoke_serial(Q9D_TX_SPACE,0,0); }
void q9_pi_cdc_write_char(unsigned char c) { (void)invoke_serial(Q9D_TX_WRITE,(uintptr_t)&c,1); }
void q9_pi_cdc_write_flush(void) { (void)invoke_serial(Q9D_TX_FLUSH,0,0); }
void q9_pi_cdc_read_flush(void) { (void)invoke_serial(Q9D_RX_CLEAR,0,0); }
void q9_pi_cdc_stop(void) { (void)invoke_serial(Q9D_STOP,0,0); }
void q9_pi_usb_reconnect(void) { (void)invoke_serial(Q9D_RECONNECT,0,0); }
static void status_text(const char *s) { while(*s) diagnostic((unsigned char)*s++); }
static void status_hex(uint32_t n) {
    for(unsigned i=0;i<8;i++) diagnostic("0123456789abcdef"[(n>>(28-4*i))&15]);
}
int q9_pi_usb_status(void)
{
    struct q9a_usb_status s;
    if(invoke_serial(Q9D_STATUS,(uintptr_t)&s,sizeof(s))) return -1;
    status_text("USB init/mounted/open: ");status_hex(s.initialized);diagnostic(' ');status_hex(s.mounted);diagnostic(' ');status_hex(s.connected);
    status_text("\r\nUSB resets/enumerations/descriptors: ");status_hex(s.resets);diagnostic(' ');status_hex(s.enumerations);diagnostic(' ');status_hex(s.descriptors);
    status_text("\r\nOTG/INT/MASK/CONFIG: ");status_hex(s.gotgctl);diagnostic(' ');status_hex(s.gintsts);diagnostic(' ');status_hex(s.gintmsk);diagnostic(' ');status_hex(s.gusbcfg);
    status_text("\r\nAHB/DCTL/DSTS/CLOCK: ");status_hex(s.gahbcfg);diagnostic(' ');status_hex(s.dctl);diagnostic(' ');status_hex(s.dsts);diagnostic(' ');status_hex(s.pcgcctl);
    status_text("\r\nCORE/HW2/HW4: ");status_hex(s.gsnpsid);diagnostic(' ');status_hex(s.ghwcfg2);diagnostic(' ');status_hex(s.ghwcfg4);
    status_text("\r\nRX/events/setup: ");status_hex(s.rx_events);diagnostic(' ');status_hex(s.last_rx);diagnostic(' ');status_hex(s.setup_events);
    status_text("\r\nEP0 ctl/size/irq/DCFG: ");status_hex(s.outctl);diagnostic(' ');status_hex(s.outsize);diagnostic(' ');status_hex(s.outint);diagnostic(' ');status_hex(s.dcfg);
    status_text("\r\nSETUP words: ");status_hex(s.setup0);diagnostic(' ');status_hex(s.setup1);
    status_text("\r\nINCTL/TXFIFO/RXFIFO/HW3: ");status_hex(s.inctl);diagnostic(' ');status_hex(s.txfifo);diagnostic(' ');status_hex(s.rxfifo);diagnostic(' ');status_hex(s.ghwcfg3);
    status_text("\r\n");return 0;
}

extern void q9_pi_update_tree(const void *);
extern int q9_pi_update(void);
int64_t q9a_driver_dispatch(void *data,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)data;
    if(op==Q9D_START) {
        if(!a || b!=sizeof(config)) return -1;
        config=*(const struct q9a_control_config *)a;
        q9_pi_update_tree(config.boot_context);
        return config.console.mirror.entry && config.quiesce?0:-1;
    }
    if(op==Q9D_STOP) return 0;
    if(op==Q9D_CONTROL) {
        if(a==2) return q9_pi_update();
        if(a==3) return q9_pi_usb_status();
#ifdef Q9A_WIFI_PROBE
        if(a==5 || a==6) {
            return q9_pi_radio_trial(&config,a==6);
        }
#endif
    }
#ifdef Q9A_WIFI_PROBE
    return q9_trial_transport(op,a,b);
#else
    return -208;
#endif
}
