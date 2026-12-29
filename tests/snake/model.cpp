#include "model.hpp"
#include <cassert>
#include <cstdio>

using snake::Cell;
using snake::Direction;
using snake::Model;
using snake::Phase;

// Follow a closed route through every board square, avoiding the trailing body.
Direction cycle(Cell head)
{
	if (head.x == 0)
		return head.y ? Direction::up : Direction::right;
	if (head.y % 2 == 0)
		return head.x == Model::columns - 1 ? Direction::down : Direction::right;
	if (head.x > 1 || head.y == Model::rows - 1)
		return Direction::left;
	return Direction::down;
}

int main()
{
	Model model;
	assert(model.shade() == 0 && model.score() == 0 && model.length() == 3);
	assert(!model.step(Direction::left) && model.segment(0) == (Cell{5, 6}));
	for (int i = 0; i < 4; ++i)
		assert(model.step(Direction::right));
	assert(model.score() == 1 && model.shade() == 17 && model.length() == 4);
	assert(model.step(Direction::up));
	assert(model.step(Direction::left));
	assert(model.step(Direction::down)); // Legal entry into the vacating tail.
	model.reset();
	for (int i = 0; i < 6; ++i)
		assert(model.step(Direction::up));
	assert(!model.step(Direction::up) && model.phase() == Phase::lost);
	const Cell stopped = model.segment(0);
	assert(!model.step(Direction::right) && model.segment(0) == stopped);

	for (uint32_t seed = 0; seed < 100; ++seed) {
		model.reset(seed);
		int moves = 0;
		while (model.phase() == Phase::playing && ++moves < Model::target * Model::columns * Model::rows) {
			const int old_score = model.score(), old_shade = model.shade();
			assert(model.step(cycle(model.segment(0))));
			assert(model.shade() >= old_shade && model.shade() <= 255);
			assert(model.length() == 3 + model.score());
			if (model.score() != old_score)
				assert(model.shade() == old_shade + 17);
			if (model.phase() == Phase::playing) {
				assert(model.food().x >= 0 && model.food().x < Model::columns);
				assert(model.food().y >= 0 && model.food().y < Model::rows);
				for (int i = 0; i < model.length(); ++i)
					assert(model.food() != model.segment(i));
			}
		}
		assert(model.phase() == Phase::won && model.shade() == 255 && model.score() == 15);
		const Cell winner = model.segment(0);
		assert(!model.step(Direction::up) && model.segment(0) == winner);
	}

	model.reset(123);
	while (model.score() < 2)
		assert(model.step(cycle(model.segment(0))));
	const Direction loops[][4] = {
		{Direction::right, Direction::down, Direction::left, Direction::up},
		{Direction::left, Direction::up, Direction::right, Direction::down},
		{Direction::up, Direction::right, Direction::down, Direction::left},
		{Direction::down, Direction::left, Direction::up, Direction::right},
	};
	bool self_collision = false;
	for (const auto &loop : loops) {
		auto copy = model;
		for (const auto direction : loop) {
			const auto before = copy.segment(0);
			copy.step(direction);
			if (copy.phase() == Phase::lost && before.x > 0 && before.x < Model::columns - 1
				&& before.y > 0 && before.y < Model::rows - 1)
				self_collision = true;
		}
	}
	assert(self_collision);
	model.reset();
	assert(model.phase() == Phase::playing && model.score() == 0 && model.shade() == 0);
	std::puts("Snake: movement, reversal, growth, tail, walls, self collision, food placement, 100 complete wins, freeze and reset passed");
}
