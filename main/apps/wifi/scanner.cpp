#include "scanner.hpp"
#include "network.hpp"
#include "esp_wifi.h"
#include "esp_timer.h"
#include <atomic>
#include <cstring>

namespace wifi_scanner {
namespace {
bool initialized = false, started = false, scanning = false;
std::atomic<int> completed{-1};
esp_event_handler_instance_t handler;
int64_t next_scan = 0, deadline = 0;
void scan_done(void *, esp_event_base_t, int32_t, void *data)
{
	completed.store(static_cast<wifi_event_sta_scan_done_t *>(data)->status);
}
}

bool start()
{
	if (!network::initialize_platform())
		return false;
	wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
	if (esp_wifi_init(&init) != ESP_OK)
		return false;
	initialized = true;
	if (esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, scan_done, nullptr, &handler) != ESP_OK) {
		stop();
		return false;
	}
	// RAM storage prevents the survey from modifying saved Codex credentials.
	if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK || esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK
		|| esp_wifi_start() != ESP_OK) {
		stop();
		return false;
	}
	started = true;
	next_scan = 0;
	return true;
}

void stop()
{
	if (initialized) {
		if (started) {
			esp_wifi_scan_stop();
			esp_wifi_clear_ap_list();
			esp_wifi_stop();
		}
		if (handler)
			esp_event_handler_instance_unregister(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, handler);
		esp_wifi_deinit();
	}
	handler = nullptr;
	initialized = started = scanning = false;
	completed.store(-1);
}

bool poll(Result &result, const AccessPoint *target)
{
	if (!started)
		return false;
	const auto now = esp_timer_get_time();
	if (!scanning) {
		if (now < next_scan)
			return false;
		wifi_scan_config_t config{};
		config.show_hidden = true;
		config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
		config.scan_time.active.min = 60;
		config.scan_time.active.max = 120;
		completed.store(-1);
		if (esp_wifi_scan_start(&config, false) != ESP_OK) {
			next_scan = now + 2000000;
			result = {};
			return true;
		}
		scanning = true;
		deadline = now + 10000000;
		return false;
	}
	const int status = completed.load();
	if (status < 0 && now < deadline)
		return false;
	scanning = false;
	next_scan = now + 500000;
	result = {};
	if (status == 0) {
		uint16_t count = 0;
		result.ok = esp_wifi_scan_get_ap_num(&count) == ESP_OK;
		// Drain every record so a weak selected AP is found even in crowded buildings.
		for (unsigned i = 0; result.ok && i < count; ++i) {
			wifi_ap_record_t record{};
			if (esp_wifi_scan_get_ap_record(&record) != ESP_OK) {
				result.ok = false;
				break;
			}
			AccessPoint ap{};
			std::memcpy(ap.ssid, record.ssid, 32);
			std::memcpy(ap.bssid.data(), record.bssid, 6);
			ap.rssi = record.rssi;
			ap.channel = record.primary;
			if (target && target->bssid == ap.bssid)
				result.target_rssi = ap.rssi;
			if (result.count < result.nearby.size())
				result.nearby[result.count++] = ap;
		}
	} else {
		esp_wifi_scan_stop();
	}
	esp_wifi_clear_ap_list();
	return true;
}
}
