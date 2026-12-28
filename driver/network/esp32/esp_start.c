/* IDF runtime side. Requires an initialized PHY environment, event loop
 * and task services. Never invoke from the Q9 call0 execution context. */
#include "radio.h"
#include "esp_start.h"
#include "esp_event.h"

static uint32_t edges;

static void change(void *arg,esp_event_base_t base,int32_t id,void *payload)
{
    if(id==WIFI_EVENT_STA_CONNECTED || id==WIFI_EVENT_STA_DISCONNECTED) {
        /* Even a rapid down/up pair must invalidate the previous lease. */
        uint32_t old=__atomic_load_n(&edges,__ATOMIC_RELAXED);
        if((old&1)!=(id==WIFI_EVENT_STA_CONNECTED))
            __atomic_store_n(&edges,old+1,__ATOMIC_RELEASE);
    }
}

/* Call periodically from one worker. Never block the SDK event task on TX. */
int q9_radio_poll(void)
{
    static uint32_t seen;
    uint32_t now=__atomic_load_n(&edges,__ATOMIC_ACQUIRE);
    if(now!=seen) {
        q9_radio_link(0);
        if(now&1) q9_radio_link(1);
        seen=now;
    }
    return q9_radio_service();
}

/* One startup per radio lifetime. The caller supplies a temporary station
 * configuration and clears it after return. No flash credential storage. */
int q9_radio_start(struct esp_sta *s,wifi_config_t *config)
{
    if(!s) return ESP_ERR_INVALID_ARG;
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable=0;
    init.dynamic_rx_buf_num=8;
    init.dynamic_tx_buf_num=8;
    int rc=esp_wifi_init(&init);
    if(rc) return rc;
    rc=esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if(!rc) rc=esp_wifi_set_mode(WIFI_MODE_STA);
    if(!rc && config) rc=esp_wifi_set_config(WIFI_IF_STA,config);
    if(rc) goto fail;
    esp_event_handler_instance_t event;
    rc=esp_event_handler_instance_register(WIFI_EVENT,ESP_EVENT_ANY_ID,change,NULL,&event);
    if(rc) goto fail;
    rc=esp_wifi_start();
    if(!rc) {
        /* Avoid DTIM bursts overflowing the two-frame receive queue. */
        rc=esp_wifi_set_ps(WIFI_PS_NONE);
        if(!rc) rc=q9_radio_bind(s);
        if(!rc) return config ? esp_wifi_connect() : ESP_OK;
        esp_wifi_stop();
    }
    esp_event_handler_instance_unregister(WIFI_EVENT,ESP_EVENT_ANY_ID,event);
fail:
    esp_wifi_deinit();
    return rc;
}

/* Blocking, for startup before joining only. Discard all AP records. */
int q9_radio_scan(uint16_t *count)
{
    if(!count) return ESP_ERR_INVALID_ARG;
    *count=0;
    wifi_scan_config_t opts={.scan_type=WIFI_SCAN_TYPE_PASSIVE};
    int rc=esp_wifi_scan_start(&opts,true);
    if(rc) return rc;
    rc=esp_wifi_scan_get_ap_num(count);
    int clear=esp_wifi_clear_ap_list();
    return rc ? rc : clear;
}
