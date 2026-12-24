#pragma once
#include "quota.hpp"

namespace ui {
	// Called with the display lock held.
	void activate(bool active);
	void destroy();
	void message(const char *title, const char *detail);
	void wifi_setup(const char *ssid, const char *password);
	void update(const Quota &quota);
}
