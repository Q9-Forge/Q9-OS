/* BCM2835 Zero W board binding. Identify the SDIO card and silicon. */
#include "bcm_board.h"
#include "q9driver.h"
#include "../brcm/firmware.h"
#include "../brcm/scan.h"
#include "../../block/sd/bcm/firmware.h"
#define SD_BASE 0x20300000U
#include "../../block/sd/bcm/registers.h"

static struct q9a_driver_services services;
static struct q9_sd host;
static struct brcm_boot boot;
static int station_ready;
static struct q9_wifi_join profile;
static struct brcm_scan scan;
static volatile uint32_t *const gpio=(void *)0x20200000;
static void wait_ms(unsigned ms)
{
    uint32_t t=millis(0);
    while((uint32_t)(millis(0)-t)<ms) {}
}
static void pin(unsigned n,unsigned mode)
{
    unsigned shift=n%10*3;
    gpio[n/10]=(gpio[n/10]&~(7U<<shift))|(mode<<shift);
    q9_bcm_barrier();
}
static void pulls(unsigned mask,unsigned mode)
{
    gpio[37]=mode;
    q9_bcm_barrier();
    wait_ms(1);
    gpio[39]=mask;
    q9_bcm_barrier();
    wait_ms(1);
    gpio[37]=0;
    gpio[39]=0;
    q9_bcm_barrier();
}
static int prepare(void)
{
    /* GPIO41 WL_ON stays low until the reference clock and bus are ready. */
    gpio[11]=1U<<(41-32);
    pin(41,1);
    wait_ms(20);
    volatile uint32_t *gpclk2=(void *)0x20101080;
    /* 19.2 MHz oscillator, 12 fractional bits, 32768 Hz output. */
    gpclk2[0]=0x5a000001;
    q9_bcm_barrier();
    uint32_t t=millis(0);
    while(gpclk2[0]&0x80) if((uint32_t)(millis(0)-t)>=20) return -1;
    gpclk2[1]=0x5a000000|2400000;
    gpclk2[0]=0x5a000211;
    q9_bcm_barrier();
    pin(43,4);
    pulls((1U<<11)|(1U<<2),0);
    pulls(0xf8,2);
    for(unsigned i=34;i<=39;i++) pin(i,7);
    gpio[8]=1U<<(41-32);
    q9_bcm_barrier();
    wait_ms(200);
    return 0;
}
static void text(const char *s)
{
    while(*s) services.diagnostic((uint8_t)*s++);
}
static void hex(uint32_t v,unsigned digits)
{
    while(digits) services.diagnostic("0123456789abcdef"[(v>>(4*--digits))&15]);
}
static void decimal(unsigned v)
{
    if(v>=10) decimal(v/10);
    services.diagnostic('0'+v%10);
}
static void report_scan(struct brcm_scan *s)
{
    text("Wi-Fi: ");decimal(s->count);
    if(s->overflow) text("+");
    text(s->complete?" access points (passive)":" access points (incomplete)");
    if(!s->complete) { text(" events ");decimal(s->events);text(" status ");hex(s->status,8); }
    text("\r\n");

}
static int probe(const struct q9_firmware_source *source)
{
    volatile uint32_t msg[7] __attribute__((aligned(16)))={28,0,0x10002,4,0,0,0};
    if(!services.mailbox(msg) || msg[4]!=0x80000004) {
        text("Wi-Fi: unknown board, probe skipped\r\n");
        return -1;
    }
    /* New revision encoding, BCM2835 processor, model 0x0c. */
    if((msg[5]&0x80fff0)!=0x8000c0) {
        text("Wi-Fi: no Zero W binding for revision ");hex(msg[5],8);text("\r\n");
        return 0;
    }
    if(((gpio[4]>>24)&63)!=0x24 || (gpio[5]&0xfff)!=0x924) {
        text("Wi-Fi: SD1 still in use, probe skipped\r\n");
        return -1;
    }
    uint32_t hz;
    if(q9_sd_clock(services.mailbox,Q9_SD_EMMC,&hz,0) || prepare()) {
        text("Wi-Fi: clock setup failed\r\n");
        return -1;
    }
    const struct q9_sd_io io={0,read_register,write_register,millis};
    station_ready=0;
    struct q9_sdio_id id;
    if(q9_sdio_discover(&host,&io,hz,&id)) {
        text("Wi-Fi: SDIO error ");hex((uint32_t)-host.error,1);text(" CMD");
        if(host.last_command>=10) services.diagnostic('0'+host.last_command/10);
        services.diagnostic('0'+host.last_command%10);
        text(" IRQ ");hex(host.last_irq,8);
        text(" response ");hex(host.last_response,8);text("\r\n");
        return -1;
    }
    text("Wi-Fi: SDIO ");hex(id.vendor,4);text(":");hex(id.device,4);
    int known=id.vendor==BRCM_SDIO_VENDOR && id.device==BRCM_SDIO_43430;
    text(", functions ");hex(id.functions,1);text("\r\n");
    if(!known) return 0;
    uint32_t chip;
    int error=q9_brcm_chip(&host,&id,&chip);
    if(error) {
        text("BCM43430 probe error ");hex((uint32_t)-error,1);
        text(" CMD");hex(host.last_command==53?0x53:0x52,2);
        text(" IRQ ");hex(host.last_irq,8);text(" response ");hex(host.last_response,8);text("\r\n");
        return -1;
    }
    text("BCM43430 revision ");hex(chip>>16,1);text(" ChipCommon ");hex(chip,8);text("\r\n");
    if(!source || chip!=0x1541a9a6) return 0;
    boot.host=&host;
    error=brcm_start(&boot,source);
    if(!error) {
        text("Wi-Fi: firmware replied SDPCM v4 mailbox ");hex(boot.mail,8);text("\r\n");
        error=brcm_control(&boot,source);
        if(boot.version[0]) { text("Wi-Fi: ");text(boot.version);text("\r\n"); }
    }
    if(!error) {
        text("Wi-Fi: regulatory data accepted\r\n");
        error=brcm_passive_scan(&boot,&scan);
        report_scan(&scan);
        station_ready=!error;
    }
    if(error) {
        text("Wi-Fi: ");
        text(boot.stage);text(" error ");hex((uint32_t)-error,1);
        text(" detail ");hex(boot.detail,8);text(" IRQ ");hex(host.last_irq,8);
        text(" R5 ");hex(host.last_response,8);text("\r\n");
        text("mailbox ");hex(boot.mail,8);text(" CLM bytes ");hex(boot.clm,4);text("\r\n");
    }
    return error;
}
int64_t q9a_driver_dispatch(void *data,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)data;
    if(op==Q9D_STOP || op==Q9D_START || op==Q9D_PROBE)
        q9_clear_private(&profile,sizeof profile);
    if(op==Q9D_STOP) { station_ready=0;return 0; }
    if(op==Q9D_START && a && b==sizeof services) {
        const struct q9a_driver_services *s=(const void *)a;
        if(s->abi!=Q9A_DRIVER_ABI || !s->mailbox || !s->diagnostic) return -1;
        services=*s;
        return 0;
    }
    if(op==Q9D_PROBE && services.mailbox) return probe(b==sizeof(struct q9_firmware_source)?(const void *)a:0);
    if(!station_ready) return -1;
    if(op==Q9D_STATUS && a && b==sizeof(struct q9_wifi_join)) {
        const struct q9_wifi_join *j=(const void *)a;
        return brcm_scan_contains(&scan,j->ssid,j->ssid_len);
    }
    if(op==Q9D_STATUS && a && b==6 && boot.keyed && boot.link) {
        for(unsigned i=0;i<6;i++) ((uint8_t *)a)[i]=boot.mac[i];
        return 0;
    }
    if(op==Q9D_STATUS && !a && !b) return 1;
    if(op==Q9D_NET_MTU) return 480;
    /* Pace inbound bursts while the polled SDIO FIFO is being drained. */
    if(op==Q9D_NET_RX_BURST) return 1;
    if(op==Q9D_CONNECTED) return boot.link && boot.keyed;
    if(op==Q9D_CONTROL && a && b==sizeof(struct q9_wifi_join)) {
        const struct q9_wifi_join *join=(const void *)a;
        q9_clear_private(&profile,sizeof profile);
        if(join->binary_pmk && join->key_len==32 && join->ssid_len && join->ssid_len<=32)
            profile=*join;
        int rc=brcm_join(&boot,(void *)a);
        if(rc) {
            text("Wi-Fi: failed at ");text(boot.stage);text(" error ");decimal(-rc);
            text(" join ");hex(boot.join_status,8);text(" auth ");hex(boot.auth_status,8);
            text(" link ");decimal(boot.link);text("\r\n");
        } else text("Wi-Fi: WPA2 authenticated\r\n");
        return rc;
    }
    if(op==Q9D_RECONNECT && profile.binary_pmk) {
        struct q9_wifi_join retry=profile;
        return brcm_join(&boot,&retry);
    }
    if(op==Q9D_READ && a) return brcm_receive(&boot,(void *)a,b);
    if(op==Q9D_WRITE && a) return brcm_send(&boot,(const void *)a,b);
    return -1;
}
