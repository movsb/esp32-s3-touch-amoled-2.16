#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace sand {
// One cell per grain: occupancy enforces collisions and conserves material.
class Simulation {
public:
	static constexpr int width = 73;
	static constexpr int height = 57;
	static constexpr uint8_t wall = 255;
	std::array<uint8_t, width * height> cells{};

	Simulation() { reset(); }
	uint32_t random()
	{
		seed ^= seed << 13;
		seed ^= seed >> 17;
		seed ^= seed << 5;
		return seed;
	}
	bool inside(int x, int y) const { return x >= 0 && x < width && y >= 0 && y < height; }
	void reset()
	{
		cells.fill(0);
		for (int y = 8; y < 34; ++y)
			for (int x = 10; x < width - 10; ++x)
				cells[y * width + x] = 1 + (y / 5) % 5;
	}
	void shuffle()
	{
		for (size_t i = 0; i < cells.size() * 2; ++i) {
			const auto a = random() % cells.size(), b = random() % cells.size();
			if (cells[a] != wall && cells[b] != wall)
				std::swap(cells[a], cells[b]);
		}
	}
	// Draw only into empty cells; erase only barriers, never grains.
	void brush(int cx, int cy, int mode)
	{
		for (int y = cy - 2; y <= cy + 2; ++y)
			for (int x = cx - 2; x <= cx + 2; ++x) {
				if (!inside(x, y) || (x - cx) * (x - cx) + (y - cy) * (y - cy) > 5)
					continue;
				auto &cell = cells[y * width + x];
				if (mode == 0 && !cell)
					cell = wall;
				else if (mode == 1 && cell == wall)
					cell = 0;
				else if (mode == 2 && cell != wall) {
					const int nx = x + static_cast<int>(random() % 9) - 4;
					const int ny = y + static_cast<int>(random() % 9) - 4;
					if (inside(nx, ny) && cells[ny * width + nx] != wall)
						std::swap(cell, cells[ny * width + nx]);
				}
			}
	}
	void stroke(int x0, int y0, int x1, int y1, int mode)
	{
		const int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
		for (int i = 0; i <= steps; ++i)
			brush(x0 + (x1 - x0) * i / std::max(1, steps), y0 + (y1 - y0) * i / std::max(1, steps), mode);
	}
	bool step(float gx, float gy)
	{
		const float strength = std::min(1.0f, std::hypot(gx, gy));
		if (strength < 0.06f)
			return false; // Face-up: no invented downward force.
		const bool horizontal = std::abs(gx) > std::abs(gy);
		const int dx = gx > 0 ? 1 : -1, dy = gy > 0 ? 1 : -1;
		const int fx = horizontal ? dx : 0, fy = horizontal ? 0 : dy;
		const float slope = horizontal ? gy / std::abs(gx) : gx / std::abs(gy);
		moved.fill(false);
		bool changed = false;
		// Traverse from the gravity-facing edge; each grain moves at most once.
		for (int j = 0; j < height; ++j) {
			const int y = gy >= 0 ? height - 1 - j : j;
			const bool reverse = random() & 1;
			for (int i = 0; i < width; ++i) {
				const int x = horizontal ? (gx >= 0 ? width - 1 - i : i) : (reverse ? width - 1 - i : i);
				const int from = y * width + x;
				if (!cells[from] || cells[from] == wall || moved[from] || random() % 1000 >= strength * 1000)
					continue;
				const int side = (static_cast<int>(random() % 2001) - 1000 < slope * 1000) ? 1 : -1;
				auto move = [&](int nx, int ny) {
					if (!inside(nx, ny) || cells[ny * width + nx])
						return false;
					const int to = ny * width + nx;
					std::swap(cells[from], cells[to]);
					moved[to] = true;
					changed = true;
					return true;
				};
				// With tilt on both axes, prefer a diagonal with matching probability.
				const bool diagonal = random() % 1000 < std::abs(slope) * 1000;
				const int sx = horizontal ? 0 : side, sy = horizontal ? side : 0;
				if (diagonal && move(x + fx + sx, y + fy + sy))
					continue;
				if (move(x + fx, y + fy))
					continue;
				if (!move(x + fx + sx, y + fy + sy))
					move(x + fx - sx, y + fy - sy);
			}
		}
		return changed;
	}
private:
	uint32_t seed = 0x91e10da5;
	std::array<bool, width * height> moved{};
};
}
