#include "simulation.hpp"
#include "motion.hpp"
#include "gravity.hpp"
#include <cassert>
#include <cstdio>

using sand::Simulation;
static int grains(const Simulation &world)
{
	int count = 0;
	for (auto cell : world.cells)
		count += cell && cell != Simulation::wall;
	return count;
}
static float center(const Simulation &world, bool horizontal)
{
	float sum = 0;
	for (int y = 0; y < Simulation::height; ++y)
		for (int x = 0; x < Simulation::width; ++x)
			if (world.cells[y * Simulation::width + x] && world.cells[y * Simulation::width + x] != Simulation::wall)
				sum += horizontal ? x : y;
	return sum / grains(world);
}
int main()
{
	Simulation world;
	const auto initial = world.cells;
	const int total = grains(world);
	assert(total == 1378);
	for (int i = 0; i < 50; ++i)
		assert(!world.step(0, 0));
	assert(initial == world.cells);
	const float directions[][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}, {0.7f, 0.7f}, {-0.7f, -0.7f}};
	for (const auto &direction : directions) {
		world.reset();
		const bool horizontal = direction[0] && !direction[1];
		const float before = center(world, horizontal);
		for (int i = 0; i < 250; ++i) {
			world.step(direction[0], direction[1]);
			assert(grains(world) == total);
		}
		const float delta = center(world, horizontal) - before;
		assert((horizontal ? direction[0] : direction[1]) * delta > 5);
	}
	// Physical board orientation: sensor samples must move sand toward the low edge.
	struct TiltCase {
		sand_motion::Sample sample;
		bool horizontal;
		int sign;
	};
	const TiltCase tilts[] = {
		{{-0.8f, 0, 0.6f}, true, 1}, // Right edge down.
		{{0.8f, 0, 0.6f}, true, -1}, // Left edge down.
		{{0, 0.8f, 0.6f}, false, 1}, // Bottom edge down.
		{{0, -0.8f, 0.6f}, false, -1}, // Top edge down.
	};
	for (const auto &tilt : tilts) {
		world.reset();
		const float before = center(world, tilt.horizontal);
		const auto gravity = sand_motion::screen_gravity(tilt.sample);
		for (int i = 0; i < 250; ++i)
			world.step(gravity.x, gravity.y);
		assert((center(world, tilt.horizontal) - before) * tilt.sign > 5);
		assert(grains(world) == total);
	}
	world.reset();
	const auto flat = sand_motion::screen_gravity({0, 0, 1});
	assert(!world.step(flat.x, flat.y) && world.cells == initial);
	// A biased, noisy flat sensor must not gradually push sand across the screen.
	sand::GravityControl control;
	world.reset();
	for (int i = 0; i < 300; ++i) {
		const float noise = (i % 7 - 3) * 0.002f;
		const auto gravity = control.update({-0.085f + noise, 0.015f - noise, 0.995f});
		assert(!world.step(gravity.x, gravity.y));
	}
	assert(world.cells == initial);
	sand::LevelCalibration calibration;
	sand_motion::Gravity bias{};
	for (int i = 0; i < 24; ++i)
		assert(!calibration.add({-0.18f + (i % 3 - 1) * 0.002f, 0.03f, 0.983f}, bias));
	assert(calibration.add({-0.18f, 0.03f, 0.983f}, bias));
	assert(control.set_level(bias));
	for (int i = 0; i < 300; ++i) {
		const auto gravity = control.update({-0.18f + (i % 3 - 1) * 0.002f, 0.03f, 0.983f});
		assert(!world.step(gravity.x, gravity.y));
	}
	assert(world.cells == initial);
	// Real inclination remains responsive after subtracting the measured bias.
	for (const auto &tilt : tilts) {
		control.reset();
		world.reset();
		const float before = center(world, tilt.horizontal);
		const sand_motion::Sample raw{tilt.sample.x - bias.x, tilt.sample.y + bias.y, tilt.sample.z};
		for (int i = 0; i < 250; ++i) {
			const auto gravity = control.update(raw);
			world.step(gravity.x, gravity.y);
		}
		assert((center(world, tilt.horizontal) - before) * tilt.sign > 5);
		assert(grains(world) == total);
	}
	assert(!control.set_level({0.5f, 0}));
	assert(!control.set_level({NAN, 0}));
	calibration.reset();
	for (int i = 0; i < 100; ++i) {
		assert(!calibration.add({0.6f, 0, 0.8f}, bias)); // Too tilted.
		assert(!calibration.add({0, 0, 2}, bias)); // Being moved.
	}
	for (int i = 0; i < 100; ++i)
		assert(!calibration.add({i % 2 ? 0.08f : -0.08f, 0, 0.997f}, bias));
	// The final sample in the unstable sequence starts the new stable window.
	for (int i = 0; i < 23; ++i)
		assert(!calibration.add({0.08f, 0, 0.997f}, bias));
	assert(calibration.add({0.08f, 0, 0.997f}, bias));
	// Hysteresis prevents stop/start chatter near the neutral threshold.
	sand::GravityControl hysteresis;
	for (int i = 0; i < 40; ++i)
		assert(hysteresis.update({-0.10f, 0, 0.995f}).x == 0);
	for (int i = 0; i < 40; ++i)
		hysteresis.update({-0.20f, 0, 0.98f});
	assert(hysteresis.update({-0.20f, 0, 0.98f}).x > 0);
	for (int i = 0; i < 40; ++i)
		hysteresis.update({-0.07f, 0, 0.998f});
	assert(hysteresis.update({-0.07f, 0, 0.998f}).x == 0);
	world.reset();
	world.stroke(0, 40, Simulation::width - 1, 40, 0);
	const auto walls = world.cells;
	for (int i = 0; i < 300; ++i)
		world.step(0, 1);
	for (int y = 0; y < Simulation::height; ++y)
		for (int x = 0; x < Simulation::width; ++x) {
			const int index = y * Simulation::width + x;
			if (walls[index] == Simulation::wall)
				assert(world.cells[index] == Simulation::wall);
			if (y > 42)
				assert(world.cells[index] == 0);
		}
	assert(grains(world) == total);
	// Brushes at every edge and diagonal strokes cannot escape the grid.
	for (int i = 0; i < 300; ++i) {
		world.brush(i % Simulation::width, (i * 7) % Simulation::height, i % 3);
		world.step(directions[i % 6][0], directions[i % 6][1]);
		if (i % 30 == 0)
			world.shuffle();
		assert(grains(world) == total);
	}
	world.cells.fill(0);
	world.cells[20 * Simulation::width + 20] = 1;
	world.step(0, 1);
	assert(world.cells[21 * Simulation::width + 20] == 1);
	assert(grains(world) == 1);
	world.reset();
	assert(world.cells == initial);
	std::puts("Sand: neutral calibration, bias/noise rejection, hysteresis, board tilt mapping, gravity in six directions, neutral plane, walls, conservation, brushes, shuffle and reset passed");
}
