#pragma once
#include <mutex>

namespace network {
	inline std::mutex config_write;
	bool start();
	bool wait_online();
	void stop();
}
