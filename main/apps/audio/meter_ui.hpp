#pragma once
namespace meter_ui {
	void start(bool microphone_ok, bool power_ok);
	// Caller holds the display lock; view: 0 FFT, 1 DIAL, 2 BARS.
	void activate(bool active, int view = 0);
	// Caller deletes the owning screen after destroying timers and handles.
	void destroy();
	void power_message(bool still_powered);
}
