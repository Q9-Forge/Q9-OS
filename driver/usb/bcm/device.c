/* Broadcom DWC2 CDC console. TinyUSB owns EP0/CDC; no Linux services. */
#include "tusb.h"
#include "bcm_board.h"
#define USB_REG(offset) REG32(USB_OTG_GLOBAL_BASE + (offset))
#include "device/dcd.h"
#include <stdint.h>
#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#include "../../../include/q9driver.h"
#include "dwc2_compat.h"
#if CFG_TUH_ENABLED
#include "host.h"
static int host;
int q9_pi_usb_host(void) { return host; }
#endif
static struct q9a_driver_services services;
static void q9_pi_video_put(unsigned char c) { if(services.diagnostic) services.diagnostic(c); }
static unsigned char output[8192];
static unsigned int head,tail,initialized,polling,quiet;
static uint32_t reset_events,enumeration_events,descriptor_requests,rx_events,last_rx,setup_events;
static uint32_t setup_words[2];
extern void __real_dcd_event_handler(dcd_event_t const *,bool);
void __wrap_dcd_event_handler(dcd_event_t const *event,bool in_isr)
{
    if(event->event_id==DCD_EVENT_SETUP_RECEIVED) {
        setup_events++;
        memcpy(setup_words,&event->setup_received,sizeof(setup_words));
    }
    __real_dcd_event_handler(event,in_isr);
}

#if Q9A_PI_DEBUG
static uint32_t debug_last,debug_shown;
static void debug_hex(uint32_t value)
{
    const char digits[]="0123456789abcdef";
    for(unsigned int i=0;i<8;i++) q9_pi_video_put((unsigned char)digits[(value>>(28-4*i))&15]);
}
#endif
uint32_t tusb_time_millis_api(void)
{
    return q9_bcm_millis();
}
static void poll(void)
{
    if(!initialized || polling) return;
    polling=1;

#if Q9A_PI_DEBUG
    uint32_t ms=tusb_time_millis_api();
    if(!debug_shown && ms-debug_last>2000) {
        debug_shown=1;
        const char *label="USB ";while(*label) q9_pi_video_put((unsigned char)*label++);
        debug_hex(USB_REG(0x0014));q9_pi_video_put(' ');
        debug_hex(USB_REG(0x0018));q9_pi_video_put(' ');
        debug_hex(USB_REG(0x000c));q9_pi_video_put(' ');
        debug_hex(USB_REG(0x0804));q9_pi_video_put(' ');
q9_pi_video_put('\r');q9_pi_video_put('\n');
        label="PHY ";while(*label) q9_pi_video_put((unsigned char)*label++);
        debug_hex(USB_REG(0x0000));q9_pi_video_put(' ');
        debug_hex(USB_REG(0x0808));q9_pi_video_put(' ');
        debug_hex(USB_REG(0x0e00));q9_pi_video_put(' ');
        debug_hex(USB_REG(0x0008));q9_pi_video_put(' ');
        debug_hex(USB_REG(0x0040));q9_pi_video_put('\r');q9_pi_video_put('\n');
    }

#endif
    uint32_t events=USB_REG(0x0014)&USB_REG(0x0018);
    if(events&(1U<<12)) reset_events++;
    if(events&(1U<<13)) enumeration_events++;
    if(events&(1U<<4)) { rx_events++;last_rx=USB_REG(0x001c); }
    tusb_int_handler(0,false);
    if(events&(1U<<13)) {
        (void)q9_dwc2_prime_ep0((volatile uint32_t *)(uintptr_t)USB_OTG_GLOBAL_BASE);
        q9_bcm_barrier();
    }
    tud_task_ext(0,false);
    if(tud_cdc_connected()) {
#if Q9A_PI_RECOVERY
        /* Pet the recovery watchdog only once a host has opened the console. */
        REG32(0xfe100024)=0x5a000000|(15U*65536);
        REG32(0xfe10001c)=0x5a000020;
#endif
        while(!quiet && tail!=head && tud_cdc_write_available()) {
            tud_cdc_write_char(output[tail]);tail=(tail+1)%sizeof(output);
        }
        tud_cdc_write_flush();
    }
    polling=0;
}
void q9_pi_put(unsigned char c)
{
    unsigned int next=(head+1)%sizeof(output);
    if(!quiet && next!=tail) { output[head]=c;head=next; }
    poll();
}
static int read_byte(void)
{
    poll();
    unsigned char c;
    return initialized && tud_cdc_available() && tud_cdc_read(&c,1)==1 ? c:-1;
}
void q9_pi_usb_init(void)
{
    if(initialized) return;
    q9_bcm_clock_init();
    volatile uint32_t power[8] __attribute__((aligned(16)))={32,0,0x28001,8,8,3,3,0};
    if(!services.mailbox(power)) return;

#if CFG_TUH_ENABLED
    /* GOTGCTL.ConIDSts is low with the grounded ID pin of an OTG adapter. */
#ifdef Q9_USB_TEST_HOST
    host = 1;
#else
    host = !(USB_REG(0) & (1U << 16));
#endif
    if (host) {
        initialized = q9_pi_host_start();
        return;
    }
#endif
    const tusb_rhport_init_t config={.role=TUSB_ROLE_DEVICE,.speed=TUSB_SPEED_HIGH};
    initialized=tusb_init(0,&config);
    if(initialized) {
        /* A warm firmware boot can leave the host tracking the old gadget.
           Hold soft disconnect long enough for the hub to observe removal. */
        USB_REG(0x0804) |= 1U<<1;
        uint32_t start=tusb_time_millis_api();
        while((uint32_t)(tusb_time_millis_api()-start)<250) {}
        /* Keep detached until slow PCIe/xHCI bring-up has finished. */
    }
#if Q9A_PI_DEBUG
    debug_last=tusb_time_millis_api();
#endif
    const char *status=initialized?"":"USB console initialization failed\r\n";
    while(*status) q9_pi_video_put((unsigned char)*status++);
    if(initialized) {
        /* EP0 must be serviced promptly once the Mac observes connection.
         * PCIe setup above can take seconds and cannot service TinyUSB. */
        USB_REG(0x0804) &= ~(1U<<1);
        uint32_t start=tusb_time_millis_api();
        while(!tud_mounted() && (uint32_t)(tusb_time_millis_api()-start)<1500) poll();
#if Q9A_PI_DEBUG
        const char *link=tud_mounted()?"USB CDC enumerated\r\n":"USB CDC awaiting enumeration\r\n";
        while(*link) q9_pi_put((unsigned char)*link++);
#endif
    }
}
const tusb_desc_device_t device={.bLength=sizeof(tusb_desc_device_t),.bDescriptorType=TUSB_DESC_DEVICE,
    .bcdUSB=0x0200,.bDeviceClass=TUSB_CLASS_MISC,.bDeviceSubClass=MISC_SUBCLASS_COMMON,
    .bDeviceProtocol=MISC_PROTOCOL_IAD,.bMaxPacketSize0=64,.idVendor=0xcafe,.idProduct=0x4009,
    .bcdDevice=0x0100,.iManufacturer=1,.iProduct=2,.iSerialNumber=3,.bNumConfigurations=1};
