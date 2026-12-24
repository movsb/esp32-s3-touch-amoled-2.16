#pragma once
#include "lvgl.h"
#include <algorithm>

namespace safe_area {
// Largest fully visible centered square, measured on the physical 480x480 panel.
inline constexpr int calibrated_size = 438;
struct Bounds {
	int x, y, size;
};
inline Bounds bounds(lv_display_t *display)
{
	const int width = lv_display_get_horizontal_resolution(display);
	const int height = lv_display_get_vertical_resolution(display);
	const int size = std::min({width, height, calibrated_size});
	return {(width - size) / 2, (height - size) / 2, size};
}
inline lv_obj_t *create(lv_obj_t *screen)
{
	lv_obj_set_style_pad_all(screen, 0, 0);
	lv_obj_set_style_border_width(screen, 0, 0);
	lv_obj_set_scrollable(screen, false);
	const auto area = bounds(lv_obj_get_display(screen));
	auto *content = lv_obj_create(screen);
	lv_obj_remove_style_all(content);
	lv_obj_set_pos(content, area.x, area.y);
	lv_obj_set_size(content, area.size, area.size);
	lv_obj_set_style_pad_all(content, 0, 0);
	lv_obj_set_style_border_width(content, 0, 0);
	lv_obj_set_style_radius(content, 0, 0);
	lv_obj_set_clickable(content, false);
	lv_obj_set_scrollable(content, false);
	return content;
}
inline lv_obj_t *content(lv_obj_t *screen)
{
	return lv_obj_get_child(screen, 0);
}
inline void constrain_dropdown(lv_obj_t *dropdown)
{
	lv_obj_add_event_cb(dropdown, [](lv_event_t *event) {
		auto *object = lv_event_get_target_obj(event);
		auto *parent = lv_obj_get_parent(object);
		lv_obj_update_layout(parent);
		lv_area_t area, control;
		lv_obj_get_coords(parent, &area);
		lv_obj_get_coords(object, &control);
		auto *list = lv_dropdown_get_list(object);
		lv_obj_set_style_shadow_width(list, 0, 0);
		lv_obj_set_style_outline_width(list, 0, 0);
		lv_obj_set_style_max_width(list, lv_area_get_width(&area), 0);
		lv_obj_set_style_max_height(list, std::max<int32_t>(1, area.y2 - control.y2), 0);
	}, LV_EVENT_READY, nullptr);
	lv_dropdown_set_dir(dropdown, LV_DIR_BOTTOM);
}
}
