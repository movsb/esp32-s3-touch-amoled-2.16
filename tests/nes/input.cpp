#include "engine.hpp"
#include "controls.hpp"
#include "cst92xx_report.h"
#include <array>
#include <cassert>
#include <cstdio>

static void test_controls()
{
	fc::Controls controls;
	int direction, a, b, duplicate;
	controls.set(&direction, fc::right);
	controls.set(&a, fc::a);
	controls.set(&b, fc::b);
	assert(controls.value() == (fc::right | fc::a | fc::b));
	controls.set(&direction, fc::up | fc::right);
	controls.set(&a, 0);
	assert(controls.value() == (fc::up | fc::right | fc::b));
	controls.set(&duplicate, fc::b);
	controls.set(&b, 0);
	assert(controls.value() & fc::b);
	controls.clear();
	assert(controls.value() == 0);
}

static void test_reports()
{
	std::array<uint8_t, 30> data{};
	cst92xx_point_t points[5];
	auto point = [&](int slot, int id, int x, int y, bool down = true) {
		auto *p = data.data() + slot * 5 + (slot ? 2 : 0);
		p[0] = (id << 4) | (down ? 6 : 0);
		p[1] = x >> 4;
		p[2] = y >> 4;
		p[3] = ((x & 15) << 4) | (y & 15);
	};
	assert(cst92xx_decode(data.data(), data.size(), points) == 0);
	data[5] = 5;
	data[6] = 0xab;
	for (int i = 0; i < 5; ++i)
		point(i, 4 - i, 10 + i * 90, 400 - i * 70);
	assert(cst92xx_decode(data.data(), data.size(), points) == 5);
	for (int i = 0; i < 5; ++i)
		assert(points[i].id == 4 - i && points[i].x == 10 + i * 90 && points[i].y == 400 - i * 70);
	point(0, 4, 0, 0, false); // A released record must not leave a hole.
	assert(cst92xx_decode(data.data(), data.size(), points) == 4 && points[0].id == 3);
	assert(cst92xx_decode(data.data(), 10, points) == -1);
	data[5] = 6;
	assert(cst92xx_decode(data.data(), data.size(), points) == -1);
	data[5] = 2;
	point(0, 1, 50, 100);
	point(1, 1, 200, 300);
	assert(cst92xx_decode(data.data(), data.size(), points) == -1);
	point(1, 3, 200, 300);
	assert(cst92xx_decode(data.data(), data.size(), points) == 2);
	point(0, 0, 0, 0, false);
	assert(cst92xx_decode(data.data(), data.size(), points) == 1 && points[0].id == 3);
	point(0, 1, 50, 100);
	data[6] = 0;
	assert(cst92xx_decode(data.data(), data.size(), points) == -1);
}

int main()
{
	test_controls();
	test_reports();
	std::puts("FC input: multi-touch key merging and hardware touch reports passed");
}
