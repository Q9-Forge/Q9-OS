typedef int esp_event_base_t;
typedef void (*esp_event_handler_instance_t)(void *,int,int32_t,void *);
enum { WIFI_EVENT,ESP_EVENT_ANY_ID,WIFI_EVENT_STA_CONNECTED,WIFI_EVENT_STA_DISCONNECTED };
int esp_event_handler_instance_register(int,int,esp_event_handler_instance_t,void *,esp_event_handler_instance_t *);
int esp_event_handler_instance_unregister(int,int,esp_event_handler_instance_t);
