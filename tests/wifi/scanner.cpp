#include "scanner.hpp"
#include "esp_wifi.h"
#include <cassert>
#include <cstdio>
#include <deque>

namespace {
int64_t now = 1;
Handler done = nullptr;
std::deque<wifi_ap_record_t> records;
bool initialized = false, running = false;
bool fail_start = false, fail_scan = false;
int stops = 0, scans = 0;
void finish(unsigned status = 0)
{
	wifi_event_sta_scan_done_t event{status};
	assert(done);
	done(nullptr, WIFI_EVENT, WIFI_EVENT_SCAN_DONE, &event);
}
}
namespace network { bool initialize_platform() { return true; } }
int64_t esp_timer_get_time() { return now; }
esp_err_t esp_wifi_init(const wifi_init_config_t *) { assert(!initialized); initialized = true; return 0; }
esp_err_t esp_wifi_deinit() { initialized = false; return 0; }
esp_err_t esp_wifi_start() { if (fail_start) return 1; running = true; return 0; }
esp_err_t esp_wifi_stop() { running = false; return 0; }
esp_err_t esp_wifi_set_storage(int value) { assert(value == WIFI_STORAGE_RAM); return 0; }
esp_err_t esp_wifi_set_mode(int value) { assert(value == WIFI_MODE_STA); return 0; }
esp_err_t esp_event_handler_instance_register(int, int, Handler handler, void *, esp_event_handler_instance_t *instance)
{
	done = handler;
	*instance = &done;
	return 0;
}
esp_err_t esp_event_handler_instance_unregister(int, int, esp_event_handler_instance_t) { done = nullptr; return 0; }
esp_err_t esp_wifi_scan_start(const wifi_scan_config_t *config, bool block)
{
	assert(running && !block && config->show_hidden);
	++scans;
	return fail_scan ? 1 : 0;
}
esp_err_t esp_wifi_scan_stop() { ++stops; return 0; }
esp_err_t esp_wifi_clear_ap_list() { records.clear(); return 0; }
esp_err_t esp_wifi_scan_get_ap_num(uint16_t *count) { *count = records.size(); return 0; }
esp_err_t esp_wifi_scan_get_ap_record(wifi_ap_record_t *record)
{
	assert(!records.empty());
	*record = records.front();
	records.pop_front();
	return 0;
}

int main()
{
	using namespace wifi_scanner;
	Result result;
	AccessPoint target;
	target.bssid[5] = 19;
	assert(start());
	assert(!poll(result, &target)); // Starts asynchronously.
	assert(!poll(result, &target)); // UI can continue while scanning.
	assert(scans == 1);
	for (int i = 0; i < 20; ++i) {
		wifi_ap_record_t ap{};
		ap.bssid[5] = i;
		ap.rssi = -40 - i;
		ap.primary = 6;
		records.push_back(ap);
	}
	finish();
	assert(poll(result, &target));
	assert(result.ok && result.count == 16 && result.target_rssi == -59);
	assert(records.empty()); // Weak target outside the displayed list is still found.
	assert(!poll(result, &target));
	now += 500000;
	assert(!poll(result, &target));
	finish();
	assert(poll(result, &target));
	assert(result.ok && result.target_rssi == -127 && result.count == 0);
	now += 500000;
	assert(!poll(result, &target));
	finish(1);
	assert(poll(result, &target) && !result.ok);
	now += 500000;
	assert(!poll(result, &target));
	now += 10000001;
	assert(poll(result, &target) && !result.ok && stops == 2);
	now += 500000;
	fail_scan = true;
	assert(poll(result, &target) && !result.ok);
	stop();
	assert(!initialized && !running && !done);
	assert(!poll(result, nullptr));
	fail_start = true;
	assert(!start());
	assert(!initialized && !running && !done);
	fail_start = fail_scan = false;
	assert(start());
	stop();
	std::puts("WiFi scanner: asynchronous scans, crowded AP lists, missing target, failures/timeouts, cleanup/restart passed");
}
