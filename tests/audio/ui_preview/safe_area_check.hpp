#pragma once
#include "safe_area.hpp"
#include <cassert>

inline void check_safe_area(lv_obj_t *screen)
{
	lv_obj_update_layout(screen);
	const auto expected = safe_area::bounds(lv_obj_get_display(screen));
	assert(expected.x == 21 && expected.y == 21 && expected.size == 438);
	auto *root = safe_area::content(screen);
	lv_area_t area;
	lv_obj_get_coords(root, &area);
	assert(area.x1 == expected.x && area.y1 == expected.y);
	assert(lv_area_get_width(&area) == expected.size && lv_area_get_height(&area) == expected.size);
	assert(lv_obj_get_style_pad_left(root, LV_PART_MAIN) == 0 && lv_obj_get_style_pad_right(root, LV_PART_MAIN) == 0);
	assert(lv_obj_get_style_pad_top(root, LV_PART_MAIN) == 0 && lv_obj_get_style_pad_bottom(root, LV_PART_MAIN) == 0);
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
		auto *child = lv_obj_get_child(root, i);
		if (lv_obj_is_hidden(child))
			continue;
		lv_area_t bounds;
		lv_obj_get_coords(child, &bounds);
		assert(bounds.x1 >= area.x1 && bounds.x2 <= area.x2);
		assert(bounds.y1 >= area.y1 && bounds.y2 <= area.y2);
	}
}