uint8_t const *tud_descriptor_device_cb(void) { descriptor_requests++;return (uint8_t const *)&device; }
const uint8_t configuration_fs[]={
    TUD_CONFIG_DESCRIPTOR(1,2,0,TUD_CONFIG_DESC_LEN+TUD_CDC_DESC_LEN,0,100),
    TUD_CDC_DESCRIPTOR(0,4,0x81,8,0x02,0x82,64)
};
const uint8_t configuration_hs[]={
    TUD_CONFIG_DESCRIPTOR(1,2,0,TUD_CONFIG_DESC_LEN+TUD_CDC_DESC_LEN,0,100),
    TUD_CDC_DESCRIPTOR(0,4,0x81,8,0x02,0x82,512)
};
uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{ (void)index;return tud_speed_get()==TUSB_SPEED_HIGH?configuration_hs:configuration_fs; }
static const tusb_desc_device_qualifier_t qualifier={.bLength=sizeof(tusb_desc_device_qualifier_t),
    .bDescriptorType=TUSB_DESC_DEVICE_QUALIFIER,.bcdUSB=0x0200,.bDeviceClass=TUSB_CLASS_MISC,
    .bDeviceSubClass=MISC_SUBCLASS_COMMON,.bDeviceProtocol=MISC_PROTOCOL_IAD,
    .bMaxPacketSize0=64,.bNumConfigurations=1,.bReserved=0};
uint8_t const *tud_descriptor_device_qualifier_cb(void) { return (uint8_t const *)&qualifier; }
uint8_t const *tud_descriptor_other_speed_configuration_cb(uint8_t index)
{
    static uint8_t other[sizeof(configuration_fs)];(void)index;
    memcpy(other,tud_speed_get()==TUSB_SPEED_HIGH?configuration_fs:configuration_hs,sizeof(other));
    other[1]=TUSB_DESC_OTHER_SPEED_CONFIG;return other;
}
uint16_t const *tud_descriptor_string_cb(uint8_t index,uint16_t language)
{
    static uint16_t buffer[64];(void)language;
    const char *strings[]={"","Q9 Forge",Q9_USB_PRODUCT,Q9_USB_SERIAL,"Q9 console"};
    unsigned int n=0;
    if(!index) { buffer[1]=0x0409;n=1; }
    else {
        if(index>=sizeof(strings)/sizeof(strings[0])) return 0;
        while(strings[index][n] && n<63) { buffer[1+n]=(unsigned char)strings[index][n];n++; }
    }
    buffer[0]=(uint16_t)(0x0300|((n+1)*2));return buffer;
}
/* Freestanding support not supplied by Q9's small shared string runtime. */
void *memmove(void *dst,const void *src,size_t n)
{
    unsigned char *d=dst;const unsigned char *s=src;
    if(d<s) while(n--) *d++=*s++;
    else while(n) { n--;d[n]=s[n]; }
    return dst;
}

