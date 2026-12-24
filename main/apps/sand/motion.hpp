#pragma once
namespace sand_motion {
	struct Sample { float x, y, z; };
	struct Gravity { float x, y; };
	// Screen text upright: right edge down -> +screen X, bottom edge down -> +screen Y.
	// Confirmed on this board: the accelerometer reports -X for right and +Y for down.
	inline Gravity screen_gravity(const Sample &sample)
	{
		return {-sample.x, sample.y};
	}
	bool load_level(Gravity &level);
	bool save_level(const Gravity &level);
	bool start();
	bool read(Sample &sample);
	void stop();
}
