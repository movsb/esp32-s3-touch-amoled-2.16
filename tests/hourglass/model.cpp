#include "model.hpp"
#include <cassert>
#include <cstdio>

using hourglass::Model;
using hourglass::Phase;
int main()
{
	int64_t now = Model::second;
	Model model;
	model.open(now);
	auto feed = [&](sand_motion::Sample sample, int ms = 40) {
		now += ms * 1000;
		model.update(now, &sample);
	};
	auto hold = [&](int direction) {
		for (int i = 0; i < 10; ++i)
			feed({0, static_cast<float>(direction), 0});
	};
	assert(model.state() == Phase::ready && model.seconds_left() == 60);
	hold(1);
	assert(model.state() == Phase::ready); // Opening or picking it up does not start a run.
	for (int i = 0; i < 10; ++i)
		feed({0, i % 2 ? 1.0f : -1.0f, 0});
	assert(model.state() == Phase::ready); // Reject threshold chatter.
	hold(-1);
	assert(model.state() == Phase::running && model.upside_down());
	for (int i = 0; i < 25; ++i)
		feed({0, -1, 0});
	assert(model.seconds_left() == 59);
	feed({0, 0, 1});
	assert(model.state() == Phase::paused);
	const int paused = model.seconds_left();
	feed({0, 0, 1}, 10000);
	assert(model.state() == Phase::paused && model.seconds_left() == paused);
	hold(-1);
	assert(model.state() == Phase::running && model.seconds_left() <= paused);
	hold(1);
	assert(model.state() == Phase::running && !model.upside_down() && model.seconds_left() == 60);
	// Sensor dropout pauses the automatic timer and re-arms without a phantom flip.
	now += 600000;
	model.update(now, nullptr);
	assert(model.state() == Phase::paused && !model.imu_valid(now));
	hold(-1);
	assert(model.state() == Phase::running && model.seconds_left() <= 60);
	model.close(now);
	const int closed = model.seconds_left();
	now += 30000000;
	model.open(now);
	hold(1);
	assert(model.state() == Phase::paused && model.seconds_left() == closed);
	model.toggle(now);
	assert(model.state() == Phase::running && model.is_manual());
	now += 90000000;
	model.update(now, nullptr);
	assert(model.state() == Phase::done && model.seconds_left() == 0 && model.fraction() == 0);
	// Manual timing works flat and with no sensor, and pause/resume doesn't restart.
	model.set_duration(180, now);
	model.toggle(now);
	feed({0, 0, 1}, 10000);
	assert(model.state() == Phase::running && model.seconds_left() == 170);
	model.toggle(now);
	feed({0, 0, 1}, 10000);
	assert(model.state() == Phase::paused && model.seconds_left() == 170);
	model.toggle(now);
	feed({0, 0, 1}, 1000);
	assert(model.seconds_left() == 169);
	model.set_duration(60, now);
	hold(1);
	feed({0, -3, 0}, 300);
	feed({0, -3, 0}, 300);
	assert(model.state() == Phase::ready); // A shaking impulse is not an inversion.
	hold(-1);
	assert(model.state() == Phase::running);
	for (int i = 0; i < 1500; ++i)
		feed({0, -1, 0});
	assert(model.state() == Phase::done && model.seconds_left() == 0);
	hold(1);
	assert(model.state() == Phase::running && model.seconds_left() == 60);
	std::puts("Hourglass: stable flip/restart, jitter/shake rejection, monotonic deadline, flat pause/resume, sensor loss, background pause, manual mode and completion passed");
}
