/* CPU0 owns SDK resources. Q9 boots on CPU1 with its own cache and vectors. */
#include "shared.h"
#include "resident.h"
#include "esp_timer.h"
#include "../../system/esp32/flash_worker.h"
extern int pbkdf2_sha1(const char *,const uint8_t *,size_t,int,uint8_t *,size_t);
static struct q9_resident service;
static uint32_t millis(void) { return (uint32_t)(esp_timer_get_time()/1000); }
static unsigned reconnect,previous_generation;
static uint32_t retry;
static unsigned delay_seconds=1;
#include "esp_start.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_cpu.h"
#include "esp32/rom/ets_sys.h"
#include "esp32/rom/cache.h"
#include "hal/cpu_utility_ll.h"
#include "heap_memory_layout.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>

#ifndef CONFIG_FREERTOS_UNICORE
#error "The radio may only schedule on core 0"
#endif
SOC_RESERVE_MEMORY_REGION(0x40078000,0x40080000,q9_cache);
SOC_RESERVE_MEMORY_REGION(0x40090000,0x400a0000,q9_iram);
SOC_RESERVE_MEMORY_REGION(0x3ffcb000,0x3ffe0000,q9_dram);
SOC_RESERVE_MEMORY_REGION(0x3ffe0440,0x3ffe4350,q9_low);
SOC_RESERVE_MEMORY_REGION(0x3ffe4350,0x40000000,q9_high);

extern const uint32_t loader[] asm("_binary_loader_raw_start");
extern const uint32_t end_loader[] asm("_binary_loader_raw_end");
extern const uint8_t _iram_end[],_heap_start[];

/* Keep CPU0 out of flash while CPU1 programs its cache mappings. */
static void __attribute__((noinline)) IRAM_ATTR launch(void)
{
    uint32_t ps,start,now;
    __asm__ volatile("rsil %0, 15; rsr %1, ccount":"=a"(ps),"=a"(start)::"memory");
    ets_set_appcpu_boot_addr(Q9_ENTRY);
    do {
        __asm__ volatile("rsr %0, ccount":"=a"(now));
    } while(!sta_load(&Q9_RADIO->booted) && now-start<12000000U);
    __asm__ volatile("wsr %0, ps; rsync"::"a"(ps):"memory");
}

static int start_q9(void)
{
    if((uintptr_t)_iram_end>0x40090000 || (uintptr_t)_heap_start>0x3ffcb000 ||
        (uintptr_t)end_loader-(uintptr_t)loader>16384) return -1;
    volatile uint32_t *out=(void *)0x40090000;
    for(const uint32_t *p=loader;(uintptr_t)p<(uintptr_t)end_loader;p++) *out++=*p;
    __asm__ volatile("memw" ::: "memory");
    Cache_Read_Disable(1);
    Cache_Flush(1);
    DPORT_REG_SET_BIT(DPORT_APP_CACHE_CTRL1_REG,DPORT_APP_CACHE_MMU_IA_CLR);
    mmu_init(1);
    DPORT_REG_CLR_BIT(DPORT_APP_CACHE_CTRL1_REG,DPORT_APP_CACHE_MMU_IA_CLR);
    Cache_Read_Enable(1);
    esp_cpu_unstall(1);
    cpu_utility_ll_enable_clock_and_reset_app_cpu();
    launch();
    if(!sta_load(&Q9_RADIO->booted)) puts("Q9 loader timeout");
    return 0;
}

static int control(struct q9_radio_shared *r,uint32_t op)
{
    if(op==RADIO_SCAN) {
        uint16_t count=0;
        int rc=q9_radio_scan(&count);
        r->count=count;
        return rc;
    }
    if(op==RADIO_DERIVE) {
        r->key[63]=0;
        int rc=r->ssid_len && r->ssid_len<=32 ?
            pbkdf2_sha1((char *)r->key,r->ssid,r->ssid_len,4096,r->pmk,sizeof r->pmk):-1;
        explicit_bzero(r->key,sizeof r->key);
        explicit_bzero(r->ssid,sizeof r->ssid);
        return rc;
    }
    if(op==RADIO_LEAVE) {
        reconnect=service.active=service.leased=service.pending=0;
        sta_store(&r->online,0);
        wifi_config_t empty={0};
        esp_wifi_disconnect();
        return esp_wifi_set_config(WIFI_IF_STA,&empty);
    }
    if(op!=RADIO_JOIN) return ESP_ERR_INVALID_ARG;
    wifi_config_t cfg={0};
    memcpy(cfg.sta.ssid,r->ssid,sizeof r->ssid);
    memcpy(cfg.sta.password,r->key,sizeof r->key);
    memset(r->ssid,0,sizeof r->ssid);
    memset(r->key,0,sizeof r->key);
    cfg.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
    cfg.sta.pmf_cfg.capable=true;
    int rc=esp_wifi_set_config(WIFI_IF_STA,&cfg);
    explicit_bzero(&cfg,sizeof cfg);
    if(!rc) rc=esp_wifi_connect();
    previous_generation=0;
    reconnect=!rc;
    retry=millis()+10000;
    delay_seconds=1;
    return rc;
}

