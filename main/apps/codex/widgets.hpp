#pragma once
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "safe_area.hpp"

namespace ui {
lv_obj_t *content();
class DisplayLock {
public:
	DisplayLock() { esp_lv_adapter_lock(-1); }
	~DisplayLock() { esp_lv_adapter_unlock(); }
	DisplayLock(const DisplayLock &) = delete;
	DisplayLock &operator=(const DisplayLock &) = delete;
};

// The active LVGL screen owns the widgets. Handles expire when the screen is cleared.
class Label {
	lv_obj_t *obj = lv_label_create(content());

public:
	Label(const char *text, const lv_font_t &font, int y, unsigned rgb = 0xffffff)
	{
		lv_obj_set_style_text_font(obj, &font, 0);
		lv_label_set_text(obj, text);
		color(rgb).align(LV_ALIGN_TOP_MID, 0, y);
	}

	Label &align(lv_align_t anchor, int x, int y)
	{
		lv_obj_align(obj, anchor, x, y);
		return *this;
	}

	Label &color(unsigned rgb)
	{
		lv_obj_set_style_text_color(obj, lv_color_hex(rgb), 0);
		return *this;
	}

	void center(int width)
	{
		lv_obj_set_width(obj, width);
		lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
	}

	void text(const char *s) { lv_label_set_text(obj, s); }

	template<typename... Args>
	void format(const char *fmt, Args... args)
	{
		lv_label_set_text_fmt(obj, fmt, args...);
	}
};

class Gauge {
	lv_obj_t *arc = lv_arc_create(content());

public:
	static int size()
	{
		return safe_area::bounds(lv_obj_get_display(content())).size / 2 - 5;
	}

	static int offset()
	{
		return (safe_area::bounds(lv_obj_get_display(content())).size - size()) / 2;
	}

	explicit Gauge(int x)
	{
		lv_obj_set_size(arc, size(), size());
		lv_obj_align(arc, LV_ALIGN_TOP_MID, x, 70);
		lv_obj_set_clickable(arc, false);
		lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
		lv_arc_set_rotation(arc, 122);
		lv_arc_set_bg_angles(arc, 0, 296);
		lv_obj_set_style_arc_width(arc, 15, LV_PART_MAIN);
		lv_obj_set_style_arc_width(arc, 15, LV_PART_INDICATOR);
		lv_obj_set_style_arc_color(arc, lv_color_hex(0x202d40), LV_PART_MAIN);
		lv_arc_set_range(arc, 0, 100);
	}

	void set(int percent, unsigned rgb)
	{
		lv_obj_set_style_arc_color(arc, lv_color_hex(rgb), LV_PART_INDICATOR);
		lv_arc_set_value(arc, percent < 0 ? 0 : percent);
	}
};
} // namespace ui
