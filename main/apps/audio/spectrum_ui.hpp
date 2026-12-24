#pragma once
#include "spectrum.hpp"
#include "lvgl.h"

namespace spectrum_ui {
	void create(lv_obj_t *parent);
	void reset();
	void show(bool visible);
	void theme(size_t index);
	void update(const spectrum::Frame &frame, float gain, const meter::Response &response, float dt);
}
