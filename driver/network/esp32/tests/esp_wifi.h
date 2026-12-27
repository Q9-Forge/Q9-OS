#pragma once
#include <stdint.h>
typedef int esp_err_t;
enum { WIFI_IF_STA, ESP_OK=0, ESP_ERR_NO_MEM, ESP_ERR_INVALID_STATE };
int esp_wifi_get_mac(int,uint8_t *);
int esp_wifi_connect(void);
#include <stddef.h>
enum { WIFI_MODE_STA=1,WIFI_STORAGE_RAM,ESP_ERR_INVALID_ARG };
typedef struct { int nvs_enable,dynamic_rx_buf_num,dynamic_tx_buf_num; } wifi_init_config_t;
#define WIFI_INIT_CONFIG_DEFAULT() {1,32,32}
typedef struct { int dummy; } wifi_config_t;
int esp_wifi_init(wifi_init_config_t *);
int esp_wifi_set_mode(int);
int esp_wifi_set_storage(int);
int esp_wifi_set_config(int,wifi_config_t *);
int esp_wifi_start(void);
int esp_wifi_stop(void);
int esp_wifi_deinit(void);
#include <stdbool.h>
#define WIFI_SCAN_TYPE_PASSIVE 1
typedef struct { int scan_type; } wifi_scan_config_t;
int esp_wifi_scan_start(wifi_scan_config_t *,bool);
int esp_wifi_scan_get_ap_num(uint16_t *);
int esp_wifi_clear_ap_list(void);

enum { WIFI_PS_NONE=0 };
int esp_wifi_set_ps(int);
