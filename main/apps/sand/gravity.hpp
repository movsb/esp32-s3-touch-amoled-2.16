#pragma once
#include "motion.hpp"
#include <algorithm>
#include <cmath>

namespace sand {
class GravityControl {
public:
	bool set_level(sand_motion::Gravity value)
	{
		if (!std::isfinite(value.x) || !std::isfinite(value.y) || std::hypot(value.x, value.y) > 0.35f)
			return false;
		bias = value;
		reset();
		return true;
	}
	void reset()
	{
		filtered = {};
		initialized = moving = false;
	}
	sand_motion::Gravity update(const sand_motion::Sample &sample)
	{
		auto gravity = sand_motion::screen_gravity(sample);
		gravity.x -= bias.x;
		gravity.y -= bias.y;
		if (!initialized) {
			filtered = gravity;
			initialized = true;
		} else {
			filtered.x += 0.3f * (gravity.x - filtered.x);
			filtered.y += 0.3f * (gravity.y - filtered.y);
		}
		const float strength = std::hypot(filtered.x, filtered.y);
		// Start near 7 degrees, stop near 4.5 degrees; noise cannot chatter at one threshold.
		if (strength < (moving ? 0.08f : 0.12f)) {
			moving = false;
			return {};
		}
		moving = true;
		return filtered;
	}
private:
	sand_motion::Gravity bias{}, filtered{};
	bool initialized = false, moving = false;
};

class LevelCalibration {
public:
	void reset() { count = 0; }
	bool add(const sand_motion::Sample &sample, sand_motion::Gravity &result)
	{
		const auto gravity = sand_motion::screen_gravity(sample);
		const float magnitude = std::sqrt(sample.x * sample.x + sample.y * sample.y + sample.z * sample.z);
		// Only accept a nearly face-up stationary board. Never learn an arbitrary tilt.
		if (!std::isfinite(magnitude) || magnitude < 0.85f || magnitude > 1.15f
			|| std::hypot(gravity.x, gravity.y) > 0.30f || std::abs(sample.z) < 0.85f) {
			reset();
			return false;
		}
		const float values[] = {sample.x, sample.y, sample.z};
		if (!count)
			begin(values);
		else {
			bool unstable = false;
			for (int i = 0; i < 3; ++i)
				unstable |= std::max(maximum[i], values[i]) - std::min(minimum[i], values[i]) > 0.04f;
			if (unstable)
				begin(values);
		}
		for (int i = 0; i < 3; ++i) {
			minimum[i] = std::min(minimum[i], values[i]);
			maximum[i] = std::max(maximum[i], values[i]);
			sum[i] += values[i];
		}
		if (++count < 25)
			return false;
		result = sand_motion::screen_gravity({sum[0] / count, sum[1] / count, sum[2] / count});
		reset();
		return true;
	}
private:
	void begin(const float *values)
	{
		count = 0;
		for (int i = 0; i < 3; ++i) {
			minimum[i] = maximum[i] = values[i];
			sum[i] = 0;
		}
	}
	int count = 0;
	float minimum[3]{}, maximum[3]{}, sum[3]{};
};
}
