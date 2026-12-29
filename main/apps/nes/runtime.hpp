#pragma once
#include <cstddef>
#include <cstdint>

namespace fc_runtime {
	const char *load(size_t index);
	void resume();
	void pause();
	void stop();
	void reset();
	void set_pad(uint8_t pad);
	void set_volume(int volume);
	bool copy_frame(uint16_t *destination);
	bool sound_ok();
}
