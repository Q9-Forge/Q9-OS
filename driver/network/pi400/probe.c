/* BCM2711 Pi 400. SD1 drives the radio, EMMC2 remains with the SD driver.
 * GPIO34..39 are ALT3. WL_ON is line 1 on the firmware GPIO expander. */
#include "bcm_board.h"
#include "q9driver.h"
#include "probe.h"
#include "../../block/sd/bcm/firmware.h"
#define SD_BASE 0xfe300000U
#include "../../block/sd/bcm/registers.h"

static void wait_ms(unsigned n)
{
    uint32_t t=millis(0);
    while(millis(0)-t<n) {}
}
static void text(const struct q9a_driver_services *s,const char *p)
{
    while(*p) s->diagnostic(*p++);
}
static void hex(const struct q9a_driver_services *s,uint32_t n,unsigned digits)
{
    while(digits) s->diagnostic("0123456789abcdef"[(n>>(4*--digits))&15]);
}
int q9_pi400_radio_off(const struct q9a_driver_services *s)
{
    uint32_t v;
    return q9_sd_property(s->mailbox,0x38041,129,0,&v,NULL);
}
static int enable(const struct q9a_driver_services *s)
{
    uint32_t v;
    volatile uint32_t *gpio=(void *)(uintptr_t)0xfe200000;
    if(q9_pi400_radio_off(s)) return -1;
    wait_ms(20);
    /* GPPUPPDN2: CLK floating, CMD and four data lines pulled up. */
    gpio[0xec/4]=(gpio[0xec/4]&~0xfff0U)|0x5540U;
    gpio[3]=(gpio[3]&~0x3ffff000U)|0x3ffff000U;
    q9_bcm_barrier();
    if(q9_sd_property(s->mailbox,0x38041,129,1,&v,NULL)) return -1;
    wait_ms(200);
    return 0;
}
int q9_pi400_wifi_probe(const struct q9a_driver_services *s,struct pi400_station *station,const struct q9_firmware_source *src,int cooperative)
{
    if(!s || s->abi!=Q9A_DRIVER_ABI || !s->mailbox || !s->diagnostic || !station) return -1;
    struct q9_sd *host=&station->host;
    station->ready=station->uploading=station->scanning=0;
    volatile uint32_t msg[7] __attribute__((aligned(16)))={28,0,0x10002,4,0,0,0};
    if(!s->mailbox(msg) || msg[4]!=0x80000004 || (msg[5]&0x80fff0)!=0x803130) {
        text(s,"Wi-Fi: unsupported board\r\n");return -1;
    }
    q9_bcm_clock_init();
    uint32_t hz;
    if(q9_sd_clock(s->mailbox,Q9_SD_EMMC,&hz,NULL)) {
        text(s,"Wi-Fi: SD1 clock unavailable\r\n");return -1;
    }
    if(enable(s)) { text(s,"Wi-Fi: power control failed\r\n");return -1; }
    const struct q9_sd_io io={0,read_register,write_register,millis};
    struct q9_sdio_id id;
    int rc=q9_sdio_discover(host,&io,hz,&id);
    if(!rc) {
        text(s,"Wi-Fi: SDIO ");hex(s,id.vendor,4);text(s,":");hex(s,id.device,4);
        text(s," functions ");hex(s,id.functions,1);text(s,"\r\n");
        uint32_t chip;
        rc=q9_brcm_chip(host,&id,&chip);
        if(!rc) {
            text(s,"Wi-Fi: ChipCommon ");hex(s,chip,8);text(s,"\r\n");
            if(!src) return 0;
            if(chip!=BRCM_43456_ID) return Q9_SD_UNSUPPORTED;
            struct brcm_boot *b=&station->boot;
            b->host=host;
            if(cooperative) {
                rc=brcm_start_begin(b,src,chip);
                station->uploading=!rc;
                return rc;
            }
            rc=brcm_start_chip(b,src,chip);
            if(!rc) {
                text(s,"Wi-Fi: mailbox ");hex(s,b->mail,8);text(s,"\r\n");
                rc=brcm_control(b,src);
            }
            if(!rc) {
                text(s,"Wi-Fi: version OK, CLM bytes ");hex(s,b->clm,8);text(s,"\r\n");
                struct brcm_scan *scan=&station->scan;
                rc=brcm_passive_scan(b,scan);
                if(!rc) {
                    text(s,"Wi-Fi: passive scan count 0x");hex(s,scan->count,2);text(s,"\r\n");
                    station->ready=1;
                    return 0;
                }
            }
            text(s,"Wi-Fi: failed at ");text(s,b->stage);text(s," detail ");hex(s,b->detail,8);text(s,"\r\n");
        }
    }
    text(s,"Wi-Fi: error ");hex(s,-rc,2);text(s," CMD ");hex(s,host->last_command,2);
    text(s," IRQ ");hex(s,host->last_irq,8);text(s,"\r\n");
    return rc;
}
