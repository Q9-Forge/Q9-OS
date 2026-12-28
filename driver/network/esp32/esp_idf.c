/* Radio side only. Build with Espressif's windowed ABI. No Q9 calls here. */
#include "station.h"
#include "radio.h"
#include "esp_wifi.h"
#include "esp_private/wifi.h"

/* The SDK exposes one STA callback without a context argument. Bind once
 * before association. The caller owns the shared storage for radio lifetime. */
static struct esp_sta *station;

static esp_err_t receive(void *data,uint16_t len,void *handle)
{
    struct esp_sta *s=__atomic_load_n(&station,__ATOMIC_ACQUIRE);
    if(s) sta_push(&s->rx,sta_load(&s->generation),data,len);
    if(handle) esp_wifi_internal_free_rx_buffer(handle);
    return ESP_OK;
}

int q9_radio_bind(struct esp_sta *s)
{
    if(!s || station) return ESP_ERR_INVALID_STATE;
    int rc=esp_wifi_get_mac(WIFI_IF_STA,s->mac);
    if(rc) return rc;
    __atomic_store_n(&station,s,__ATOMIC_RELEASE);
    rc=esp_wifi_internal_reg_rxcb(WIFI_IF_STA,receive);
    if(rc) __atomic_store_n(&station,NULL,__ATOMIC_RELEASE);
    return rc;
}

/* Serialize these calls on the radio worker, forwarding STA connected and
 * disconnected events in order. IDF copies the transmit buffer on success. */
void q9_radio_link(int connected)
{
    if(station) sta_link(station,connected);
}

int q9_radio_service(void)
{
    struct esp_sta *s=station;
    if(!s) return ESP_ERR_INVALID_STATE;
    uint32_t g=sta_load(&s->generation);
    if(sta_load(&s->reconnect)) {
        sta_store(&s->reconnect,0);
        if(!(g&1)) return esp_wifi_connect();
    }
    if(!(g&1)) return ESP_OK;
    for(unsigned i=0;i<ESP_STA_DEPTH;i++) {
        struct esp_sta_frame *f=sta_peek(&s->tx,g);
        if(!f) break;
        int rc=esp_wifi_internal_tx(WIFI_IF_STA,f->bytes,f->length);
        if(rc!=ESP_ERR_NO_MEM) sta_consume(&s->tx);
        if(rc) return rc;
    }
    return ESP_OK;
}
