#include "power.hpp"
#include "launcher.hpp"
#include "network.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "account.hpp"
#include "ui.hpp"
#include <string>
#include <string_view>

namespace account {

#define CLIENT "app_EMoamEEZ73f0CkXaXp7hrann"
#define AUTH "https://auth.openai.com"
#define DEVICE AUTH "/api/accounts/deviceauth/"
#define USAGE "https://chatgpt.com/backend-api/wham/usage"

static std::string access_token, refresh_token;
static int status;
static size_t received;
static constexpr size_t capacity = 32768;
static std::unique_ptr<char[]> response;

static void save_refresh(const char *token);

static esp_err_t collect(esp_http_client_event_t *e)
{
	if (e->event_id == HTTP_EVENT_ON_DATA) {
		if (received + e->data_len >= capacity) {
			received = capacity;
			return ESP_FAIL;
		}
		memcpy(response.get() + received, e->data, e->data_len);
		received += e->data_len;
	}
	return ESP_OK;
}

static Json request(const char *url, const char *body)
{
	status = 0;
	if (!launcher::wait_codex())
		return nullptr;
	// A rotated refresh token must be committed before PWR can cut supply.
	std::lock_guard guard(network::config_write);
	status = 0;
	received = 0;
	if (!response)
		response = std::make_unique<char[]>(capacity);
	esp_http_client_config_t cfg{};
	cfg.url = url;
	cfg.crt_bundle_attach = esp_crt_bundle_attach;
	cfg.timeout_ms = 18000;
	cfg.disable_auto_redirect = true;
	cfg.event_handler = collect;
	cfg.buffer_size_tx = 8192;
	cfg.user_agent = "CodexMeter/1.0 (ESP32-S3)";
	esp_http_client_handle_t h = esp_http_client_init(&cfg);
	if (!h)
		return nullptr;
	esp_err_t err;
	std::string bearer;
	if (body) {
		err = esp_http_client_set_method(h, HTTP_METHOD_POST);
		if (!err)
			err = esp_http_client_set_header(h, "Content-Type",
				body[0] == '{' ? "application/json" : "application/x-www-form-urlencoded");
		if (!err)
			err = esp_http_client_set_post_field(h, body, strlen(body));
	} else {
		bearer = "Bearer " + access_token;
		err = esp_http_client_set_header(h, "Authorization", bearer.c_str());
	}
	if (!err && esp_http_client_perform(h) == ESP_OK && received < capacity)
		status = esp_http_client_get_status_code(h);
	esp_http_client_cleanup(h);
	if (status != 200)
		return nullptr;
	response[received] = 0;
	Json result(cJSON_Parse(response.get()));
	if (!strcmp(url, AUTH "/oauth/token")) {
		if (auto token = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(result.get(), "refresh_token")))
			save_refresh(token);
		if (auto token = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(result.get(), "access_token")))
			access_token = token;
	}
	return result;
}

static const char *str(const Json &j, const char *key)
{
	return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j.get(), key));
}

static std::string escape(std::string_view src)
{
	constexpr char hex[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(src.size() * 3);
	for (unsigned char ch : src) {
		out += '%';
		out += hex[ch >> 4];
		out += hex[ch & 15];
	}
	return out;
}

static void save_refresh(const char *token)
{
	nvs_handle_t h;
	ESP_ERROR_CHECK(nvs_open("meter", NVS_READWRITE, &h));
	ESP_ERROR_CHECK(nvs_set_blob(h, "refresh", token, strlen(token) + 1));
	ESP_ERROR_CHECK(nvs_commit(h));
	nvs_close(h);
	refresh_token = token;
}

static void load_refresh()
{
	nvs_handle_t h;
	if (nvs_open("meter", NVS_READONLY, &h) != ESP_OK)
		return;
	size_t len;
	if (!nvs_get_blob(h, "refresh", nullptr, &len) && len > 1 && len < 8192) {
		std::string token(len, '\0');
		if (!nvs_get_blob(h, "refresh", token.data(), &len) && !token.back()) {
			token.pop_back();
			refresh_token = std::move(token);
		}
	}
	nvs_close(h);
}

static Json authorize()
{
	ui::message("Sign in", "Requesting device code");
	auto j = request(DEVICE "usercode", "{\"client_id\":\"" CLIENT "\"}");
	const char *id = str(j, "device_auth_id"), *code = str(j, "user_code");
	if (!code)
		code = str(j, "usercode");
	if (!id || !code) {
		return nullptr;
	}
	int interval = str(j, "interval") ? atoi(str(j, "interval")) : 5;
	if (interval < 5 || interval > 60)
		interval = 5;
	char prompt[128];
	snprintf(prompt, sizeof prompt, "auth.openai.com/codex/device\n\n%s", code);
	ui::message("Sign in", prompt);
	Json poll(cJSON_CreateObject());
	cJSON_AddStringToObject(poll.get(), "device_auth_id", id);
	cJSON_AddStringToObject(poll.get(), "user_code", code);
	std::unique_ptr<char, decltype(&cJSON_free)> body(cJSON_PrintUnformatted(poll.get()), cJSON_free);
	if (!body)
		return nullptr;
	int64_t deadline = esp_timer_get_time() + 900000000LL;
	do {
		if (!power::wait(interval * 1000))
			return nullptr;
		j = request(DEVICE "token", body.get());
		if (launcher::codex_stopping())
			return nullptr;
		if (status != 403 && status != 404 && status != 0)
			break;
	} while (esp_timer_get_time() < deadline);
	const auto code_value = str(j, "authorization_code");
	const auto verifier = str(j, "code_verifier");
	if (!code_value || !verifier)
		return nullptr;
	const auto form = "grant_type=authorization_code&client_id=" CLIENT
		"&redirect_uri=" AUTH "/deviceauth/callback&code=" + escape(code_value)
		+ "&code_verifier=" + escape(verifier);
	return request(AUTH "/oauth/token", form.c_str());
}

static bool login()
{
	if (refresh_token.empty())
		load_refresh();
	Json j;
	if (refresh_token.empty()) {
		j = authorize();
	} else {
		const auto form = "grant_type=refresh_token&client_id=" CLIENT "&refresh_token=" + escape(refresh_token);
		j = request(AUTH "/oauth/token", form.c_str());
		if (status == 400 || status == 401) {
			std::lock_guard guard(network::config_write);
			save_refresh("");
		}
	}
	return !access_token.empty();
}

void release()
{
	response.reset();
	std::string{}.swap(access_token);
	std::string{}.swap(refresh_token);
	status = 0;
	received = 0;
}

Result usage()
{
	for (int i = 0; i < 2; i++) {
		if (access_token.empty() && !login())
			break;
		auto data = request(USAGE, nullptr);
		if (status != 401)
			return {status, std::move(data)};
		access_token.clear();
	}
	return {status, nullptr};
}

} // namespace account
