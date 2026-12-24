#pragma once

namespace screen_calibration {
	// Caller holds the LVGL adapter lock. This page uses the full physical screen.
	void start();
	void stop();
}
