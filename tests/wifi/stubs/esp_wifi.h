#pragma once
#include <cstdint>
using esp_err_t = int;
using esp_event_base_t = int;
using esp_event_handler_instance_t = void *;
using Handler = void (*)(void *, esp_event_base_t, int32_t, void *);
constexpr int ESP_OK = 0, WIFI_EVENT = 1, WIFI_EVENT_SCAN_DONE = 2;
constexpr int WIFI_STORAGE_RAM = 1, WIFI_MODE_STA = 1, WIFI_SCAN_TYPE_ACTIVE = 0;
struct wifi_init_config_t {};
#define WIFI_INIT_CONFIG_DEFAULT() wifi_init_config_t{}
struct wifi_event_sta_scan_done_t { uint32_t status; };
struct wifi_scan_config_t {
	bool show_hidden;
	int scan_type;
	struct { struct { unsigned min, max; } active; } scan_time;
};
struct wifi_ap_record_t {
	uint8_t ssid[33];
	uint8_t bssid[6];
	int8_t rssi;
	uint8_t primary;
};
esp_err_t esp_wifi_init(const wifi_init_config_t *);
esp_err_t esp_wifi_deinit();
esp_err_t esp_wifi_start();
esp_err_t esp_wifi_stop();
esp_err_t esp_wifi_set_storage(int);
esp_err_t esp_wifi_set_mode(int);
esp_err_t esp_event_handler_instance_register(int, int, Handler, void *, esp_event_handler_instance_t *);
esp_err_t esp_event_handler_instance_unregister(int, int, esp_event_handler_instance_t);
esp_err_t esp_wifi_scan_start(const wifi_scan_config_t *, bool);
esp_err_t esp_wifi_scan_stop();
esp_err_t esp_wifi_clear_ap_list();
esp_err_t esp_wifi_scan_get_ap_num(uint16_t *);
esp_err_t esp_wifi_scan_get_ap_record(wifi_ap_record_t *);
