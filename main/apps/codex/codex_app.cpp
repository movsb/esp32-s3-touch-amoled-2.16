#include "codex_app.hpp"
#include "launcher.hpp"
#include "network.hpp"
#include "account.hpp"
#include "power.hpp"
#include "ui.hpp"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include <cstdio>

namespace codex_app {
namespace {
TaskHandle_t worker;
EventGroupHandle_t completion;

void run()
{
	if (!launcher::wait_codex() || !network::start())
		return;
	ui::message("Codex Meter", "Checking quota...");
	while (launcher::wait_codex()) {
		if (!network::wait_online())
			return;
		auto [http, data] = account::usage();
		if (launcher::codex_stopping())
			return;
		Quota quota{};
		const bool valid = parse_quota(data.get(), quota);
		ESP_LOGI("meter", "Quota HTTP %d, parsed=%s", http, valid ? "yes" : "no");
		if (valid) {
			ui::update(quota);
		} else {
			char error[100];
			snprintf(error, sizeof error, "HTTP %d\nRetrying automatically", http);
			ui::message("Update failed", http ? error : "Network or TLS error\nRetrying automatically");
		}
		if (!power::wait(http == 429 ? 600000 : 120000))
			return;
	}
}

void monitor(void *)
{
	run();
	network::stop();
	account::release();
	// All C++ locals, HTTP handles and locks have been released before this signal.
	xEventGroupSetBits(completion, BIT0);
	vTaskSuspend(nullptr);
}
} // namespace

bool start()
{
	if (worker)
		return true;
	completion = xEventGroupCreate();
	if (!completion)
		return false;
	if (xTaskCreate(monitor, "meter", 16384, nullptr, 5, &worker) != pdPASS) {
		worker = nullptr;
		vEventGroupDelete(completion);
		completion = nullptr;
		return false;
	}
	return true;
}

void request_stop()
{
	launcher::cancel_codex();
}

bool reap()
{
	if (!worker)
		return true;
	if (!(xEventGroupGetBits(completion) & BIT0) || eTaskGetState(worker) != eSuspended)
		return false;
	vTaskDelete(worker);
	worker = nullptr;
	vEventGroupDelete(completion);
	completion = nullptr;
	return true;
}
} // namespace codex_app
