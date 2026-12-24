#include "screen_calibration.hpp"
#include "safe_area.hpp"
#include "lvgl.h"
#include <algorithm>
#include <cstdint>

namespace screen_calibration {
namespace {
lv_obj_t *screen;
lv_obj_t *square;
lv_obj_t *value;
int side = safe_area::calibrated_size;
int maximum;

void update()
{
	lv_obj_set_size(square, side, side);
	lv_obj_center(square);
	lv_label_set_text_fmt(value, "%d x %d px", side, side);
}

void button(const char *text, int x, int delta)
{
	auto *object = lv_button_create(screen);
	lv_obj_set_size(object, 88, 64);
	lv_obj_align(object, LV_ALIGN_CENTER, x, 40);
	lv_obj_set_style_shadow_width(object, 0, 0);
	lv_obj_set_style_bg_color(object, lv_color_hex(0x167c77), 0);
	auto *caption = lv_label_create(object);
	lv_label_set_text(caption, text);
	lv_obj_set_style_text_font(caption, &lv_font_montserrat_26, 0);
	lv_obj_center(caption);
	lv_obj_add_event_cb(object, [](lv_event_t *event) {
		const auto code = lv_event_get_code(event);
		if (code != LV_EVENT_SHORT_CLICKED && code != LV_EVENT_LONG_PRESSED && code != LV_EVENT_LONG_PRESSED_REPEAT)
			return;
		const auto step = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
		side = std::clamp(side + step, 240, maximum);
		update();
	}, LV_EVENT_ALL, reinterpret_cast<void *>(static_cast<intptr_t>(delta)));
}
}

void start()
{
	screen = lv_obj_create(nullptr);
	lv_obj_remove_style_all(screen);
	lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(screen, false);
	auto *display = lv_obj_get_display(screen);
	maximum = std::min(lv_display_get_horizontal_resolution(display), lv_display_get_vertical_resolution(display));
	side = std::clamp(side, 240, maximum);
	// Deliberately bypass the safe area so the panel itself clips the square.
	square = lv_obj_create(screen);
	lv_obj_remove_style_all(square);
	lv_obj_set_style_border_color(square, lv_color_white(), 0);
	lv_obj_set_style_border_width(square, 1, 0);
	lv_obj_set_style_border_opa(square, LV_OPA_COVER, 0);
	lv_obj_set_clickable(square, false);
	lv_obj_set_scrollable(square, false);
	value = lv_label_create(screen);
	lv_obj_set_style_text_color(value, lv_color_white(), 0);
	lv_obj_set_style_text_font(value, &lv_font_montserrat_26, 0);
	lv_obj_align(value, LV_ALIGN_CENTER, 0, -48);
	button("-", -60, -1);
	button("+", 60, 1);
	update();
	lv_screen_load(screen);
}

void stop()
{
	if (screen)
		lv_obj_delete(screen);
	screen = square = value = nullptr;
}
}
