#include "power.hpp"
#include "launcher.hpp"
#include "driver/gpio.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "esp_http_server.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "nvs_flash.h"
#include "network.hpp"
#include "ui.hpp"
#include "json.hpp"

namespace network {

static EventGroupHandle_t events;
static wifi_config_t station;
static httpd_handle_t server;
static char password[17];
static esp_netif_t *sta_netif;
static esp_netif_t *ap_netif;
static bool platform_initialized = false;
static bool wifi_initialized = false;
static bool ntp_initialized = false;
static bool reset_gesture_checked = false;

static esp_err_t page(httpd_req_t *req)
{
	return httpd_resp_sendstr(req,
		"<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
		"<h2>Codex Meter</h2><form><p>2.4 GHz Wi-Fi</p>"
		"<input placeholder=SSID required maxlength=32><p><input type=password "
		"placeholder=Password maxlength=63></p><button>Connect</button></form>"
		"<script>document.forms[0].onsubmit=async e=>{e.preventDefault();let f=e.target;"
		"let r=await fetch('/join',{method:'POST',headers:{'Content-Type':'application/json'},"
		"body:JSON.stringify([f[0].value,f[1].value])});alert(await r.text())}</script>");
}

static esp_err_t join(httpd_req_t *req)
{
	if (!launcher::codex_active())
		return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Open Codex on the device first");
	char body[512], type[40];
	if (httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof type) ||
			strcmp(type, "application/json") || req->content_len >= sizeof body)
		return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid request");
	size_t n = 0;
	while (n < req->content_len) {
		int len = httpd_req_recv(req, body + n, req->content_len - n);
		if (len <= 0)
			return ESP_FAIL;
		n += len;
	}
	body[n] = 0;
	Json data(cJSON_Parse(body));
	char *ssid = cJSON_GetStringValue(cJSON_GetArrayItem(data.get(), 0));
	char *pass = cJSON_GetStringValue(cJSON_GetArrayItem(data.get(), 1));
	if (!ssid || !*ssid || strlen(ssid) > 32 || !pass || strlen(pass) > 63) {
		return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Check SSID and password");
	}
	wifi_config_t cfg{};
	memcpy(cfg.sta.ssid, ssid, strlen(ssid));
	memcpy(cfg.sta.password, pass, strlen(pass));
	std::lock_guard guard(config_write);
	esp_wifi_disconnect();
	esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
	if (!err)
		err = esp_wifi_connect();
	return httpd_resp_sendstr(req, err ? "Try again" : "Check the display. Retry if still offline.");
}

static void portal(void)
{
	constexpr char ssid[] = "Codex-Meter";
	wifi_config_t ap{};
	memcpy(ap.ap.ssid, ssid, sizeof ssid);
	ap.ap.max_connection = 1;
	ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
	ap.ap.channel = 6;
	snprintf(password, sizeof password, "%08lx%08lx", static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()));
	memcpy(ap.ap.password, password, sizeof password);
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
	ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
	httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
	cfg.stack_size = 6144;
	ESP_ERROR_CHECK(httpd_start(&server, &cfg));
	httpd_uri_t root{};
	root.uri = "/";
	root.method = HTTP_GET;
	root.handler = page;
	httpd_uri_t post{};
	post.uri = "/join";
	post.method = HTTP_POST;
	post.handler = join;
	ESP_ERROR_CHECK(httpd_register_uri_handler(server, &root));
	ESP_ERROR_CHECK(httpd_register_uri_handler(server, &post));
	ui::wifi_setup(ssid, password);
}

static void event(void *ctx, esp_event_base_t base, int32_t id, void *data)
{
	if (base == IP_EVENT)
		xEventGroupSetBits(events, BIT0);
	else
		xEventGroupClearBits(events, BIT0);
}

bool wait_online()
{
	if (!launcher::wait_codex())
		return false;
	while (!(xEventGroupGetBits(events) & BIT0)) {
		ui::message("Wi-Fi offline", "Reconnecting...");
		if (!launcher::wait_codex())
			return false;
		esp_wifi_connect();
		if (!power::wait(15000, events, BIT0))
			return false;
	}
	return true;
}

