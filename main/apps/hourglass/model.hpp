#pragma once
#include "motion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hourglass {
enum class Phase { ready, running, paused, done };

class Model {
public:
	static constexpr int64_t second = 1000000;
	void set_duration(int seconds, int64_t now)
	{
		duration = std::clamp(seconds, 1, 3600) * second;
		remaining = duration;
		phase = Phase::ready;
		manual = auto_paused = false;
		last_tick = now;
	}
	void open(int64_t now)
	{
		last_tick = now;
		reset_orientation();
	}
	void close(int64_t now)
	{
		advance(now);
		if (phase == Phase::running)
			phase = Phase::paused;
		auto_paused = false;
		reset_orientation();
	}
	void toggle(int64_t now)
	{
		advance(now);
		if (phase == Phase::running) {
			phase = Phase::paused;
			auto_paused = false;
		} else {
			if (phase == Phase::ready || phase == Phase::done)
				remaining = duration;
			phase = Phase::running;
			manual = true; // Touch Start also works with a flat board or no IMU.
			auto_paused = false;
		}
	}
	void update(int64_t now, const sand_motion::Sample *sample)
	{
		advance(now);
		bool flipped = false;
		if (sample) {
			if (last_sample && now - last_sample > 500000)
				reset_orientation(); // Never infer a flip across a sensor outage.
			last_sample = now;
			const float magnitude = std::sqrt(sample->x * sample->x + sample->y * sample->y + sample->z * sample->z);
			const bool steady = std::isfinite(magnitude) && magnitude >= 0.75f && magnitude <= 1.25f;
			const int direction = steady && std::abs(sample->y) >= 0.65f ? (sample->y > 0 ? 1 : -1) : 0;
			vertical = direction != 0;
			if (!direction) {
				candidate = 0;
			} else if (candidate != direction) {
				candidate = direction;
				candidate_since = now;
			} else if (now - candidate_since >= 250000) {
				flipped = orientation && orientation != direction;
				orientation = direction;
				display_orientation = direction;
			}
		}
		if (!last_sample || now - last_sample > 500000) {
			vertical = false;
			candidate = 0;
		}
		if (flipped) {
			remaining = duration;
			phase = Phase::running;
			manual = auto_paused = false;
		} else if (!manual && phase == Phase::running && !vertical) {
			phase = Phase::paused;
			auto_paused = true;
		} else if (phase == Phase::paused && auto_paused && vertical && candidate == orientation
			&& now - candidate_since >= 250000) {
			phase = Phase::running;
			auto_paused = false;
		}
	}
	int seconds_left() const { return static_cast<int>((remaining + second - 1) / second); }
	float fraction() const { return static_cast<float>(remaining) / duration; }
	int seconds_total() const { return static_cast<int>(duration / second); }
	bool imu_valid(int64_t now) const { return last_sample && now - last_sample <= 500000; }
	bool upside_down() const { return display_orientation < 0; }
	bool is_manual() const { return manual; }
	Phase state() const { return phase; }
private:
	void advance(int64_t now)
	{
		if (phase == Phase::running) {
			remaining = std::max<int64_t>(0, remaining - std::max<int64_t>(0, now - last_tick));
			if (!remaining)
				phase = Phase::done;
		}
		last_tick = now;
	}
	void reset_orientation()
	{
		orientation = candidate = 0;
		candidate_since = last_sample = 0;
		vertical = false;
	}
	Phase phase = Phase::ready;
	int64_t duration = 60 * second, remaining = duration, last_tick = 0;
	int64_t last_sample = 0, candidate_since = 0;
	int orientation = 0, candidate = 0, display_orientation = 1;
	bool vertical = false, manual = false, auto_paused = false;
};
}
