/* Shared Broadcom EMMC module. Board glue supplies pins, timing and base.
 * Do not touch media until the first explicit probe or block query. */
#include "../../../../include/q9driver.h"
#include "../common/sdhost.h"
#include "firmware.h"
static struct q9a_driver_services services;
static struct q9_sd card;
static unsigned char sector[512],again[512];
#include "registers.h"
#include "../../../../include/q9io_abi.h"
/* The synchronous probe owns the output buffer until dispatch returns. */
static struct q9_block_report *report;
static void emit_report(unsigned char c)
{
    if (!report) services.diagnostic(c);
    else if (report->length < sizeof report->text) report->text[report->length++] = c;
    else report->status = -207;
}
static void text(const char *p) { while(*p) emit_report((unsigned char)*p++); }
static void number(uint64_t v)
{
    char digits[20];unsigned n=0;
    do { digits[n++]=(char)('0'+v%10);v/=10; } while(v);
    while(n) emit_report((unsigned char)digits[--n]);
}
static void hex(uint32_t v)
{ for(unsigned i=0;i<8;i++) emit_report("0123456789abcdef"[(v>>(28-i*4))&15]); }
static uint32_t le32(const unsigned char *p)
{ return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static unsigned le16(const unsigned char *p) { return p[0]|(unsigned)p[1]<<8; }
static int property(uint32_t tag,uint32_t id,uint32_t value,uint32_t *result)
{
    struct q9_sd_reply reply;
    int error=q9_sd_property(services.mailbox,tag,id,value,result,&reply);
    if(error) {
        text("SD mailbox tag/transport/code/length/status/value: ");
        hex(tag);text(" ");hex(reply.transport);text(" ");hex(reply.code);text(" ");
        hex(reply.length);text(" ");hex(reply.status);text(" ");hex(reply.value);text("\r\n");
    }
    return error;
}
static int initialize(void)
{
    uint32_t value,hz;
    card.ready=0;
    q9_bcm_clock_init();
    if(prepare()) return -1;
    if(property(0x28001,0,3,&value) || (value&3)!=1) {
        text("SD: firmware power request failed\r\n");return -1;
    }
    struct q9_sd_reply reply;
    if(q9_sd_clock(services.mailbox,SD_CLOCK,&hz,&reply)) {
        text("SD: " SD_NAME " clock unavailable, measured code/length/id/value: ");
        hex(reply.code);text(" ");hex(reply.length);text(" ");
        hex(reply.status);text(" ");hex(reply.value);text("\r\n");
        return -1;
    }
    const struct q9_sd_io io={0,read_register,write_register,millis};
    return q9_sd_init(&card,&io,hz);
}
static void error(void)
{
    text("SD error ");number((uint64_t)(-card.error));text(" at CMD");number(card.last_command);
    text(" IRQ=");hex(card.last_irq);text(" response=");hex(card.last_response);
    text(" state=");hex(read_register(0,0x24));text(" control=");hex(read_register(0,0x2c));text("\r\n");
}
static int probe(void)
{
    text("SD: probing " SD_NAME " (read only)\r\n");
    if(!card.ready && initialize()) { if(card.error) error();return -1; }
    text("SDHC/SDXC: ");number(card.sectors/2048);text(" MiB, ");number(card.clock/1000000);
    text(" MHz, 1-bit PIO\r\n");
    if(q9_sd_read(&card,0,sector) || q9_sd_read(&card,0,again)) { error();return -1; }
    for(unsigned i=0;i<512;i++) if(sector[i]!=again[i]) {
        card.ready=0;text("SD: repeated sector reads differ\r\n");return -1;
    }
    if(sector[510]!=0x55 || sector[511]!=0xaa) { text("SD: no MBR signature\r\n");return -1; }
    text("SD: sector 0 read twice, matching MBR\r\n");
    for(unsigned i=0;i<4;i++) {
        const unsigned char *p=sector+446+i*16;uint32_t start=le32(p+8),count=le32(p+12);
        if(!p[4] || !count) continue;
        text("Partition ");number(i+1);text(": type ");hex(p[4]);text(", LBA ");number(start);
        text(", ");number(count/2048);text(" MiB");
        if(!start || (uint64_t)start+count>card.sectors) { text(" [invalid bounds]\r\n");continue; }
        if(p[4]!=0xb && p[4]!=0xc && p[4]!=6 && p[4]!=0xe) { text("\r\n");continue; }
        if(q9_sd_read(&card,start,again)) { text("\r\n");error();return -1; }
        if(again[510]==0x55 && again[511]==0xaa && le16(again+11)==512) {
            text("; FAT boot sector, ");number(again[13]);text(" sectors/cluster");
            unsigned reserved=le16(again+14),info=le16(again+48);
            if (report && !le16(again+22) && reserved<count && info && info<reserved) {
                if (q9_sd_read(&card,(uint64_t)start+info,again)) return -1;
                text("\r\n  FSInfo sector ");number(info);text(", free clusters: ");
                uint32_t free_count=le32(again+488);
                if (le32(again)!=0x41615252 || le32(again+484)!=0x61417272 ||
                    le32(again+508)!=0xaa550000 || free_count==UINT32_MAX) text("unknown");
                else number(free_count);
                if (q9_sd_read(&card,(uint64_t)start+reserved,again)) return -1;
                text((le32(again+4)&0x0c000000U)==0x0c000000U?", clean":", dirty or I/O error");
            }
        }
        text("\r\n");
    }
    return 0;
}
int64_t q9a_driver_dispatch(void *data,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)data;
    switch(op) {
    case Q9D_START:
        if(!a || ((const struct q9a_driver_services *)a)->abi!=Q9A_DRIVER_ABI) return -1;
        services=*(const struct q9a_driver_services *)a;
        return services.mailbox && services.diagnostic?0:-1;
    case Q9D_PROBE:return probe();
    case Q9D_BLOCK_REPORT:
        if (!a || b != sizeof(*report) || report) return -225;
        report = (struct q9_block_report *)a;
        report->length = 0;
        report->status = 0;
        if (probe()) report->status = -244;
        report = 0;
        return 0;
    case Q9D_BLOCK_INFO: {
        if(!a || b!=sizeof(struct q9a_block_info)) return -1;
        if(!card.ready && initialize()) return -1;
        *(struct q9a_block_info *)a=(struct q9a_block_info){card.sectors,512,Q9_SD_READ_ONLY};return 0;
    }
    case Q9D_BLOCK_SYNC:return q9_sd_sync(&card);
    case Q9D_BLOCK_READ:case Q9D_BLOCK_WRITE: {
        if(!a || b!=sizeof(struct q9a_block_read)) return -1;
        const struct q9a_block_read *r=(const struct q9a_block_read *)a;
        if(op==Q9D_BLOCK_READ) return q9_sd_read(&card,r->sector,r->buffer);
#if Q9_SD_READ_ONLY
        return -1;
#else
        return q9_sd_write(&card,r->sector,r->buffer);
#endif
    }
    case Q9D_STOP:card.ready=0;return 0;
    default:return -1;
    }
}
