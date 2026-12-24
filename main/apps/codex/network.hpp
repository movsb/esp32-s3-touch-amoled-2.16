#pragma once
#include <mutex>

namespace network {
	inline std::mutex config_write;
	// Called only while the caller owns the Wi-Fi driver lifecycle.
	bool initialize_platform();
	bool start();
	bool wait_online();
	void stop();
}