int q9_pi_usb_ready(void) { return initialized; }
void q9_pi_usb_update_poll(void) { poll(); }
void q9_pi_usb_quiet(int enabled)
{
    quiet=(unsigned)enabled;tail=head;
    if(enabled) tud_cdc_write_clear();
}

int64_t q9a_driver_dispatch(void *data,uint64_t operation,uintptr_t a,uintptr_t b)
{
    (void)data;
#if CFG_TUH_ENABLED
    if (host && initialized) {
#ifdef Q9_USB_SERIAL_ID
        if(operation==Q9D_RX_READ || operation==Q9D_RX_CLEAR ||
           operation==Q9D_TX_WRITE || operation==Q9D_TX_FLUSH) {
            int idx=q9_pi_host_serial();
            if(idx<0) return -1;
            if(operation==Q9D_RX_READ) return tuh_cdc_read(idx,(void *)a,b);
            if(operation==Q9D_RX_CLEAR) return tuh_cdc_read_clear(idx);
            if(operation==Q9D_TX_WRITE) return tuh_cdc_write(idx,(const void *)a,b);
            return tuh_cdc_write_flush(idx);
        }
#endif
        switch (operation) {
        case Q9D_POLL: q9_pi_host_poll(); return 0;
        case Q9D_READ: return q9_pi_host_key();
        case Q9D_MOUSE: return q9_pi_host_mouse();
        case Q9D_CONNECTED: return 0;
        case Q9D_STOP: q9_pi_host_stop(); initialized = 0; return 0;
        default: return -1;
        }
    }
#endif
    switch(operation) {
    case Q9D_START:
        if(!a || ((const struct q9a_driver_services *)a)->abi!=Q9A_DRIVER_ABI) return -1;
        services=*(const struct q9a_driver_services *)a;
        if(!services.mailbox) return -1;
        q9_pi_usb_init();return initialized?0:-1;
    case Q9D_READ:return read_byte();
    case Q9D_WRITE:q9_pi_put((unsigned char)a);return 0;
    case Q9D_POLL:poll();return 0;
    case Q9D_STOP:tud_disconnect();USB_REG(0x0008)=0;initialized=0;return 0;
    case Q9D_CONNECTED:return tud_cdc_connected();
    case Q9D_RX_COUNT:return tud_cdc_available();
    case Q9D_RX_READ:return tud_cdc_read((void *)a,(uint32_t)b);
    case Q9D_TX_SPACE:return tud_cdc_write_available();
    case Q9D_TX_WRITE:return tud_cdc_write((const void *)a,(uint32_t)b);
    case Q9D_TX_FLUSH:return tud_cdc_write_flush();
    case Q9D_RX_CLEAR:tud_cdc_read_flush();return 0;
    case Q9D_QUIET:q9_pi_usb_quiet((int)a);return 0;
    case Q9D_RECONNECT: {
        if(!initialized) return -1;
        tud_disconnect();
        uint32_t start=tusb_time_millis_api();
        while((uint32_t)(tusb_time_millis_api()-start)<500) poll();
        tud_connect();return 0;
    }
    case Q9D_STATUS:
        if(!a || b!=sizeof(struct q9a_usb_status)) return -1;
        poll();
        *(struct q9a_usb_status *)a=(struct q9a_usb_status){
            initialized,tud_mounted(),tud_cdc_connected(),reset_events,enumeration_events,descriptor_requests,
            USB_REG(0x0000),USB_REG(0x0014),USB_REG(0x0018),USB_REG(0x000c),
            USB_REG(0x0008),USB_REG(0x0804),USB_REG(0x0808),USB_REG(0x0e00),
            USB_REG(0x0040),USB_REG(0x0048),USB_REG(0x0050),
            rx_events,last_rx,setup_events,USB_REG(0x0b00),USB_REG(0x0b10),USB_REG(0x0b08),USB_REG(0x0800),
            setup_words[0],setup_words[1],USB_REG(0x0900),USB_REG(0x0028),USB_REG(0x0024),USB_REG(0x004c)};
        return 0;
    default:return -1;
    }
}
