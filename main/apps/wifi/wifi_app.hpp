#pragma once
namespace wifi_app {
	// Caller holds the LVGL adapter lock for all three functions.
	void start();
	void poll();
	void stop();
}
