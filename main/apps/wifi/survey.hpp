#pragma once
#include <array>
#include <algorithm>
#include <cstdint>

namespace wifi_survey {
constexpr int missing = -127;
inline const char *quality(int rssi)
{
	return rssi == missing ? "NO SIGNAL" : rssi >= -55 ? "EXCELLENT" : rssi >= -67 ? "GOOD"
		: rssi >= -75 ? "FAIR" : "WEAK / DEAD ZONE";
}
struct Survey {
	std::array<int, 60> history{};
	unsigned count = 0, seen = 0, lost = 0;
	int latest = missing, weakest = 0, strongest = -127;
	int64_t total = 0;
	void add(int rssi)
	{
		std::move(history.begin() + 1, history.end(), history.begin());
		history.back() = latest = rssi;
		++count;
		if (rssi == missing) {
			++lost;
			return;
		}
		++seen;
		total += rssi;
		weakest = std::min(weakest, rssi);
		strongest = std::max(strongest, rssi);
	}
	int average() const { return seen ? static_cast<int>(total / seen) : missing; }
};
}