static void run(void *unused)
{
    esp_log_level_set("*",ESP_LOG_NONE);
    struct q9_radio_shared *r=Q9_RADIO;
    memset(r,0,sizeof *r);
#ifdef Q9_EMULATOR
    int rc=-1;
#else
    int rc=esp_event_loop_create_default();
    if(!rc) rc=q9_radio_start(&r->sta,NULL);
#endif
    if(!rc) sta_store(&r->ready,Q9_RADIO_MAGIC);
    if(rc) printf("Radio error %d\n",rc);
    if(start_q9()) { puts("Q9 memory overlap");return; }
    while(!sta_load(&r->booted)) vTaskDelay(1);
    uint32_t active=r->active_bank;
    if(active==0x120000 || active==0x140000) sta_store(&r->flash_ready,Q9_RADIO_MAGIC);
    service.link.dev=(struct q9a_driver_instance){&r->sta,q9_esp_station};
    service.link.millis=millis;
    unsigned failures=0,rx_start=0;
    for(;;) {
        flash_service(r,active);
        sta_store(&r->ms,(uint32_t)(esp_timer_get_time()/1000));
        uint32_t op=sta_load(&r->request);
        if(op && op!=RADIO_PING && op!=RADIO_RESOLVE) {
            r->result=control(r,op);
            sta_store(&r->request,RADIO_IDLE);
        }
        if(!rc) q9_radio_poll();
        uint32_t now=millis();
        unsigned generation=sta_load(&r->sta.generation);
        int up=generation&1;
        if(generation!=previous_generation) {
            service.active=service.leased=service.pending=0;
            previous_generation=generation;
            failures=0;
            if(up) delay_seconds=1;
            retry=up?now:now+1000;
        }
        if(reconnect && !service.active && (int32_t)(now-retry)>=0) {
            if(up) {
                rx_start=service.rx;
                q9_resident_begin(&service);
            }
            else esp_wifi_connect();
            retry=now+delay_seconds*1000;
            delay_seconds=q9_net_backoff(delay_seconds);
        }
        if(op==RADIO_RESOLVE && !service.pending &&
           q9_resident_resolve(&service,r->hostname)) {
            r->result=1;
            sta_store(&r->request,RADIO_IDLE);
            op=RADIO_IDLE;
        }
        int acquiring=service.active && !service.leased;
        int status=q9_resident_poll(&service,op==RADIO_PING);
        if(service.leased) { delay_seconds=1;failures=0; }
        else if(acquiring && !service.active && reconnect && up &&
                q9_radio_rejoin(&failures,service.rx-rx_start)) {
            /* An associated station can stop receiving without a link
             * event. Keep the RAM-only configuration for the next join. */
            esp_wifi_disconnect();
            retry=now+1000;
        }
        if(sta_load(&r->socket_pending)) {
            struct q9_net_job job;
            _Static_assert(sizeof job<=sizeof r->socket_job,"socket mailbox");
            memcpy(&job,r->socket_job,sizeof job);
            r->socket_result=!service.leased ||
                netip_entry(NULL,Q9_NET_PATH_ABI,NULL,&job)!=0;
            memcpy(r->socket_job,&job,sizeof job);
            sta_store(&r->socket_pending,0);
        }
        sta_store(&r->online,service.leased);
        sta_store(&r->rx,service.rx);
        sta_store(&r->tx,service.tx);
        if(op==RADIO_RESOLVE && status!=Q9_PING_PENDING) {
            r->result=status!=Q9_PING_DONE;
            r->resolved=r->result?0:service.job.address;
            sta_store(&r->request,RADIO_IDLE);
        }
        if(op==RADIO_PING && (!service.leased || status!=Q9_PING_PENDING)) {
            r->result=status!=Q9_PING_DONE;
            r->pings=service.serial;
            r->rtt=service.job.rtt;
            sta_store(&r->request,RADIO_IDLE);
        }
        vTaskDelay(1);
    }
}


void app_main(void)
{
    if(xTaskCreate(run,"q9service",8192,NULL,4,NULL)!=pdPASS) puts("Q9 service unavailable");
}
