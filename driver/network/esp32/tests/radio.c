#include <assert.h>
#include "station.h"
#include "radio.h"
#include "esp_wifi.h"
#include "esp_private/wifi.h"

#include "esp_start.h"
#include "esp_event.h"
static esp_event_handler_instance_t event;
static wifi_rxcb_t rx;
static int released,connects,attempts;
static uint8_t packet[1515]={1};
int esp_wifi_get_mac(int i,uint8_t *mac)
{
    assert(i==WIFI_IF_STA);
    memcpy(mac,"abcdef",6);
    return ESP_OK;
}
int esp_wifi_connect(void) { connects++;return ESP_OK; }
int esp_wifi_internal_reg_rxcb(int i,wifi_rxcb_t cb)
{
    assert(i==WIFI_IF_STA);
    rx=cb;
    return ESP_OK;
}
void esp_wifi_internal_free_rx_buffer(void *p) { assert(p==packet);released++; }
int esp_wifi_internal_tx(int i,void *p,uint16_t n)
{
    assert(i==WIFI_IF_STA && n==1514 && !memcmp(p,packet,n));
    return attempts++ ? ESP_OK : ESP_ERR_NO_MEM;
}
int main(void)
{
    unsigned failures=0;
    assert(q9_radio_rejoin(&failures,0));
    assert(!q9_radio_rejoin(&failures,10));
    assert(q9_radio_rejoin(&failures,12) && !failures);
    assert(!q9_radio_rejoin(&failures,1));
    assert(q9_radio_rejoin(&failures,0) && !failures);
    struct esp_sta s={0};
    uint8_t buf[1514];
    wifi_config_t cfg={0};
    uint16_t count; assert(!q9_radio_scan(&count) && count==5);
    assert(!q9_radio_start(&s,&cfg) && connects==1 && q9_radio_bind(&s));
    assert(q9_esp_station(&s,Q9D_RECONNECT,0,0)<0);
    assert(!q9_radio_poll() && connects==2);
    event(NULL,WIFI_EVENT,WIFI_EVENT_STA_CONNECTED,NULL);
    assert(!q9_radio_poll());
    assert(!q9_esp_station(&s,Q9D_STATUS,(uintptr_t)buf,6));
    assert(!memcmp(buf,"abcdef",6));
    for(int n=1515;n>=1512;n--) assert(!rx(packet,n,packet));
    assert(released==4 && s.rx.head==2);
    packet[0]=2;
    assert(q9_esp_station(&s,Q9D_READ,(uintptr_t)buf,sizeof buf)==1514 && buf[0]==1);
    assert(!q9_esp_station(&s,Q9D_WRITE,(uintptr_t)packet,1514));
    assert(q9_radio_service()==ESP_ERR_NO_MEM && !s.tx.tail);
    assert(!q9_radio_service() && s.tx.tail==1);
    assert(!q9_esp_station(&s,Q9D_WRITE,(uintptr_t)packet,1514));
    event(NULL,WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,NULL);
    event(NULL,WIFI_EVENT,WIFI_EVENT_STA_CONNECTED,NULL);
    assert(!q9_radio_poll());
    assert(!q9_esp_station(&s,Q9D_CONNECTED,0,0));
    assert(!rx(packet,60,packet));
    assert(!q9_esp_station(&s,Q9D_STATUS,(uintptr_t)buf,6));
    assert(q9_esp_station(&s,Q9D_READ,(uintptr_t)buf,sizeof buf)==60 && buf[0]==2);
    assert(!q9_radio_service() && attempts==2);
    return 0;
}

int esp_wifi_init(wifi_init_config_t *p) { assert(!p->nvs_enable);return 0; }
int esp_wifi_set_mode(int i) { assert(i==WIFI_MODE_STA);return 0; }
int esp_wifi_set_storage(int i) { assert(i==WIFI_STORAGE_RAM);return 0; }
int esp_wifi_set_config(int i,wifi_config_t *cfg) { assert(i==WIFI_IF_STA && cfg);return 0; }
int esp_wifi_start(void) { return 0; }
int esp_wifi_stop(void) { return 0; }
int esp_wifi_deinit(void) { return 0; }
int esp_event_handler_instance_register(int base,int id,esp_event_handler_instance_t cb,
                                        void *arg,esp_event_handler_instance_t *out)
{
    assert(base==WIFI_EVENT && id==ESP_EVENT_ANY_ID && !arg);
    event=*out=cb;
    return 0;
}
int esp_event_handler_instance_unregister(int base,int id,esp_event_handler_instance_t cb)
{
    assert(base==WIFI_EVENT && id==ESP_EVENT_ANY_ID && cb==event);
    return 0;
}
int esp_wifi_scan_start(wifi_scan_config_t *p,bool sync)
{ assert(p->scan_type==WIFI_SCAN_TYPE_PASSIVE && sync); return 0; }
int esp_wifi_scan_get_ap_num(uint16_t *n) { *n=5;return 0; }
int esp_wifi_clear_ap_list(void) { return 0; }

int esp_wifi_set_ps(int mode) { assert(mode==WIFI_PS_NONE);return 0; }
