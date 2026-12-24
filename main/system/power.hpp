#pragma once
#include <cstdint>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

namespace power {
	[[nodiscard]] bool start();
	void poll();
	struct Battery {
		int percent = -1;
		bool usb = false;
		bool charging = false;
		bool operator==(const Battery &) const = default;
	};
	Battery battery();
	bool wait(uint32_t ms, EventGroupHandle_t events = nullptr, EventBits_t until = 0);
}
