/* Disposable hardware harness. ESP-IDF supplies tasks and radio only.
 * The IP implementation is the shared Q9 network service, with no lwIP netif. */
#include <stdio.h>
#include "esp_log.h"
#include <esp_event.h>
#include "esp_rom_uart.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_start.h"
#include "station.h"
#include "service.h"

static struct esp_sta sta;
static struct q9_net_service net;

static uint32_t millis(void) { return (uint32_t)(esp_timer_get_time()/1000); }
static void wipe(void *ptr,size_t n)
{
    volatile uint8_t *p=ptr;
    while(n--) *p++=0;
}

static int receive_exact(uint8_t *p,unsigned n)
{
    uint32_t start=millis();
    while(n) {
        if(millis()-start>3000) return -1;
        if(esp_rom_output_rx_one_char(p)==0) { p++;n--; }
        else vTaskDelay(1);
    }
    return 0;
}

/* A local sender supplies two lengths and the raw fields after a marker.
 * No echo, persistent storage, or logs of either field. */
static int join(void)
{
    wifi_config_t config={0};
    uint8_t header[2];
    int rc=-1;
    if(!receive_exact(header,2) && header[0] && header[0]<=32 &&
       header[1]>=8 && header[1]<=63 &&
       !receive_exact(config.sta.ssid,header[0]) &&
       !receive_exact(config.sta.password,header[1])) {
        config.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
        config.sta.pmf_cfg.capable=true;
        rc=esp_wifi_set_config(WIFI_IF_STA,&config);
    }
    wipe(&config,sizeof config);
    if(!rc) rc=esp_wifi_connect();
    return rc;
}

static void trial(void *arg)
{
    int rc=esp_event_loop_create_default();
    if(!rc) rc=q9_radio_start(&sta,NULL);
    printf("Q9 INIT %d\n",rc);
    if(rc) goto done;
    uint16_t n=0;
    rc=q9_radio_scan(&n);
    printf("Q9 SCAN %d %u %lu\n",rc,n,(unsigned long)esp_get_free_heap_size());
    if(rc) goto done;
    for(;;) {
        uint8_t c;
        if(esp_rom_output_rx_one_char(&c)==0 && c==0xa9) break;
        vTaskDelay(1);
    }
    if(join()) { puts("Q9 JOIN ERROR");goto done; }
    uint32_t start=millis();
    while(!(sta_load(&sta.generation)&1)) {
        q9_radio_poll();
        if(millis()-start>20000) { puts("Q9 JOIN TIMEOUT");goto done; }
        vTaskDelay(1);
    }
    puts("Q9 ASSOCIATED");
    struct q9a_driver_instance dev={&sta,q9_esp_station};
    if(q9_net_begin(&net,dev,millis)) { puts("Q9 MAC ERROR");goto done; }
    int ping=0;
    start=millis();
    while(millis()-start<30000) {
        q9_radio_poll();
        q9_net_step(&net);
        if(net.phase==IDLE && net.lease) {
            if(ping) {
                puts(net.result?"Q9 PING ERROR":"Q9 PING OK");
                goto done;
            }
            puts("Q9 DHCP OK");
            if(q9_net_ping(&net)) { puts("Q9 ROUTE ERROR");goto done; }
            ping=1;
        }
        vTaskDelay(1);
    }
    puts("Q9 NETWORK TIMEOUT");
done:
    esp_wifi_stop();
    puts("Q9 END");
    vTaskDelete(NULL);
}

void app_main(void)
{
    esp_log_level_set("*",ESP_LOG_NONE);
    if(xTaskCreate(trial,"q9radio",8192,NULL,4,NULL)!=pdPASS) puts("Q9 TASK ERROR");
}
