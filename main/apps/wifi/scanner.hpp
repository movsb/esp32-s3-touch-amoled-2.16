#pragma once
#include <array>
#include <cstdint>

namespace wifi_scanner {
struct AccessPoint {
	char ssid[33]{};
	std::array<uint8_t, 6> bssid{};
	int rssi = -127;
	unsigned channel = 0;
};
struct Result {
	std::array<AccessPoint, 16> nearby{};
	unsigned count = 0;
	int target_rssi = -127;
	bool ok = false;
};
// Exclusive ownership: Codex must finish network::stop() before start().
bool start();
void stop();
// Nonblocking; returns true once for each completed scan or error.
bool poll(Result &result, const AccessPoint *target);
}
