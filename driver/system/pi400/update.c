/* Explicit, polled CDC RAM update. No SD writes and no background activation. */
#include "maintenance.h"
#include "pi400/native/update_format.h"
#include "fdt/memory.h"
extern int q9_pi_memory_reservations(struct q9_memory_map *);
#include <stdint.h>
#include <string.h>
extern void q9_pi_put(unsigned char);
extern void q9_pi_usb_update_poll(void);
extern int q9_pi_usb_ready(void);
extern void q9_pi_usb_quiet(int);
extern int q9_pi_keyboard_getchar(void);
extern int q9_pi_keyboard_stop(void);
extern uint32_t q9_pi_millis(void) __attribute__((visibility("hidden")));
extern const unsigned char q9_update_jump_start[] __attribute__((visibility("hidden")));
extern const unsigned char q9_update_jump_end[] __attribute__((visibility("hidden")));
static const void *saved_tree;
void q9_pi_update_tree(const void *tree) { saved_tree=tree; }
static void say(const char *s) { while(*s) q9_pi_put((unsigned char)*s++); }
static int cancelled(void) { return q9_pi_keyboard_getchar()==27; }
static int send(const char *s)
{
    uint32_t start=q9_pi_millis();
    while(*s) {
        q9_pi_usb_update_poll();
        if((uint32_t)(q9_pi_millis()-start)>3000 || !q9_pi_cdc_connected()) return 0;
        if(q9_pi_cdc_write_available()) q9_pi_cdc_write_char(*s++);
    }
    q9_pi_cdc_write_flush();return 1;
}
static int receive(unsigned char *p,unsigned size)
{
    uint32_t start=q9_pi_millis();
    while(size) {
        q9_pi_usb_update_poll();
        if(cancelled() || !q9_pi_cdc_connected() || (uint32_t)(q9_pi_millis()-start)>10000) return 0;
        unsigned n=q9_pi_cdc_read(p,size);
        p+=n;size-=n;
    }
    return 1;
}
static int available(const struct q9_memory_map *map,uint64_t base,uint64_t size)
{
    for(unsigned i=0;i<map->count;i++)
        if(base>=map->range[i].start && base+size<=map->range[i].end) return 1;
    return 0;
}
static int staging_ready(void)
{
    const unsigned char *tree=saved_tree;
    if(!q9_pi_usb_ready() || !tree || tree[0]!=0xd0 || tree[1]!=0x0d || tree[2]!=0xfe || tree[3]!=0xed) {
        say("Update unavailable: USB or firmware tree missing.\r\n");return -1;
    }
    uint64_t control;__asm__ volatile("mrs %0,sctlr_el1":"=r"(control));
    if((control&5)==4) { say("Update requires mapped or uncached RAM.\r\n");return -1; }
    uint32_t tree_size=(uint32_t)tree[4]<<24|(uint32_t)tree[5]<<16|(uint32_t)tree[6]<<8|tree[7];
    if(tree_size<40 || tree_size>256*1024) return -1;
    struct q9_memory_map map;
    if(!q9_memory_parse(tree,tree_size,&map) || !q9_pi_memory_reservations(&map) ||
       !available(&map,Q9_UPDATE_STAGE,Q9_UPDATE_LIMIT) ||
       !available(&map,Q9_UPDATE_DTB,256*1024) || !available(&map,Q9_UPDATE_JUMP,4096)) {
        say("Update unavailable: staging RAM is reserved or absent.\r\n");return -1;
    }
    return (int)tree_size;
}
#ifdef Q9A_WIFI_PROBE
#include "../../network/pi400/trial.h"
static unsigned read_trial(const char *path,void *dst,unsigned cap)
{
    if(!send("\nQ9WIFI ") || !send(path) || !send("\n")) return 0;
    unsigned char header[4];
    if(!receive(header,4)) return 0;
    unsigned n=update_le32(header);
    return n && n<=cap && q9_update_blocks(dst,n,send,receive)?n:0;
}
int64_t q9_trial_transport(uint64_t op,uintptr_t a,uintptr_t n)
{
    if(op==Q9D_READ) { q9_pi_usb_update_poll();return q9_pi_keyboard_getchar(); }
    if(op==Q9D_WRITE) { q9_pi_put((unsigned char)a);return 0; }
    if(op==Q9D_RX_READ && a && n==sizeof(struct trial_read)) {
        const struct trial_read *r=(void *)a;
        return read_trial(r->name,r->dst,r->capacity);
    }
    if(op==Q9D_TX_FLUSH) return send(a?"\nQ9UPDATE ERROR\n":"\nQ9WIFI COMPLETE\n");
    return -208;
}
int q9_pi_radio_trial(const struct q9a_control_config *config,int join)
{
    struct q9a_driver_instance radio;
    if(staging_ready()<0 || !q9_pi_cdc_connected() || !config->acquire ||
       config->acquire(config->module_context,"wifipi",14,0,&radio)) return -1;
    struct radio_trial trial={config->self,(void *)(uintptr_t)Q9_UPDATE_STAGE,Q9_UPDATE_LIMIT,join};
    q9_pi_cdc_read_flush();
    int rc=(int)q9a_driver_call(&radio,Q9D_PROBE,(uintptr_t)&trial,sizeof trial);
    q9_pi_cdc_read_flush();
    return rc;
}
#endif
int q9_pi_update(void)
{
    unsigned char *stage=(void *)(uintptr_t)Q9_UPDATE_STAGE;
    const unsigned char *tree=saved_tree;
    int tree_size=staging_ready();
    if(tree_size<0) return -1;
    say("USB RAM update: start the Mac sender. Escape cancels; waiting 60 seconds.\r\n");
    q9_pi_usb_quiet(1);
    if(!q9_pi_cdc_connected()) q9_pi_usb_reconnect();
    uint32_t start=q9_pi_millis(),last=start-1000;int announced=0;
    while(1) {
        q9_pi_usb_update_poll();
        uint32_t now=q9_pi_millis();
        if(cancelled() || now-start>60000) goto failed;
        if(q9_pi_cdc_connected()) {
            if(!announced) { q9_pi_cdc_read_flush();announced=1; }
            if(now-last>=1000) { if(!send("Q9UPDATE READY 1\n")) goto failed;last=now; }
            if(q9_pi_cdc_available()) break;
        }
    }
    uint32_t size=q9_update_receive(stage,send,receive);
    if(!size) goto failed;
    /* Preserve firmware data and executable handoff before replacing boot RAM. */
    memcpy((void *)(uintptr_t)Q9_UPDATE_DTB,tree,tree_size);
    size_t jump_size=(size_t)(q9_update_jump_end-q9_update_jump_start);
    if(jump_size>4096) goto failed;
    memcpy((void *)(uintptr_t)Q9_UPDATE_JUMP,q9_update_jump_start,jump_size);
    /* Halt xHCI DMA before its old rings and contexts can be overwritten. */
    if(q9_pi_keyboard_stop()) { say("Update stopped: USB host did not halt.\r\n");goto failed; }
    (void)send("Q9UPDATE BOOTING\n");
    start=q9_pi_millis();
    while((uint32_t)(q9_pi_millis()-start)<100) q9_pi_usb_update_poll();
    q9_pi_cdc_stop();
    __asm__ volatile("msr daifset,#15; dsb sy; ic iallu; dsb sy; isb":::"memory");
    ((void (*)(const void *,uint64_t,const void *))(uintptr_t)Q9_UPDATE_JUMP)(stage,size,(const void *)(uintptr_t)Q9_UPDATE_DTB);
    __builtin_unreachable();
failed:
    (void)send("Q9UPDATE ERROR\n");
    q9_pi_cdc_read_flush();q9_pi_usb_quiet(0);
    say("Update cancelled or rejected; current Q9 retained.\r\n");
    (void)q9_pi_usb_status();return -1;
}
