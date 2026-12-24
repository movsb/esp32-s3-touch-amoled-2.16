#pragma once
#include "levels.hpp"
#include "spectrum.hpp"

namespace audio {
	bool start();
	void stop();
	// Waits for the capture task to finish its current read before returning.
	void set_active(bool active);
	meter::Frame latest();
	void set_spectrum_enabled(bool enabled);
	spectrum::Frame latest_spectrum();
}
