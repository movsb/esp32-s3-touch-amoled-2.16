#pragma once
#include <array>
#include <cstdint>

namespace snake {
enum class Direction { up, down, left, right };
enum class Phase { playing, lost, won };
struct Cell {
	int x, y;
	bool operator==(const Cell &) const = default;
};

class Model {
public:
	static constexpr int columns = 18, rows = 12, target = 15;

	explicit Model(uint32_t seed = 1) { reset(seed); }
	void reset(uint32_t seed = 1)
	{
		random = seed ? seed : 1;
		length_ = 3;
		score_ = 0;
		phase_ = Phase::playing;
		body_[0] = {5, 6};
		body_[1] = {4, 6};
		body_[2] = {3, 6};
		food_ = {9, 6};
	}

	bool step(Direction direction)
	{
		if (phase_ != Phase::playing)
			return false;
		Cell next = body_[0];
		switch (direction) {
		case Direction::up: --next.y; break;
		case Direction::down: ++next.y; break;
		case Direction::left: --next.x; break;
		case Direction::right: ++next.x; break;
		}
		// Ignore reversal into the neck without consuming a move.
		if (next == body_[1])
			return false;
		const bool eating = next == food_;
		if (next.x < 0 || next.x >= columns || next.y < 0 || next.y >= rows) {
			phase_ = Phase::lost;
			return false;
		}
		// The tail vacates its square on a non-growing move.
		for (int i = 0; i < length_ - (eating ? 0 : 1); ++i) {
			if (next == body_[i]) {
				phase_ = Phase::lost;
				return false;
			}
		}
		if (eating)
			++length_;
		for (int i = length_ - 1; i > 0; --i)
			body_[i] = body_[i - 1];
		body_[0] = next;
		if (eating && ++score_ == target)
			phase_ = Phase::won;
		else if (eating)
			place_food();
		return true;
	}

	int length() const { return length_; }
	int score() const { return score_; }
	int shade() const { return score_ * 255 / target; }
	Phase phase() const { return phase_; }
	Cell segment(int index) const { return body_[index]; }
	Cell food() const { return food_; }

private:
	std::array<Cell, columns * rows> body_{};
	int length_ = 3, score_ = 0;
	Phase phase_ = Phase::playing;
	Cell food_{};
	uint32_t random = 1;

	void place_food()
	{
		random ^= random << 13;
		random ^= random >> 17;
		random ^= random << 5;
		int free_index = random % (columns * rows - length_);
		for (int y = 0; y < rows; ++y) {
			for (int x = 0; x < columns; ++x) {
				const Cell candidate{x, y};
				bool occupied = false;
				for (int i = 0; i < length_; ++i)
					occupied |= body_[i] == candidate;
				if (!occupied && free_index-- == 0) {
					food_ = candidate;
					return;
				}
			}
		}
	}
};
}