bool initialize_platform()
{
	if (platform_initialized)
		return true;
	if (nvs_flash_init() != ESP_OK || esp_netif_init() != ESP_OK)
		return false;
	const auto err = esp_event_loop_create_default();
	if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
		return false;
	platform_initialized = true;
	return true;
}

bool start()
{
	if (!initialize_platform())
		return false;
	events = xEventGroupCreate();
	sta_netif = esp_netif_create_default_wifi_sta();
	ap_netif = esp_netif_create_default_wifi_ap();
	wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&init));
	wifi_initialized = true;
	ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_FLASH));
	ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, event, nullptr));
	ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, event, nullptr));
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_start());
	ESP_ERROR_CHECK(esp_wifi_get_config(WIFI_IF_STA, &station));
	if (!reset_gesture_checked) {
		// BOOT remains exclusively the startup configuration reset gesture.
		gpio_set_direction(GPIO_NUM_0, GPIO_MODE_INPUT);
		gpio_pullup_en(GPIO_NUM_0);
		ui::message("Codex Meter", "Hold BOOT for 5s to clear\nWi-Fi and login");
		if (!power::wait(1800))
			return false;
		int ticks = 0;
		while (!gpio_get_level(GPIO_NUM_0) && ticks < 50) {
			if (!power::wait(100))
				return false;
			ticks++;
		}
		if (ticks == 50) {
			std::lock_guard guard(config_write);
			nvs_handle_t h;
			ESP_ERROR_CHECK(nvs_open("meter", NVS_READWRITE, &h));
			ESP_ERROR_CHECK(nvs_erase_all(h));
			ESP_ERROR_CHECK(nvs_commit(h));
			nvs_close(h);
			station = {};
			ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &station));
		}
		reset_gesture_checked = true;
	}

	if (station.sta.ssid[0]) {
		ui::message("Wi-Fi", "Connecting...");
		if (!launcher::wait_codex())
			return false;
		esp_wifi_connect();
		if (!power::wait(20000, events, BIT0))
			return false;
	}
	if (!(xEventGroupGetBits(events) & BIT0)) {
		if (!launcher::wait_codex())
			return false;
		portal();
		while (!(xEventGroupGetBits(events) & BIT0)) {
			if (!power::wait(20000, events, BIT0))
				return false;
			if (!(xEventGroupGetBits(events) & BIT0)) {
				if (!launcher::wait_codex())
					return false;
				esp_wifi_connect();
			}
		}
		httpd_stop(server);
		server = nullptr;
		ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	}
	setenv("TZ", "CST-8", 1);
	tzset();
	esp_sntp_config_t ntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
	ESP_ERROR_CHECK(esp_netif_sntp_init(&ntp));
	ntp_initialized = true;
	while (time(nullptr) < 1735689600) {
		if (!wait_online())
			return false;
		ui::message("Syncing clock", "Waiting for NTP");
		if (!power::wait(2000))
			return false;
	}
	return !launcher::codex_stopping();
}

void stop()
{
	// The worker is no longer making requests; the portal may still have a handler.
	if (server) {
		httpd_stop(server);
		server = nullptr;
	}
	if (ntp_initialized) {
		esp_netif_sntp_deinit();
		ntp_initialized = false;
	}
	if (wifi_initialized) {
		esp_event_handler_unregister(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, event);
		esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, event);
		esp_wifi_stop();
		esp_wifi_deinit();
		wifi_initialized = false;
	}
	if (sta_netif)
		esp_netif_destroy_default_wifi(sta_netif);
	if (ap_netif)
		esp_netif_destroy_default_wifi(ap_netif);
	sta_netif = ap_netif = nullptr;
	if (events)
		vEventGroupDelete(events);
	events = nullptr;
	station = {};
	memset(password, 0, sizeof password);
}

} // namespace network
